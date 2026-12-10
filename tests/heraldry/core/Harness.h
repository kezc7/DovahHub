#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// A minimal test harness: no dependencies, so dovahheraldry-tests builds wherever the DLL does.
namespace dovah::tests
{
    struct Test
    {
        const char*           name;
        std::function<void()> body;
    };

    inline std::vector<Test>& Registry()
    {
        static std::vector<Test> tests;
        return tests;
    }

    inline int& Failures()
    {
        static int failures = 0;
        return failures;
    }

    void Check(bool a_ok, const char* a_what, const char* a_file, int a_line);

#ifdef DOVAH_GOLDEN_DIR
    // DHR-94: the golden folder: the one built in when the build was configured, or, when that isn't there (a release
    // build's test binary, configured on the neutral drive and run by hand), tests/core/golden in the folder it runs in
    inline std::string GoldenDir()
    {
        std::error_code ec;
        if (std::filesystem::is_directory(DOVAH_GOLDEN_DIR, ec)) return DOVAH_GOLDEN_DIR;
        return "tests/core/golden";
    }
#endif

    struct Register
    {
        Register(const char* a_name, std::function<void()> a_body) { Registry().push_back({ a_name, std::move(a_body) }); }
    };
}

#define DS_CONCAT_INNER(a, b) a##b
#define DS_CONCAT(a, b) DS_CONCAT_INNER(a, b)

// TEST("name") { ... }
#define TEST(name)                                                                               \
    static void                    DS_CONCAT(ds_test_, __LINE__)();                            \
    static ::dovah::tests::Register  DS_CONCAT(ds_reg_, __LINE__)(name, DS_CONCAT(ds_test_, __LINE__)); \
    static void                    DS_CONCAT(ds_test_, __LINE__)()

// No #expr: MSVC's conforming preprocessor (the release configuration) can't stringize a raw string or escaped
// quotes, which the JSON tests are full of. The file and line point at the check.
#define CHECK(expr) ::dovah::tests::Check((expr), "check failed", __FILE__, __LINE__)
