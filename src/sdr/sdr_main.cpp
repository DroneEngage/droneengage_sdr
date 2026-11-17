#include "../de_common/helpers/colors.hpp"
#include "../de_common/helpers/helpers.hpp"

#include "../global.hpp"
#include "../defines.hpp"
#include "../version.h"
#include "../de_common/de_databus/configFile.hpp"
#include "../de_common/de_databus/localConfigFile.hpp"
#include "../de_common/de_databus/cap_schema.hpp"
#include "sdr_main.hpp"
#include "sdr_facade.hpp"
#include "sdr_driver.hpp"
#ifdef DE_SIM_BUILD
#include "sdr_virtual.hpp"
#include "sdr_sim.hpp"
#include "../de_common/de_sim/de_sim_context.hpp"
#endif
#include "sdr_radius.hpp"


// "sdr" capability wire names (de.cap/1): one definition shared by the
// advert, the invoke dispatcher and the publishState()/fireEvent()
// calls - a free-text typo would compile and break the contract silently.
#define SDR_CAP_NS                  "sdr"
#define SDR_CAP_ACTION_SCAN         "scan"
#define SDR_CAP_ACTION_STOP         "stop"
#define SDR_CAP_EVENT_SIGNAL        "signal"
#define SDR_CAP_F_START             "f_start"
#define SDR_CAP_F_END               "f_end"
#define SDR_CAP_THRESHOLD_DBM       "threshold_dbm"
#define SDR_CAP_DWELL_MS            "dwell_ms"
#define SDR_CAP_GAIN                "gain"
#define SDR_CAP_FREQ                "freq"
#define SDR_CAP_RSSI_DBM            "rssi_dbm"
#define SDR_CAP_POS                 "pos"
#define SDR_CAP_RADIUS_M            "radius_m"
#define SDR_CAP_SNR_DB              "snr_db"
#define SDR_CAP_SCANNING            "scanning"
#define SDR_CAP_PEAK_DBM            "peak_dbm"
#define SDR_CAP_PEAK_FREQ           "peak_freq"
#define SDR_CAP_STOPPED             "stopped"



void de::sdr::CSDRMain::loopScheduler()
{
    while (!m_exit_thread)
    {
        try
        {
            // timer each 10m sec.
            wait_time_nsec (0,10000000);

            m_counter++;

            if (m_counter%1000 ==0)
            {   // each 1000 msec
                
                //CSDRDriver::getInstance().connect();
            }
            if (m_counter%1000 ==0)
            {   // each 10000 msec
                
                // CSDR_Facade::getInstance().API_SDRInfo("");
                CSDR_Facade::getInstance().sendLocationInfo("");
            }
        }
        catch (int error)
        {

        }
    }

    return ;
}


void de::sdr::CSDRMain::initSDRParameters()
{
    de::CConfigFile& cConfigFile = de::CConfigFile::getInstance();
    de::CLocalConfigFile& cLocalConfigFile = de::CLocalConfigFile::getInstance();

    m_driver = cLocalConfigFile.getStringField("driver");
    if (m_driver=="")
    {
        const Json_de& jsonConfig = cConfigFile.GetConfigJSON();

        if (jsonConfig.contains("sdr_config"))
        {
            const Json_de sdr_config = jsonConfig["sdr_config"];
            if (validateField(sdr_config, "driver",Json_de::value_t::string))
            {
                m_driver = sdr_config["driver"].get<std::string>();
                cLocalConfigFile.addStringField("driver",m_driver.c_str());
                cLocalConfigFile.apply();
            }
            else
            {
                std::cout << _ERROR_CONSOLE_BOLD_TEXT_ << "FATAL ERROR:" << _INFO_CONSOLE_TEXT << " Missing field " <<  _TEXT_BOLD_HIGHTLITED_ << "sdr_config.driver" <<  _INFO_CONSOLE_TEXT << " in config.module.json" <<   "is missing in config file." << _NORMAL_CONSOLE_TEXT_ << std::endl;    
                exit(0);
            }
        }
        else
        {
            // FATA Error JSON FILE IS MISSING SDR SETTINGS
            std::cout << _ERROR_CONSOLE_BOLD_TEXT_ << "FATAL ERROR:" << _INFO_CONSOLE_TEXT << " Missing field " <<  _TEXT_BOLD_HIGHTLITED_ << "sdr_config" <<  _INFO_CONSOLE_TEXT << " in " <<  configName << "is missing in config file." << _NORMAL_CONSOLE_TEXT_ << std::endl;    
            exit(0);
        }
    }


    const u_int32_t lng = cLocalConfigFile.getNumericField("lng");
    if (lng == 0xffffffff)
    {
                
        const Json_de& jsonConfig = cConfigFile.GetConfigJSON();

        if (!jsonConfig.contains("sdr_config"))
        {
            m_report_static_location = false;
            std::cout << _INFO_CONSOLE_TEXT << "Warning " << _LOG_CONSOLE_BOLD_TEXT << " No static location is defined for the unit (sdr_config.location)" <<  _INFO_CONSOLE_BOLD_TEXT << " No Location will be reported. " << _NORMAL_CONSOLE_TEXT_ << std::endl;    
            return ;
        }

        const Json_de sdr_config = jsonConfig["sdr_config"];
        if (sdr_config.contains("location"))
        {
            try
            {
                const Json_de unit_location = sdr_config["location"];
                        
                m_unit_location_info.longitude = unit_location["lng"].get<int>();
                m_unit_location_info.latitude = unit_location["lat"].get<int>();
                m_unit_location_info.altitude = INT32_MIN; // invalid
                // "alt_mm" (preferred, mm) with "alt" fallback for older configs
                m_unit_location_info.altitude_relative = unit_location.contains("alt_mm")
                    ? unit_location["alt_mm"].get<int>()
                    : unit_location["alt"].get<int>();
                m_unit_location_info.is_new = true;
                m_unit_location_info.is_valid = true;
                                            
                cLocalConfigFile.addNumericField("lng", (const u_int32_t&)m_unit_location_info.longitude);
                cLocalConfigFile.addNumericField("lat", (const u_int32_t&)m_unit_location_info.latitude);
                cLocalConfigFile.addNumericField("alt", (const u_int32_t&)m_unit_location_info.altitude);
                cLocalConfigFile.apply();
                m_report_static_location = true;
            }
            catch (...)
            {
                m_report_static_location = false;
                std::cout << _INFO_CONSOLE_TEXT << "Warning " << _LOG_CONSOLE_BOLD_TEXT << " No static location is defined for the unit (sdr_config.location)" <<  _INFO_CONSOLE_BOLD_TEXT << " No Location will be reported. " << _NORMAL_CONSOLE_TEXT_ << std::endl;    
            }
        }
        else
        {
            m_report_static_location = false;
            std::cout << _INFO_CONSOLE_TEXT << "Warning " << _LOG_CONSOLE_BOLD_TEXT << " No static location is defined for the unit (sdr_config.location)" <<  _INFO_CONSOLE_BOLD_TEXT << " No Location will be reported. " << _NORMAL_CONSOLE_TEXT_ << std::endl;    
        }
    }
    else
    {
        m_unit_location_info.longitude = lng;
        m_unit_location_info.latitude = cLocalConfigFile.getNumericField("lat");
        m_unit_location_info.altitude = cLocalConfigFile.getNumericField("alt");
        m_report_static_location = true;
    }
    
    
    std::cout << _LOG_CONSOLE_BOLD_TEXT << "SDR Driver: " << _INFO_CONSOLE_TEXT << m_driver << _NORMAL_CONSOLE_TEXT_ << std::endl;
    std::cout << _LOG_CONSOLE_BOLD_TEXT << "Location (lng,lat): " << _INFO_CONSOLE_TEXT << std::to_string(m_unit_location_info.longitude) << "," << std::to_string(m_unit_location_info.latitude) << _NORMAL_CONSOLE_TEXT_ << std::endl;
    
}

/**
 * @brief signal_detect config: ref_power_dbm, path_loss_n,
 * debounce_sweeps (radius estimator + detector knobs) and
 * sdr_scan.dwell_ms (default band dwell for "sdr.scan").
 */
void de::sdr::CSDRMain::initSignalDetectParameters()
{
    const Json_de& jsonConfig = de::CConfigFile::getInstance().GetConfigJSON();

    if (jsonConfig.contains("signal_detect"))
    {
        const Json_de signal_detect = jsonConfig["signal_detect"];
        if (signal_detect.contains("ref_power_dbm") && signal_detect["ref_power_dbm"].is_number())
            m_ref_power_dbm = signal_detect["ref_power_dbm"].get<double>();
        if (signal_detect.contains("path_loss_n") && signal_detect["path_loss_n"].is_number())
            m_path_loss_n = signal_detect["path_loss_n"].get<double>();
        if (signal_detect.contains("debounce_sweeps") && signal_detect["debounce_sweeps"].is_number())
            m_debounce_sweeps = signal_detect["debounce_sweeps"].get<uint32_t>();
    }

    if (jsonConfig.contains("sdr_scan")
        && jsonConfig["sdr_scan"].contains("dwell_ms")
        && jsonConfig["sdr_scan"]["dwell_ms"].is_number())
    {
        m_dwell_ms = jsonConfig["sdr_scan"]["dwell_ms"].get<uint64_t>();
    }
}


/**
 * @brief "virtual_sdr" config block: enables the simulated "virtualSDR"
 * device (also auto-enabled when sdr_config.driver is "virtualSDR") and
 * passes the RF scene (noise floor, emitters, seed, realtime pacing) to
 * CSDRVirtualDevice. Must run before setSDRDriverByName(), which calls
 * listDevices().
 */
#ifdef DE_SIM_BUILD
void de::sdr::CSDRMain::initVirtualSDRParameters()
{
    const Json_de& jsonConfig = de::CConfigFile::getInstance().GetConfigJSON();

    bool virtual_sdr_enabled = (m_driver == "virtualSDR");
    Json_de virtual_sdr;

    if (jsonConfig.contains("virtual_sdr"))
    {
        virtual_sdr = jsonConfig["virtual_sdr"];
        if (virtual_sdr.contains("enabled") && virtual_sdr["enabled"].is_boolean())
        {
            virtual_sdr_enabled = virtual_sdr["enabled"].get<bool>();
        }
    }

    CSDRDriver::getInstance().setVirtualSDREnabled(virtual_sdr_enabled);
    if (virtual_sdr_enabled)
    {
        // the device noise/emitter stream is seeded from the sim
        // context (sim.seed + "sdr"), not the json seed - two runs of
        // one sim give identical spectra and detector results
        virtual_sdr["seed"] =
            static_cast<uint64_t>(de::sim::context().rng("sdr")());
        CSDRVirtualDevice::getInstance().configure(virtual_sdr);
    }

    std::cout << _LOG_CONSOLE_BOLD_TEXT << "Virtual SDR: " << _INFO_CONSOLE_TEXT
              << (virtual_sdr_enabled ? "enabled" : "disabled")
              << _NORMAL_CONSOLE_TEXT_ << std::endl;
}
#endif


bool de::sdr::CSDRMain::init()
{

    initSDRParameters();
    initSignalDetectParameters();
#ifdef DE_SIM_BUILD
    initVirtualSDRParameters();
    CSDRSim::getInstance().init();
#else
    if (m_driver == "virtualSDR")
    {
        std::cout << _ERROR_CONSOLE_BOLD_TEXT_
                  << "FATAL: \"virtualSDR\" is a simulation-only device - run de_sdr_sim to use it."
                  << _NORMAL_CONSOLE_TEXT_ << std::endl;
        std::exit(1);
    }
#endif


    CSDRDriver::getInstance().setSDRDriverByName(m_driver);
    //CSDRDriver::getInstance().setSDRDriverIndex(0);
    CSDRDriver::getInstance().init();

    m_exit_thread = false; 


    m_scheduler_thread = std::thread{[&](){ loopScheduler(); }};

    return true;
}

bool de::sdr::CSDRMain::uninit()
{
#ifdef DE_SIM_BUILD
    CSDRSim::getInstance().uninit();
#endif
    // stop a running sdr.scan sweep and wait for it, so no late
    // sdr.signal event reaches a module that is shutting down
    CSDRDriver& cSDRDriver = CSDRDriver::getInstance();
    if (m_scan_running || cSDRDriver.isScanning()) cSDRDriver.stopScan();
    {
        std::lock_guard<std::mutex> lock(m_scan_thread_lock);
        if (m_scan_thread.joinable()) m_scan_thread.join();
    }

    m_exit_thread = true;

    // Wait for the thread to finish
    if (m_scheduler_thread.joinable()) m_scheduler_thread.join();
    
    return true;
}


/**
 * @brief position for a "sdr.signal" event: the unit's latest location
 * (9102) when it is fresher than 2 s, or the configured static location;
 * null otherwise.
 */
Json_de de::sdr::CSDRMain::currentEventPosition() const
{
    if (!m_unit_location_info.is_valid) return Json_de();

    const bool fresh_9102 =
        (m_unit_location_info.last_access_time != 0)
        && ((get_time_usec_monotonic() - m_unit_location_info.last_access_time) < 2000000ULL);

    if (!fresh_9102 && !m_report_static_location) return Json_de();

    double alt_m = 0.0;
    if (m_unit_location_info.altitude != INT32_MIN)
        alt_m = m_unit_location_info.altitude * 0.001;
    else if (m_unit_location_info.altitude_relative != INT32_MIN)
        alt_m = m_unit_location_info.altitude_relative * 0.001;

    return Json_de::array({
        m_unit_location_info.latitude  * 1e-7,
        m_unit_location_info.longitude * 1e-7,
        alt_m});
}


/**
 * @brief spectrum frame from CSDRDriver while a scan runs: convert the
 * linear bar magnitudes to dBm, run the detector, fire "sdr.signal" and
 * publish the peak state when a detection qualifies.
 */
void de::sdr::CSDRMain::onScanSpectrum (const double freq_min_hz, const float freq_step_hz, const std::vector<float>& bins_magnitude)
{
    if (!m_scan_running) return;

    std::vector<float> bins_dbm(bins_magnitude.size());
    for (size_t i = 0; i < bins_magnitude.size(); ++i)
    {
        // uncalibrated SDR magnitude -> relative dBm; ref_power_dbm is the
        // calibration knob for the radius estimate.
        const float mag = std::max(bins_magnitude[i], 1e-9f);
        bins_dbm[i] = 20.0f * std::log10(mag);
    }

    SDR_Detection detection;
    const double now_s = get_time_usec_monotonic() * 1e-6;
    if (!m_detector.processSweep(freq_min_hz, freq_step_hz, bins_dbm, now_s, detection)) return;

    m_scan_peak_dbm  = detection.rssi_dbm;
    m_scan_peak_freq = detection.freq_hz;

    Json_de payload = {
        {SDR_CAP_FREQ,     detection.freq_hz},
        {SDR_CAP_RSSI_DBM, detection.rssi_dbm},
        {SDR_CAP_POS,      currentEventPosition()},
        {SDR_CAP_RADIUS_M, sdrEstimateRadiusM(detection.rssi_dbm, m_ref_power_dbm, m_path_loss_n)},
        {SDR_CAP_SNR_DB,   detection.snr_db}
    };

    m_sdr_facade.fireEvent(SDR_CAP_NS, SDR_CAP_EVENT_SIGNAL, payload);

#ifdef DE_SIM_BUILD
    // one truth row per signal (SENSORS.md detection schema)
    CSDRSim::getInstance().onSignal(payload, freq_step_hz);
#endif

    m_sdr_facade.publishState(SDR_CAP_NS, {
        {SDR_CAP_PEAK_DBM,  m_scan_peak_dbm},
        {SDR_CAP_PEAK_FREQ, m_scan_peak_freq}
    });
}


void de::sdr::CSDRMain::onScanStopped ()
{
    if (!m_scan_running) return;
    m_scan_running = false;
    m_detector.reset();

    m_sdr_facade.publishState(SDR_CAP_NS, {{SDR_CAP_SCANNING, false}});
}


void de::sdr::CSDRMain::setupCapabilities ()
{
    de::comm::CCapAdvert advert;
    advert.reset(SDR_CAP_NS, "de_sdr", version_string);

    advert.action(SDR_CAP_ACTION_SCAN, de::comm::CCapAction()
        .desc("Sweep [f_start, f_end] and report detected signals as sdr.signal area events")
        .param(SDR_CAP_F_START,       de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("Hz").min(1))
        .param(SDR_CAP_F_END,         de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("Hz").min(1))
        .param(SDR_CAP_THRESHOLD_DBM, de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("dBm").defaultValue(-70))
        .param(SDR_CAP_DWELL_MS,      de::comm::CCapParam(de::comm::CAP_TYPE_INT).unit("ms").min(0).defaultValue((int)m_dwell_ms))
        .param(SDR_CAP_GAIN,          de::comm::CCapParam(Json_de{de::comm::CAP_TYPE_NUMBER, de::comm::CAP_TYPE_STRING}).optional().desc("gain dB or \"auto\""))
        .timeout_s(10));

    advert.action(SDR_CAP_ACTION_STOP, de::comm::CCapAction()
        .desc("Stop the running scan sweep")
        .timeout_s(10));

    advert.event(SDR_CAP_EVENT_SIGNAL, de::comm::CCapEvent()
        .desc("Spectrum peak above threshold, debounced")
        .param(SDR_CAP_FREQ,     de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("Hz"))
        .param(SDR_CAP_RSSI_DBM, de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("dBm"))
        .param(SDR_CAP_POS,      de::comm::CCapParam(de::comm::CAP_TYPE_GEO))
        .param(SDR_CAP_RADIUS_M, de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("m"))
        .param(SDR_CAP_SNR_DB,   de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("dB")));

    advert.state(SDR_CAP_SCANNING,  de::comm::CCapParam(de::comm::CAP_TYPE_BOOL));
    advert.state(SDR_CAP_F_START,   de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("Hz"));
    advert.state(SDR_CAP_F_END,     de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("Hz"));
    advert.state(SDR_CAP_PEAK_DBM,  de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("dBm"));
    advert.state(SDR_CAP_PEAK_FREQ, de::comm::CCapParam(de::comm::CAP_TYPE_NUMBER).unit("Hz"));

    if (!m_sdr_facade.setCapabilities({advert.dump()}))
    {
        std::cout << _ERROR_CONSOLE_BOLD_TEXT_ << "capability advert rejected for ns sdr"
                  << _NORMAL_CONSOLE_TEXT_ << std::endl;
        return;
    }

    m_sdr_facade.onInvoke([this](const std::string& id, const std::string& ns,
                                 const std::string& act, const Json_de& params,
                                 std::string& err) -> Json_de
    {
        return this->onCapabilityInvoke(id, ns, act, params, err);
    });

    m_caps_advertised = true;

    m_sdr_facade.publishState(SDR_CAP_NS, {
        {SDR_CAP_SCANNING, false},
        {SDR_CAP_F_START, 0},
        {SDR_CAP_F_END, 0},
        {SDR_CAP_PEAK_DBM, 0},
        {SDR_CAP_PEAK_FREQ, 0}
    }, true);
}


Json_de de::sdr::CSDRMain::onCapabilityInvoke (const std::string& id,
                                             const std::string& ns,
                                             const std::string& act,
                                             const Json_de& params,
                                             std::string& err)
{
    UNUSED(id);
    UNUSED(ns);

    CSDRDriver& cSDRDriver = CSDRDriver::getInstance();

    if (act == SDR_CAP_ACTION_SCAN)
    {
        const double f_start = params[SDR_CAP_F_START].get<double>();
        const double f_end   = params[SDR_CAP_F_END].get<double>();

        if (f_end <= f_start)
        {
            err = "f_end must be greater than f_start";
            return Json_de();
        }

        if (m_scan_running || cSDRDriver.isScanning())
        {
            err = "a scan is already running - invoke sdr.stop first";
            return Json_de();
        }

        const double threshold_dbm = params.value(SDR_CAP_THRESHOLD_DBM, -70.0);
        const uint64_t dwell_ms = params.contains(SDR_CAP_DWELL_MS)
                                  ? params[SDR_CAP_DWELL_MS].get<uint64_t>()
                                  : m_dwell_ms;

        // optional gain: number -> fixed dB, "auto" -> SoapySDR AGC
        if (params.contains(SDR_CAP_GAIN))
        {
            if (params[SDR_CAP_GAIN].is_number())
            {
                cSDRDriver.setGain(params[SDR_CAP_GAIN].get<float>());
                cSDRDriver.setAutoGain(false);
            }
            else if (params[SDR_CAP_GAIN].is_string()
                     && (params[SDR_CAP_GAIN].get<std::string>() == "auto"))
            {
                cSDRDriver.setAutoGain(true);
            }
            else
            {
                err = "gain must be a number or \"auto\"";
                return Json_de();
            }
        }

        // ensure a connected device; reuse the legacy SET_CONFIG open path
        if (cSDRDriver.getStatus() != ENUM_STATE::CONNECTED)
        {
            if (!cSDRDriver.openSDR())
            {
                err = "SDR device could not be opened";
                return Json_de();
            }
        }

        m_detector.configure(threshold_dbm, m_debounce_sweeps);
        m_scan_f_start = f_start;
        m_scan_f_end   = f_end;
        m_scan_running = true;

        m_sdr_facade.publishState(SDR_CAP_NS, {
            {SDR_CAP_SCANNING, true},
            {SDR_CAP_F_START, f_start},
            {SDR_CAP_F_END, f_end}
        });

        {
            // the previous sweep has ended (checked above); reap its thread
            std::lock_guard<std::mutex> lock(m_scan_thread_lock);
            if (m_scan_thread.joinable()) m_scan_thread.join();
            m_scan_thread = std::thread([f_start, f_end, dwell_ms]() {
                CSDRDriver::getInstance().startScan(f_start, f_end, dwell_ms);
            });
        }

        // "ok" lives in the result envelope, not in data
        return {
            {SDR_CAP_F_START, f_start},
            {SDR_CAP_F_END, f_end}
        };
    }

    if (act == SDR_CAP_ACTION_STOP)
    {
        const bool was_running = m_scan_running || cSDRDriver.isScanning();
        if (was_running)
        {
            cSDRDriver.stopScan();
            return {{SDR_CAP_STOPPED, true}};
        }
        return {{SDR_CAP_STOPPED, false}};
    }

    err = "unknown action '" + act + "'";
    return Json_de();
}