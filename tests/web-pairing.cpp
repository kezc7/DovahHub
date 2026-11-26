// DHUB-109: web access lets in only the home network, and a paired browser's cookie never carries the access code.
// Build: xmake build dhub-test-web-pairing (runs it).
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "WebPairing.h"
#include "WebDevices.h"
#include <vector>
#include <set>
#include <string>

using namespace DovahHub::Web::Pairing;

int main()
{
    // Each private range, at its edges, IPv4 and IPv6.
    for (const char* inside : { "127.0.0.1", "127.255.255.254", "10.0.0.1", "10.255.255.255", "172.16.0.1", "172.31.255.254", "192.168.0.1",
                                "192.168.255.255", "169.254.0.1", "169.254.255.254", "::1", "fe80::1", "fe80::1%12", "febf::1", "fc00::1", "fd12:3456::1",
                                "::ffff:192.168.1.20", "::ffff:10.0.0.5", "::ffff:127.0.0.1" }) {
        if (!PrivateAddress(inside)) std::cerr << "not private: " << inside << std::endl;
        CHECK(PrivateAddress(inside));
    }
    std::cout << "PASS each private range is allowed: loopback, 10/8, 172.16/12, 192.168/16, link-local, IPv6's own and IPv4 inside IPv6" << std::endl;

    // Just outside each range, public addresses, and anything that isn't an address.
    for (const char* outside : { "8.8.8.8", "1.1.1.1", "172.15.255.255", "172.32.0.1", "192.167.255.255", "192.169.0.1", "169.253.255.255", "169.255.0.1",
                                 "11.0.0.1", "9.255.255.255", "128.0.0.1", "100.64.0.1", "0.0.0.0", "255.255.255.255", "2001:4860:4860::8888", "fec0::1",
                                 "fe00::1", "::", "::2", "::ffff:8.8.8.8", "", "localhost", "192.168.1", "192.168.1.300", "192.168.1.1 ", "evil.example",
                                 "10.0.0.1.evil", "::ffff:10.0.0.1x" }) {
        if (PrivateAddress(outside)) std::cerr << "private: " << outside << std::endl;
        CHECK(!PrivateAddress(outside));
    }
    std::cout << "PASS an outside address is refused: public IPv4 and IPv6, the edges of each range, and anything that isn't an address" << std::endl;

    // The cookie: never the code, signed with the key, tied to the code, and each pairing different.
    const auto key = RandomHex(32), other = RandomHex(32);
    CHECK(ValidKey(key) && ValidKey(other) && key != other && !ValidKey("") && !ValidKey(key.substr(1)) && !ValidKey(std::string(64, 'G')));
    const std::string code = "481516";
    std::set<std::string> seen;
    for (int i = 0; i < 50; ++i) {
        const auto cookie = MakeCookie(key, code);
        CHECK(cookie.size() == 97 && cookie.find(code) == std::string::npos && seen.insert(cookie).second);
        CHECK(CookieValid(cookie, key, code));
        CHECK(!CookieValid(cookie, other, code));      // another install's key
        CHECK(!CookieValid(cookie, key, "481517"));    // a new access code un-pairs it
        std::string tampered = cookie;
        tampered[40] = tampered[40] == '0' ? '1' : '0';
        CHECK(!CookieValid(tampered, key, code));
        tampered = cookie;
        tampered[3] = tampered[3] == '0' ? '1' : '0';   // another nonce with this signature
        CHECK(!CookieValid(tampered, key, code));
    }
    CHECK(MakeCookie("", code).empty() && MakeCookie(key, "").empty() && !CookieValid(MakeCookie(key, code), key, ""));
    std::cout << "PASS the cookie never contains the code, is different each pairing, and only this key and this code accept it" << std::endl;

    // 0.98.7 and older set dovahhub_code=<the code>: that cookie, or the code anywhere, no longer pairs.
    CHECK(!CookieValid(code, key, code));
    CHECK(CookieValue("dovahhub_code=481516", kCookie).empty());
    CHECK(CookieValue("theme=dark; dovahhub_code=481516", kCookie).empty());
    CHECK(!CookieValid(CookieValue("dovahhub_pair=481516", kCookie), key, code));
    CHECK(!CookieValid(CookieValue("x_dovahhub_pair=" + MakeCookie(key, code), kCookie), key, code));
    const auto good = MakeCookie(key, code);
    CHECK(CookieValue("theme=dark; dovahhub_pair=" + good + "; other=1", kCookie) == good && CookieValue("dovahhub_pair=" + good, kCookie) == good);
    CHECK(CookieValid(CookieValue("dovahhub_code=481516; dovahhub_pair=" + good, kCookie), key, code));
    std::cout << "PASS an old code cookie no longer works, and only the dovahhub_pair cookie is read" << std::endl;

    // DHUB-101: devices. Each pairing a token of its own; only its HMAC kept; found again by its token; revoked alone.
    namespace D = DovahHub::Web::Devices;
    std::vector<D::Device> devices;
    const auto kitchen = D::Pair(devices, key, "  Kitchen <tablet>  ", "192.168.1.40", 1000);
    const auto phone = D::Pair(devices, key, "", "192.168.1.23", 1001);
    CHECK(D::ValidToken(kitchen.token) && kitchen.token != phone.token && devices.size() == 2);
    CHECK(devices[0].name == "Kitchen tablet" && devices[1].name == "192.168.1.23" && !devices[0].actions);
    CHECK(D::Find(devices, key, kitchen.token) == &devices[0] && D::Find(devices, key, phone.token) == &devices[1]);
    CHECK(!D::Find(devices, other, kitchen.token) && !D::Find(devices, key, "") && !D::Find(devices, key, code) && !D::Find(devices, key, std::string(64, 'a')));
    const auto saved = D::Encode(devices);
    CHECK(saved.find(kitchen.token) == std::string::npos && saved.find(devices[0].tokenHash) != std::string::npos);  // never the token
    auto loaded = D::Decode(saved);
    CHECK(loaded.size() == 2 && D::Find(loaded, key, kitchen.token) && loaded[0].name == "Kitchen tablet");
    CHECK(D::Decode("{").empty() && D::Decode(R"([{"id":"x","hash":"00"}])").empty());
    // "Last seen": saved on a new address, or at most every ten minutes.
    CHECK(!D::Seen(loaded[0], "192.168.1.40", 1100) && D::Seen(loaded[0], "192.168.1.41", 1101) && !D::Seen(loaded[0], "192.168.1.41", 1200) && D::Seen(loaded[0], "192.168.1.41", 1701 + 600));
    CHECK(D::SetActions(loaded, loaded[1].id, true) && loaded[1].actions && !D::SetActions(loaded, "nobody", true));
    CHECK(D::Revoke(loaded, loaded[0].id) && loaded.size() == 1 && !D::Find(loaded, key, kitchen.token) && D::Find(loaded, key, phone.token));
    // At most 16: the one seen longest ago makes way.
    std::vector<D::Device> many;
    for (int i = 0; i < 17; ++i) D::Pair(many, key, "D" + std::to_string(i), "192.168.1.2", 2000 + i);
    CHECK(many.size() == D::kMaxDevices && many.front().name == "D1");
    CHECK(!D::View(many)[0].contains("hash"));
    std::cout << "PASS devices: a token each, only its HMAC kept, found again, last seen saved sparingly, revoked alone, sixteen at most" << std::endl;
    // API review L2: wrong codes, per address and overall; the address map stays small.
    {
        namespace P = DovahHub::Web::Pairing;
        using namespace std::chrono_literals;
        P::Failures f;
        auto t = P::Failures::Clock::time_point{} + 1h;
        for (int i = 0; i < P::Failures::kPerAddress; ++i) CHECK(!f.Blocked("10.0.0.1", t) && !f.Fail("10.0.0.1", t));
        CHECK(f.Blocked("10.0.0.1", t) && !f.Blocked("10.0.0.2", t));         // that address waits a minute; others don't
        CHECK(!f.Blocked("10.0.0.1", t + 61s));
        // Many addresses: 30 wrong codes in ten minutes pause pairing for everyone, logged once.
        int pausedAt = -1;
        for (int i = 0; i < 40; ++i) {
            const auto who = "10.0.1." + std::to_string(i);
            if (f.Blocked(who, t + 1s)) break;
            if (f.Fail(who, t + 1s)) pausedAt = i;
        }
        CHECK(pausedAt == static_cast<int>(P::Failures::kOverall - P::Failures::kPerAddress - 1));
        CHECK(f.Paused(t + 1s) && f.Blocked("192.168.1.50", t + 2s));
        CHECK(f.PausedUntil(t + 2s) == t + P::Failures::kWindow);             // until the oldest of the 30 is ten minutes old
        CHECK(!f.Paused(t + P::Failures::kWindow + 2s) && !f.Blocked("192.168.1.50", t + P::Failures::kWindow + 2s));
        f.Succeed("10.0.0.1");
        // The map never grows past its cap; addresses whose wait is over go first.
        P::Failures many;
        auto when = P::Failures::Clock::time_point{} + 2h;
        for (int i = 0; i < 1000; ++i) { many.Fail("10.1." + std::to_string(i / 250) + "." + std::to_string(i % 250), when); when += 2min; }
        CHECK(many.Addresses() <= P::Failures::kMaxAddresses);
        std::cout << "PASS pairing failures: eight per address then a minute's wait, thirty overall in ten minutes pause pairing (logged once), the address map capped" << std::endl;
    }
    // API review L1: what another device may be sent of a page script.
    {
        namespace P = DovahHub::Web::Pairing;
        CHECK(!P::ForOtherDevices("window.dovahhubSetWebDevices && window.dovahhubSetWebDevices([]);").send);
        const auto plain = P::ForOtherDevices("window.dovahhubSetPeople({\"code\":\"123456\"});");
        CHECK(plain.send && !plain.changed);  // only the settings' web code is blanked
        const auto settings = P::ForOtherDevices(R"(window.dovahhubSetSettings({"a":1,"web":{"addresses":["x"],"browsers":1,"code":"654321","enabled":true}});)");
        CHECK(settings.send && settings.changed && *settings.changed == R"(window.dovahhubSetSettings({"a":1,"web":{"addresses":["x"],"browsers":1,"code":"","enabled":true}});)");
        const auto blank = P::ForOtherDevices(R"(window.dovahhubSetSettings({"web":{"code":"","enabled":true}});)");
        CHECK(blank.send && !blank.changed);
        CHECK(!P::ForOtherDevices(R"(window.dovahhubSetSettings({"web":{"code":"65432)").send);  // cut short: not sent
        std::cout << "PASS another device gets no device list and the settings without the access code" << std::endl;
    }
    return 0;
}
