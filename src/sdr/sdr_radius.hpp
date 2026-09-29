#ifndef SDR_RADIUS_H_
#define SDR_RADIUS_H_

#include <cmath>
#include <algorithm>

namespace de
{
namespace sdr
{

    /**
     * @brief crude range estimate for a detected emitter.
     *
     * Free-space path-loss inversion:   d = 10^((P_ref - rssi_dbm) / (10*n))
     * where P_ref is the RSSI a 1 m away reference transmitter would show.
     * RSSI here is relative (uncalibrated SDR magnitude in dB), so this is a
     * rough hint only - ref_power_dbm / path_loss_n are the calibration
     * knobs (signal_detect.ref_power_dbm / .path_loss_n in the config).
     *
     * Result is clamped to [50 m, 2000 m]: below 50 m the model is
     * meaningless and above 2000 m the emitter is effectively "anywhere".
     */
    inline double sdrEstimateRadiusM (const double rssi_dbm,
                                      const double ref_power_dbm,
                                      const double path_loss_n)
    {
        if (path_loss_n <= 0.0) return 2000.0;
        const double d = std::pow(10.0, (ref_power_dbm - rssi_dbm) / (10.0 * path_loss_n));
        return std::min(2000.0, std::max(50.0, d));
    }

}
}

#endif
