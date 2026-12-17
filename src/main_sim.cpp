/*******************************************************************************************
 *
 * DroneEngage SDR Module - simulation entry point
 *
 * This file compiles into the de_sdr_sim target only. The entry point
 * exists in a sim build only; main.cpp provides moduleMain().
 *
 * */

#include "./de_common/de_platform/de_sim_gate.hpp"
#include "./de_common/de_platform/de_driver_factory.hpp"
#include "./sdr/sdr_driver.hpp"

extern int moduleMain (int argc, char *argv[]);

/// GL-0208: SDR driver name -> the device driver that serves it
/// (GL-0207 factory). Shared with main.cpp's registry - the sim entry
/// point adds the driver only this binary carries.
using CSDRDriverFactory = de::helpers::DeDriverFactory<de::sdr::CSDRDriver*>;

DE_EXPECT_SIM(true);
int main (int argc, char *argv[])
{
    // GL-0208: the sim-only driver registers here, so it stays out of
    // the production binary - only this entry point names it.
    CSDRDriverFactory::add("virtualSDR",
        []() -> de::sdr::CSDRDriver* { return &de::sdr::CSDRDriver::getInstance(); });
    return moduleMain(argc, argv);
}
