#include <algorithm>
#include <cmath>

#include "sdr_detector.hpp"

using namespace de::sdr;


void CSDRSignalDetector::configure (const double threshold_dbm,
                                    const uint32_t debounce_sweeps,
                                    const double throttle_s,
                                    const double rise_db)
{
    m_threshold_dbm   = threshold_dbm;
    m_debounce_sweeps = debounce_sweeps == 0 ? 1 : debounce_sweeps;
    m_throttle_s      = throttle_s;
    m_rise_db         = rise_db;
    reset();
}


void CSDRSignalDetector::reset ()
{
    m_band_state.clear();
    m_last_fired.clear();
}


bool CSDRSignalDetector::processSweep (const double freq_min_hz,
                                       const double freq_step_hz,
                                       const std::vector<float>& bins_dbm,
                                       const double now_s,
                                       SDR_Detection& detection)
{
    if (bins_dbm.empty() || (freq_step_hz <= 0.0))
    {
        // DE-0181: an empty (or step-less) frame carries no band
        // identity - it is a read hiccup, not evidence that a band went
        // quiet. Only a real frame with a below-threshold peak resets
        // its own band's debounce, so no band state is touched here.
        return false;
    }

    // the frame's frequency range identifies its band; a frame that
    // carries no above-threshold peak resets only its own band
    const std::pair<int64_t,int64_t> band_key = {
        static_cast<int64_t>(std::llround(freq_min_hz)),
        static_cast<int64_t>(std::llround(freq_step_hz * bins_dbm.size()))};
    BandDebounce& band = m_band_state[band_key];

    // strongest bin
    const auto peak_it = std::max_element(bins_dbm.begin(), bins_dbm.end());
    const size_t peak_index = static_cast<size_t>(peak_it - bins_dbm.begin());
    const double peak_dbm = *peak_it;
    const double peak_freq_hz = freq_min_hz + (peak_index + 0.5) * freq_step_hz;

    if (peak_dbm < m_threshold_dbm)
    {
        band.consec = 0;
        return false;
    }

    // debounce: same bin cluster (within one step) on consecutive frames
    // of this band
    if ((band.consec > 0) && (std::fabs(peak_freq_hz - band.candidate_freq_hz) <= freq_step_hz))
    {
        ++band.consec;
    }
    else
    {
        band.consec = 1;
    }
    band.candidate_freq_hz = peak_freq_hz;

    if (band.consec < m_debounce_sweeps) return false;

    // throttle: max one event per throttle_s per frequency bin, unless the
    // RSSI improved by rise_db over the last reported value.
    const int64_t key = static_cast<int64_t>(std::llround(peak_freq_hz / freq_step_hz));
    const auto it = m_last_fired.find(key);
    if (it != m_last_fired.end())
    {
        const bool cooled_down = (now_s - it->second.first) >= m_throttle_s;
        const bool risen       = peak_dbm >= (it->second.second + m_rise_db);
        if (!cooled_down && !risen) return false;
    }
    m_last_fired[key] = {now_s, peak_dbm};

    // snr above the frame's median noise floor
    std::vector<float> sorted = bins_dbm;
    const auto mid = sorted.begin() + sorted.size() / 2;
    std::nth_element(sorted.begin(), mid, sorted.end());
    const double noise_dbm = *mid;

    detection.freq_hz  = peak_freq_hz;
    detection.rssi_dbm = peak_dbm;
    detection.snr_db   = peak_dbm - noise_dbm;

    return true;
}
