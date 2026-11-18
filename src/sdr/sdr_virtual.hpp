#ifndef SDR_VIRTUAL_H_
#define SDR_VIRTUAL_H_

#include <cstdint>
#include <cstddef>
#include <atomic>
#include <mutex>
#include <string>
#include <random>
#include <vector>

#include "../de_common/helpers/json_nlohmann.hpp"
using Json_de = nlohmann::json;


namespace de
{
namespace sdr
{

    /**
     * @brief one simulated transmitter. Two flavours:
     *  - fixed power: "power_dbm" is the PEAK bar level the emitter shows
     *    at the default gain (bw_hz spreads the spectral look, not the
     *    peak height);
     *  - positioned ("pos" in degE7): rssi follows the same log-distance
     *    path-loss model used by sdr_radius.hpp, computed against the
     *    unit's current location (setUnitPosition).
     * Internal synthesis state (phases, current offset) is kept on the
     * same struct.
     */
    typedef struct sdrVirtualEmitter
    {
        double freq_hz            = 0.0;
        double power_dbm          = -60.0;
        bool   positioned         = false;
        int32_t pos_lat_e7        = 0;
        int32_t pos_lng_e7        = 0;
        double ref_dbm_1m         = -30.0;
        double path_loss_n        = 2.7;
        double bw_hz              = 12500.0;
        double drift_hz_per_s     = 0.0;
        std::string tid;                    ///< world entity id (truth rows), empty = unnamed

        // synthesis state
        double freq_current_hz    = 0.0;   // absolute frequency incl. drift
        double f_off_current_hz   = 0.0;   // FFT-domain offset (wrapped, see setSampleParams)
        double carrier_phase      = 0.0;
        double noise_phase        = 0.0;
        double noise_std          = 0.0;
        double amplitude          = 0.0;
        bool   in_band            = false;
    } SDR_VirtualEmitter;


    /**
     * @brief synthetic SDR front-end ("virtualSDR"). Produces interleaved
     * float I/Q samples (CF32) shaped like a SoapySDR readStream result:
     * a Gaussian noise floor plus configured emitters modulated as
     * phase-noise carriers.
     *
     * Amplitude calibration is approximate (real SDRs are uncalibrated
     * anyway): a tone at "power_dbm" lands within a few dB of that level
     * once CSDRDriver converts the FFT bars with 20*log10. Emitter
     * frequencies outside [fc - s/2, fc + s/2] are skipped, like a real
     * front-end passband. "freq_hz" is where the peak appears in the
     * reported spectrum (the 6516 fcm/fcst convention), so sdr.signal
     * reports the configured frequency.
     */
    class CSDRVirtualDevice
    {
        public:

            static CSDRVirtualDevice& getInstance()
            {
                static CSDRVirtualDevice instance;

                return instance;
            }

            CSDRVirtualDevice(CSDRVirtualDevice const&)           = delete;
            void operator=(CSDRVirtualDevice const&)              = delete;


        private:

            CSDRVirtualDevice()
            {

            }


        public:

            ~CSDRVirtualDevice ()
            {

            }

        public:

            /// parse the "virtual_sdr" config block (emitters, noise floor, seed)
            void configure (const Json_de& virtual_sdr_config);

            /// unit position used by positioned emitters (lat/lng in degrees)
            void setUnitPosition (const bool valid, const double lat_deg, const double lng_deg);

            /// receiver gain in dB; output is scaled relative to the 50 dB default
            void setGain (const double gain_db);

            /// retune / reconfigure - called on openSDR() and every scan hop
            void setSampleParams (const double frequency_center_hz, const double sample_rate, const size_t fft_size);

            /// replace the emitter list from a sim "emitters" feed
            /// message (data is the {emitters:[...]} object or the bare
            /// array) - safe against the read thread
            void setEmitters (const Json_de& emitters);

            /// GL-0181: sim "device" feed faults. open_fail makes the
            /// driver's openSDR take the NULL-device failure path; lost
            /// makes startStreamingOnce take the stream-error path.
            /// Atomics - the feed thread writes, the driver reads.
            void setDeviceFault (const bool open_fail, const bool lost);
            bool openFails () const;
            bool deviceLost () const;

            /// tid of the emitter owning the peak at freq_hz, else
            /// "clutter" (the Studio stub's truth-row rule). The
            /// detector reports bar centers, so tol_hz must carry the
            /// bar step - half a bw plus half a bar catches a peak a
            /// full bar from the emitter center
            std::string emitterTidAt (const double freq_hz, const double tol_hz = 0.0) const;

            /// fill out_interleaved with num_elems CF32 samples; returns samples written
            size_t readSamples (float* out_interleaved, const size_t num_elems);

            inline bool isRealtime() const
            {
                return m_realtime;
            }

        private:

            double effectivePowerDbm (const SDR_VirtualEmitter& emitter) const;

            /// per-emitter synthesis state at a retune or a setEmitters
            /// swap (caller holds m_lock)
            void initEmitterState (SDR_VirtualEmitter& emitter) const;

        private:

            bool   m_realtime             = true;
            double m_noise_floor_dbm      = -95.0;
            double m_fallback_distance_m  = 1000.0;
            double m_gain_db              = 50.0;

            double m_frequency_center_hz  = 0.0;
            double m_sample_rate          = 0.0;
            size_t m_fft_size             = 0;
            double m_noise_sigma          = 0.0;

            bool   m_unit_position_valid  = false;
            double m_unit_lat_deg         = 0.0;
            double m_unit_lng_deg         = 0.0;

            double m_time_s               = 0.0;

            std::vector<SDR_VirtualEmitter> m_emitters;
            /// GL-0181: device-fault flags from the sim "device" feed -
            /// atomics, written by the feed thread, read by the driver
            std::atomic<bool> m_fault_open_fail {false};
            std::atomic<bool> m_fault_lost      {false};
            /// guards m_emitters and the synthesis state it carries -
            /// the feed thread's setEmitters swaps it while the read
            /// thread iterates it (GL-0139)
            mutable std::mutex m_lock;
            std::mt19937 m_rng;
            std::normal_distribution<double> m_gauss{0.0, 1.0};
    };
}
}

#endif
