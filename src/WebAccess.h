#pragma once
#include "host/HostView.h"
#include <cstddef>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// DovahHub in a web browser while the game runs. A small server serves the same page and passes
// its calls and updates through the PrismaUI view API, which this wraps.
namespace DovahHub::Web
{
    struct Settings
    {
        bool enabled = false;
        std::uint16_t port = 8710;
        bool network = false;  // phones and tablets on the home network, with the access code
        std::string code;      // six digits
        std::string key;       // DHUB-109: 64 hex, the secret pairing cookies are signed with (WebPairing.h)
        std::string devices;   // DHUB-101: the paired devices (WebDevices.h Encode), read the first time only
    };

    struct Hooks
    {
        std::function<std::filesystem::path()> root;  // the folder with index.html
        std::function<void()> refresh;                // a browser wants everything again
        // DHUB-101: the paired devices changed (a pairing, a revoke, Actions, a new address): save this. Any thread.
        std::function<void(const std::string&)> devicesChanged;
        // DHUB-102: a call from a device (not this PC) that changes something: queue it for the game thread, which runs
        // it only when the game allows. a_device is the device's name. Any thread. Unset: the call runs as it is.
        std::function<void(Host::View::ListenerCallback, std::string a_payload, std::string a_name, std::string a_device)> remoteCall;
        std::function<std::uint64_t()> saveGeneration;  // the current save at receipt, or 0 while loading
        Host::View::ListenerCallback rejectModuleCall = nullptr;
        // DHUB-269: run work once after a delay (the game thread's timer, GameThread::After). Unset: a refresh asked for
        // within 5 s of the last one is dropped, as before.
        std::function<void(std::chrono::milliseconds, std::function<void()>)> after;
    };

    void Configure(Hooks hooks);
    // Starts, restarts or stops the server to match. Safe to call from any thread.
    void Apply(const Settings& settings);
    bool Running();
    std::string Problem();                     // why it isn't running, if it should be
    std::vector<std::string> Addresses();      // http://... addresses to open
    std::size_t Clients();
    // DHUB-101: the paired devices for Settings (in game only): [{id, name, address, paired, seen, actions}].
    std::string DevicesJson();
    bool RevokeDevice(const std::string& id);
    bool SetDeviceActions(const std::string& id, bool on);
    // DHUB-100: the Now snapshot for browsers: a_full is the whole snapshot (JSON) a browser gets when it connects or
    // falls behind; a_diff is what changed since the last one. Updates and save resets are delivered in order.
    void PublishNow(const std::string& a_full, const std::string& a_diff);
    void ClearNow();  // discard pending Now data and tell connected browsers the save changed
    std::string NewCode();
    std::string NewKey();  // 64 hex for Settings::key; empty only if Windows gives no random bytes
    bool ValidKey(const std::string& key);

    // Page updates also go to browsers; page calls are recorded so browsers can make them.
    Host::View::IViewAPI* Wrap(Host::View::IViewAPI* a_real);
    // While set on this thread, updates go to browsers only (a refresh a browser asked for while
    // the in-game menu is closed).
    void BrowsersOnly(bool on);
}
