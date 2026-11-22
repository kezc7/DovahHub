// DHUB-191: src/PageBridge.h builds page calls that are always valid script: bad names give nothing, numbers that
// aren't finite are null, invalid UTF-8 is replaced instead of throwing, and line separators are escaped.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#include "PageBridge.h"

using namespace DovahHub::PageBridge;
using Json = nlohmann::json;

int main()
{
    // Names
    CHECK(IsCallableName("dovahhubNowUpdate"));
    CHECK(IsCallableName("DovahHubChoices.refresh"));
    CHECK(IsCallableName("$a._b2"));
    CHECK(!IsCallableName(""));
    CHECK(!IsCallableName("2a"));
    CHECK(!IsCallableName("a..b"));
    CHECK(!IsCallableName(".a"));
    CHECK(!IsCallableName("a."));
    CHECK(!IsCallableName("a.2b"));
    CHECK(!IsCallableName("alert(1);x"));
    CHECK(!IsCallableName("a b"));
    CHECK(!IsCallableName(std::string(129, 'a')));

    // Calls
    CHECK(Call("f", {}) == "window.f && window.f();");
    CHECK(Call("f", { 1, "x" }) == "window.f && window.f(1,\"x\");");
    CHECK(Call("a.b", { true }) == "window.a && window.a.b && window.a.b(true);");
    CHECK(Call("a.b.c", {}) == "window.a && window.a.b && window.a.b.c && window.a.b.c();");
    CHECK(Call("bad name", { 1 }).empty());

    // Numbers that aren't finite are null, never nan or inf.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    CHECK(Call("f", { nan, inf, -inf }) == "window.f && window.f(null,null,null);");
    CHECK(Literal(Json{ { "x", nan } }) == "{\"x\":null}");
    CHECK(Literal(2.5) == "2.5");

    // Bad UTF-8 is replaced, not thrown.
    const std::string bad = std::string("Bj") + static_cast<char>(0xF6) + "rn";  // an older Windows encoding
    bool threw = false;
    std::string text;
    try {
        text = Literal(bad);
    } catch (...) {
        threw = true;
    }
    CHECK(!threw);
    CHECK(text == "\"Bj\xEF\xBF\xBDrn\"");

    // Line and paragraph separators are escaped; other text is untouched.
    CHECK(Literal("a\xE2\x80\xA8" "b\xE2\x80\xA9" "c") == "\"a\\u2028b\\u2029c\"");
    CHECK(Literal("\xE2\x80\x94") == "\"\xE2\x80\x94\"");  // an em dash stays
    CHECK(Literal("</script>") == "\"</script>\"");

    std::puts("PASS page-bridge: names checked, every call guarded, nan and bad text safe, separators escaped");
    return 0;
}
