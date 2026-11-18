#include "../de_common/helpers/colors.hpp"
#include "../de_common/helpers/helpers.hpp"

#include "../de_common/de_databus/messages.hpp"
#include "sdr_facade.hpp"
#include "sdr_driver.hpp"
#include "sdr_main.hpp"
#include "sdr_read_guard.hpp"
#include <exception>
#ifdef DE_SIM_BUILD
#include "sdr_virtual.hpp"
#endif

// #define DDEBUG 1

using namespace de::sdr;

CSDR_Facade &cSDR_Facade = CSDR_Facade::getInstance();


void CSDRDriver::setStatus(ENUM_STATE status)
{
    bool changed = (m_status != status);
    m_status = status;

    if (changed)
    {
        cSDR_Facade.API_SDRInfo(std::string(""));
    }
}

bool CSDRDriver::init()
{

    m_gain = 50.0;

    m_freq_center = 100.3e6;

    m_sample_rate = 1.3e6;

    return true;
}

void CSDRDriver::listDevices()
{
    SoapySDR::Kwargs device_arg;

    m_device_args.clear();

    m_device_args = SoapySDR::Device::enumerate();

#ifdef DE_SIM_BUILD
    // "virtualSDR" is appended last so real devices keep their indices.
    // It is always present when enabled - even with zero real devices -
    // which is what makes the module detectable/usable in simulation.
    if (m_virtual_sdr_enabled)
    {
        SoapySDR::Kwargs virtual_device;
        virtual_device["driver"] = "virtualSDR";
        virtual_device["label"]  = "DroneEngage Virtual SDR";
        virtual_device["serial"] = "virtualSDR-0";
        virtual_device["index"]  = std::to_string(m_device_args.size());
        m_device_args.push_back(virtual_device);
    }
#endif

    std::cout << "Number of SDR Devices Found: " << (long)m_device_args.size() << std::endl;

    if (m_device_args.size() < 1)
        return;

    for (unsigned int k = 0; k < m_device_args.size(); ++k)
    {
        fprintf(stderr, "SDR device =  %ld ", (long)k);
        device_arg = m_device_args[k];
        for (SoapySDR::Kwargs::const_iterator it = device_arg.begin(); it != device_arg.end(); ++it)
        {
            std::cout << it->first << " = " << it->second << std::endl;
        }
    }
}

/**
 * @brief select driver name by driver index.
 * index should be included in the connection string
 * as multiple devices with same brand can exist.
 *
 * @param sdr_driver_index
 */
void CSDRDriver::setSDRDriverIndex(const int sdr_driver_index)
{
    listDevices();

    if ((int)m_device_args.size() <= sdr_driver_index)
    {
        std::cout << "SDR Driver - Out of index." << std::endl;
        return;
    }

    m_sdr_index = sdr_driver_index;

    SoapySDR::Kwargs device_arg = m_device_args[m_sdr_index];

    for (SoapySDR::Kwargs::const_iterator it = device_arg.begin(); it != device_arg.end(); ++it)
    {
        std::cout << it->first << " = " << it->second << std::endl;
        if (it->first == "driver")
        {
            m_sdr_driver = it->second;
            return;
        }
    }
}

void CSDRDriver::setSDRDriverByName(const std::string sdr_driver)
{
    listDevices();

    for (int i = 0; i < (int)m_device_args.size(); ++i)
    {
        SoapySDR::Kwargs device_arg = m_device_args[i];

        for (SoapySDR::Kwargs::const_iterator it = device_arg.begin(); it != device_arg.end(); ++it)
        {
            std::cout << it->first << " = " << it->second << std::endl;
            if (it->first == "driver")
            {
                if (sdr_driver == it->second)
                {
                    m_sdr_index = i;
                    m_sdr_driver = it->second;
                    return;
                }
                // "driver" key seen and it does not match: keep scanning
                // the remaining devices instead of returning on the first
                // one - required so "virtualSDR" (appended last) can be
                // selected while real devices are also present.
                break;
            }
        }
    }

    std::cout << "SDR Driver '" << sdr_driver << "' not found." << std::endl;
}

bool CSDRDriver::closeSDR()
{
    try
    {
        // deactivate drivers.
        if (m_sdr != NULL)
        {

            m_sdr->deactivateStream(m_rxStream, 0, 0);

            m_sdr->closeStream(m_rxStream);

            SoapySDR::Device::unmake(m_sdr);

            // avoid dangling pointers: without this, a second closeSDR() call
            // (e.g. openSDR() calling closeSDR() again, or two DISCONNECT
            // commands in a row) would dereference a freed device/stream.
            m_sdr = NULL;
        }
        m_rxStream = NULL;

        // release the FFT plan created in openSDR(), otherwise every
        // reconnect/reconfigure (openSDR() is called on SET_CONFIG too) leaks it.
        if (p1 != nullptr)
        {
            fftwf_destroy_plan(p1);
            p1 = nullptr;
        }

        // delete buffers

        buff1.clear();
        buff2.clear();

        buff1.shrink_to_fit();
        buff2.shrink_to_fit();

        return true;
    }
    catch (...)
    {
        return false;
    }
}


void CSDRDriver::pauseStreaming()
{
    m_exit = true;
}

void CSDRDriver::startStreaming()
{
    // Prevent multiple SDR_ACTION_READ_DATA commands from spawning overlapping
    // streaming loops that would fight over m_exit/m_status concurrently.
    bool expected = false;
    if (!m_streaming_active.compare_exchange_strong(expected, true))
    {
        std::cout << "SDR streaming already active. Ignoring duplicate start request." << std::endl;
        return;
    }

    m_exit = false;

    do
    {
        startStreamingOnce();
        if (m_exit || (m_status == ENUM_STATE::ERROR))
            break;
        // m_intervals is milliseconds (see SDR_ACTION field "t" / webclient
        // "Interval (ms)" UI) - convert ms -> ns (1e6 ns per ms), NOT
        // treated as whole seconds (that was a pre-existing unit bug: 1e9
        // ns/sec made a UI value of e.g. 1000 wait ~16.7 minutes instead of 1s).
        wait_time_nsec(0, m_intervals * 1000000l);
        if (m_exit || (m_status == ENUM_STATE::ERROR))
            break;
    } while (m_intervals);

    m_intervals = 0;
    // GL-0182: a device-lost abort keeps ERROR - never overwrite it
    // with CONNECTED; scanning still reports false via onScanStopped
    if (m_status != ENUM_STATE::ERROR)
        setStatus(ENUM_STATE::CONNECTED);

    m_streaming_active = false;
    CSDRMain::getInstance().onScanStopped();
}


/**
 * @brief connect to SDR driver and activate stream.
 *
 * @return true
 * @return false
 */
bool CSDRDriver::openSDR()
{
    m_exit = true;
    std::lock_guard<std::mutex> lock(m_lock);

    if (!closeSDR())
    {
        const std::string error_msg = "Could not close SDR.";
        cSDR_Facade.sendErrorMessage(std::string(), 0, ERROR_TYPE_ERROR_P2P, NOTIFICATION_TYPE_WARNING, error_msg);
        std::cout << error_msg << std::endl;
        setStatus(ENUM_STATE::ERROR);
    }

    setStatus(ENUM_STATE::NOT_CONNECTED);
    setSDRDriverIndex(m_sdr_index);

    // Reject a sample rate that would cause a bogus/huge buffer & FFT plan
    // allocation (e.g. negative, zero, or an unreasonably large value coming
    // from an unvalidated SET_CONFIG command).
    if ((m_sample_rate <= 0) || (m_sample_rate > 200e6))
    {
        const std::string error_msg = "Invalid SDR sample rate.";
        std::cout << error_msg << std::endl;
        cSDR_Facade.sendErrorMessage(std::string(), 0, ERROR_TYPE_ERROR_P2P, NOTIFICATION_TYPE_ERROR, error_msg);
        setStatus(ENUM_STATE::ERROR);
        return false;
    }

    // Open SDR Device.
    std::cout << "m_sdr_driver: " << m_sdr_driver << " m_sdr_index: " << m_sdr_index << std::endl;

#ifdef DE_SIM_BUILD
    m_virtual_sdr_active = (m_sdr_driver == "virtualSDR");
#else
    if (m_sdr_driver == "virtualSDR")
    {
        const std::string error_msg = "\"virtualSDR\" is a simulation-only device - run de_sdr_sim to use it.";
        std::cout << error_msg << std::endl;
        cSDR_Facade.sendErrorMessage(std::string(), 0, ERROR_TYPE_ERROR_P2P, NOTIFICATION_TYPE_ERROR, error_msg);
        setStatus(ENUM_STATE::ERROR);
        return false;
    }
#endif

#ifdef DE_SIM_BUILD
    if (m_virtual_sdr_active)
    {
        if (CSDRVirtualDevice::getInstance().openFails())
        {
            // GL-0181: the sim "device" feed's open_fail fault - take
            // the same failure path as a NULL device
            const std::string error_msg = "No SDR device found.";
            std::cout << error_msg << std::endl;
            cSDR_Facade.sendErrorMessage(std::string(), 0, ERROR_TYPE_ERROR_P2P, NOTIFICATION_TYPE_ERROR, error_msg);
            setStatus(ENUM_STATE::ERROR);
            return false;
        }

        // simulation device: no SoapySDR open/stream; the shared FFT
        // buffers and plan below are allocated exactly like the real path.
        m_max_tx_unit = 131072;

        std::cout << "MCU: " << m_max_tx_unit << std::endl;

        setStatus(ENUM_STATE::CONNECTED);
        cSDR_Facade.sendErrorMessage(std::string(), 0, ERROR_TYPE_ERROR_P2P, NOTIFICATION_TYPE_INFO, "SDR is Active (virtualSDR).");
    }
    else
#endif
    {
        // SoapySDR kwargs need "driver=<name>" to select a driver; a bare
        // driver word does not match and make() silently falls back to the
        // first/default device (e.g. SoapyAudio "Dummy Output" on a headless
        // host), which reports "SDR is Active" over non-RF samples.
        std::string connection = "driver=" + m_sdr_driver;
        try
        {
            m_sdr = SoapySDR::Device::make(connection);
        }
        catch (const std::exception& e)
        {
            // GL-0182: a thrown make() takes the same failure path as a
            // NULL device below
            std::cout << "SoapySDR::Device::make threw: " << e.what() << std::endl;
            m_sdr = NULL;
        }
        catch (...)
        {
            std::cout << "SoapySDR::Device::make threw an unknown exception." << std::endl;
            m_sdr = NULL;
        }

        if (m_sdr != NULL)
        {
            // make() can still return a different device (arg fallback);
            // verify the opened driver matches the requested one.
            std::string made_driver = m_sdr->getDriverKey();
            std::string made_lower = made_driver;
            std::string want_lower = m_sdr_driver;
            for (auto &ch : made_lower) ch = std::tolower(static_cast<unsigned char>(ch));
            for (auto &ch : want_lower) ch = std::tolower(static_cast<unsigned char>(ch));
            if (made_lower != want_lower)
            {
                std::cout << _ERROR_CONSOLE_BOLD_TEXT_ << "SDR device mismatch: requested "
                          << _TEXT_BOLD_HIGHTLITED_ << m_sdr_driver << _ERROR_CONSOLE_BOLD_TEXT_
                          << " but opened " << made_driver << _NORMAL_CONSOLE_TEXT_ << std::endl;
                SoapySDR::Device::unmake(m_sdr);
                m_sdr = NULL;
            }
        }

        if (m_sdr == NULL)
        {
            const std::string error_msg = "No SDR device found.";
            std::cout << error_msg << std::endl;
            cSDR_Facade.sendErrorMessage(std::string(), 0, ERROR_TYPE_ERROR_P2P, NOTIFICATION_TYPE_ERROR, error_msg);
            setStatus(ENUM_STATE::ERROR);
            return false;
        }

        setStatus(ENUM_STATE::CONNECTED);
        cSDR_Facade.sendErrorMessage(std::string(), 0, ERROR_TYPE_ERROR_P2P, NOTIFICATION_TYPE_INFO, "SDR is Active.");

        m_sdr->setFrequency(SOAPY_SDR_RX, 0, "RF", m_freq_center);

#ifdef DDEBUG
        std::cout << "m_freq_center:" << m_freq_center << std::endl;
#endif

        m_sdr->setSampleRate(SOAPY_SDR_RX, 0, m_sample_rate);

#ifdef DDEBUG
        std::cout << "m_sample_rate:" << m_sample_rate << std::endl;
#endif

        m_sdr->setGain(SOAPY_SDR_RX, 0, m_gain);

#ifdef DDEBUG
        std::cout << "m_gain:" << m_gain << std::endl;
#endif

        m_size = m_sample_rate / 20;

        if (m_gain_auto)
        {
            m_sdr->setGainMode(SOAPY_SDR_RX, 0, true);
        }

        m_rxStream = m_sdr->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CF32, {});

        if (m_sdr->activateStream(m_rxStream, 0, 0, 0) != 0)
        {
            std::cout << _ERROR_CONSOLE_BOLD_TEXT_ << "ERROR: " << _TEXT_BOLD_HIGHTLITED_ << "Could not activate stream." << _NORMAL_CONSOLE_TEXT_ << std::endl;
            setStatus(ENUM_STATE::ERROR);
            return false;
        }

        m_max_tx_unit = m_sdr->getStreamMTU(m_rxStream);

        std::cout << "MCU: " << m_max_tx_unit << std::endl;
    }

    // Allocate buffers for FFT
    buff1 = std::vector<float> ((int)m_sample_rate * 2);// new float[(int)m_sample_rate * 2];
    buff2 = std::vector<float> ((int)m_sample_rate * 2);// new float[(int)m_sample_rate * 2];

    /**
     *      EXAMPLE: p1 = fftwf_plan_dft_1d(n, in, out, FFTW_ESTIMATE);
     * Here, n is the number of complex samples, in is the input array (time-domain signal),
     * out is the output array (frequency-domain signal), 
     * and FFTW_ESTIMATE is a flag that tells FFTW to use a simple, fast strategy for planning.
     */
    p1 = fftwf_plan_dft_1d(m_sample_rate, (fftwf_complex *)buff1.data(), (fftwf_complex *)buff2.data(), FFTW_FORWARD, FFTW_ESTIMATE);

#ifdef DE_SIM_BUILD
    if (m_virtual_sdr_active)
    {
        CSDRVirtualDevice::getInstance().setGain(m_gain);
        CSDRVirtualDevice::getInstance().setSampleParams(m_freq_center, m_sample_rate, (size_t)m_sample_rate);
    }
#endif

    std::cout << _SUCCESS_CONSOLE_BOLD_TEXT_ << "Initialized SDR with sample rate: " << m_sample_rate << _NORMAL_CONSOLE_TEXT_ << std::endl;

    return true;
}



void CSDRDriver::startStreamingOnce()
{
    std::lock_guard<std::mutex> lock(m_lock);

    if ((m_status != ENUM_STATE::CONNECTED) && (m_status != ENUM_STATE::STREAMING_INTERVALS))
        return;
    try
    {
        // switch to streaming mode.
        setStatus(m_intervals!=0?ENUM_STATE::STREAMING_INTERVALS:ENUM_STATE::STREAMING_ONCE);


        void *buffs[1];
        float *out;
        int flags = 0;
        long long timeNs = 0;
        int rec = m_sample_rate; // Total number of samples to read
        uint numElems;
        out = buff1.data();

#ifdef DE_SIM_BUILD
        if (m_virtual_sdr_active)
        {
            // positioned emitters track the unit location once per frame
            CSDRMain& cSDRMain = CSDRMain::getInstance();
            ANDRUAV_UNIT_LOCATION& location_info = cSDRMain.getUnitLocationInfo();
            CSDRVirtualDevice::getInstance().setUnitPosition(
                location_info.is_valid,
                location_info.latitude * 1e-7,
                location_info.longitude * 1e-7);
            CSDRVirtualDevice::getInstance().setGain(m_gain);
        }
#endif

#ifdef DDEBUG
        std::cout << " ============= rec:" << rec << std::endl;
#endif

        CSDRReadGuard read_guard;
        while ((rec > 0) && !m_exit)
        {
            flags = 0;
            
            // Prepare to read samples into a buffer
            buffs[0] = out;
            numElems = std::min(static_cast<uint>(std::max(0, rec)), static_cast<uint>(m_max_tx_unit));  // Limit to max transmission unit

#ifdef DDDEBUG
            std::cout << "=====================numElems " << numElems << std::endl;
#endif

            // IMPORTANT: DO READING HERE
            int ret;
#ifdef DE_SIM_BUILD
            if (m_virtual_sdr_active)
            {
                if (CSDRVirtualDevice::getInstance().deviceLost())
                {
                    // GL-0181: the sim "device" feed's lost fault reads
                    // like a hardware stream error - the shared ret < 0
                    // path handles it
                    ret = -2;   // SOAPY_SDR_STREAM_ERROR
                }
                else
                {
                    ret = (int)CSDRVirtualDevice::getInstance().readSamples(out, numElems);

                    if (CSDRVirtualDevice::getInstance().isRealtime())
                    {
                        // a real readStream blocks for num_elems/sample_rate;
                        // pace the virtual device the same way
                        wait_time_nsec(0, (long)((double)numElems / m_sample_rate * 1e9));
                    }
                }
            }
            else
#endif
            {
                ret = m_sdr->readStream(m_rxStream, buffs, numElems, flags, timeNs, 100000L);
            }

            if (ret <= 0)
            {
                // GL-0182: an error or empty read paces its retry (10 ms),
                // then the error budget declares the device lost - a dead
                // device cannot spin this loop at full CPU while it holds
                // m_lock, and sdr.stop (m_exit) can always break it.
                wait_time_nsec(0, 10000000);
                if (!read_guard.note(ret, static_cast<int64_t>(get_time_usec_monotonic())))
                {
                    const std::string error_msg = "SDR device lost.";
                    std::cout << _ERROR_CONSOLE_BOLD_TEXT_ << "ERROR: " << _TEXT_BOLD_HIGHTLITED_
                              << error_msg << _NORMAL_CONSOLE_TEXT_ << std::endl;
                    cSDR_Facade.sendErrorMessage(std::string(), 0, ERROR_TYPE_ERROR_P2P, NOTIFICATION_TYPE_ERROR, error_msg);
                    setStatus(ENUM_STATE::ERROR);
                    return;
                }
                continue;
            }
            read_guard.note(ret, static_cast<int64_t>(get_time_usec_monotonic()));

            // advance pointer to next location in buffer
            out += 2 * (long long)ret;

            // update remaining number of samples to read.
            rec -= ret;
        }

        if (m_exit && (rec > 0))
        {
            // sdr.stop / pauseStreaming landed mid-frame: drop the partial
            // buffer instead of running FFT on stale data.
            setStatus(ENUM_STATE::CONNECTED);
            return;
        }

        // Execute FFT on the received samples
        // Before this line is executed, you typically create an FFT plan using a function like fftwf_plan_dft_1d. 
        // The plan specifies how to compute the FFT for a given set of input data.
        fftwf_execute(p1);

        

        // m_bars is user-configurable (SDR_ACTION_SET_CONFIG "r"); guard against
        // 0 (division by zero -> SIGFPE, uncatchable by try/catch) or a value
        // larger than the sample rate (empty bins).
        if ((m_bars == 0) || (m_bars > (uint64_t)m_sample_rate))
        {
            std::cout << "ERROR: invalid number of bars (" << m_bars << ") for sample rate " << m_sample_rate << std::endl;
            setStatus(ENUM_STATE::CONNECTED);
            return;
        }

        const double frequency_min = m_freq_center - 0.5 * m_sample_rate;
        const uint64_t frequency_step_uint = (int)m_sample_rate / m_bars;
        const float frequency_step = static_cast<float>(m_sample_rate) / m_bars;
        
        std::vector<float> output(m_bars);
        uint64_t number_of_data = 0;
        for (long int current_bar_index = 0; current_bar_index < m_bars; ++current_bar_index)
        {
            double frequency_value_sum = 0.0;
            const long int start_index = current_bar_index * frequency_step_uint;
            const long int end_index = start_index + frequency_step_uint - 1;

            for (long int i = start_index; i <= end_index; ++i)
            {
                const long int index = i * 2;
                const double frequency_value = hypot(buff2[index], buff2[index + 1]); // Magnitude
                frequency_value_sum += frequency_value;
                
            }

            // Calculate average frequency value
            double average_frequency_value = frequency_value_sum / static_cast<double>(frequency_step_uint);
            output[number_of_data] = static_cast<float>(average_frequency_value);
            ++number_of_data;

            if ((m_trigger_level > 0) && (average_frequency_value > m_trigger_level))
            {
                CSDR_Facade::getInstance().sendSignalAlert("", frequency_min + ((start_index + end_index) / 2.0), average_frequency_value);
            }
        }

#ifdef DEBUG
        std::cout << "sendSpectrumResultInfo" << std::endl;
#endif

        CSDR_Facade::getInstance().sendSpectrumResultInfo("", frequency_min, frequency_step, output.size(), output.data());

        if (m_scan_active)
        {   // feed the signal detector while a "sdr.scan" sweep is running
            CSDRMain::getInstance().onScanSpectrum(frequency_min, frequency_step, output);
        }
        

        // switch back to connected state "READY"
        if (m_status != ENUM_STATE::STREAMING_INTERVALS)
        {   // avoid chaning status rapidly when we are still in streaming process. otherwise dont send update message.
            setStatus(ENUM_STATE::CONNECTED);
        }
    }
    catch (...)
    {
        std::cout << "ERROR:" << std::endl;
        setStatus(ENUM_STATE::CONNECTED);
    }
}


void CSDRDriver::tune (const double frequency_center)
{
    m_freq_center = frequency_center;
#ifdef DE_SIM_BUILD
    if (m_virtual_sdr_active)
    {
        CSDRVirtualDevice::getInstance().setSampleParams(m_freq_center, m_sample_rate, (size_t)m_sample_rate);
    }
#endif
    if (m_sdr != NULL)
    {
        m_sdr->setFrequency(SOAPY_SDR_RX, 0, "RF", m_freq_center);
    }
}


/**
 * @brief capability "sdr.scan" sweep loop. Covers [f_start_hz, f_end_hz]
 * with sub-bands of width m_sample_rate; per band the device is retuned,
 * one spectrum frame is captured (startStreamingOnce sends 6516 and feeds
 * the detector), then the loop dwells dwell_ms. Repeats until stopped.
 */
void CSDRDriver::startScan (const double f_start_hz, const double f_end_hz, const uint64_t dwell_ms)
{
    // same single-streamer guard as startStreaming()
    bool expected = false;
    if (!m_streaming_active.compare_exchange_strong(expected, true))
    {
        std::cout << "SDR scan/stream already active. Ignoring duplicate scan request." << std::endl;
        CSDRMain::getInstance().onScanStopped();
        return;
    }

    if (m_status != ENUM_STATE::CONNECTED)
    {
        std::cout << "SDR scan requested but device is not connected." << std::endl;
        m_streaming_active = false;
        CSDRMain::getInstance().onScanStopped();
        return;
    }

    m_exit = false;
    m_scan_active = true;

    const double span = m_sample_rate;
    const double range = f_end_hz - f_start_hz;
    uint64_t bands = static_cast<uint64_t>(std::ceil(range / span));
    if (bands == 0) bands = 1;

    std::cout << _SUCCESS_CONSOLE_BOLD_TEXT_ << "SDR scan: " << f_start_hz << " .. " << f_end_hz
              << " Hz in " << bands << " band(s), dwell " << dwell_ms << " ms" << _NORMAL_CONSOLE_TEXT_ << std::endl;

    while (!m_exit && (m_status != ENUM_STATE::ERROR))
    {
        for (uint64_t b = 0; (b < bands) && !m_exit; ++b)
        {
            // center each sub-band inside the requested range; a range
            // narrower than the span is covered by a single band centered
            // on the range.
            double fc = f_start_hz + (b + 0.5) * span;
            const double fc_last = f_end_hz - 0.5 * span;
            if (fc > fc_last) fc = fc_last;
            const double fc_first = f_start_hz + 0.5 * span;
            if (fc < fc_first) fc = 0.5 * (f_start_hz + f_end_hz);

            tune(fc);
            startStreamingOnce();
            if (m_exit || (m_status == ENUM_STATE::ERROR)) break;
            wait_time_nsec(0, dwell_ms * 1000000l);
        }
    }

    m_scan_active = false;
    m_streaming_active = false;
    // GL-0182: a device-lost abort keeps ERROR - never overwrite it
    // with CONNECTED; scanning still reports false via onScanStopped
    if (m_status != ENUM_STATE::ERROR)
        setStatus(ENUM_STATE::CONNECTED);

    CSDRMain::getInstance().onScanStopped();
}


void CSDRDriver::stopScan ()
{
    pauseStreaming();
}