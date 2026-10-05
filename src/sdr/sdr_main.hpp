#ifndef SDR_MAIN_H_
#define SDR_MAIN_H_

#include <thread>         // std::thread
#include <mutex>          // std::mutex, std::unique_lock
#include <atomic>         // std::atomic
#include <vector>         // std::vector



#include "../de_common/de_databus/messages.hpp"
#include "../de_common/de_databus/de_module.hpp"
#include "../defines.hpp"

#include "sdr_facade.hpp"
#include "sdr_parser.hpp"
#include "sdr_detector.hpp"


#include "../de_common/helpers/json_nlohmann.hpp"
using Json_de = nlohmann::json;


typedef struct andruavUnitLocation {

    int32_t latitude = 0;
    int32_t longitude = 0;
    int32_t altitude = std::numeric_limits<int32_t>::min();  
    int32_t altitude_relative = std::numeric_limits<int32_t>::min(); 
    float   air_speed = 0.0f;
    float   ground_speed = 0.0f;
    uint64_t last_access_time = 0;
    uint32_t h_acc; /*< [mm] Position uncertainty.*/
    uint32_t v_acc; /*< [mm] Altitude uncertainty.*/
    uint32_t vel_acc; /*< [mm] Speed uncertainty.*/
    uint16_t yaw; /*< [cdeg] Yaw in earth frame from north. Use 0 if this GPS does not provide yaw. Use 65535 if this GPS is configured to provide yaw and is currently unable to provide it. Use 36000 for north.*/

    bool is_valid = false;
    bool is_new = false;   
} ANDRUAV_UNIT_LOCATION;

namespace de
{
namespace sdr
{

    /**
     * @brief 
     * 
     */
    class CSDRMain
    {
        public:

            static CSDRMain& getInstance()
            {
                static CSDRMain instance;

                return instance;
            }

            CSDRMain(CSDRMain const&)               = delete;
            void operator=(CSDRMain const&)         = delete;

        
        private:

            CSDRMain() 
            {

            }

            
        public:
            
            ~CSDRMain ()
            {

            }
        
        public:
            
            bool init ();
            bool uninit ();
            void loopScheduler();

        public:
            // Phase-3 "sdr" capability namespace
            void setupCapabilities ();
            Json_de onCapabilityInvoke (const std::string& id,
                                        const std::string& ns,
                                        const std::string& act,
                                        const Json_de& params,
                                        std::string& err);

            /// spectrum frame callback from CSDRDriver while scanning
            void onScanSpectrum (const double freq_min_hz, const float freq_step_hz, const std::vector<float>& bins_magnitude);
            /// called by CSDRDriver when the scan sweep exits
            void onScanStopped ();


        public:
            /**
             * @brief Set the PartyID & GroupID
             * 
             * @param party_id 
             * @param group_id 
             */
            void setPartyID (const std::string& party_id, const std::string& group_id) 
            {
                m_party_id = party_id;
                m_group_id = group_id;
            };


        public:


            inline ANDRUAV_UNIT_LOCATION& getUnitLocationInfo()
            {
                return m_unit_location_info;
            }


            const inline int32_t getLatitude() const 
            {
                return m_unit_location_info.latitude;
            }

            const inline int32_t getLongitude() const 
            {
                return m_unit_location_info.longitude;
            }

            const inline int32_t getRelativeAltitude() const 
            {
                return m_unit_location_info.altitude_relative;
            }

            const inline int32_t getAbsoluteAltitude() const 
            {
                return m_unit_location_info.altitude;
            }

            const  inline double getLocationReportStatus() const 
            {
                return m_report_static_location;
            }

            const inline bool getSendingLocation () const
            {
                return m_sending_location;
            }
            

            const inline void setSendingLocation (const bool enable)
            {
                m_sending_location = enable;
            }

        protected:
            void initSDRParameters();
            void initSignalDetectParameters();
            void initVirtualSDRParameters();
            Json_de currentEventPosition() const;

        private:
            de::sdr::CSDR_Facade& m_sdr_facade = de::sdr::CSDR_Facade::getInstance();

        private:
            // "sdr" capability state
            CSDRSignalDetector m_detector;
            bool m_caps_advertised = false;
            std::atomic<bool> m_scan_running{false};
            // sdr.scan sweep thread (CSDRDriver::startScan blocks); joined
            // before the next scan and in uninit()
            std::thread m_scan_thread;
            std::mutex  m_scan_thread_lock;
            double m_scan_f_start = 0.0;
            double m_scan_f_end   = 0.0;
            double m_scan_peak_dbm  = 0.0;
            double m_scan_peak_freq = 0.0;

            // signal_detect config defaults
            double   m_ref_power_dbm    = -40.0;
            double   m_path_loss_n      = 2.7;
            uint32_t m_debounce_sweeps  = 3;
            uint64_t m_dwell_ms         = 500;

        private:
            bool m_sending_location = true;
            bool m_exit_thread = true;
            u_int64_t m_counter = 0;
            std::thread m_scheduler_thread;

            std::string m_party_id;
            std::string m_group_id;

            std::string m_driver;

            bool m_report_static_location = false;
            
            ANDRUAV_UNIT_LOCATION m_unit_location_info;
    };

}
}
#endif
