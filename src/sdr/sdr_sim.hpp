#ifndef SDR_SIM_HPP_
#define SDR_SIM_HPP_

/**
 * @brief GL-0139: the de_sdr_sim-only glue between the de_common sim
 * layer and the module. Compiles into the sim target only; the
 * production binary carries no symbol from this file.
 *
 * GL-0208: derives from de::sim::CSensorDriverBase (GL-0207), which
 * owns the isSim() gate, the truth writer opened from
 * sim.truth_path + sim.unit, the feed bound on sim.feed.port, the
 * seeded rng() and the SENSORS.md writeDetection(). What stays here is
 * the sdr wiring: the "emitters" kind into
 * CSDRVirtualDevice::setEmitters, the GL-0181 "device" fault flags,
 * and one truth row per fired sdr.signal in the detection schema.
 *
 * No "pose" kind exists on purpose: the unit position keeps arriving
 * on the production 9102 path (sdr_parser.cpp), so that path stays
 * under test.
 */

#include "../de_common/helpers/json_nlohmann.hpp"
#include "../de_common/de_sim/de_sensor_driver_base.hpp"

namespace de
{
namespace sdr
{
    class CSDRSim : private de::sim::CSensorDriverBase
    {
        public:

            static CSDRSim& getInstance()
            {
                static CSDRSim instance;
                return instance;
            }

            CSDRSim(CSDRSim const&)              = delete;
            void operator=(CSDRSim const&)       = delete;

            /// base init (isSim gate, truth writer, feed bind), then
            /// subscribe "emitters" and "device"
            void init ();

            /// feed + truth writer teardown
            void uninit ();

            /// one truth row per fired sdr.signal (SENSORS.md schema).
            /// freq_step_hz is the detector's bar step, used to name
            /// the emitter owning the reported (quantized) peak
            void onSignal (const Json_de& payload, const double freq_step_hz = 0.0);

        private:

            /// the tag the base prints before a feed-bind failure -
            /// keeps the pilot's "de_sdr_sim: feed bind ..." line
            CSDRSim() : de::sim::CSensorDriverBase("de_sdr_sim") {}
            ~CSDRSim() { uninit(); }

            void onEmitters (const de::sim::FeedMessage& msg);

            /// GL-0181: sim "device" feed - {open_fail, lost} fault
            /// flags for the virtual device
            void onDevice (const de::sim::FeedMessage& msg);
    };
}
}

#endif
