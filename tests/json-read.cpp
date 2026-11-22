// DHUB-148: src/JsonRead.h reads fields without throwing: the wrong type, null, a missing key or a value that isn't an
// object give the default; numbers out of the type's range or not finite give the default too.
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#include "JsonRead.h"

using DovahHub::JsonRead::Value;
using Json = nlohmann::json;

int main()
{
    const auto j = Json::parse(R"({"s":"text","b":true,"i":-7,"u":4000000000,"f":2.75,"n":null,"a":[1],"o":{"k":1},"big":1e300})");

    // Strings
    CHECK(Value(j, "s", std::string("d")) == "text");
    CHECK(Value(j, "b", std::string("d")) == "d");   // a boolean isn't a string
    CHECK(Value(j, "n", std::string("d")) == "d");   // null
    CHECK(Value(j, "missing", "d") == "d");
    CHECK(Value(Json::array({ 1, 2 }), "s", std::string("d")) == "d");  // not an object
    CHECK(Value(Json(), "s", std::string("d")) == "d");                 // null document

    // Booleans
    CHECK(Value(j, "b", false) == true);
    CHECK(Value(j, "s", true) == true);   // "text" isn't a boolean
    CHECK(Value(j, "i", false) == false); // a number isn't a boolean
    CHECK(Value(j, "n", true) == true);

    // Integers
    CHECK(Value(j, "i", 0) == -7);
    CHECK(Value(j, "i", 5u) == 5u);                      // negative into unsigned: the default
    CHECK(Value(j, "u", 0u) == 4000000000u);
    CHECK(Value(j, "u", 1) == 1);                        // beyond int: the default
    CHECK(Value(j, "u", std::int64_t{ 0 }) == 4000000000LL);
    CHECK(Value(j, "f", 0) == 2);                        // fractional: truncated
    CHECK(Value(j, "big", 9) == 9);                      // out of range: the default
    CHECK(Value(j, "s", 3) == 3);                        // a string isn't a number
    CHECK(Value(j, "n", 3) == 3);
    CHECK(Value(j, "b", 3) == 1);                        // a boolean as a number, as the library converts it

    // Floating point
    CHECK(Value(j, "f", 0.0) == 2.75);
    CHECK(Value(j, "i", 0.0) == -7.0);
    CHECK(Value(j, "s", 1.5) == 1.5);
    CHECK(Value(j, "big", 0.5f) == 0.5f);                // a double that doesn't fit a float: the default
    CHECK(Value(j, "big", 0.0) == 1e300);

    // A json default: the field whatever its type (as the library's own value() does), the default when it's missing.
    CHECK(Value(j, "o", Json()).is_object());
    CHECK(Value(j, "a", Json::object()).is_array());
    CHECK(Value(j, "missing", Json::array()).is_array());
    CHECK(Value(Json::array(), "o", Json::object()).is_object());

    // Arrays and objects
    CHECK(DovahHub::JsonRead::Array(j, "a") && DovahHub::JsonRead::Array(j, "a")->size() == 1);
    CHECK(!DovahHub::JsonRead::Array(j, "o"));
    CHECK(DovahHub::JsonRead::Object(j, "o") && !DovahHub::JsonRead::Object(j, "a"));
    CHECK(!DovahHub::JsonRead::Field(Json::array(), "a"));

    // The library's own value() throws in these cases, which is why the reader exists.
    bool threw = false;
    try {
        (void)j.value("s", 0);
    } catch (const Json::type_error&) {
        threw = true;
    }
    CHECK(threw);

    std::puts("PASS json read: wrong types, null, missing keys and non-objects give the default; numbers are range-checked");
    return 0;
}
