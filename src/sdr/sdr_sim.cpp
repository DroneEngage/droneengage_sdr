#include "sdr_sim.hpp"

#include <iostream>

#include "../de_common/de_sim/de_sim_context.hpp"
#include "../de_common/de_sim/de_truth_writer.hpp"

#include "sdr_virtual.hpp"

using namespace de::sdr;


void CSDRSim::init()
{
    if (m_started) return;

    de::sim::DeSimContext& ctx = de::sim::context();
    if (!ctx.isSim()) return;

    if (!ctx.truthPath().empty())
    {
        de::sim::truthWriter().init(ctx.truthPath(), ctx.unit());
    }

    if (ctx.feed().port > 0)
    {
        if (de::sim::DeSimFeed::getInstance().init(ctx.feed().port))
        {
            de::sim::DeSimFeed::getInstance().on("emitters",
                [](const de::sim::FeedMessage& msg)
                {
                    getInstance().onEmitters(msg);
                });
            de::sim::DeSimFeed::getInstance().on("device",
                [](const de::sim::FeedMessage& msg)
                {
                    getInstance().onDevice(msg);
                });
        }
        else
        {
            std::cout << "de_sdr_sim: feed bind on port "
                      << ctx.feed().port << " failed." << std::endl;
        }
    }

    m_started = true;
}


void CSDRSim::uninit()
{
    de::sim::DeSimFeed::getInstance().uninit();
    de::sim::truthWriter().uninit();
    m_started = false;
}


void CSDRSim::onEmitters (const de::sim::FeedMessage& msg)
{
    // the device's setEmitters swaps the list under its lock, so a
    // feed datagram mid-scan is safe (GL-0139)
    CSDRVirtualDevice::getInstance().setEmitters(msg.data);
}


void CSDRSim::onDevice (const de::sim::FeedMessage& msg)
{
    // {open_fail, lost} fault flags -> the virtual device; the driver
    // reads them on its own threads, no lock needed (GL-0181)
    CSDRVirtualDevice::getInstance().setDeviceFault(
        msg.data.value("open_fail", false), msg.data.value("lost", false));
}


void CSDRSim::onSignal (const Json_de& payload, const double freq_step_hz)
{
    // the Studio stub's truth-row shape: {src:"sdr", tid, cls:"rf",
    // freq, rssi_dbm, lat, lng, sent}; tid names the emitter owning the
    // peak, "clutter" when none does
    double lat = 0.0, lng = 0.0;
    if (payload.contains("pos") && payload["pos"].is_array()
        && payload["pos"].size() >= 2
        && payload["pos"][0].is_number() && payload["pos"][1].is_number())
    {
        lat = payload["pos"][0].get<double>();
        lng = payload["pos"][1].get<double>();
    }

    const double freq = payload.value("freq", 0.0);
    const std::string tid =
        CSDRVirtualDevice::getInstance().emitterTidAt(freq, 0.5 * freq_step_hz);

    de::sim::truthWriter().writeDetection("sdr", tid, lat, lng, true,
    {
        {"cls",      "rf"},
        {"freq",     freq},
        {"rssi_dbm", payload.value("rssi_dbm", 0.0)},
        {"radius_m", payload.value("radius_m", 0.0)},
        {"snr_db",   payload.value("snr_db",   0.0)}
    });
}
