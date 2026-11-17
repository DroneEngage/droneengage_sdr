// Standalone tests for the "sdr.scan" signal detector and the
// RSSI->radius estimator. Pure logic, no SoapySDR needed:
//
//   g++ -std=c++17 -I../src test_sdr_detector.cpp ../src/sdr/sdr_detector.cpp -o test_sdr_detector
//
// or run the Makefile in this directory.

#include <cmath>
#include <iostream>
#include <vector>

#include "../src/sdr/sdr_detector.hpp"
#include "../src/sdr/sdr_radius.hpp"

using namespace de::sdr;

#define ASSERT_TRUE(condition) \
    do { \
        if (!(condition)) { \
            std::cerr << "ASSERTION FAILED: " << #condition << " at line " << __LINE__ << std::endl; \
            return false; \
        } \
    } while(0)

#define ASSERT_FALSE(condition) ASSERT_TRUE(!(condition))
#define ASSERT_NEAR(v, e, tol) ASSERT_TRUE(std::fabs((v) - (e)) <= (tol))


/// a spectrum frame of `nbins` at noise_dbm, with an optional peak
static std::vector<float> frame (const size_t nbins, const float noise_dbm,
                                 const int peak_bin = -1, const float peak_dbm = 0.0f)
{
    std::vector<float> bins(nbins, noise_dbm);
    if ((peak_bin >= 0) && (peak_bin < (int)nbins)) bins[peak_bin] = peak_dbm;
    return bins;
}



/// DE-0181: an empty sweep frame is a read hiccup - it carries no band
/// identity and must not clear any band's debounce state. A real
/// below-threshold frame of the same band still resets it (covered by
/// test_peak_disappears_resets_debounce).
static bool test_empty_frame_keeps_debounce ()
{
    std::cout << "Testing: empty frame does not clear debounce..." << std::endl;
    CSDRSignalDetector det;
    det.configure(-70.0, 3);
    SDR_Detection out;
    // two of the three required sweeps see the peak
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 0.0, out));
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 0.5, out));
    // the hiccup: an empty frame, then a step-less frame
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, {}, 1.0, out));
    ASSERT_FALSE(det.processSweep(100e6, 0.0, frame(32, -90.0f, 10, -60.0f), 1.5, out));
    // the next real frame completes debounce - the earlier two still count
    ASSERT_TRUE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 2.0, out));
    std::cout << "passed" << std::endl;
    return true;
}


static bool test_noise_only_no_event ()
{
    std::cout << "Testing: noise-only spectrum produces no event..." << std::endl;

    CSDRSignalDetector det;
    det.configure(-70.0, 3);
    SDR_Detection out;

    // 10 sweeps of pure noise well below threshold
    for (int s = 0; s < 10; ++s)
    {
        ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f), s * 0.5, out));
    }
    // noise hovering just under threshold still nothing
    for (int s = 0; s < 10; ++s)
    {
        ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -71.0f, 10, -72.0f), 10 + s * 0.5, out));
    }
    return true;
}


static bool test_stable_peak_fires_after_debounce ()
{
    std::cout << "Testing: stable peak fires once after debounce..." << std::endl;

    CSDRSignalDetector det;
    det.configure(-70.0, 3);
    SDR_Detection out;

    // sweeps 1..2: peak present but still debouncing
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 0.0, out));
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 0.5, out));

    // sweep 3: debounce reached -> event
    ASSERT_TRUE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 1.0, out));
    ASSERT_NEAR(out.freq_hz, 100e6 + 10.5 * 40625.0, 1.0);
    ASSERT_NEAR(out.rssi_dbm, -60.0, 1e-6);
    ASSERT_NEAR(out.snr_db, 30.0, 1e-6);   // peak -60 over noise -90

    // same peak, same rssi within 3 s -> throttled
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 1.5, out));
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 2.0, out));
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 3.5, out));

    // after 3 s the stable peak reports again
    ASSERT_TRUE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 4.1, out));

    return true;
}


static bool test_rising_peak_refires ()
{
    std::cout << "Testing: rising peak fires a second event inside throttle window..." << std::endl;

    CSDRSignalDetector det;
    det.configure(-70.0, 3);
    SDR_Detection out;

    for (int s = 0; s < 3; ++s)
    {
        // last of these fires the first event at t=1.0
        det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), s * 0.5, out);
    }

    // +5 dB rise: below the 6 dB rule -> still throttled
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -55.0f), 1.5, out));

    // +6 dB rise over the last reported -60 -> immediate event
    ASSERT_TRUE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -54.0f), 2.0, out));
    ASSERT_NEAR(out.rssi_dbm, -54.0, 1e-6);

    return true;
}


static bool test_peak_disappears_resets_debounce ()
{
    std::cout << "Testing: a vanishing peak resets the debounce..." << std::endl;

    CSDRSignalDetector det;
    det.configure(-70.0, 3);
    SDR_Detection out;

    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 0.0, out));
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 0.5, out));
    // peak gone -> counter resets
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f), 1.0, out));
    // returns -> needs a fresh 3 consecutive sweeps
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 1.5, out));
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 2.0, out));
    ASSERT_TRUE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 2.5, out));

    return true;
}


static bool test_peak_moves_resets_debounce ()
{
    std::cout << "Testing: a hopping peak does not accumulate debounce..." << std::endl;

    CSDRSignalDetector det;
    det.configure(-70.0, 3);
    SDR_Detection out;

    // peak jumps >1 bin each sweep -> never 3 consecutive on one cluster
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 5, -60.0f), 0.0, out));
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 15, -60.0f), 0.5, out));
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 25, -60.0f), 1.0, out));
    // now it settles on bin 25
    ASSERT_FALSE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 25, -60.0f), 1.5, out));
    ASSERT_TRUE(det.processSweep(100e6, 40625.0, frame(32, -90.0f, 25, -60.0f), 2.0, out));

    return true;
}


static bool test_radius_estimator_table ()
{
    std::cout << "Testing: radius estimator table + clamps..." << std::endl;

    const double pref = -40.0, n = 2.7;

    // d = 10^((P_ref - rssi) / (10*n))
    // rssi == ref -> d = 1 m -> clamped to 50
    ASSERT_NEAR(sdrEstimateRadiusM(-40.0, pref, n), 50.0, 1e-9);
    // strong signals clamp to 50 m
    ASSERT_NEAR(sdrEstimateRadiusM(-10.0, pref, n), 50.0, 1e-9);
    // rssi -67 -> d = 10^(27/27) = 10 m -> 50 m
    ASSERT_NEAR(sdrEstimateRadiusM(-67.0, pref, n), 50.0, 1e-9);
    // rssi -94 -> d = 10^(54/27) = 100 m
    ASSERT_NEAR(sdrEstimateRadiusM(-94.0, pref, n), 100.0, 1e-6);
    // rssi -121 -> d = 10^(81/27) = 1000 m
    ASSERT_NEAR(sdrEstimateRadiusM(-121.0, pref, n), 1000.0, 1e-4);
    // rssi -148 -> d = 10^(108/27) = 10^4 -> clamped to 2000 m
    ASSERT_NEAR(sdrEstimateRadiusM(-148.0, pref, n), 2000.0, 1e-9);
    // very weak -> clamped
    ASSERT_NEAR(sdrEstimateRadiusM(-200.0, pref, n), 2000.0, 1e-9);

    // monotonic: weaker rssi -> larger radius
    double prev = 0.0;
    for (double rssi = -40.0; rssi >= -140.0; rssi -= 10.0)
    {
        const double d = sdrEstimateRadiusM(rssi, pref, n);
        ASSERT_TRUE(d >= prev);
        prev = d;
    }

    // degenerate path-loss exponent -> max clamp
    ASSERT_NEAR(sdrEstimateRadiusM(-80.0, pref, 0.0), 2000.0, 1e-9);

    return true;
}


/// MP-0459: in a multi-band scan the sweeps alternate between bands. A
/// below-threshold frame from band B must not reset band A's debounce —
/// an emitter visible in a single band still has to fire.
static bool test_multiband_scan_single_band_emitter_fires ()
{
    std::cout << "Testing: single-band emitter fires during multi-band scan..." << std::endl;

    CSDRSignalDetector det;
    det.configure(-70.0, 3);
    SDR_Detection out;

    // band A 868 MHz carries the emitter, band B 433 MHz is noise only;
    // sweeps alternate like the p5_sdr_watch scenario
    double t = 0.0;
    bool fired = false;
    for (int s = 0; s < 8 && !fired; ++s)
    {
        if (det.processSweep(868e6, 40625.0, frame(32, -90.0f, 10, -60.0f), t, out))
            fired = true;
        t += 0.5;
        if (!fired && det.processSweep(433e6, 40625.0, frame(32, -90.0f), t, out))
            fired = true;
        t += 0.5;
    }

    ASSERT_TRUE(fired);
    ASSERT_NEAR(out.freq_hz, 868e6 + 10.5 * 40625.0, 1.0);
    return true;
}


/// MP-0459: a below-threshold frame inside the *same* band still resets
/// that band's debounce — the per-band state must not make debounce
/// meaningless for a disappearing emitter.
static bool test_same_band_gap_still_resets ()
{
    std::cout << "Testing: emitter gap inside its own band still resets debounce..." << std::endl;

    CSDRSignalDetector det;
    det.configure(-70.0, 3);
    SDR_Detection out;

    ASSERT_FALSE(det.processSweep(868e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 0.0, out));
    ASSERT_FALSE(det.processSweep(868e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 0.5, out));
    // emitter drops out inside band A -> band A debounce resets
    ASSERT_FALSE(det.processSweep(868e6, 40625.0, frame(32, -90.0f), 1.0, out));
    // needs a full 3 consecutive hits again
    ASSERT_FALSE(det.processSweep(868e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 1.5, out));
    ASSERT_FALSE(det.processSweep(868e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 2.0, out));
    ASSERT_TRUE(det.processSweep(868e6, 40625.0, frame(32, -90.0f, 10, -60.0f), 2.5, out));
    return true;
}


int main ()
{
    if (!test_multiband_scan_single_band_emitter_fires()) return 1;
    if (!test_empty_frame_keeps_debounce())    return 1;
    if (!test_same_band_gap_still_resets()) return 1;
    if (!test_noise_only_no_event())            return 1;
    if (!test_stable_peak_fires_after_debounce()) return 1;
    if (!test_rising_peak_refires())            return 1;
    if (!test_peak_disappears_resets_debounce()) return 1;
    if (!test_peak_moves_resets_debounce())     return 1;
    if (!test_radius_estimator_table())         return 1;

    std::cout << "ALL TESTS PASSED" << std::endl;
    return 0;
}
