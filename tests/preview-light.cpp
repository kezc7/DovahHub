// DHUB-19: the people preview's light (src/PreviewLight.h). Neutral daylight keeps each light's strength and drops its
// tint; the brightness setting is clamped; the INI words are read strictly. Never Skyrim proof.
#include <cstdlib>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "PreviewLight.h"

using namespace DovahHub::PreviewLight;

namespace
{
    bool Near(float a_left, float a_right) { return std::abs(a_left - a_right) < 0.0005f; }
}

int main()
{
    // A cool fill light (blue-heavy, as the inventory scheme's): white at the same luminance, so no tint is left.
    const Rgb cool{ 0.43f, 0.50f, 0.61f };
    const auto day = Daylight(cool, 1.0f);
    CHECK(Near(day.r, day.g) && Near(day.g, day.b) && Near(Luminance(day), Luminance(cool)) && Tint(day) == 0.0f && Tint(cool) > 0.3f);
    // A warm key light: the same.
    const Rgb warm{ 1.08f, 1.01f, 0.91f };
    CHECK(Near(Luminance(Daylight(warm, 1.0f)), Luminance(warm)) && Tint(Daylight(warm, 1.0f)) == 0.0f);
    // Fair hair (yellow) under the cool light against daylight of the same strength: brighter, and as yellow as it is.
    const Rgb hair{ 0.60f, 0.45f, 0.25f };
    const auto under = [&](const Rgb& a_light) { return Rgb{ hair.r * a_light.r, hair.g * a_light.g, hair.b * a_light.b }; };
    CHECK(Luminance(under(day)) > Luminance(under(cool)));
    CHECK(Near(under(day).r / under(day).b, hair.r / hair.b));
    std::cout << "PASS daylight keeps each light's strength and drops its tint; fair hair reads brighter and keeps its colour" << std::endl;

    // Brightness: a multiplier, clamped to 0.5..2; nonsense is the default.
    CHECK(Near(Daylight(cool, 1.5f).r, Luminance(cool) * 1.5f) && Near(Daylight(cool, 9.0f).r, Luminance(cool) * kMaxBrightness) &&
          Near(Daylight(cool, 0.1f).r, Luminance(cool) * kMinBrightness));
    CHECK(ClampBrightness(std::nanf("")) == kDefaultBrightness && ClampBrightness(-3.0f) == kMinBrightness);
    // No light stays dark; bad channels count as none.
    CHECK(Luminance(Daylight({ 0, 0, 0 }, 2.0f)) == 0.0f && Luminance({ std::nanf(""), -1.0f, 0.0f }) == 0.0f);
    std::cout << "PASS brightness is clamped to 0.5..2; no light stays dark" << std::endl;

    // DovahHub.ini [Preview] PersonLight: "daylight" or "game", nothing else.
    CHECK(ParseMode("daylight") == Mode::Daylight && ParseMode("game") == Mode::Game);
    CHECK(!ParseMode("Daylight") && !ParseMode("") && !ParseMode("bright"));
    CHECK(std::string(ModeName(Mode::Daylight)) == "daylight" && std::string(ModeName(Mode::Game)) == "game");
    CHECK(Describe({ 0.825f, 0.8f, 0.95f }) == "0.83,0.80,0.95" || Describe({ 0.825f, 0.8f, 0.95f }) == "0.82,0.80,0.95");
    std::cout << "PASS PersonLight reads daylight or game only" << std::endl;
    return 0;
}
