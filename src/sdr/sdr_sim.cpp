#include "sdr_sim.hpp"

#include "sdr_virtual.hpp"

using namespace de::sdr;


void CSDRSim::init()
{
    // the base owns the isSim() gate, the truth writer and the feed
    // bind; a bind failure prints "de_sdr_sim: feed bind ... failed."
    // (the constructor's driver_tag) exactly like the pilot did
    if (!de::sim::CSensorDriverBase::init()) return;

    onFeedKind("emitters",
        [this](const de::sim::FeedMessage& msg) { onEmitters(msg); });
    onFeedKind("device",
        [this](const de::sim::FeedMessage& msg) { onDevice(msg); });
}


void CSDRSim::uninit()
{
    de::sim::CSensorDriverBase::uninit();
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

    writeDetection("sdr", tid, lat, lng, true,
    {
        {"cls",      "rf"},
        {"freq",     freq},
        {"rssi_dbm", payload.value("rssi_dbm", 0.0)},
        {"radius_m", payload.value("radius_m", 0.0)},
        {"snr_db",   payload.value("snr_db",   0.0)}
    });
}
