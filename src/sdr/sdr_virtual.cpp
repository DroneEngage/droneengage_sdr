#include <cmath>

#include "../de_common/helpers/helpers.hpp"
#include "../de_common/de_libs/geo_projection.hpp"

#include "sdr_virtual.hpp"


using namespace de::sdr;

#define VIRTUAL_SDR_DEFAULT_SEED    7


/// one emitter entry of the config/feed JSON -> SDR_VirtualEmitter.
/// false when freq_hz is missing or not numeric (the entry is skipped).
static bool parseEmitter (const Json_de& emitter_config, SDR_VirtualEmitter& emitter)
{
    if (!validateField(emitter_config, "freq_hz", Json_de::value_t::number_float)
        && !validateField(emitter_config, "freq_hz", Json_de::value_t::number_integer)
        && !validateField(emitter_config, "freq_hz", Json_de::value_t::number_unsigned))
    {
        std::cout << "virtual_sdr: emitter without valid freq_hz skipped." << std::endl;
        return false;
    }

    emitter.freq_hz = emitter_config["freq_hz"].get<double>();

    // DE-0212: positive coordinates parse as number_unsigned, so a strict
    // value_t check drops the positioned flag on them. is_number_integer()
    // covers both signed and unsigned integers.
    if (emitter_config.contains("pos") && emitter_config["pos"].is_object()
        && emitter_config["pos"].value("lat", Json_de()).is_number_integer()
        && emitter_config["pos"].value("lng", Json_de()).is_number_integer())
    {
        emitter.positioned  = true;
        emitter.pos_lat_e7  = emitter_config["pos"]["lat"].get<int32_t>();
        emitter.pos_lng_e7  = emitter_config["pos"]["lng"].get<int32_t>();
        emitter.ref_dbm_1m  = emitter_config.value("ref_dbm_1m", -30.0);
        emitter.path_loss_n = emitter_config.value("path_loss_n", 2.7);
    }

    emitter.power_dbm      = emitter_config.value("power_dbm", -60.0);
    emitter.bw_hz          = emitter_config.value("bw_hz", 12500.0);
    emitter.drift_hz_per_s = emitter_config.value("drift_hz_per_s", 0.0);
    emitter.tid            = emitter_config.value("tid", std::string());

    return true;
}


void CSDRVirtualDevice::configure (const Json_de& virtual_sdr_config)
{
    std::lock_guard<std::mutex> lock(m_lock);
    if (virtual_sdr_config.is_null() || !virtual_sdr_config.is_object())
    {
        // no config block: device still works as a pure noise source
        m_rng.seed(VIRTUAL_SDR_DEFAULT_SEED);
        return;
    }

    if (virtual_sdr_config.contains("realtime") && virtual_sdr_config["realtime"].is_boolean())
    {
        m_realtime = virtual_sdr_config["realtime"].get<bool>();
    }

    if (virtual_sdr_config.contains("noise_floor_dbm") && virtual_sdr_config["noise_floor_dbm"].is_number())
    {
        m_noise_floor_dbm = virtual_sdr_config["noise_floor_dbm"].get<double>();
    }

    if (virtual_sdr_config.contains("fallback_distance_m") && virtual_sdr_config["fallback_distance_m"].is_number())
    {
        m_fallback_distance_m = virtual_sdr_config["fallback_distance_m"].get<double>();
    }

    uint64_t seed = VIRTUAL_SDR_DEFAULT_SEED;
    if (virtual_sdr_config.contains("seed") && virtual_sdr_config["seed"].is_number())
    {
        seed = virtual_sdr_config["seed"].get<uint64_t>();
    }
    m_rng.seed(seed);

    m_emitters.clear();

    if (!virtual_sdr_config.contains("emitters") || !virtual_sdr_config["emitters"].is_array())
    {
        return;
    }

    for (const Json_de& emitter_config : virtual_sdr_config["emitters"])
    {
        SDR_VirtualEmitter emitter;
        if (parseEmitter(emitter_config, emitter))
        {
            m_emitters.push_back(emitter);
        }
    }

    std::cout << "virtual_sdr: " << m_emitters.size() << " emitter(s) configured." << std::endl;
}


void CSDRVirtualDevice::setUnitPosition (const bool valid, const double lat_deg, const double lng_deg)
{
    std::lock_guard<std::mutex> lock(m_lock);
    m_unit_position_valid = valid;
    m_unit_lat_deg        = lat_deg;
    m_unit_lng_deg        = lng_deg;
}


void CSDRVirtualDevice::setGain (const double gain_db)
{
    std::lock_guard<std::mutex> lock(m_lock);
    m_gain_db = gain_db;
}


void CSDRVirtualDevice::setSampleParams (const double frequency_center_hz, const double sample_rate, const size_t fft_size)
{
    std::lock_guard<std::mutex> lock(m_lock);
    m_frequency_center_hz = frequency_center_hz;
    m_sample_rate         = sample_rate;
    m_fft_size            = fft_size;

    if ((m_sample_rate <= 0.0) || (m_fft_size == 0)) return;

    // complex white noise scaled so the mean FFT-bin magnitude (Rayleigh:
    // sigma * sqrt(N * pi / 2)) lands at noise_floor_dbm after 20*log10
    m_noise_sigma = std::pow(10.0, m_noise_floor_dbm / 20.0)
                  * std::sqrt(2.0 / (static_cast<double>(m_fft_size) * M_PI));

    for (SDR_VirtualEmitter& emitter : m_emitters)
    {
        initEmitterState(emitter);
    }
}


void CSDRVirtualDevice::initEmitterState (SDR_VirtualEmitter& emitter) const
{
    emitter.freq_current_hz  = emitter.freq_hz;
    // The driver maps the unshifted FFT output linearly onto
    // [fc - s/2, fc + s/2] (6516 fcm/fcst): FFT bin i displays at
    // fmin + i*step. So the peak lands on freq_hz when the FFT-domain
    // offset is (freq_hz - fmin) wrapped into (-s/2, s/2], NOT the
    // physical offset freq_hz - fc.
    // a feed message can arrive before the first setSampleParams:
    // m_sample_rate is 0 then, and the wrap loop below would spin
    // forever while m_lock is held (GL-0139)
    if (m_sample_rate <= 0.0)
    {
        emitter.f_off_current_hz = 0.0;
        emitter.carrier_phase    = 0.0;
        emitter.noise_phase      = 0.0;
        emitter.noise_std        = 0.0;
        return;
    }

    emitter.f_off_current_hz = emitter.freq_hz - m_frequency_center_hz
                             + 0.5 * m_sample_rate;
    while (emitter.f_off_current_hz >= 0.5 * m_sample_rate)
    {
        emitter.f_off_current_hz -= m_sample_rate;
    }
    while (emitter.f_off_current_hz < -0.5 * m_sample_rate)
    {
        emitter.f_off_current_hz += m_sample_rate;
    }
    emitter.carrier_phase    = 0.0;
    emitter.noise_phase      = 0.0;
    // random-walk phase noise -> Lorentzian spread; FWHM ~ bw_hz
    emitter.noise_std = std::sqrt(2.0 * M_PI * std::max(0.0, emitter.bw_hz) / m_sample_rate);
    if (emitter.noise_std > 1.0) emitter.noise_std = 1.0;
}


void CSDRVirtualDevice::setEmitters (const Json_de& emitters)
{
    std::lock_guard<std::mutex> lock(m_lock);

    // a feed message carries {emitters:[...]}; a bare array also works
    const Json_de& list = (emitters.is_object() && emitters.contains("emitters"))
                        ? emitters["emitters"] : emitters;
    if (!list.is_array()) return;

    std::vector<SDR_VirtualEmitter> next;
    for (const Json_de& emitter_config : list)
    {
        SDR_VirtualEmitter emitter;
        if (parseEmitter(emitter_config, emitter))
        {
            initEmitterState(emitter);
            next.push_back(emitter);
        }
    }
    m_emitters.swap(next);
}


void CSDRVirtualDevice::setDeviceFault (const bool open_fail, const bool lost)
{
    m_fault_open_fail.store(open_fail, std::memory_order_relaxed);
    m_fault_lost.store(lost, std::memory_order_relaxed);
}


bool CSDRVirtualDevice::openFails () const
{
    return m_fault_open_fail.load(std::memory_order_relaxed);
}


bool CSDRVirtualDevice::deviceLost () const
{
    return m_fault_lost.load(std::memory_order_relaxed);
}


std::string CSDRVirtualDevice::emitterTidAt (const double freq_hz, const double tol_hz) const
{
    std::lock_guard<std::mutex> lock(m_lock);

    for (const SDR_VirtualEmitter& emitter : m_emitters)
    {
        if (emitter.tid.empty()) continue;
        if (std::fabs(emitter.freq_hz - freq_hz) <= 0.5 * emitter.bw_hz + tol_hz)
        {
            return emitter.tid;
        }
    }
    return "clutter";
}


double CSDRVirtualDevice::effectivePowerDbm (const SDR_VirtualEmitter& emitter) const
{
    if (!emitter.positioned) return emitter.power_dbm;

    const double distance_m = m_unit_position_valid
        ? std::max(1.0, de::geo::geoDistanceM(m_unit_lat_deg, m_unit_lng_deg,
                                            emitter.pos_lat_e7 * 1e-7,
                                            emitter.pos_lng_e7 * 1e-7))
        : m_fallback_distance_m;

    return emitter.ref_dbm_1m - 10.0 * emitter.path_loss_n * std::log10(distance_m);
}


size_t CSDRVirtualDevice::readSamples (float* out_interleaved, const size_t num_elems)
{
    std::lock_guard<std::mutex> lock(m_lock);
    if ((out_interleaved == nullptr) || (m_sample_rate <= 0.0) || (m_fft_size == 0))
    {
        return 0;
    }

    const double dt = 1.0 / m_sample_rate;

    // resolve per-read emitter state (positioned power depends on the
    // unit position, which may move between frames)
    for (SDR_VirtualEmitter& emitter : m_emitters)
    {
        const double power_dbm = effectivePowerDbm(emitter);
        // a coherent tone of amplitude A over fft_size samples gives an
        // FFT bin magnitude of A * fft_size -> 20*log10 ~= power_dbm.
        // power_dbm is the PEAK bar level the emitter shows: the random
        // phase noise spreads its energy over ~bw_hz bins with a
        // Lorentzian shape, so the amplitude is boosted by sqrt(pi*bw/2)
        // to keep the peak at power_dbm regardless of bandwidth.
        const double spread_boost = (emitter.bw_hz > 1.0)
            ? std::sqrt(M_PI * emitter.bw_hz / 2.0)
            : 1.0;
        emitter.amplitude = std::pow(10.0, power_dbm / 20.0)
                          * spread_boost
                          / static_cast<double>(m_fft_size);
        // passband check uses the physical offset, like a real front end
        emitter.in_band = std::fabs(emitter.freq_current_hz - m_frequency_center_hz)
                        <= (0.5 * m_sample_rate);
    }

    // gain relative to the 50 dB default, applied like a real front end
    const double gain_linear = std::pow(10.0, (m_gain_db - 50.0) / 20.0);

    for (size_t n = 0; n < num_elems; ++n)
    {
        double sample_i = m_gauss(m_rng) * m_noise_sigma;
        double sample_q = m_gauss(m_rng) * m_noise_sigma;

        for (SDR_VirtualEmitter& emitter : m_emitters)
        {
            if (!emitter.in_band) continue;

            emitter.freq_current_hz  += emitter.drift_hz_per_s * dt;
            emitter.f_off_current_hz += emitter.drift_hz_per_s * dt;
            if (emitter.f_off_current_hz >= 0.5 * m_sample_rate)
            {
                emitter.f_off_current_hz -= m_sample_rate;
            }
            else if (emitter.f_off_current_hz < -0.5 * m_sample_rate)
            {
                emitter.f_off_current_hz += m_sample_rate;
            }
            emitter.carrier_phase    += 2.0 * M_PI * emitter.f_off_current_hz * dt;
            emitter.noise_phase      += m_gauss(m_rng) * emitter.noise_std;

            const double phase = emitter.carrier_phase + emitter.noise_phase;
            sample_i += emitter.amplitude * std::cos(phase);
            sample_q += emitter.amplitude * std::sin(phase);

            if (std::fabs(emitter.carrier_phase) > 1e6)
            {
                emitter.carrier_phase = std::fmod(emitter.carrier_phase, 2.0 * M_PI);
            }
            if (std::fabs(emitter.noise_phase) > 1e6)
            {
                emitter.noise_phase = std::fmod(emitter.noise_phase, 2.0 * M_PI);
            }
        }

        out_interleaved[2 * n]     = static_cast<float>(sample_i * gain_linear);
        out_interleaved[2 * n + 1] = static_cast<float>(sample_q * gain_linear);
    }

    m_time_s += static_cast<double>(num_elems) * dt;

    return num_elems;
}
