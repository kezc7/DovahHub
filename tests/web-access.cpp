// Web access against a fake game: the page is served with the bridge, calls reach the listeners
// one at a time, updates stream to browsers, and the security rules hold.
// Build: cl /std:c++latest /EHsc /utf-8 /Isrc /DDOVAHHUB_WEB_TEST /DWIN32_LEAN_AND_MEAN /DNOMINMAX tests\web-access.cpp src\WebAccess.cpp
// Run with "serve" to keep it running on port 18710 with sample data, for a browser.
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
// Without #x: MSVC cannot turn the raw string literals these checks hold into text.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << std::endl; std::exit(1); } } while (0)
#include "WebAccess.h"
#include "third_party/httplib/httplib.h"
#include "WebPairing.h"
#include "WebDevices.h"
#include <atomic>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

namespace
{
    Host::View::IViewAPI* api = nullptr;
    std::mutex seenMutex;
    std::vector<std::string> seen;
    std::atomic<int> refreshes{ 0 };
    // DHUB-269: the delayed work web access asks for (GameThread::After in the game), kept here to run by hand.
    std::mutex afterMutex;
    std::vector<std::pair<std::chrono::milliseconds, std::function<void()>>> afters;

    class FakeView final : public Host::View::IViewAPI
    {
    public:
        Host::View::ViewHandle CreateView(const Host::View::ViewCreateInfo*) override { return 1; }
        void DestroyView(Host::View::ViewHandle) override {}
        bool IsValid(Host::View::ViewHandle) const override { return true; }
        bool IsReady(Host::View::ViewHandle) const override { return true; }
        bool RegisterListener(Host::View::ViewHandle, const char*, Host::View::ListenerCallback) override { return true; }
        bool ExecuteJavaScript(Host::View::ViewHandle, const char*) override { return true; }
        bool Show(Host::View::ViewHandle) override { return true; }
        bool Hide(Host::View::ViewHandle) override { return true; }
        Host::View::FocusResult TryFocus(Host::View::ViewHandle, Host::View::FocusMode) override { return Host::View::FocusResult::Granted; }
        void Unfocus(Host::View::ViewHandle) override {}
        bool HasFocus(Host::View::ViewHandle) const override { return false; }
        bool HasAnyFocus() const override { return false; }
        bool SetConsoleListener(Host::View::ViewHandle, Host::View::ConsoleCallback) override { return true; }
    } fake;

    void Remember(const char* a_name, const char* a_payload)
    {
        const std::lock_guard lock{ seenMutex };
        seen.push_back(std::string(a_name) + ":" + (a_payload ? a_payload : ""));
    }

    void SendSample()
    {
        api->ExecuteJavaScript(1, R"(window.dovahhubSetPlayer({"name":"Cerberus","level":59,"gold":86955,"carry":{"current":721,"max":1094},"time":"2:29 PM","date":"Morndas, 15th of Mid Year"});)");
        api->ExecuteJavaScript(1, R"(window.dovahhubSetPeople({"portraitKnownStarted":true,"people":[{"id":"p0","refId":4096,"name":"Lydia","race":"Nord","className":"Housecarl","following":true,"location":"Breezehome","female":true,"level":28},{"id":"p1","refId":4097,"name":"Morven Stroud","race":"Breton","className":"Warrior","location":"Soul Cairn","level":1}]});)");
        api->ExecuteJavaScript(1, R"(window.dovahhubSetSettings && window.dovahhubSetSettings({"web":{"enabled":true,"port":18710,"network":false,"running":true,"addresses":["http://localhost:18710"],"browsers":1}});)");
    }

    std::string Token(const std::string& a_page)
    {
        const auto at = a_page.find("\"token\":\"");
        CHECK(at != std::string::npos);
        return a_page.substr(at + 9, 32);
    }

    // DHUB-124: an event stream held open on its own thread, as a phone or this PC's browser holds it.
    struct Stream
    {
        std::string text;
        std::mutex mutex;
        std::atomic<bool> ended{ false };
        std::thread thread;
        void Open(int a_port, std::string a_path, httplib::Headers a_headers)
        {
            thread = std::thread([this, a_port, a_path, a_headers] {
                httplib::Client sse("127.0.0.1", a_port);
                sse.set_read_timeout(60);
                sse.Get(a_path, a_headers, [this](const char* a_data, std::size_t a_size) {
                    const std::lock_guard lock{ mutex };
                    text.append(a_data, a_size);
                    return true;
                });
                ended = true;
            });
        }
        bool Has(const std::string& a_what)
        {
            const std::lock_guard lock{ mutex };
            return text.find(a_what) != std::string::npos;
        }
        bool WaitFor(const std::string& a_what)
        {
            for (int i = 0; i < 150 && !Has(a_what); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
            return Has(a_what);
        }
        bool WaitEnded()
        {
            for (int i = 0; i < 150 && !ended.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
            return ended.load();
        }
        ~Stream()
        {
            if (thread.joinable()) thread.join();
        }
    };

    bool WaitClients(std::size_t a_count)
    {
        for (int i = 0; i < 150 && DovahHub::Web::Clients() != a_count; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return DovahHub::Web::Clients() == a_count;
    }

    void Send(const std::string& a_marker)
    {
        api->ExecuteJavaScript(1, ("window.dovahhubSetHomes({\"m\":\"" + a_marker + "\"});").c_str());
    }

    // The cookie a pairing set: its token.
    std::string PairToken(const httplib::Result& a_res)
    {
        for (auto [at, end] = a_res->headers.equal_range("Set-Cookie"); at != end; ++at) {
            if (at->second.starts_with("dovahhub_pair=")) return at->second.substr(14, at->second.find(';') - 14);
        }
        return {};
    }
}

int main(int argc, char** argv)
{
    const bool serve = argc > 1 && std::string(argv[1]) == "serve";
    api = DovahHub::Web::Wrap(&fake);
    api->RegisterListener(1, "dovahhubGetHomes", [](const char* p) { Remember("dovahhubGetHomes", p); });
    api->RegisterListener(1, "dovahhubSetNote", [](const char* p) { Remember("dovahhubSetNote", p); });
    api->RegisterListener(1, "dovahhubClose", [](const char* p) { Remember("dovahhubClose", p); });
    api->RegisterListener(1, "dovahhubSetWebAccess", [](const char* p) { Remember("dovahhubSetWebAccess", p); });
    api->RegisterListener(1, "dovahhubModuleCall", [](const char* p) { Remember("dovahhubModuleCall", p); });
    DovahHub::Web::Configure({ [] { return std::filesystem::path("web"); },
        [] { ++refreshes; std::thread([] { SendSample(); }).detach(); }, {}, {}, [] { return 17u; }, nullptr,
        [](std::chrono::milliseconds a_delay, std::function<void()> a_work) { const std::lock_guard lock{ afterMutex }; afters.emplace_back(a_delay, std::move(a_work)); } });
    DovahHub::Web::Apply({ true, 18710, false, "" });
    CHECK(DovahHub::Web::Running() && DovahHub::Web::Problem().empty());
    CHECK(DovahHub::Web::Addresses() == std::vector<std::string>{ "http://localhost:18710" });

    if (serve) {
        std::cout << "serving http://localhost:18710 (Ctrl+C to stop)" << std::endl;
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
    }

    httplib::Client local("127.0.0.1", 18710);
    // The page comes with the bridge and a token, before any other script.
    auto page = local.Get("/");
    CHECK(page && page->status == 200);
    const auto head = page->body.find("<head>");
    CHECK(head != std::string::npos && page->body.find("<script>window.__dovahhubWeb=", head) == head + 6);
    CHECK(page->body.find("\"dovahhubGetHomes\"") != std::string::npos && page->body.find("\"dovahhubClose\"") == std::string::npos);
    CHECK(page->body.find("\"dovahhubSetWebAccess\"") == std::string::npos);
    const auto token = Token(page->body);
    // DHUB-269: the page however its name is typed (the same file on Windows) gets the bridge too.
    {
        const auto upper = local.Get("/INDEX.HTML");
        CHECK(upper && upper->status == 200 && upper->body.find("<script>window.__dovahhubWeb=") != std::string::npos);
    }
    std::cout << "PASS page served with the bridge, a token and only the calls a browser may make" << std::endl;

    // Other names for this PC are refused; so are paths outside the page folder.
    httplib::Headers evil{ { "Host", "evil.example:18710" } };
    CHECK(local.Get("/", evil)->status == 403);
    CHECK(local.Get("/../src/WebAccess.cpp")->status == 404);
    CHECK(local.Get("/%2e%2e/src/WebAccess.cpp")->status == 404);
    CHECK(local.Get("/controller.js")->status == 200);
    // DHUB-157: a NUL (or any control byte) in the path is refused, whatever type follows it.
    CHECK(local.Get("/index.html%00.txt")->status == 404);
    CHECK(local.Get("/controller.js%00.png")->status == 404);
    CHECK(local.Get("/%01controller.js")->status == 404);
    std::cout << "PASS other host names, paths outside the page folder and paths with control bytes are refused" << std::endl;

    // DHUB-155: bodies over the caps are refused before they are read: the pairing form and a refresh take a few bytes,
    // a call 4 MiB.
    {
        // The server answers 413 and closes without reading the body, so the client may see the answer or only the
        // closed connection: either is a refusal. It still serves after.
        const auto refusedOrClosed = [](const httplib::Result& a_res) { return !a_res || a_res->status == 413; };
        const std::string big(64 * 1024, 'x');
        httplib::Client pairing("127.0.0.1", 18710), refreshing("127.0.0.1", 18710), calling("127.0.0.1", 18710);
        CHECK(refusedOrClosed(pairing.Post("/pair", big, "application/x-www-form-urlencoded")));
        CHECK(refusedOrClosed(refreshing.Post("/api/refresh", big, "application/json")));
        const std::string huge(5 * 1024 * 1024, 'x');
        CHECK(refusedOrClosed(calling.Post("/api/call", huge, "application/json")));
        const auto after = local.Get("/controller.js");
        CHECK(after && after->status == 200);
    }
    std::cout << "PASS bodies over the caps are refused before they are read" << std::endl;

    // Calls need the token, reach only allowed listeners, and run in order.
    httplib::Headers auth{ { "X-DovahHub-Token", token } };
    CHECK(local.Post("/api/call", R"({"name":"dovahhubGetHomes","payload":"{}"})", "application/json")->status == 401);
    CHECK(local.Post("/api/call", auth, R"({"name":"dovahhubClose","payload":""})", "application/json")->status == 404);
    CHECK(local.Post("/api/call", auth, R"({"name":"dovahhubSetWebAccess","payload":"{\"network\":true}"})", "application/json")->status == 404);
    CHECK(local.Post("/api/call", auth, R"({"name":"dovahhubNope","payload":""})", "application/json")->status == 404);
    for (int i = 0; i < 5; ++i) {
        const auto body = std::string(R"({"name":"dovahhubSetNote","payload":")") + std::to_string(i) + "\"}";
        CHECK(local.Post("/api/call", auth, body, "application/json")->status == 204);
    }
    CHECK(local.Post("/api/call", auth, R"({"name":"dovahhubGetHomes","payload":"{}"})", "application/json")->status == 204);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    {
        const std::lock_guard lock{ seenMutex };
        CHECK(seen.size() == 6 && seen[0] == "dovahhubSetNote:0" && seen[4] == "dovahhubSetNote:4" && seen[5] == "dovahhubGetHomes:{}");
    }
    std::cout << "PASS calls need the token, only reach allowed listeners, and run in order" << std::endl;

    // DHUB-158: this PC's own browser isn't a phone: its module calls carry no "remote" origin, even one it sent itself.
    CHECK(local.Post("/api/call", auth, R"({"name":"dovahhubModuleCall","payload":"{\"module\":\"m\",\"request\":\"r\",\"origin\":\"remote\",\"token\":\"t\",\"saveGeneration\":99}"})",
                     "application/json")->status == 204);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    {
        const std::lock_guard lock{ seenMutex };
        CHECK(!seen.empty() && seen.back().starts_with("dovahhubModuleCall:"));
        const auto relayed = nlohmann::json::parse(seen.back().substr(19));
        CHECK(!relayed.contains("origin") && relayed["module"] == "m" && relayed["saveGeneration"] == 17);
        seen.pop_back();
    }
    std::cout << "PASS this PC's module calls aren't marked as from a phone" << std::endl;

    // Updates stream to a browser; the in-game menu's own open/close calls don't.
    CHECK(local.Get("/api/events?t=wrong")->status == 401);
    std::string stream;
    std::mutex streamMutex;
    std::atomic<bool> stop{ false };
    std::thread listener([&] {
        httplib::Client sse("127.0.0.1", 18710);
        sse.Get("/api/events?t=" + token, [&](const char* data, std::size_t size) {
            const std::lock_guard lock{ streamMutex };
            stream.append(data, size);
            return !stop.load();
        });
    });
    for (int i = 0; i < 50 && DovahHub::Web::Clients() == 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(DovahHub::Web::Clients() == 1);
    api->ExecuteJavaScript(1, "window.dovahhubClosed && window.dovahhubClosed();");
    api->ExecuteJavaScript(1, "window.dovahhubSetHomes({\"homes\":[\"Breezehome\"],\"note\":\"line\\nbreak\"});");
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    {
        const std::lock_guard lock{ streamMutex };
        CHECK(stream.find("dovahhubSetHomes") != std::string::npos);
        CHECK(stream.find("dovahhubClosed") == std::string::npos);
        CHECK(stream.find("dovahhubSetPeople") != std::string::npos);  // connecting asked for everything
    }
    CHECK(refreshes.load() == 1);
    std::cout << "PASS updates stream to browsers, a new browser gets everything, the menu's open/close calls stay in game" << std::endl;

    // DHUB-100: the Now snapshot. A connected browser gets what changed; one that connects later gets it all first.
    DovahHub::Web::PublishNow(R"({"place":"Riverwood","health":[100,240]})", R"({"place":"Riverwood","health":[100,240]})");
    DovahHub::Web::PublishNow(R"({"place":"Riverwood","health":[90,240]})", R"({"health":[90,240]})");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    {
        const std::lock_guard lock{ streamMutex };
        // The second either followed as its diff or, if the first was still waiting, took its place as the whole snapshot.
        CHECK(stream.find(R"(window.dovahhubNow({"health":[90,240]},false);)") != std::string::npos ||
              stream.find(R"(window.dovahhubNow({"place":"Riverwood","health":[90,240]},true);)") != std::string::npos);
    }
    std::string late;
    std::mutex lateMutex;
    std::thread second([&] {
        httplib::Client sse("127.0.0.1", 18710);
        sse.Get("/api/events?t=" + token, [&](const char* data, std::size_t size) {
            const std::lock_guard lock{ lateMutex };
            late.append(data, size);
            return !stop.load() && late.size() < 64 * 1024;
        });
    });
    for (int i = 0; i < 50 && DovahHub::Web::Clients() < 2; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    {
        const std::lock_guard lock{ lateMutex };
        const auto at = late.find("window.dovahhubNow(");
        CHECK(at != std::string::npos && late.find(R"({"place":"Riverwood","health":[90,240]},true);)", at) != std::string::npos);
        CHECK(late.find("dovahhubSetPeople") == std::string::npos || at < late.find("dovahhubSetPeople"));  // the snapshot comes first
    }
    std::cout << "PASS the Now snapshot: browsers get what changed, a new one gets the whole snapshot first" << std::endl;

    // DHUB-269: the second browser connected within 5 s of the first: its refresh waits out the 5 s instead of being
    // dropped, and another ask in the same 5 s adds none.
    {
        std::function<void()> due;
        {
            const std::lock_guard lock{ afterMutex };
            CHECK(afters.size() == 1 && afters[0].first.count() > 0 && afters[0].first.count() <= 5000);
            due = afters[0].second;
        }
        CHECK(refreshes.load() == 1);
        const auto again = local.Post("/api/refresh", auth, "{}", "application/json");
        CHECK(again && again->status == 204);
        {
            const std::lock_guard lock{ afterMutex };
            CHECK(afters.size() == 1);
        }
        due();
        CHECK(refreshes.load() == 2);
    }
    std::cout << "PASS a refresh asked for within 5 s of the last runs once when they are up" << std::endl;

    // A save reset reaches existing streams before any subsequent snapshot.
    DovahHub::Web::ClearNow();
    DovahHub::Web::PublishNow(R"({"available":true,"place":"Solitude"})", R"({"available":true,"place":"Solitude"})");
    const auto resetFrame = R"(window.dovahhubNow({"available":false},true);)";
    const auto nextPlace = R"("place":"Solitude")";
    for (int i = 0; i < 50; ++i) {
        {
            const std::lock_guard lock{ streamMutex };
            if (stream.find(nextPlace) != std::string::npos) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    {
        const std::lock_guard lock{ streamMutex };
        const auto resetAt = stream.find(resetFrame);
        const auto nextAt = stream.find(nextPlace);
        CHECK(resetAt != std::string::npos && nextAt != std::string::npos && resetAt < nextAt);
    }
    std::cout << "PASS the Now reset reaches connected browsers before the next save's snapshot" << std::endl;

    // Off stops it; a busy port says so.
    stop = true;
    api->ExecuteJavaScript(1, "window.wake && window.wake();");
    DovahHub::Web::Apply({ false, 18710, false, "" });
    listener.join();
    second.join();
    CHECK(!DovahHub::Web::Running() && DovahHub::Web::Clients() == 0);
    httplib::Server blocker;
    CHECK(blocker.bind_to_port("127.0.0.1", 18711));
    DovahHub::Web::Apply({ true, 18711, false, "" });
    CHECK(!DovahHub::Web::Running() && DovahHub::Web::Problem().find("18711") != std::string::npos);
    DovahHub::Web::Apply({ true, 18712, false, "" });
    CHECK(DovahHub::Web::Running());
    DovahHub::Web::Apply({ false, 18712, false, "" });
    std::cout << "PASS turning it off stops it, and a busy port is reported" << std::endl;

    // DHUB-109/101: pairing gives each device its own random token, never the code; the old code cookie goes.
    {
        const auto key = DovahHub::Web::NewKey();
        CHECK(DovahHub::Web::ValidKey(key));
        std::string savedDevices;
        std::mutex savedMutex;
        std::vector<std::string> queued;
        std::mutex queuedMutex;
        DovahHub::Web::Configure({ [] { return std::filesystem::path("web"); }, [] {},
                                   [&](const std::string& a_json) { const std::lock_guard lock{ savedMutex }; savedDevices = a_json; },
                                   [&](Host::View::ListenerCallback, std::string a_payload, std::string a_name, std::string a_device) {
                                       const std::lock_guard lock{ queuedMutex };
                                       queued.push_back(a_name + "|" + a_device + "|" + a_payload);
                                   } });
        DovahHub::Web::Apply({ true, 18713, true, "481516", key });
        CHECK(DovahHub::Web::Running());
        httplib::Client phone("127.0.0.1", 18713);
        const httplib::Headers asPhone{ { "X-Test-Device", "1" } };
        const auto form = "application/x-www-form-urlencoded";
        CHECK(phone.Get("/", asPhone)->status == 302);  // not paired: to the pairing page
        const auto pageText = phone.Get("/pair", asPhone)->body;
        CHECK(pageText.find("name=\"name\"") != std::string::npos);
        const auto wrong = phone.Post("/pair", asPhone, "code=000000&name=Kitchen", form);
        CHECK(wrong && wrong->status == 200 && !wrong->has_header("Set-Cookie") && wrong->body.find("value=\"Kitchen\"") != std::string::npos);
        const auto right = phone.Post("/pair", asPhone, "code=481516&name=Kitchen%20tablet", form);
        CHECK(right && right->status == 302);
        std::string paired, cleared;
        for (auto [at, end] = right->headers.equal_range("Set-Cookie"); at != end; ++at) {
            CHECK(at->second.find("481516") == std::string::npos);
            if (at->second.starts_with("dovahhub_pair=")) paired = at->second;
            if (at->second.starts_with("dovahhub_code=")) cleared = at->second;
        }
        CHECK(!paired.empty() && paired.find("HttpOnly") != std::string::npos && paired.find("SameSite=Strict") != std::string::npos);
        const auto token = paired.substr(14, paired.find(';') - 14);
        CHECK(DovahHub::Web::Devices::ValidToken(token));
        CHECK(cleared.starts_with("dovahhub_code=;") && cleared.find("Max-Age=0") != std::string::npos);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        {
            const std::lock_guard lock{ savedMutex };
            CHECK(savedDevices.find("Kitchen tablet") != std::string::npos && savedDevices.find(token) == std::string::npos);  // only its HMAC is kept
        }
        const auto list = nlohmann::json::parse(DovahHub::Web::DevicesJson());
        CHECK(list.size() == 1 && list[0]["name"] == "Kitchen tablet" && list[0]["actions"] == false && !list[0].contains("hash"));
        const std::string id = list[0]["id"];
        httplib::Headers asPaired{ { "X-Test-Device", "1" }, { "Cookie", "dovahhub_pair=" + token } };
        CHECK(phone.Get("/", asPaired)->status == 200);
        // Read-only until its Actions are on; reads always.
        const auto webToken = [&] {
            const auto body = phone.Get("/", asPaired)->body;
            const auto at = body.find("\"token\":\"") + 9;
            return body.substr(at, body.find('"', at) - at);
        }();
        asPaired.emplace("X-DovahHub-Token", webToken);
        CHECK(phone.Post("/api/call", asPaired, R"({"name":"dovahhubSetNote","payload":"x"})", "application/json")->status == 403);
        CHECK(phone.Post("/api/call", asPaired, R"({"name":"dovahhubGetHomes","payload":"{}"})", "application/json")->status == 204);
        CHECK(DovahHub::Web::SetDeviceActions(id, true));
        CHECK(phone.Post("/api/call", asPaired, R"({"name":"dovahhubSetNote","payload":"x"})", "application/json")->status == 204);
        {
            const std::lock_guard lock{ queuedMutex };
            CHECK(queued.size() == 1 && queued[0] == "dovahhubSetNote|Kitchen tablet|x");  // a device's change waits for the game
        }
        // The module relay is told it came from a device, and whether that device may act; the page can't say otherwise.
        CHECK(phone.Post("/api/call", asPaired, R"({"name":"dovahhubModuleCall","payload":"{\"module\":\"m\",\"request\":\"r\",\"origin\":\"local\",\"actions\":true,\"token\":\"t\"}"})",
                         "application/json")->status == 204);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        {
            const std::lock_guard lock{ seenMutex };
            CHECK(!seen.empty() && seen.back().starts_with("dovahhubModuleCall:"));
            const auto relayed = nlohmann::json::parse(seen.back().substr(19));
            CHECK(relayed["origin"] == "remote" && relayed["actions"] == true && relayed["device"] == "Kitchen tablet");
        }
        // DHUB-124: this device's open stream and one from this PC both get updates.
        const httplib::Headers streamAs{ { "X-Test-Device", "1" }, { "Cookie", "dovahhub_pair=" + token } };
        const auto events = "/api/events?t=" + webToken;
        Stream here, revoked;
        here.Open(18713, events, {});
        revoked.Open(18713, events, streamAs);
        CHECK(WaitClients(2));
        Send("before-revoke");
        CHECK(here.WaitFor("before-revoke") && revoked.WaitFor("before-revoke"));
        // API review L1: another device gets neither the device list nor the access code; this PC's browser gets both.
        api->ExecuteJavaScript(1, R"(window.dovahhubSetWebDevices && window.dovahhubSetWebDevices([{"id":"x","name":"Kitchen tablet","address":"192.168.1.20"}]);)");
        api->ExecuteJavaScript(1, R"(window.dovahhubSetSettings({"controllerAvailable":true,"web":{"addresses":["http://192.168.1.2:18713"],"browsers":2,"code":"481516","enabled":true,"network":true},"marker":"settings-sent"});)");
        CHECK(here.WaitFor("settings-sent") && revoked.WaitFor("settings-sent"));
        CHECK(here.Has("dovahhubSetWebDevices") && here.Has("\"code\":\"481516\""));
        CHECK(!revoked.Has("dovahhubSetWebDevices") && !revoked.Has("481516") && revoked.Has("\"code\":\"\"") && revoked.Has("\"browsers\":2"));
        // API review L8: a change to this device's Actions reaches its open page at once; this PC's page isn't told.
        CHECK(DovahHub::Web::SetDeviceActions(id, false));
        CHECK(revoked.WaitFor("canAct=false") && revoked.Has("dovahhubCanActChanged(false)") && !here.Has("canAct=false"));
        std::cout << "PASS another device's stream gets no device list and a blank access code; a change to its Actions reaches it at once" << std::endl;
        // Revoke signs that one device out.
        CHECK(DovahHub::Web::RevokeDevice(id) && !DovahHub::Web::RevokeDevice(id));
        CHECK(phone.Get("/", asPaired)->status == 302);
        // DHUB-124: its open stream ends, and nothing sent after reaches it; this PC's stream carries on.
        CHECK(revoked.WaitEnded() && WaitClients(1));
        Send("after-revoke");
        CHECK(here.WaitFor("after-revoke") && !revoked.Has("after-revoke"));
        CHECK(phone.Get(events, streamAs)->status == 401);  // and it can't open another
        // DHUB-173: a 0.98.8 cookie (signed with the code) isn't taken any more: to the pairing page, and no device made.
        // Revoking changes neither the code nor the key, so one kept after a revoke would otherwise pair again.
        const auto old = DovahHub::Web::Pairing::MakeCookie(key, "481516");
        const auto refused = phone.Get("/", httplib::Headers{ { "X-Test-Device", "1" }, { "Cookie", "dovahhub_pair=" + old } });
        CHECK(refused->status == 302 && !refused->has_header("Set-Cookie"));
        CHECK(nlohmann::json::parse(DovahHub::Web::DevicesJson()).empty());
        // It pairs again with the code, as a device of its own.
        const auto moved = phone.Post("/pair", asPhone, "code=481516&name=Moved", form);
        CHECK(moved && moved->status == 302 && !PairToken(moved).empty());
        CHECK(nlohmann::json::parse(DovahHub::Web::DevicesJson()).size() == 1);
        // DHUB-124: the moved device streams until a new access code signs every device out; then its stream ends
        // and nothing sent after the change reaches it. The server keeps running, and this PC's stream with it.
        const httplib::Headers movedAs{ { "X-Test-Device", "1" }, { "Cookie", "dovahhub_pair=" + PairToken(moved) } };
        Stream rotated;
        rotated.Open(18713, events, movedAs);
        CHECK(WaitClients(2));
        Send("before-rotation");
        CHECK(rotated.WaitFor("before-rotation"));
        // A new access code signs every device out.
        DovahHub::Web::Apply({ true, 18713, true, "999999", key });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        CHECK(nlohmann::json::parse(DovahHub::Web::DevicesJson()).empty());
        CHECK(DovahHub::Web::Running() && rotated.WaitEnded() && WaitClients(1));
        Send("after-rotation");
        CHECK(here.WaitFor("after-rotation") && !rotated.Has("after-rotation"));
        // DHUB-124: the oldest device pushed out by the 17th pairing: its stream ends too.
        const auto pairAs = [&](const char* a_name) {
            const auto res = phone.Post("/pair", asPhone, std::string("code=999999&name=") + a_name, form);
            CHECK(res && res->status == 302);
            return PairToken(res);
        };
        const auto first = pairAs("First");
        Stream evicted;
        evicted.Open(18713, events, httplib::Headers{ { "X-Test-Device", "1" }, { "Cookie", "dovahhub_pair=" + first } });
        CHECK(WaitClients(2));
        Send("before-eviction");
        CHECK(evicted.WaitFor("before-eviction"));
        std::string last;
        for (int i = 0; i < 16; ++i) last = pairAs(("Device" + std::to_string(i)).c_str());
        CHECK(nlohmann::json::parse(DovahHub::Web::DevicesJson()).size() == 16);
        CHECK(evicted.WaitEnded() && WaitClients(1));
        Send("after-eviction");
        CHECK(here.WaitFor("after-eviction") && !evicted.Has("after-eviction"));
        // DHUB-124: a new key: tokens made under the old one stop working, and their streams end.
        const httplib::Headers lastAs{ { "X-Test-Device", "1" }, { "Cookie", "dovahhub_pair=" + last } };
        Stream rekeyed;
        rekeyed.Open(18713, events, lastAs);
        CHECK(WaitClients(2));
        Send("before-key");
        CHECK(rekeyed.WaitFor("before-key"));
        const auto newKey = DovahHub::Web::NewKey();
        DovahHub::Web::Apply({ true, 18713, true, "999999", newKey });
        CHECK(rekeyed.WaitEnded() && WaitClients(1));
        Send("after-key");
        CHECK(here.WaitFor("after-key") && !rekeyed.Has("after-key"));
        CHECK(phone.Get(events, lastAs)->status == 401);
        // DHUB-124: turning web access off ends every stream; nothing more arrives.
        const auto again = pairAs("Again");
        Stream off;
        off.Open(18713, events, httplib::Headers{ { "X-Test-Device", "1" }, { "Cookie", "dovahhub_pair=" + again } });
        CHECK(WaitClients(2));
        Send("before-off");
        CHECK(off.WaitFor("before-off"));
        DovahHub::Web::Apply({ false, 18713, true, "999999", newKey });
        CHECK(!DovahHub::Web::Running());
        CHECK(off.WaitEnded() && here.WaitEnded() && WaitClients(0));
        Send("after-off");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        CHECK(!off.Has("after-off") && !here.Has("after-off"));
    }
    std::cout << "PASS pairing gives each device its own token (never the code), read-only until its Actions are on, revoked alone, signed out by a new code" << std::endl;
    std::cout << "PASS an open stream from another device ends on revoke, a new code, a new key, being pushed out by a new pairing, and web access off; nothing sent after reaches it, it can't reconnect, and this PC's stream carries on" << std::endl;
    const auto code = DovahHub::Web::NewCode();
    CHECK(code.size() == 6 && code.find_first_not_of("0123456789") == std::string::npos);
    std::cout << "PASS access codes are six digits" << std::endl;
    return 0;
}
