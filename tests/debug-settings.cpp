// DHUB-76: DovahHub.ini's [Debug] section (src/DebugSettings.h). LockTracer and bSelfTest are read wherever they sit,
// including a LockTracer under an older heading, and saving writes both back under [Debug], so a save never drops one.
// Built with DovahHub and run after every build (xmake target dhub-debug-settings-tests).
#include "DebugSettings.h"

#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

using namespace DovahHub::DebugSettings;

static Values Parse(const std::string& a_text)
{
    std::istringstream in(a_text);
    return ReadFile(in);
}

int main()
{
    // Off by default, and with no file.
    CHECK(Parse("") == Values{});

    // The values a player or the player might type.
    for (const char* on : { "LockTracer=1", "LockTracer=true", "locktracer = TRUE", "  LockTracer=1  " }) CHECK(Parse(on).lockTracer);
    for (const char* off : { "LockTracer=0", "LockTracer=false", "LockTracer=yes", "LockTracer=", "; LockTracer=1", "# LockTracer=1" }) CHECK(!Parse(off).lockTracer);
    CHECK(Parse("bSelfTest=1").selfTest && !Parse("bSelfTest=1").lockTracer);

    // Before 0.98.1 a LockTracer could sit under any heading: it's still read once from there.
    const auto old = Parse("[Controls]\nControllerEnabled=true\n[Preview]\nLockTracer=true\nGameRenderer=true\n[Session]\nLastTab=people\n");
    CHECK(old.lockTracer && !old.selfTest);

    // Saving writes both under [Debug]; reading the saved text gives the same values (all four combinations).
    for (int bits = 0; bits < 4; ++bits) {
        const Values values{ (bits & 1) != 0, (bits & 2) != 0 };
        const auto section = Section(values);
        CHECK(section.rfind("[Debug]\n", 0) == 0);
        CHECK(section.find(std::string("bSelfTest=") + (values.selfTest ? "1" : "0") + "\n") != std::string::npos);
        CHECK(section.find(std::string("LockTracer=") + (values.lockTracer ? "1" : "0") + "\n") != std::string::npos);
        CHECK(Parse("[Controls]\nControllerEnabled=true\n" + section + "[Session]\nLastTab=people\n") == values);
    }

    // The old place, saved once, moves under [Debug] and keeps its value.
    const auto moved = Section(old);
    CHECK(Parse(moved) == old && moved.find("LockTracer=1") != std::string::npos);

    // ReadKey, as LoadSettings uses it: only our keys; a bad value says so and keeps the default.
    Values values;
    CHECK(ReadKey("ControllerEnabled", "true", values) == Read::NotOurs);
    CHECK(ReadKey("LockTracer", "maybe", values) == Read::BadValue && !values.lockTracer);
    CHECK(ReadKey("bSelfTest", "1", values) == Read::Ok && values.selfTest);
    CHECK(ReadKey("BSELFTEST", "0", values) == Read::Ok && !values.selfTest);

    std::cout << "PASS DovahHub.ini [Debug]: LockTracer and bSelfTest read wherever they sit, written back under [Debug], the round trip keeps both" << std::endl;
    return 0;
}
