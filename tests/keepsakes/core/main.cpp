#include <cstdio>

#include "Harness.h"

namespace dovah::tests
{
    void Check(bool a_ok, const char* a_what, const char* a_file, int a_line)
    {
        if (!a_ok) {
            ++Failures();
            std::printf("  FAIL %s:%d: %s\n", a_file, a_line, a_what);
        }
    }
}

int main()
{
    using namespace dovah::tests;
    for (const auto& test : Registry()) {
        const int before = Failures();
        test.body();
        std::printf("%s %s\n", Failures() == before ? "ok  " : "FAIL", test.name);
    }
    std::printf("%zu tests, %d failed checks\n", Registry().size(), Failures());
    return Failures() == 0 ? 0 : 1;
}
