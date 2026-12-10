#include "Harness.h"

#include <clocale>
#include <cmath>
#include <limits>

#include "core/GameDate.h"
#include "core/Json.h"
#include "core/Localization.h"
#include "core/texture/Text.h"

using namespace keepsakes;

// DKS-52: the shared pieces at their edges

TEST("json: numbers read and write with a point whatever the locale, and non-finite numbers write null")
{
    const char* before = std::setlocale(LC_NUMERIC, nullptr);
    const std::string saved = before ? before : "C";
    std::setlocale(LC_NUMERIC, "de-DE");  // a decimal comma, where Windows has it
    const auto parsed = json::Parse(R"({"x":62.5,"y":-0.25,"z":1e3})");
    CHECK(parsed && (*parsed)["x"].AsNumber() == 62.5 && (*parsed)["y"].AsNumber() == -0.25 && (*parsed)["z"].AsNumber() == 1000);
    auto v = json::Value::Obj();
    v.Set("half", json::Value::Num(62.5));
    v.Set("whole", json::Value::Num(42));
    CHECK(v.Dump().find("62.5") != std::string::npos && v.Dump().find("42") != std::string::npos);
    std::setlocale(LC_NUMERIC, saved.c_str());
    auto odd = json::Value::Arr();
    odd.Push(json::Value::Num(std::numeric_limits<double>::quiet_NaN()));
    odd.Push(json::Value::Num(std::numeric_limits<double>::infinity()));
    odd.Push(json::Value::Num(0.1));
    CHECK(odd.Dump() == "[null,null,0.10000000000000001]");
    CHECK(json::Parse(odd.Dump()).has_value());
    CHECK(!json::Parse("[1.5.5]").has_value());
}

TEST("localization: an unknown language is English without the key's context; arguments are never filled again")
{
    CHECK(Translate("Wanted#woman", "xx") == "Wanted");
    CHECK(Translate("Wanted#woman", "en") == "Wanted");
    CHECK(Format("{0}: \"{1}\"", "en", { "Ask about {1}", "Lydia" }) == "Ask about {1}: \"Lydia\"");
    CHECK(Format("{0} and {0}, not {2}", "en", { "x", "y" }) == "x and x, not {2}");
    CHECK(Format("{0", "en", { "x" }) == "{0");
}

TEST("game date: a broken day count is today, a long way off is quick, and the month is always one of twelve")
{
    const gamedate::Date now{ 201, 7, 17 };
    const auto           same = gamedate::At(std::numeric_limits<double>::quiet_NaN(), now, 10);
    CHECK(same.year == 201 && same.month == 7 && same.day == 17);
    const auto far = gamedate::At(1e300, now, 10);
    CHECK(far.year == 201 && far.month == 7 && far.day == 17);
    const auto later = gamedate::At(10 + 365 * 3 + 1, now, 10);
    CHECK(later.year == 204 && later.month == 7 && later.day == 18);
    const auto back = gamedate::At(10 - 365 * 2, now, 10);
    CHECK(back.year == 199 && back.month == 7 && back.day == 17);
    const auto wrapped = gamedate::At(10, gamedate::Date{ 201, 19, 40 }, 10);
    CHECK(wrapped.month == 7 && wrapped.day == 31);
}

TEST("pictures: one larger than 8192 on a side is refused from its header")
{
    texture::Image big(8193, 1);
    for (auto& b : big.rgba) b = 255;
    const auto png = texture::EncodePng(big);
    CHECK(!png.empty());
    CHECK(!texture::DecodePicture(png).has_value());
    texture::Image small(4, 4);
    CHECK(texture::DecodePicture(texture::EncodePng(small)).has_value());
}
