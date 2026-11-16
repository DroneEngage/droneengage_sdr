#ifndef SDR_DETECTOR_H_
#define SDR_DETECTOR_H_

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace de
{
namespace sdr
{

    /**
     * @brief a detected spectrum peak that passed debounce + throttle.
     */
    typedef struct
    {
        double freq_hz  = 0.0;
        double rssi_dbm = 0.0;
        double snr_db   = 0.0;   // peak above the sweep's median noise floor
    } SDR_Detection;


    /**
     * @brief pure spectrum-peak detector used by the "sdr" capability scan.
     *
     * Input is one spectrum frame per call: m_bars averaged magnitudes
     * already converted to dBm. A "detection" is the strongest bin above
     * threshold_dbm. It must repeat (same bin cluster within one frequency
     * step) for debounce_sweeps consecutive frames before the first event.
     *
     * Afterwards events are throttled to at most one per throttle_s seconds
     * per frequency bin (freq_hz quantised to freq_step_hz), except that a
     * peak rising >= rise_db dB over the last reported RSSI fires
     * immediately. Debounce state is kept per band (the frame's frequency
     * range), so in a multi-band scan a below-threshold frame from one
     * band does not reset another band's count. All band state and the
     * throttle table are reset on configure()/reset(), and a band's
     * debounce resets whenever a frame of that band has no
     * above-threshold peak.
     */
    class CSDRSignalDetector
    {
        public:

            CSDRSignalDetector() {}

            void configure (const double threshold_dbm,
                            const uint32_t debounce_sweeps,
                            const double throttle_s = 3.0,
                            const double rise_db = 6.0);

            void reset ();

            /**
             * @brief feed one spectrum frame.
             * @param freq_min_hz  lowest bin edge ("fcm" on the 6516 wire)
             * @param freq_step_hz bin width in Hz ("fcst")
             * @param bins_dbm     bin magnitudes in dBm (20*log10 of the
             *                     linear bars emitted by CSDRDriver)
             * @param now_s        timestamp in seconds (caller clock)
             * @param detection    filled when the call returns true
             * @return true when a "sdr.signal" event should be fired
             */
            bool processSweep (const double freq_min_hz,
                               const double freq_step_hz,
                               const std::vector<float>& bins_dbm,
                               const double now_s,
                               SDR_Detection& detection);

        private:

            double   m_threshold_dbm    = -70.0;
            uint32_t m_debounce_sweeps  = 3;
            double   m_throttle_s       = 3.0;
            double   m_rise_db          = 6.0;

            // debounce state per band, keyed by the frame's frequency
            // range {freq_min_hz, span_hz}: in a multi-band scan the
            // sweeps alternate between bands and must not share one
            // counter (MP-0459)
            struct BandDebounce
            {
                double   candidate_freq_hz = 0.0;
                uint32_t consec            = 0;
            };
            std::map<std::pair<int64_t,int64_t>, BandDebounce> m_band_state;

            // per-frequency throttle: quantised bin -> {last fired s, rssi}
            std::map<int64_t, std::pair<double,double>> m_last_fired;
    };

}
}

#endif
