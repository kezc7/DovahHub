// DHUB-191: src/SafeNumber.h: number text is never nan or inf, rounding keeps finite values and replaces broken ones, and
// a double reaches an integer only inside its range.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#include "SafeNumber.h"

using namespace DovahHub::SafeNumber;

int main()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    // Text: as std::to_chars general with 6 digits for finite values (what the pages read before), "0" otherwise.
    CHECK(Text(12.5) == "12.5");
    CHECK(Text(static_cast<float>(0.1f)) == "0.1");
    CHECK(Text(3.0) == "3");
    CHECK(Text(-2.25) == "-2.25");
    CHECK(Text(1234567.0) == "1.23457e+06");
    CHECK(Text(nan) == "0");
    CHECK(Text(inf) == "0");
    CHECK(Text(-inf) == "0");
    CHECK(Text(static_cast<float>(nan)) == "0");

    // Rounded
    CHECK(Rounded(1.23456, 2) == 1.23);
    CHECK(Rounded(-0.5, 0) == -1.0);
    CHECK(Rounded(nan, 2) == 0.0);
    CHECK(Rounded(inf, 2, 1.0) == 1.0);
    CHECK(Rounded(1e300, 3) == 1e300);  // scaling overflows: the value as it is

    // ToInt
    CHECK(ToInt<std::int32_t>(41.9) == 41);
    CHECK(ToInt<std::int32_t>(-41.9) == -41);
    CHECK(ToInt<std::int32_t>(nan, -1) == -1);
    CHECK(ToInt<std::int32_t>(1e300) == (std::numeric_limits<std::int32_t>::max)());
    CHECK(ToInt<std::int32_t>(-1e300) == (std::numeric_limits<std::int32_t>::min)());
    CHECK(ToInt<std::int32_t>(inf) == (std::numeric_limits<std::int32_t>::max)());
    CHECK(ToInt<std::uint32_t>(-5.0) == 0u);
    CHECK(ToInt<std::uint32_t>(4294967296.0) == 4294967295u);
    CHECK(ToInt<std::size_t>(7.0) == 7u);
    CHECK(ToInt<std::int64_t>(9.3e18) == (std::numeric_limits<std::int64_t>::max)());

    std::puts("PASS safe-number: no nan or inf in text, rounding safe, integers clamped to their range");
    return 0;
}
