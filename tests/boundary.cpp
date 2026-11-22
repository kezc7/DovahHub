// DHUB-191: src/Boundary.h: an exception inside an outside party's callback is caught and logged with where it was, and
// never leaves; a body that finishes runs as before.
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#include "Boundary.h"

namespace
{
    std::string g_where;
    std::string g_what;
    int g_logs = 0;

    void Log(const char* a_where, const char* a_what) noexcept
    {
        ++g_logs;
        g_where = a_where ? a_where : "";
        g_what = a_what ? a_what : "<none>";
    }
}

int main()
{
    using namespace DovahHub::Boundary;

    // No logger yet: a throw is still caught.
    CHECK(!Run("early", []() { throw std::runtime_error("x"); }));

    SetLog(&Log);

    int ran = 0;
    CHECK(Run("fine", [&]() { ++ran; }));
    CHECK(ran == 1);
    CHECK(g_logs == 0);

    CHECK(!Run("co-save save", []() { throw std::runtime_error("bad record"); }));
    CHECK(g_logs == 1);
    CHECK(g_where == "co-save save");
    CHECK(g_what == "bad record");

    CHECK(!Run("input", []() { throw 42; }));
    CHECK(g_logs == 2);
    CHECK(g_where == "input");
    CHECK(g_what == "<none>");

    CHECK(Value("wheel available", false, []() { return true; }) == true);
    CHECK(Value("wheel available", false, []() -> bool { throw std::logic_error("gone"); }) == false);
    CHECK(g_logs == 3);
    CHECK(g_what == "gone");

    static_assert(noexcept(Run("x", []() {})));

    std::puts("PASS boundary: throws inside a callback are caught and logged with their place; normal bodies run as before");
    return 0;
}
