#ifndef SDR_SIM_HPP_
#define SDR_SIM_HPP_

/**
 * @brief GL-0139: the de_sdr_sim-only glue between the de_common sim
 * layer and the module. Compiles into the sim target only; the
 * production binary carries no symbol from this file.
 *
 * init() binds the Studio feed port (sim.feed.port), subscribes the
 * "emitters" kind into CSDRVirtualDevice::setEmitters and opens the
 * truth writer (sim.truth_path). onSignal() writes one truth row per
 * fired sdr.signal, in the SENSORS.md detection schema.
 *
 * No "pose" kind exists on purpose: the unit position keeps arriving
 * on the production 9102 path (sdr_parser.cpp), so that path stays
 * under test.
 */

#include "../de_common/de_sim/de_sim_feed.hpp"
#include "../de_common/helpers/json_nlohmann.hpp"

namespace de
{
namespace sdr
{
    class CSDRSim
    {
        public:

            static CSDRSim& getInstance()
            {
                static CSDRSim instance;
                return instance;
            }

            CSDRSim(CSDRSim const&)              = delete;
            void operator=(CSDRSim const&)       = delete;

            /// bind the feed, subscribe "emitters", open truth.jsonl
            void init ();

            /// feed + truth writer teardown
            void uninit ();

            /// one truth row per fired sdr.signal (SENSORS.md schema).
            /// freq_step_hz is the detector's bar step, used to name
            /// the emitter owning the reported (quantized) peak
            void onSignal (const Json_de& payload, const double freq_step_hz = 0.0);

        private:

            CSDRSim() = default;
            ~CSDRSim() { uninit(); }

            void onEmitters (const de::sim::FeedMessage& msg);

            /// GL-0181: sim "device" feed - {open_fail, lost} fault
            /// flags for the virtual device
            void onDevice (const de::sim::FeedMessage& msg);

        private:

            bool m_started = false;
    };
}
}

#endif
