// Standalone test for the "virtualSDR" simulation device: synthesized I/Q
// -> real FFTW -> bar averaging (same math as CSDRDriver) -> detector.
//
//   g++ -std=c++17 -I../src test_virtual_sdr.cpp ../src/sdr/sdr_virtual.cpp ../src/sdr/sdr_detector.cpp ../src/de_common/helpers/helpers.cpp -lfftw3f -o test_virtual_sdr
//
// or run `make run_virtual` in this directory.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fstream>
#include <thread>

#include "sdr/sdr_sim.hpp"
#include "de_common/de_sim/de_truth_writer.hpp"

#include <iostream>
#include <vector>

#include <fftw3.h>

#include "../src/sdr/sdr_virtual.hpp"
#include "../src/sdr/sdr_detector.hpp"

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


static const size_t  FFT_SIZE    = 1000000;     // == sample_rate, like the driver
static const double  SAMPLE_RATE = 1000000.0;
static const double  FC_HZ       = 100000000.0;
static const uint64_t BARS       = 64;


/// fill `buff` via chunked readSamples() calls (same MTU-chunk shape the
/// driver uses), run the FFT, return bar magnitudes in dBm.
static std::vector<float> spectrum_dbm (CSDRVirtualDevice& device,
                                        std::vector<float>& buff_in,
                                        std::vector<float>& buff_out,
                                        fftwf_plan plan,
                                        const double freq_min_hz,
                                        const float freq_step_hz)
{
    // chunked reads: exercises phase continuity across readSamples calls
    float* out = buff_in.data();
    size_t remaining = FFT_SIZE;
    const size_t chunk = 65536;
    while (remaining > 0)
    {
        const size_t num_elems = std::min(remaining, chunk);
        const size_t written = device.readSamples(out, num_elems);
        if (written != num_elems)
        {
            std::cerr << "readSamples wrote " << written << " of " << num_elems << std::endl;
            return {};
        }
        out += 2 * num_elems;
        remaining -= num_elems;
    }

    fftwf_execute(plan);

    const size_t bins_per_bar = FFT_SIZE / BARS;
    std::vector<float> bars(BARS);
    for (uint64_t bar = 0; bar < BARS; ++bar)
    {
        double sum = 0.0;
        for (size_t i = bar * bins_per_bar; i < (bar + 1) * bins_per_bar; ++i)
        {
            sum += std::hypot(buff_out[2 * i], buff_out[2 * i + 1]);
        }
        bars[bar] = static_cast<float>(sum / bins_per_bar);
    }

    (void)freq_min_hz;
    (void)freq_step_hz;

    std::vector<float> bars_dbm(BARS);
    for (uint64_t bar = 0; bar < BARS; ++bar)
    {
        bars_dbm[bar] = 20.0f * std::log10(std::max(bars[bar], 1e-12f));
    }
    return bars_dbm;
}


static Json_de scene_config (const Json_de& emitters)
{
    return Json_de{
        {"realtime", false},
        {"noise_floor_dbm", -95.0},
        {"seed", 7},
        {"fallback_distance_m", 1000},
        {"emitters", emitters}
    };
}


static bool test_peak_lands_at_configured_level ()
{
    std::cout << "Testing: emitter peak lands at configured freq/power..." << std::endl;

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    device.configure(scene_config(Json_de::array({
        {{"freq_hz", 100150000.0}, {"power_dbm", -60.0}, {"bw_hz", 8000}}
    })));
    device.setGain(50.0);
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);

    std::vector<float> buff_in(2 * FFT_SIZE), buff_out(2 * FFT_SIZE);
    fftwf_plan plan = fftwf_plan_dft_1d(FFT_SIZE,
        (fftwf_complex*)buff_in.data(), (fftwf_complex*)buff_out.data(),
        FFTW_FORWARD, FFTW_ESTIMATE);

    const double freq_min = FC_HZ - 0.5 * SAMPLE_RATE;
    const float  freq_step = static_cast<float>(SAMPLE_RATE) / BARS;
    std::vector<float> bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);

    const auto peak_it = std::max_element(bars.begin(), bars.end());
    const size_t peak_bar = static_cast<size_t>(peak_it - bars.begin());
    const double peak_freq = freq_min + (peak_bar + 0.5) * freq_step;
    const double peak_dbm = *peak_it;

    std::cout << "  peak: " << peak_freq << " Hz, " << peak_dbm << " dBm" << std::endl;

    ASSERT_NEAR(peak_freq, 100150000.0, freq_step);
    // calibration target ~-60 dBm; allow scalloping/phase-noise spread
    ASSERT_NEAR(peak_dbm, -60.0, 5.0);

    // noise floor: median of the remaining bars near -95 dBm
    std::vector<float> sorted = bars;
    const auto mid = sorted.begin() + sorted.size() / 2;
    std::nth_element(sorted.begin(), mid, sorted.end());
    std::cout << "  noise floor (median bar): " << *mid << " dBm" << std::endl;
    ASSERT_NEAR(*mid, -95.0, 4.0);

    fftwf_destroy_plan(plan);
    return true;
}


static bool test_detector_fires_on_virtual_spectrum ()
{
    std::cout << "Testing: real detector fires on the virtual spectrum..." << std::endl;

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    device.configure(scene_config(Json_de::array({
        {{"freq_hz", 100150000.0}, {"power_dbm", -60.0}, {"bw_hz", 8000}}
    })));
    device.setGain(50.0);
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);

    std::vector<float> buff_in(2 * FFT_SIZE), buff_out(2 * FFT_SIZE);
    fftwf_plan plan = fftwf_plan_dft_1d(FFT_SIZE,
        (fftwf_complex*)buff_in.data(), (fftwf_complex*)buff_out.data(),
        FFTW_FORWARD, FFTW_ESTIMATE);

    const double freq_min = FC_HZ - 0.5 * SAMPLE_RATE;
    const float  freq_step = static_cast<float>(SAMPLE_RATE) / BARS;

    CSDRSignalDetector detector;
    detector.configure(-70.0, 3);
    SDR_Detection detection;

    ASSERT_FALSE(detector.processSweep(freq_min, freq_step,
        spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step), 0.0, detection));
    ASSERT_FALSE(detector.processSweep(freq_min, freq_step,
        spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step), 0.5, detection));
    ASSERT_TRUE(detector.processSweep(freq_min, freq_step,
        spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step), 1.0, detection));

    std::cout << "  detection: " << detection.freq_hz << " Hz, "
              << detection.rssi_dbm << " dBm, snr " << detection.snr_db << " dB" << std::endl;

    ASSERT_NEAR(detection.freq_hz, 100150000.0, freq_step);
    ASSERT_NEAR(detection.rssi_dbm, -60.0, 5.0);
    ASSERT_TRUE(detection.snr_db > 20.0);

    fftwf_destroy_plan(plan);
    return true;
}


static bool test_out_of_band_emitter_not_seen ()
{
    std::cout << "Testing: out-of-band emitter produces no detection..." << std::endl;

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    // emitter 2 MHz above fc: outside the 1 MHz passband
    device.configure(scene_config(Json_de::array({
        {{"freq_hz", 102000000.0}, {"power_dbm", -50.0}, {"bw_hz", 8000}}
    })));
    device.setGain(50.0);
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);

    std::vector<float> buff_in(2 * FFT_SIZE), buff_out(2 * FFT_SIZE);
    fftwf_plan plan = fftwf_plan_dft_1d(FFT_SIZE,
        (fftwf_complex*)buff_in.data(), (fftwf_complex*)buff_out.data(),
        FFTW_FORWARD, FFTW_ESTIMATE);

    const double freq_min = FC_HZ - 0.5 * SAMPLE_RATE;
    const float  freq_step = static_cast<float>(SAMPLE_RATE) / BARS;
    std::vector<float> bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);

    const auto peak = *std::max_element(bars.begin(), bars.end());
    std::cout << "  strongest bar: " << peak << " dBm" << std::endl;
    ASSERT_TRUE(peak < -80.0);   // only noise visible

    fftwf_destroy_plan(plan);
    return true;
}


static bool test_positioned_emitter_rssi_vs_distance ()
{
    std::cout << "Testing: positioned emitter rssi drops with distance..." << std::endl;

    const double emitter_lat = -35.3538460;
    const double emitter_lng = 149.1659260;

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    device.configure(scene_config(Json_de::array({
        {{"freq_hz", 100150000.0},
         {"pos", {{"lat", (int32_t)(emitter_lat * 1e7)}, {"lng", (int32_t)(emitter_lng * 1e7)}}},
         {"ref_dbm_1m", -30.0}, {"path_loss_n", 2.7}, {"bw_hz", 8000}}
    })));
    device.setGain(50.0);
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);

    std::vector<float> buff_in(2 * FFT_SIZE), buff_out(2 * FFT_SIZE);
    fftwf_plan plan = fftwf_plan_dft_1d(FFT_SIZE,
        (fftwf_complex*)buff_in.data(), (fftwf_complex*)buff_out.data(),
        FFTW_FORWARD, FFTW_ESTIMATE);

    const double freq_min = FC_HZ - 0.5 * SAMPLE_RATE;
    const float  freq_step = static_cast<float>(SAMPLE_RATE) / BARS;

    auto peak_at = [&](const double lat, const double lng) {
        device.setUnitPosition(true, lat, lng);
        std::vector<float> bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);
        return *std::max_element(bars.begin(), bars.end());
    };

    // at the emitter: d ~ 0 -> clamped to 1 m -> rssi = ref_dbm_1m = -30
    const double near_dbm = peak_at(emitter_lat, emitter_lng);
    std::cout << "  rssi at emitter pos: " << near_dbm << " dBm" << std::endl;
    ASSERT_NEAR(near_dbm, -30.0, 5.0);

    // ~1 km away: rssi = -30 - 10*2.7*log10(1000) = -111 -> below floor
    const double far_dbm = peak_at(emitter_lat + 0.009, emitter_lng);
    std::cout << "  rssi at ~1 km: " << far_dbm << " dBm" << std::endl;
    ASSERT_TRUE(far_dbm < near_dbm - 50.0);

    // invalid unit position -> fallback_distance_m (1000 m) -> -111
    device.setUnitPosition(false, 0.0, 0.0);
    std::vector<float> bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);
    const double fallback_dbm = *std::max_element(bars.begin(), bars.end());
    std::cout << "  rssi at fallback distance: " << fallback_dbm << " dBm" << std::endl;
    ASSERT_TRUE(fallback_dbm < -80.0);

    fftwf_destroy_plan(plan);
    return true;
}


static bool test_deterministic_seed ()
{
    std::cout << "Testing: same seed -> identical samples..." << std::endl;

    const Json_de cfg = scene_config(Json_de::array({
        {{"freq_hz", 100150000.0}, {"power_dbm", -60.0}, {"bw_hz", 8000}}
    }));

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    device.setGain(50.0);
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);

    std::vector<float> a(2 * 65536), b(2 * 65536);

    device.configure(cfg);
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);
    device.readSamples(a.data(), 65536);

    device.configure(cfg);
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);
    device.readSamples(b.data(), 65536);

    ASSERT_TRUE(std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);

    return true;
}



static const Json_de FEED_EMITTERS = Json_de{
    {"emitters", Json_de::array({
        {{"freq_hz", 100150000.0}, {"power_dbm", -60.0},
         {"bw_hz", 8000}, {"tid", "mast_1"}}
    })}
};


// GL-0139: an "emitters" feed message moves the peak; an empty list
// clears the spectrum back to noise
static bool test_set_emitters_feed_update ()
{
    std::cout << "Testing: emitters feed message updates the spectrum..." << std::endl;

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    device.configure(scene_config(Json_de::array()));   // no emitters
    device.setGain(50.0);
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);

    std::vector<float> buff_in(2 * FFT_SIZE), buff_out(2 * FFT_SIZE);
    fftwf_plan plan = fftwf_plan_dft_1d(FFT_SIZE,
        (fftwf_complex*)buff_in.data(), (fftwf_complex*)buff_out.data(),
        FFTW_FORWARD, FFTW_ESTIMATE);

    const double freq_min = FC_HZ - 0.5 * SAMPLE_RATE;
    const float  freq_step = static_cast<float>(SAMPLE_RATE) / BARS;

    // 1) noise-only baseline (noise_floor_dbm = -95 dBm -> <= -89 dBm)
    std::vector<float> bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);
    const float noise_peak = *std::max_element(bars.begin(), bars.end());
    ASSERT_TRUE(noise_peak < -89.0f);

    // 2) feed message lands the emitter at its freq and persists across sweeps
    device.setEmitters(FEED_EMITTERS);
    bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);
    auto peak_it = std::max_element(bars.begin(), bars.end());
    double peak_freq = freq_min
        + (static_cast<size_t>(peak_it - bars.begin()) + 0.5) * freq_step;
    std::cout << "  after feed 1: peak " << peak_freq << " Hz, " << *peak_it << " dBm" << std::endl;
    ASSERT_NEAR(peak_freq, 100150000.0, freq_step);
    ASSERT_NEAR(*peak_it, -60.0, 5.0);
    // detected peaks are bar centers: the tid check takes half a bar
    // step of tolerance, exactly like onScanSpectrum passes it
    ASSERT_TRUE(device.emitterTidAt(peak_freq, 0.5 * freq_step) == "mast_1");
    ASSERT_TRUE(device.emitterTidAt(101000000.0, 0.5 * freq_step) == "clutter");

    // 3) a second non-empty feed message replaces the list in arrival order
    const Json_de feed_emitters_second = Json_de{
        {"emitters", Json_de::array({
            {{"freq_hz", 99800000.0}, {"power_dbm", -55.0},
             {"bw_hz", 8000}, {"tid", "mast_2"}}
        })}
    };
    device.setEmitters(feed_emitters_second);
    bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);
    peak_it = std::max_element(bars.begin(), bars.end());
    peak_freq = freq_min
        + (static_cast<size_t>(peak_it - bars.begin()) + 0.5) * freq_step;
    std::cout << "  after feed 2: peak " << peak_freq << " Hz, " << *peak_it << " dBm" << std::endl;
    ASSERT_NEAR(peak_freq, 99800000.0, freq_step);
    ASSERT_NEAR(*peak_it, -55.0, 5.0);
    ASSERT_TRUE(device.emitterTidAt(peak_freq, 0.5 * freq_step) == "mast_2");
    ASSERT_TRUE(device.emitterTidAt(100150000.0, 0.5 * freq_step) == "clutter");

    // 4) an empty list clears the spectrum below noise_floor_dbm + 6 dB (-89 dBm)
    device.setEmitters(Json_de{{"emitters", Json_de::array()}});
    bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);
    const float cleared_peak = *std::max_element(bars.begin(), bars.end());
    std::cout << "  after clear: peak " << cleared_peak << " dBm" << std::endl;
    ASSERT_TRUE(cleared_peak < -89.0f);

    fftwf_destroy_plan(plan);
    return true;
}


// DE-0212: a feed emitter with positive coordinates must keep its
// position - nlohmann types positive ints as number_unsigned, which the
// old strict number_integer check rejected, dropping the emitter to the
// flat power_dbm path
static bool test_feed_emitter_positive_lng_positions ()
{
    std::cout << "Testing: feed emitter with positive lat/lng stays positioned..." << std::endl;

    const double lat = 24.7136000;    // positive e7 -> number_unsigned
    const double lng = 149.1659260;   // positive e7 -> number_unsigned

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    device.configure(scene_config(Json_de::array()));
    device.setGain(50.0);
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);
    device.setUnitPosition(true, lat, lng);          // unit at the emitter

    // build the message the way the real feed does - parsed JSON text.
    // Positive lat and lng literals both type as number_unsigned, which is
    // the type the bug hit; a C++ int32_t cast stays signed and would not test it.
    device.setEmitters(Json_de::parse(
        "{\"emitters\": [{\"freq_hz\": 100150000.0,"
        "\"pos\": {\"lat\": 247136000, \"lng\": 1491659260},"
        "\"ref_dbm_1m\": -30.0, \"path_loss_n\": 2.7, \"bw_hz\": 8000}]}"));

    std::vector<float> buff_in(2 * FFT_SIZE), buff_out(2 * FFT_SIZE);
    fftwf_plan plan = fftwf_plan_dft_1d(FFT_SIZE,
        (fftwf_complex*)buff_in.data(), (fftwf_complex*)buff_out.data(),
        FFTW_FORWARD, FFTW_ESTIMATE);
    const double freq_min = FC_HZ - 0.5 * SAMPLE_RATE;
    const float  freq_step = static_cast<float>(SAMPLE_RATE) / BARS;

    // unit at the emitter: positioned path gives ref_dbm_1m = -30;
    // a lost position would give the -60 default instead
    std::vector<float> bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);
    const double near_dbm = *std::max_element(bars.begin(), bars.end());
    std::cout << "  rssi at emitter pos: " << near_dbm << " dBm" << std::endl;
    ASSERT_NEAR(near_dbm, -30.0, 5.0);

    // ~1 km away: positioned path loss takes the peak below the floor
    device.setUnitPosition(true, lat + 0.009, lng);
    bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);
    const double far_dbm = *std::max_element(bars.begin(), bars.end());
    std::cout << "  rssi at ~1 km: " << far_dbm << " dBm" << std::endl;
    ASSERT_TRUE(far_dbm < -89.0);

    // invalid unit position -> fallback_distance_m (1000 m) -> -111 dBm (below floor)
    device.setUnitPosition(false, 0.0, 0.0);
    bars = spectrum_dbm(device, buff_in, buff_out, plan, freq_min, freq_step);
    const double fallback_dbm = *std::max_element(bars.begin(), bars.end());
    std::cout << "  rssi at fallback distance: " << fallback_dbm << " dBm" << std::endl;
    ASSERT_TRUE(fallback_dbm < -89.0);

    fftwf_destroy_plan(plan);
    return true;
}


// GL-0181: the "device" feed's fault flags - set/clear round-trip and
// a second thread flipping them while the main thread reads (the TSan
// build proves the atomics)
static bool test_device_fault_flags ()
{
    std::cout << "Testing: device fault flags set and clear..." << std::endl;

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    device.setDeviceFault(true, false);
    ASSERT_TRUE(device.openFails() && !device.deviceLost());
    device.setDeviceFault(false, true);
    ASSERT_TRUE(!device.openFails() && device.deviceLost());

    std::atomic<bool> stop {false};
    std::thread writer([&device, &stop] {
        while (!stop.load(std::memory_order_relaxed))
        {
            device.setDeviceFault(true, true);
            device.setDeviceFault(false, false);
        }
    });
    for (int i = 0; i < 100000; ++i)
    {
        (void)device.openFails();
        (void)device.deviceLost();
    }
    stop.store(true, std::memory_order_relaxed);
    writer.join();

    device.setDeviceFault(false, false);
    ASSERT_TRUE(!device.openFails() && !device.deviceLost());
    return true;
}


// GL-0139: emitter updates from a second thread while the read thread
// sweeps - no crash, no torn list (TSan run proves the lock)
static bool test_set_emitters_concurrent ()
{
    std::cout << "Testing: concurrent setEmitters during reads..." << std::endl;

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    device.configure(scene_config(Json_de::array()));
    device.setGain(50.0);
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);

    std::atomic<bool> stop{false};
    std::thread writer([&]()
    {
        const Json_de alt = Json_de{{"emitters", Json_de::array({
            {{"freq_hz", 99500000.0}, {"power_dbm", -55.0}, {"bw_hz", 8000}}
        })}};
        while (!stop.load())
        {
            device.setEmitters(FEED_EMITTERS);
            device.setEmitters(alt);
            device.setEmitters(Json_de{{"emitters", Json_de::array()}});
        }
    });

    std::vector<float> buff_in(2 * 65536);
    for (int i = 0; i < 200; ++i)
    {
        device.readSamples(buff_in.data(), 65536);
    }
    stop.store(true);
    writer.join();

    return true;
}


// GL-0139: same seed + same feed -> identical samples (the detector
// result is a pure function of the samples)
static bool test_same_seed_same_feed_identical ()
{
    std::cout << "Testing: same seed + same feed -> identical samples..." << std::endl;

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    device.setGain(50.0);

    std::vector<float> a(2 * 65536), b(2 * 65536);

    device.configure(scene_config(Json_de::array()));
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);
    device.setEmitters(FEED_EMITTERS);
    device.readSamples(a.data(), 65536);

    device.configure(scene_config(Json_de::array()));
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);
    device.setEmitters(FEED_EMITTERS);
    device.readSamples(b.data(), 65536);

    ASSERT_TRUE(std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);

    // and a different emitter list gives a different stream (the feed
    // actually drove the output, not a stale list)
    device.configure(scene_config(Json_de::array()));
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);
    device.readSamples(b.data(), 65536);
    ASSERT_TRUE(std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) != 0);

    return true;
}


// GL-0139: one truth row per sdr.signal, in the SENSORS.md shape
static bool test_truth_row_per_signal ()
{
    std::cout << "Testing: sdr.signal writes one SENSORS.md truth row..." << std::endl;

    CSDRVirtualDevice& device = CSDRVirtualDevice::getInstance();
    device.configure(scene_config(Json_de::array()));
    device.setSampleParams(FC_HZ, SAMPLE_RATE, FFT_SIZE);
    device.setEmitters(FEED_EMITTERS);

    const std::string path = "/tmp/gl0139_truth_test.jsonl";
    std::remove(path.c_str());
    de::sim::truthWriter().init(path, "unit1");

    // the payload shape onScanSpectrum fires on the bus
    const Json_de payload = {
        {"freq", 100150000.0}, {"rssi_dbm", -58.5},
        {"pos", Json_de::array({24.7136, 46.6753})},
        {"radius_m", 42.0}, {"snr_db", 36.5}
    };
    CSDRSim::getInstance().onSignal(payload, static_cast<float>(SAMPLE_RATE) / BARS);
    de::sim::truthWriter().uninit();

    std::ifstream f(path);
    std::string line;
    std::getline(f, line);
    ASSERT_TRUE(!line.empty());
    // exactly one row
    std::string extra;
    ASSERT_TRUE(!std::getline(f, extra));
    f.close();
    std::remove(path.c_str());

    const Json_de row = Json_de::parse(line);
    // SENSORS.md detection schema
    ASSERT_TRUE(row.value("type", "") == "detection");
    ASSERT_TRUE(row.value("src", "") == "sdr");
    ASSERT_TRUE(row.value("unit", "") == "unit1");
    ASSERT_TRUE(row.value("tid", "") == "mast_1");      // band owner, not "clutter"
    ASSERT_NEAR(row.value("lat", 0.0), 24.7136, 1e-6);
    ASSERT_NEAR(row.value("lng", 0.0), 46.6753, 1e-6);
    ASSERT_TRUE(row.value("sent", false) == true);
    ASSERT_TRUE(row.contains("t_ms") && row["t_ms"].is_number());
    // the sdr extras
    ASSERT_TRUE(row.value("cls", "") == "rf");
    ASSERT_NEAR(row.value("freq", 0.0), 100150000.0, 1.0);
    ASSERT_NEAR(row.value("rssi_dbm", 0.0), -58.5, 0.01);

    return true;
}

int main ()
{
    if (!test_peak_lands_at_configured_level())      return 1;
    if (!test_detector_fires_on_virtual_spectrum())  return 1;
    if (!test_out_of_band_emitter_not_seen())        return 1;
    if (!test_positioned_emitter_rssi_vs_distance()) return 1;
    if (!test_deterministic_seed())                  return 1;
    if (!test_set_emitters_feed_update())          return 1;
    if (!test_feed_emitter_positive_lng_positions()) return 1;
    if (!test_device_fault_flags())                return 1;
    if (!test_set_emitters_concurrent())           return 1;
    if (!test_same_seed_same_feed_identical())     return 1;
    if (!test_truth_row_per_signal())              return 1;

    std::cout << "ALL TESTS PASSED" << std::endl;
    return 0;
}
