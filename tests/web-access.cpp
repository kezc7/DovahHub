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
}

int main(int argc, char** argv)
{
    const bool serve = argc > 1 && std::string(argv[1]) == "serve";
    api = DovahHub::Web::Wrap(&fake);
    api->RegisterListener(1, "dovahhubGetHomes", [](const char* p) { Remember("dovahhubGetHomes", p); });
    api->RegisterListener(1, "dovahhubSetNote", [](const char* p) { Remember("dovahhubSetNote", p); });
    api->RegisterListener(1, "dovahhubClose", [](const char* p) { Remember("dovahhubClose", p); });
    api->RegisterListener(1, "dovahhubSetWebAccess", [](const char* p) { Remember("dovahhubSetWebAccess", p); });
    DovahHub::Web::Configure({ [] { return std::filesystem::path("web"); }, [] { ++refreshes; std::thread([] { SendSample(); }).detach(); } });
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
    std::cout << "PASS page served with the bridge, a token and only the calls a browser may make" << std::endl;

    // Other names for this PC are refused; so are paths outside the page folder.
    httplib::Headers evil{ { "Host", "evil.example:18710" } };
    CHECK(local.Get("/", evil)->status == 403);
    CHECK(local.Get("/../src/WebAccess.cpp")->status == 404);
    CHECK(local.Get("/%2e%2e/src/WebAccess.cpp")->status == 404);
    CHECK(local.Get("/controller.js")->status == 200);
    std::cout << "PASS other host names and paths outside the page folder are refused" << std::endl;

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

    // DHUB-109: pairing hands out a signed random value, never the code, and clears the old code cookie.
    {
        const auto key = DovahHub::Web::NewKey();
        CHECK(DovahHub::Web::ValidKey(key));
        DovahHub::Web::Apply({ true, 18713, true, "481516", key });
        CHECK(DovahHub::Web::Running());
        httplib::Client pair("127.0.0.1", 18713);
        const auto form = "application/x-www-form-urlencoded";
        const auto wrong = pair.Post("/pair", "code=000000", form);
        CHECK(wrong && wrong->status == 200 && !wrong->has_header("Set-Cookie"));
        const auto right = pair.Post("/pair", "code=481516", form);
        CHECK(right && right->status == 302);
        std::string paired, cleared;
        for (auto [at, end] = right->headers.equal_range("Set-Cookie"); at != end; ++at) {
            CHECK(at->second.find("481516") == std::string::npos);
            if (at->second.starts_with("dovahhub_pair=")) paired = at->second;
            if (at->second.starts_with("dovahhub_code=")) cleared = at->second;
        }
        CHECK(!paired.empty() && paired.find("HttpOnly") != std::string::npos && paired.find("SameSite=Strict") != std::string::npos);
        const auto value = paired.substr(14, paired.find(';') - 14);
        CHECK(DovahHub::Web::Pairing::CookieValid(value, key, "481516") && !DovahHub::Web::Pairing::CookieValid(value, key, "481517"));
        CHECK(cleared.starts_with("dovahhub_code=;") && cleared.find("Max-Age=0") != std::string::npos);
        DovahHub::Web::Apply({ false, 18713, true, "481516", key });
        CHECK(!DovahHub::Web::Running());
    }
    std::cout << "PASS pairing sets a signed cookie that never holds the code, and clears the old code cookie" << std::endl;
    const auto code = DovahHub::Web::NewCode();
    CHECK(code.size() == 6 && code.find_first_not_of("0123456789") == std::string::npos);
    std::cout << "PASS access codes are six digits" << std::endl;
    return 0;
}
