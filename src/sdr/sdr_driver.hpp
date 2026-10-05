#ifndef SDR_DRIVER_H_
#define SDR_DRIVER_H_
#include <SoapySDR/Version.hpp>
#include <SoapySDR/Modules.hpp>
#include <SoapySDR/Registry.hpp>
#include <SoapySDR/Device.hpp>
#include <SoapySDR/Formats.h>
#include <vector>
#include <string>
#include <liquid/liquid.h>
#include <fftw3.h>
#include <mutex>
#include <atomic>


namespace de
{
namespace sdr
{


    typedef struct Filters{
        int np;
        ampmodem demodAM;
        freqdem demod;
        msresamp_crcf iqSampler;
        msresamp_rrrf iqSampler2;
        nco_crcf fShift;
        int thread;	
        double amHistory;
    } DE_Filters;


    typedef struct rxStruct{
        
        
        
        
        int iprint;
        
        double dummy;
        int last;
        std::mutex mutexo;
        std::mutex mutex1;
        std::mutex mutexa;

    } DE_SDR_RX;

    enum class ENUM_STATE
	{
		NOT_CONNECTED       = 0,
        CONNECTED           = 1,
		STREAMING_ONCE      = 2,
        STREAMING_INTERVALS  = 3,
        ERROR               = 999
	};

    enum class ENUM_DECODING_MODE
	{
		MODE_RAW        = 0,
        MODE_FM         = 1,
		MODE_NBFM       = 2,
		MODE_AM         = 3,
		MODE_NAM        = 4,
		MODE_USB        = 5,
		MODE_LSB        = 6,
        MODE_CW         = 7,
	};






#define NUM_ABUFF 10

#define NUM_DATA_BUFF 10


    
    /**
     * @brief 
     * 
     */
    class CSDRDriver
    {
        public:

            static CSDRDriver& getInstance()
            {
                static CSDRDriver instance;

                return instance;
            }

            CSDRDriver(CSDRDriver const&)               = delete;
            void operator=(CSDRDriver const&)           = delete;

        
        private:

            CSDRDriver() 
            {

            }

            
        public:
            
            ~CSDRDriver ()
            {

            }
        

        public:

            bool init();
            void listDevices();
            void startStreamingOnce();
            void startStreaming();
            void pauseStreaming();

            /**
             * @brief capability "sdr.scan": sweep sub-bands of width
             * m_sample_rate covering [f_start_hz, f_end_hz], dwelling
             * dwell_ms per band, until stopScan()/pauseStreaming().
             * Blocks - run it on its own thread (same contract as
             * startStreaming). Each band's bars are forwarded to
             * CSDRMain::onScanSpectrum() for signal detection in
             * addition to the normal 6516 spectrum report.
             */
            void startScan (const double f_start_hz, const double f_end_hz, const uint64_t dwell_ms);
            void stopScan();

            inline bool isScanning() const
            {
                return m_scan_active.load();
            }

            inline void setAutoGain (const bool auto_gain)
            {
                m_gain_auto = auto_gain;
            }

            bool openSDR();
            bool closeSDR();
        
            
        public:

            inline ENUM_STATE getStatus() const
            {
                return m_status;
            }

            inline int getSDRDriverIndex() const
            {
                return m_sdr_index;
            }

            inline uint64_t getBars() const
            {
                return m_bars;
            }

            inline void setBars(const uint64_t bars)
            {
                m_bars = bars;
            }

            inline uint64_t getIntervals() const
            {
                return m_intervals;
            }

            inline void setIntervals(const uint64_t intervals)
            {
                m_intervals = intervals;
            }

            inline uint64_t getTriggerLevel() const
            {
                return m_trigger_level;
            }

            inline void setTriggerLevel(const uint64_t trigger_level)
            {
                m_trigger_level = trigger_level;
            }

            inline float getFrequencyCenter() const
            {
                return m_freq_center;
            }

            inline void setFrequencyCenter(const float frequency_center)
            {
                m_freq_center = frequency_center;
            }


            inline float getSampleRate() const
            {
                return m_sample_rate;
            }

            inline void setSampleRate(const float sample_rate)
            {
                m_sample_rate = sample_rate;
            }


            inline float getGain() const
            {
                return m_gain;
            }

            inline void setGain(const float gain)
            {
                m_gain = gain;
            }

            
            inline float getDecodeMode() const
            {
                return static_cast<float>(ENUM_DECODING_MODE::MODE_RAW);
            }

            inline std::vector<SoapySDR::Kwargs> get_device_agrs() const
            {
                return m_device_args;
            }

        public:

            void setSDRDriverIndex(const int  sdr_driver_index);
            void setSDRDriverByName(const std::string sdr_driver);

            /// runtime simulation: when enabled a "virtualSDR" device is
            /// appended to listDevices() and, if selected, synthesizes IQ
            /// instead of using SoapySDR hardware.
            inline void setVirtualSDREnabled (const bool enabled)
            {
                m_virtual_sdr_enabled = enabled;
            }

            inline bool isVirtualSDR() const
            {
                return m_virtual_sdr_active;
            }

        private:

            void setStatus(ENUM_STATE status);

            /// retune the open device (used by the scan sweep)
            void tune (const double frequency_center);



        private:

            std::vector<SoapySDR::Kwargs> m_device_args;
            SoapySDR::Device *m_sdr = NULL;
            SoapySDR::Stream *m_rxStream = NULL;

            ENUM_STATE m_status;

            std::string m_sdr_driver;
            int m_sdr_index = 0; 
            std::vector<float>buff1;
            std::vector<float>buff2;
            

            fftwf_plan p1 = nullptr;
            fftwf_plan p2 = nullptr;
            size_t m_max_tx_unit;

            long m_size;
            uint64_t m_bars = 32;
            double m_freq_center;
            double m_gain;
            double m_sample_rate;
            uint64_t m_intervals = 0; // no interval
            uint64_t m_trigger_level = 0; // no trigger
            std::atomic<bool> m_exit{false};
            std::atomic<bool> m_streaming_active{false}; // prevents overlapping streaming threads/loops
            std::atomic<bool> m_scan_active{false};      // true while a "sdr.scan" sweep is running
            bool m_gain_auto = false;                    // SoapySDR automatic gain control
            bool m_virtual_sdr_enabled = false;          // "virtualSDR" listed in enumerate
            bool m_virtual_sdr_active = false;           // "virtualSDR" selected and opened

            std::mutex m_lock;
    };
}
}

#endif