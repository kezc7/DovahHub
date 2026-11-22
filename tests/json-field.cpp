// DHUB-171: src/JsonField.h finds a field's value in the page's small payloads, and never inside a string value.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
// Without #x: MSVC cannot turn the raw string literals these checks hold into text.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d\n", __LINE__); std::exit(1); } } while (0)
#include "JsonField.h"

using DovahHub::JsonField::FindValue;

namespace
{
    std::string_view At(std::string_view a_text, std::string_view a_field)
    {
        const auto at = FindValue(a_text, a_field);
        return at == std::string_view::npos ? std::string_view("<none>") : a_text.substr(at);
    }
}

int main()
{
    CHECK(At(R"({"id":5})", "id") == "5}");
    CHECK(At(R"({ "id" :  "x" })", "id") == "\"x\" }");
    CHECK(At(R"({"a":1,"id":2})", "id") == "2}");
    // A string value that names the field is a value, not the key (the view state sends "route":"magic").
    CHECK(At(R"({"route":"magic","magic":3})", "magic") == "3}");
    // DHUB-171: "id": inside an earlier string value is skipped whole, escapes and all.
    CHECK(At(R"({"note":"say \"id\":1","id":5})", "id") == "5}");
    CHECK(At(R"({"note":"a \\","id":7})", "id") == "7}");   // an escaped backslash ends the string where it should
    CHECK(At(R"({"note":"\"id\": nothing here"})", "id") == "<none>");
    // A key is matched whole, not as part of a longer one.
    CHECK(At(R"({"refId":1})", "id") == "<none>");
    CHECK(At(R"({"idx":1,"id":2})", "id") == "2}");
    // Broken text: no value, never a read past the end.
    CHECK(At(R"({"id)", "id") == "<none>");
    CHECK(At(R"({"note":"unclosed)", "id") == "<none>");
    CHECK(At("", "id") == "<none>");
    CHECK(At(R"("id")", "id") == "<none>");
    std::puts("PASS json field: values found by their key only, never inside a string value; broken text gives none");
    return 0;
}
