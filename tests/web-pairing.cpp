// DHUB-109: web access lets in only the home network, and a paired browser's cookie never carries the access code.
// Build: xmake build dhub-test-web-pairing (runs it).
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "WebPairing.h"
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
    return 0;
}
