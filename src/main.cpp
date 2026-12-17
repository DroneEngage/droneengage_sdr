#include <iostream>
#include <signal.h>
#include <ctime>
#include <plog/Log.h> 
#include "plog/Initializers/RollingFileInitializer.h"

#include "version.h"
#include "./de_common/helpers/colors.hpp"
#include "./de_common/helpers/helpers.hpp"
#include "./de_common/helpers/shutdown_signal.hpp"
#include "./de_common/helpers/util_rpi.hpp"
#include "./de_common/helpers/getopt_cpp.hpp"
#include "./de_common/de_platform/de_driver_factory.hpp"
#include "./de_common/de_platform/de_sim_gate.hpp"
// NB: de_sim_gate.hpp defines DE_SIM_BUILD=0 when unset, so use #if
// (not #ifdef) in every file that includes it
#if DE_SIM_BUILD
#include "./de_common/de_sim/de_sim_context.hpp"
#endif
#include "./de_common/de_databus/messages.hpp"
#include "./de_common/de_databus/configFile.hpp"
#include "./de_common/de_databus/localConfigFile.hpp"
#include "./de_common/de_databus/udpClient.hpp"
#include "./de_common/de_databus/de_module.hpp"
#include "./sdr/sdr_driver.hpp"
#include "./sdr/sdr_main.hpp"


using namespace de;

#define MESSAGE_FILTER {TYPE_AndruavMessage_ID, \
                        TYPE_AndruavMessage_Error, \
                        TYPE_AndruavMessage_SDR_ACTION, \
                        TYPE_AndruavMessage_SDR_REMOTE_EXECUTE, \
                        TYPE_AndruavMessage_SDR_TRIGGER, \
                        TYPE_AndruavMessage_Upload_DE_Mission, \
                        TYPE_AndruavMessage_Sync_EventFire, \
                        TYPE_AndruavModule_Location_Info, \
                        TYPE_AndruavMessage_DUMMY}

// This is a timestamp used as instance unique number. if changed then communicator module knows module has restarted.
std::time_t instance_time_stamp;


// DroneEngage Current PartyID read from communicator
std::string  PartyID;
// DroneEngage Current GroupID read from communicator
std::string  GroupID;
std::string  ModuleKey;

de::comm::CModule& cModule= de::comm::CModule::getInstance();
de::sdr::CSDRMain& cSDRMain = de::sdr::CSDRMain::getInstance();
de::sdr::CSDRParser& cSDRParser = de::sdr::CSDRParser::getInstance();

/// GL-0208: SDR driver name -> the device driver that serves it
/// (GL-0207 factory). One registry per binary: this entry point
/// registers the hardware driver; main_sim.cpp adds "virtualSDR", so
/// a production binary never names a driver it does not carry.
using CSDRDriverFactory = de::helpers::DeDriverFactory<de::sdr::CSDRDriver*>;

de::CConfigFile& cConfigFile = de::CConfigFile::getInstance();
de::CLocalConfigFile& cLocalConfigFile = de::CLocalConfigFile::getInstance();

/**
 * @brief hardware serial number
 * 
 */
static std::string hardware_serial;


       
void onReceive (const char * message, int len);
void uninit ();


/**
 * @brief display version info
 * 
 */
void _version (void)
{
    std::cout << std::endl << _SUCCESS_CONSOLE_BOLD_TEXT_ "Drone-Engage Software-Defined Radio (SDR) Module version " << _INFO_CONSOLE_TEXT << version_string << _NORMAL_CONSOLE_TEXT_ << std::endl;
}


/**
 * @brief display version info
 * 
 */
void _versionOnly (void)
{
    std::cout << version_string << std::endl;
}


/**
 * @brief display help for -h command argument.
 * 
 */
void _usage(void)
{
    _version ();
    std::cout << std::endl << _INFO_CONSOLE_TEXT "Options" << _NORMAL_CONSOLE_TEXT_ << std::endl;
    std::cout << std::endl << _INFO_CONSOLE_TEXT "\t--serial:          display serial number needed for registration" << _NORMAL_CONSOLE_TEXT_ << std::ends;
    std::cout << std::endl << _INFO_CONSOLE_TEXT "\t                   -s " << _NORMAL_CONSOLE_TEXT_ << std::ends;
    std::cout << std::endl << _INFO_CONSOLE_TEXT "\t--config:          name and path of configuration file. default [" << configName << "]" << _NORMAL_CONSOLE_TEXT_ << std::ends;
    std::cout << std::endl << _INFO_CONSOLE_TEXT "\t                   -c ./config.json" << _NORMAL_CONSOLE_TEXT_ << std::ends;
    std::cout << std::endl << _INFO_CONSOLE_TEXT "\t--bconfig:          name and path of configuration file. default [" << localConfigName << "]" << _NORMAL_CONSOLE_TEXT_ << std::ends;
    std::cout << std::endl << _INFO_CONSOLE_TEXT "\t                   -b ./config.local" << _NORMAL_CONSOLE_TEXT_ << std::ends;
    std::cout << std::endl << _INFO_CONSOLE_TEXT "\t--version:         -v" << _NORMAL_CONSOLE_TEXT_ << std::endl;
}

/**
 * @brief display hardware serial number.
 * 
 */
void _displaySerial (void)
{
    _version ();
    std::cout << std::endl << _INFO_CONSOLE_TEXT "Serial Number: " << _TEXT_BOLD_HIGHTLITED_ << hardware_serial << _NORMAL_CONSOLE_TEXT_ << std::endl;
    
}



void onReceive (const char * message, int len, Json_de jMsg)
{
        
    #ifdef DDEBUG        
        std::cout << _INFO_CONSOLE_TEXT << "RX MSG: :len " << std::to_string(len) << ":" << message <<   _NORMAL_CONSOLE_TEXT_ << std::endl;
    #endif
    
    try
    {
        const int messageType = jMsg[ANDRUAV_PROTOCOL_MESSAGE_TYPE].get<int>();

        if (std::strcmp(jMsg[INTERMODULE_ROUTING_TYPE].get<std::string>().c_str(), CMD_TYPE_INTERMODULE)==0)
        {
            
            
        
            if (messageType== TYPE_AndruavModule_ID)
            {
                
                cSDRMain.setPartyID(cModule.getPartyId(), cModule.getGroupId());
                
                return ;
            }
        }

        cSDRParser.parseMessage(jMsg, message, len);
    }
    catch(const std::exception& e)
    {
        std::cerr << e.what() << '\n';
    }
}



void initArguments (int argc, char *argv[])
{
    int opt;
    const struct GetOptLong::option options[] = {
        {"config",         true,   0, 'c'},
        {"bconfig",        true,   0, 'b'},
        {"serial",         false,  0, 's'},
        {"version",        false,  0, 'v'},
        {"versiononly",    false,  0, 'o'},
        {"help",           false,  0, 'h'},
        {0, false, 0, 0}
    };
    // adding ':' means there is extra parameter needed
    GetOptLong gopt(argc, argv, "c:b:svoh",
                    options);

    /*
      parse command line options
     */
    while ((opt = gopt.getoption()) != -1) {
        switch (opt) {
        case 'c':
            configName = gopt.optarg;
            break;
        case 'b':
            localConfigName = gopt.optarg;
            break;
        case 'v':
            _version();
            exit(0);
            break;
        case 'o':
            _versionOnly();
            exit(0);
        case 's':
            _displaySerial();
            exit(0);
            break;
        case 'h':
            _usage();
            exit(0);
        default:
            printf("Unknown option '%c'\n", (char)opt);
            exit(1);
        }
    }
}


void initDEModule(int argc, char *argv[])
{
    const Json_de& jsonConfig = cConfigFile.GetConfigJSON();
    CLocalConfigFile& cLocalConfigFile = de::CLocalConfigFile::getInstance();
        
    cModule.defineModule(
        MODULE_CLASS_SDR,
        jsonConfig["module_id"],
        cLocalConfigFile.getStringField("module_key"),
        version_string,
        Json_de::array(MESSAGE_FILTER)
    );

    cModule.addModuleFeatures(MODULE_FEATURE_SENDING_TELEMETRY);
    cModule.addModuleFeatures(MODULE_FEATURE_RECEIVING_TELEMETRY);
    cModule.setHardware(hardware_serial, ENUM_HARDWARE_TYPE::HARDWARE_TYPE_CPU);
    
    cModule.setMessageOnReceive (&onReceive);
    
    
    // 0 = auto-detect: CModule::init() picks 8192 for localhost, 1472 for remote.
    int udp_chunk_size = 0;

    if (validateField(jsonConfig, "s2s_udp_packet_size",Json_de::value_t::string))
    {
        udp_chunk_size = std::stoi(jsonConfig["s2s_udp_packet_size"].get<std::string>());
    }
    else
    {
        std::cout << _INFO_CONSOLE_BOLD_TEXT << "WARNING:" << _INFO_CONSOLE_TEXT << " MISSING FIELD " << _ERROR_CONSOLE_BOLD_TEXT_ << "s2s_udp_packet_size " <<  _INFO_CONSOLE_TEXT << "is missing in config file. Auto-detect mode is used." << _NORMAL_CONSOLE_TEXT_ << std::endl;
    }

    // UDP Server
    cModule.init(jsonConfig["s2s_udp_target_ip"].get<std::string>().c_str(),
            std::stoi(jsonConfig["s2s_udp_target_port"].get<std::string>().c_str()),
            jsonConfig["s2s_udp_listening_ip"].get<std::string>().c_str() ,
            std::stoi(jsonConfig["s2s_udp_listening_port"].get<std::string>().c_str()),
            udp_chunk_size);
    
}

void initSerial()
{
    ::helpers::CUtil_Rpi::getInstance().get_cpu_serial(hardware_serial);
    hardware_serial.append(get_linux_machine_id());
}




/**
 * initialize components
 **/
void init (int argc, char *argv[]) 
{
    instance_time_stamp = std::time(nullptr);
    
    initArguments (argc, argv);
    
    de::shutdown::installHandlers();
	
    //initialize serial
    initSerial();

    // Reading Configuration
    std::cout << std::endl << _SUCCESS_CONSOLE_BOLD_TEXT_ << "=================== " << "STARTING PLUGIN ===================" << _NORMAL_CONSOLE_TEXT_ << std::endl;
    _version();

    std::cout << _LOG_CONSOLE_BOLD_TEXT << std::asctime(std::localtime(&instance_time_stamp)) << instance_time_stamp << _INFO_CONSOLE_BOLD_TEXT<< " seconds since the Epoch" << std::endl;
    
    cConfigFile.initConfigFile (configName.c_str());
    cLocalConfigFile.InitConfigFile (localConfigName.c_str());

    // GL-0137: stop here when the build mode and the sim block disagree -
    // a production de_sdr must not run with sim.enabled true, and a sim
    // de_sdr must not run without it.
    de::sim::verifyStartup(cConfigFile.GetConfigJSON());

#if DE_SIM_BUILD
    // GL-0139: the one place that loads the "sim" block - every other
    // component asks de::sim::context() for seed/unit/feed/truth_path
    de::sim::context().load(cConfigFile.GetConfigJSON());
#endif

    ModuleKey = cLocalConfigFile.getStringField("module_key");
    if (ModuleKey=="")
    {
        
        ModuleKey = std::to_string(get_time_usec());
        cLocalConfigFile.addStringField("module_key",ModuleKey.c_str());
        cLocalConfigFile.apply();
    }

    // GL-0208: the hardware driver registers here; the sim-only
    // "virtualSDR" registers in main_sim.cpp beside it.
    CSDRDriverFactory::add("rtlsdr",
        []() -> de::sdr::CSDRDriver* { return &de::sdr::CSDRDriver::getInstance(); });

    cSDRMain.init();

    // should be last
    initDEModule (argc,argv);

    cSDRMain.setupCapabilities();

}


void uninit ()
{

    #ifdef DEBUG
    std::cout <<__FILE__ << "." << __FUNCTION__ << " line:" << __LINE__ << "  "  << _LOG_CONSOLE_TEXT << "DEBUG: Unint" << _NORMAL_CONSOLE_TEXT_ << std::endl;
    #endif

    #ifdef DEBUG
    std::cout <<__FILE__ << "." << __FUNCTION__ << " line:" << __LINE__ << "  "  << _LOG_CONSOLE_TEXT << "DEBUG: Unint" << _NORMAL_CONSOLE_TEXT_ << std::endl;
    #endif

    // stops and joins a running scan before the bus goes away
    cSDRMain.uninit();

    cModule.uninit();

    #ifdef DEBUG
    std::cout <<__FILE__ << "." << __FUNCTION__ << " line:" << __LINE__ << "  "  << _LOG_CONSOLE_TEXT << "DEBUG: Unint_after Stop" << _NORMAL_CONSOLE_TEXT_ << std::endl;
    #endif
    
    // end program here
	exit(0);
}





int moduleMain (int argc, char *argv[])
{
    init (argc, argv);

    de::shutdown::waitForRequest();

    uninit();

    return 0;
}


#if !DE_SIM_BUILD
// The production entry point exists in a production build only. In a sim
// build this file still provides moduleMain(); main_sim.cpp holds main().
DE_EXPECT_SIM(false);
int main (int argc, char *argv[])
{
    return moduleMain(argc, argv);
}
#endif
