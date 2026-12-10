// DovahDamage's core tests (its tests/core_tests.cpp at 161c5a4), inside DovahHub since DHUB-213. Every check is
// DDMG_CHECK, which runs in a release build too (DovahHub's rule: no plain assert, which NDEBUG compiles out).
#include <cstdio>
#include <cstdlib>

[[noreturn]] static void DamageCheckFailed(const char* a_expression, int a_line)
{
    std::printf("FAIL damage core: %s (tests/damage-core.cpp:%d)\n", a_expression, a_line);
    std::exit(EXIT_FAILURE);
}
#define DDMG_CHECK(...) ((__VA_ARGS__) ? (void)0 : DamageCheckFailed(#__VA_ARGS__, __LINE__))

#include "core/Aggregator.h"
#include "core/Animation.h"
#include "core/Config.h"
#include "core/Formatting.h"
#include "core/History.h"
#include "core/HitMarker.h"
#include "core/HubSettings.h"
#include "core/IniFile.h"
#include "core/Location.h"
#include "core/Place.h"
#include "core/Placement.h"
#include "core/SelfTest.h"
#include "core/Overlay.h"
#include "core/TripleBuffer.h"
#include "core/Crowd.h"
#include "core/Elements.h"
#include "core/ExceptionGuard.h"
#include "core/Healing.h"
#include "core/LastHit.h"
#include "core/NextFrameFallback.h"
#include "core/Stats.h"
#include "core/StreamDetector.h"
#include "core/TaskGate.h"
// only the shared header's queue, which needs no game
#define DOVAH_GAME_THREAD_QUEUE_ONLY
#include "api/DovahGameThread.h"

#include "DefaultIni.h"
#include "third_party/nlohmann/json.hpp"
#include "core/TickAccumulator.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <format>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
#include <set>

using namespace dovah::core;

namespace
{
    PresentationEvent Event(std::uint32_t target, float amount, DamageType type = DamageType::Physical)
    {
        PresentationEvent event;
        event.targetHandle = target;
        event.amount = amount;
        event.type = type;
        event.timestamp = Clock::now();
        return event;
    }
}

int main(int argc, char** argv)
{
    // --dump-options <dir>: the settings page's options in English, French and Japanese, for the page's
    // browser check
    if (argc == 3 && std::string_view(argv[1]) == "--dump-options") {
        for (const auto language : { Language::English, Language::French, Language::Japanese }) {
            Config config;
            config.language = language;
            std::ofstream(std::filesystem::path(argv[2]) / ("options-" + std::string(LanguageCode(language)) + ".json"), std::ios::binary)
                << OptionsSchema(config);
        }
        return 0;
    }
    {
        Aggregator aggregator(4);
        auto first = Event(1, 12.0F);
        auto second = Event(1, 18.0F);
        second.timestamp = first.timestamp + std::chrono::milliseconds(100);
        DDMG_CHECK(aggregator.Enqueue(first));
        DDMG_CHECK(aggregator.Enqueue(second));
        AggregationResult output[2]{};
        DDMG_CHECK(aggregator.Flush(second.timestamp, AggregationMode::Target, std::chrono::milliseconds(150), 2, output, 2) == 1);
        DDMG_CHECK(output[0].event.amount == 30.0F);
        DDMG_CHECK(output[0].merged);
    }
    {
        Aggregator aggregator(1);
        DDMG_CHECK(aggregator.Enqueue(Event(1, 1.0F)));
        DDMG_CHECK(!aggregator.Enqueue(Event(2, 2.0F)));
        DDMG_CHECK(aggregator.Dropped() == 1);
    }
    {
        const auto animation = EvaluateAnimation(AnimationPreset::Float, 0.5F, 1.0F);
        DDMG_CHECK(animation.y < 0.0F);
        DDMG_CHECK(animation.alpha > 0.0F && animation.alpha < 1.0F);
        DDMG_CHECK(!EvaluateAnimation(AnimationPreset::Minimal, 1.0F, 1.0F).alive);
        // 0.5s fade on a 1.2s life
        DDMG_CHECK(EvaluateAnimation(AnimationPreset::Float, 0.6F, 1.2F, 0.5F).alpha == 1.0F);
        const float half = EvaluateAnimation(AnimationPreset::Float, 0.95F, 1.2F, 0.5F).alpha;
        DDMG_CHECK(half > 0.49F && half < 0.51F);
        DDMG_CHECK(EvaluateAnimation(AnimationPreset::Float, 1.2F, 1.2F, 0.5F).alpha == 0.0F);
        DDMG_CHECK(EvaluateAnimation(AnimationPreset::Fade, 0.6F, 1.2F, 9.0F).alpha < 0.51F);
        DDMG_CHECK(EvaluateAnimation(AnimationPreset::Fade, 1.19F, 1.2F, 0.0F).alpha == 1.0F);
        DDMG_CHECK(Config::Defaults().fadeDurationSeconds == 0.5F);
    }
    {
        DDMG_CHECK(FormatAmount(12.4F) == "12");
        DDMG_CHECK(FormatAmount(-7.0F) == "+7");
        DDMG_CHECK(FormatLabels(true, true, BodyPart::Unknown, true, true, true) == "CRIT  SNEAK");
        DDMG_CHECK(FormatLabels(false, true, BodyPart::Unknown, true, true, true) == "SNEAK");
        DDMG_CHECK(FormatLabels(false, true, BodyPart::Unknown, true, false, true).empty());
        DDMG_CHECK(FormatLabels(false, false, BodyPart::Unknown, true, true, true).empty());
        DDMG_CHECK(FormatLabels(false, true, BodyPart::Head, true, true, true) == "HEAD  SNEAK");
        DDMG_CHECK(FormatLabels(false, false, BodyPart::Leg, true, true, true) == "LEG");
        DDMG_CHECK(FormatLabels(false, false, BodyPart::Leg, true, true, false).empty());
        DDMG_CHECK(ParseLanguage("French") == Language::French);
        DDMG_CHECK(ParseLanguage("not-a-language") == Language::English);
        // DDA-6 and DDA-8: the suite's ten codes are stored; the older English names and zh-Hans still read
        for (const auto language : kLanguages) {
            DDMG_CHECK(ParseLanguage(LanguageCode(language)) == language && ParseLanguage(LanguageName(language)) == language);
        }
        DDMG_CHECK(ParseLanguage("ES") == Language::Spanish && ParseLanguage(" de ") == Language::German && ParseLanguage("italian") == Language::Italian);
        DDMG_CHECK(ParseLanguage("zh-Hans") == Language::ChineseSimplified && ParseLanguage("Simplified Chinese") == Language::ChineseSimplified);
        DDMG_CHECK(ParseLanguage("ja") == Language::Japanese && ParseLanguage("KO") == Language::Korean);
        // an older value is rewritten as its code; a code, a missing key or an unknown value is left alone
        DDMG_CHECK(LanguageCodeToWriteBack("French") == "fr" && LanguageCodeToWriteBack("english") == "en");
        DDMG_CHECK(LanguageCodeToWriteBack("Japanese") == "ja" && LanguageCodeToWriteBack("zh-Hans") == "zh-CN");
        DDMG_CHECK(LanguageCodeToWriteBack("fr").empty() && LanguageCodeToWriteBack("zh-CN").empty() && LanguageCodeToWriteBack("").empty());
        DDMG_CHECK(LanguageCodeToWriteBack("Klingon").empty());
        {
            const std::string ini = "[General]\r\n; label language\r\nsLanguage = French\r\nbEnabled = true\r\n";
            DDMG_CHECK(GetIniValue(ini, "sLanguage") == "French" && GetIniValue(ini, "slanguage") == "French" && !GetIniValue(ini, "sMissing"));
            DDMG_CHECK(SetIniValue(ini, "General", "sLanguage", LanguageCodeToWriteBack(*GetIniValue(ini, "sLanguage"))) ==
                   "[General]\r\n; label language\r\nsLanguage = fr\r\nbEnabled = true\r\n");
            DDMG_CHECK(!GetIniValue("[General]\n;sLanguage = French\n", "sLanguage"));
        }

        // DDA-8: the ten files in the DLL are valid JSON; tools/check_translations.py checks what's in them
        DDMG_CHECK(CatalogueLoaded());
        DDMG_CHECK(FormatLabels(true, true, BodyPart::Head, true, true, true, Language::French) == "T\xC3\x8ATE  CRITIQUE  ATTAQUE SOURNOISE");
        DDMG_CHECK(FormatLabels(false, false, BodyPart::Torso, true, true, true, Language::French) == "TORSE");
        DDMG_CHECK(FormatLabels(false, false, BodyPart::Arm, true, true, true, Language::Spanish) == "BRAZO");
        // the labels reach Scaleform as UTF-8, so these must be the exact bytes (escapes, so the check doesn't depend on
        // how this file is read); without /utf-8 MSVC reads the sources as Windows-1252
        DDMG_CHECK(Text(Language::Spanish, "label.critical") == "CR\xC3\x8DTICO");
        DDMG_CHECK(Text(Language::Polish, "label.head") == "G\xC5\x81OWA");
        DDMG_CHECK(Text(Language::Japanese, "label.head") == "\xE9\xA0\xAD");
        DDMG_CHECK(Text(Language::Korean, "label.leg") == "\xEB\x8B\xA4\xEB\xA6\xAC");
        // a key nobody has comes back as itself
        DDMG_CHECK(Text(Language::German, "no.such.key") == "no.such.key");
        DDMG_CHECK(Fill("{1} of {0}", { "a", "b" }) == "b of a" && Fill("{2} {x} {", { "a" }) == "{2} {x} {");

        // DDA-5: labels drawn in $EverywhereBoldFont stay inside the capitals that every font it can map to has glyphs
        // for. Taken from the code tables of Futura Condensed Bold (fonts_en and fonts_pl), FuturisXCondCTT (fonts_ru),
        // 1_Skyrim_JP_EveryFont_0805 (fonts_ja), DFMing-B5 Otf W9 (fonts_cn) and Edge UI's Futura Book BT. The other
        // languages use a font embedded in DovahDamage.swf; the coverage script checks its glyphs.
        const std::u32string drawable = U" ABCDEFGHIJKLMNOPQRSTUVWXYZÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÐÑÒÓÔÕÖØÙÚÛÜÝÞ";
        const auto decode = [](std::string_view text) {
            std::u32string result;
            for (std::size_t i = 0; i < text.size();) {
                const auto c = static_cast<unsigned char>(text[i]);
                const std::size_t length = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
                char32_t code = length == 1 ? c : length == 2 ? (c & 0x1F) : length == 3 ? (c & 0x0F) : (c & 0x07);
                for (std::size_t k = 1; k < length; ++k) code = (code << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
                result += code;
                i += length;
            }
            return result;
        };
        for (const auto language : kLanguages) {
            if (!LabelFont(language).empty()) continue;
            for (const auto* key : { "label.head", "label.torso", "label.arm", "label.leg", "label.critical", "label.sneak" }) {
                for (const auto code : decode(Text(language, key))) DDMG_CHECK(drawable.find(code) != std::u32string::npos);
            }
        }
        DDMG_CHECK(LabelFont(Language::English).empty() && LabelFont(Language::Spanish).empty());
        DDMG_CHECK(LabelFont(Language::Polish) == "DovahDamage Latin" && LabelFont(Language::Turkish) == "DovahDamage Latin");
        DDMG_CHECK(LabelFont(Language::ChineseSimplified) == "DovahDamage SC" && LabelFont(Language::Japanese) == "DovahDamage JP" &&
               LabelFont(Language::Korean) == "DovahDamage KR");

        // DDA-8: dates are kept as numbers and written out in the chosen language
        DDMG_CHECK(StoredDate(201, 8, 17) == "4E201-08-17");
        DDMG_CHECK(LocalDate("4E201-08-17", Language::English) == "17th of Last Seed, 4E 201");
        DDMG_CHECK(LocalDate("4E201-08-01", Language::English) == "1st of Last Seed, 4E 201");
        DDMG_CHECK(LocalDate("4E202-02-22", Language::English) == "22nd of Sun's Dawn, 4E 202");
        DDMG_CHECK(LocalDate("4E201-12-13", Language::English) == "13th of Evening Star, 4E 201");
        DDMG_CHECK(LocalDate("4E201-08-17", Language::German) == "17. Letzte Saat, 4\xC3\x84 201");
        DDMG_CHECK(LocalDate("4E201-08-17", Language::French) == "17 Vifazur, 4E 201");
        // 0.3.x saves hold the game's own text, in English or the game's language
        DDMG_CHECK(LocalDate("17th of Last Seed, 4E 201", Language::French) == "17 Vifazur, 4E 201");
        DDMG_CHECK(LocalDate("17. of Letzte Saat, 4E 201", Language::English) == "17th of Last Seed, 4E 201");
        DDMG_CHECK(LocalDate("3rd of Sun's Dawn, 4E 202", Language::English) == "3rd of Sun's Dawn, 4E 202");
        // anything else is shown as it is
        DDMG_CHECK(LocalDate("Someday", Language::French) == "Someday" && LocalDate("4E201-13-01", Language::French) == "4E201-13-01");
        DDMG_CHECK(LocalDate("", Language::French).empty());
        {
            const auto out = LocalizeSnapshot(
                R"({"open":{"date":"4E201-08-17"},"fights":[{"date":"4E201-08-17","place":"Whiterun"}],"records":{"biggestHit":{"date":"4E201-08-17"}}})",
                Language::German);
            std::size_t found = 0;
            for (auto at = out.find("Letzte Saat"); at != std::string::npos; at = out.find("Letzte Saat", at + 1)) ++found;
            DDMG_CHECK(found == 3 && out.find("Whiterun") != std::string::npos);
            DDMG_CHECK(out.find(R"("language":"de")") != std::string::npos);
            DDMG_CHECK(out.find("\"page.overview\":\"\xC3\x9C" "bersicht\"") != std::string::npos);
            // only the page's words
            DDMG_CHECK(out.find("label.head") == std::string::npos && out.find("setting.") == std::string::npos);
            DDMG_CHECK(LocalizeSnapshot("not json", Language::German) == "not json");
        }
    }
    {
        const auto path = std::filesystem::temp_directory_path() / "DovahDamage-core-test.ini";
        { std::ofstream file(path); file << "[General]\nbEnabled = false\n[Display]\nfOpacity = 2.0\n"; }
        auto config = Config::Load(path);
        DDMG_CHECK(!config.enabled);
        DDMG_CHECK(!config.Validate());
        DDMG_CHECK(!config.arrowImpactProbe);
        const auto fixed = config.Sanitised();
        DDMG_CHECK(fixed.Validate());
        DDMG_CHECK(!fixed.enabled);
        DDMG_CHECK(fixed.opacity == 1.0F);
        std::filesystem::remove(path);
    }
    {
        const auto path = std::filesystem::temp_directory_path() / "DovahDamage-core-test-probe.ini";
        { std::ofstream file(path); file << "[Debug]\nbArrowImpactProbe = true\n"; }
        DDMG_CHECK(Config::Load(path).arrowImpactProbe);
        DDMG_CHECK(!Config::Defaults().arrowImpactProbe);
        std::filesystem::remove(path);
    }
    {
        using namespace std::chrono_literals;
        TickAccumulator ticks;
        const auto start = Clock::now();
        for (int frame = 0; frame < 30; ++frame) {
            auto slice = Event(7, 0.17F, DamageType::Fire);
            slice.timestamp = start + frame * 16ms;
            DDMG_CHECK(ticks.Add(slice));
        }
        auto other = Event(8, 0.2F, DamageType::Fire);
        other.timestamp = start;
        DDMG_CHECK(ticks.Add(other));
        DDMG_CHECK(ticks.ActiveBuckets() == 2);
        std::array<PresentationEvent, 8> out{};
        DDMG_CHECK(ticks.Collect(start + 100ms, 500ms, 1.0F, 2000ms, out.data(), out.size()) == 0);
        // 7 sums to ~5.1, 8 is still under 1
        DDMG_CHECK(ticks.Collect(start + 600ms, 500ms, 1.0F, 2000ms, out.data(), out.size()) == 1);
        DDMG_CHECK(out[0].targetHandle == 7 && out[0].amount > 5.0F && out[0].amount < 5.2F);
        DDMG_CHECK(ticks.ActiveBuckets() == 1);
        DDMG_CHECK(ticks.Collect(start + 2100ms, 500ms, 1.0F, 2000ms, out.data(), out.size()) == 0);
        DDMG_CHECK(ticks.ActiveBuckets() == 0);
        for (std::uint32_t target = 0; target < TickAccumulator::kCapacity; ++target) DDMG_CHECK(ticks.Add(Event(100 + target, 0.1F)));
        DDMG_CHECK(!ticks.Add(Event(9999, 0.1F)));
        ticks.Clear();
        DDMG_CHECK(ticks.ActiveBuckets() == 0);
        DDMG_CHECK(Config::Defaults().minimumDamage == 1.0F);
    }
    {
        // names seen in game, plus standard bones for the rest
        DDMG_CHECK(ClassifyBodyPart("NPC Head [Head]") == BodyPart::Head);
        DDMG_CHECK(ClassifyBodyPart("NPC Neck [Neck]") == BodyPart::Head);
        DDMG_CHECK(ClassifyBodyPart("NPC Spine1 [Spn1]") == BodyPart::Torso);
        DDMG_CHECK(ClassifyBodyPart("NPC Spine2 [Spn2]") == BodyPart::Torso);
        DDMG_CHECK(ClassifyBodyPart("NPC Pelvis [Pelv]") == BodyPart::Torso);
        DDMG_CHECK(ClassifyBodyPart("NPC R Thigh [RThg]") == BodyPart::Leg);
        DDMG_CHECK(ClassifyBodyPart("NPC R Calf [RClf]") == BodyPart::Leg);
        DDMG_CHECK(ClassifyBodyPart("NPC L Foot [Lft ]") == BodyPart::Leg);
        DDMG_CHECK(ClassifyBodyPart("NPC L UpperArm [LUar]") == BodyPart::Arm);
        DDMG_CHECK(ClassifyBodyPart("NPC R Forearm [RLar]") == BodyPart::Arm);
        DDMG_CHECK(ClassifyBodyPart("NPC R Hand [RHnd]") == BodyPart::Arm);
        DDMG_CHECK(ClassifyBodyPart("OBJECT ROOT") == BodyPart::Unknown);
        DDMG_CHECK(ClassifyBodyPart("NPC Root [Root]") == BodyPart::Unknown);
        DDMG_CHECK(ClassifyBodyPart("Mcrab_Body") == BodyPart::Unknown);
        DDMG_CHECK(ClassifyBodyPart("<none>") == BodyPart::Unknown);
        DDMG_CHECK(ClassifyBodyPart("") == BodyPart::Unknown);
    }
    {
        using namespace std::chrono_literals;
        constexpr std::uint32_t player = 0x14;
        ImpactTable impacts;
        const auto t0 = Clock::now();
        impacts.Record(0xB0F5A, player, BodyPart::Head, t0);
        DDMG_CHECK(impacts.Take(0xB0F5A, 0x1234, t0 + 25ms, 150ms) == BodyPart::Unknown);
        DDMG_CHECK(impacts.Take(0xBEEF, player, t0 + 25ms, 150ms) == BodyPart::Unknown);
        DDMG_CHECK(impacts.Take(0xB0F5A, player, t0 + 25ms, 150ms) == BodyPart::Head);
        DDMG_CHECK(impacts.Take(0xB0F5A, player, t0 + 26ms, 150ms) == BodyPart::Unknown);
        impacts.Record(0xB0F5A, player, BodyPart::Leg, t0);
        DDMG_CHECK(impacts.Take(0xB0F5A, player, t0 + 200ms, 150ms) == BodyPart::Unknown);
        // newest wins
        impacts.Record(0xB0F5A, player, BodyPart::Leg, t0);
        impacts.Record(0xB0F5A, player, BodyPart::Torso, t0 + 10ms);
        DDMG_CHECK(impacts.Take(0xB0F5A, player, t0 + 30ms, 150ms) == BodyPart::Torso);
        // stamped just after now by another thread
        impacts.Record(0x77, player, BodyPart::Arm, t0 + 1ms);
        DDMG_CHECK(impacts.Take(0x77, player, t0, 150ms) == BodyPart::Arm);
        // wraps instead of growing
        for (std::uint32_t i = 0; i < ImpactTable::kCapacity + 5; ++i) impacts.Record(1000 + i, player, BodyPart::Head, t0);
        DDMG_CHECK(impacts.Take(1000, player, t0 + 1ms, 150ms) == BodyPart::Unknown);
        DDMG_CHECK(impacts.Take(1000 + ImpactTable::kCapacity + 4, player, t0 + 1ms, 150ms) == BodyPart::Head);
        impacts.Clear();
        DDMG_CHECK(impacts.Take(1001 + 5, player, t0 + 1ms, 150ms) == BodyPart::Unknown);
        DDMG_CHECK(Config::Defaults().showLocationLabels);
    }
    {
        // x=1994 from a real point-blank hit
        const auto kept = KeepInsideFrame(1994.0F, 16.0F, 0.0F, 0.0F, 1280.0F, 720.0F, 0.08F);
        DDMG_CHECK(kept.clamped);
        DDMG_CHECK(kept.x > 1177.0F && kept.x < 1178.0F);
        DDMG_CHECK(kept.y > 57.0F && kept.y < 58.0F);
        const auto inside = KeepInsideFrame(668.0F, 298.0F, 0.0F, 0.0F, 1280.0F, 720.0F, 0.08F);
        DDMG_CHECK(!inside.clamped && inside.x == 668.0F && inside.y == 298.0F);
        const auto far = KeepInsideFrame(-5177.0F, 5870.0F, 0.0F, 0.0F, 1280.0F, 720.0F, 0.08F);
        DDMG_CHECK(far.clamped && far.x > 102.0F && far.x < 103.0F && far.y > 662.0F && far.y < 663.0F);
        // iMaxNumbersPerActor: the target's oldest makes way once it has the cap; other targets don't count
        struct Slot { std::uint32_t target; int born; bool live; };
        const std::array<Slot, 6> slots{ { { 7, 30, true }, { 7, 10, true }, { 9, 5, true }, { 7, 20, true }, { 7, 1, false }, { 9, 2, false } } };
        const auto live = [](const Slot& s) { return s.live; };
        const auto targetOf = [](const Slot& s) { return s.target; };
        const auto born = [](const Slot& s) { return s.born; };
        DDMG_CHECK(MakeWayFor(slots, 7, 3, live, targetOf, born) == 1);
        DDMG_CHECK(MakeWayFor(slots, 7, 4, live, targetOf, born) == -1);
        DDMG_CHECK(MakeWayFor(slots, 9, 1, live, targetOf, born) == 2);
        DDMG_CHECK(MakeWayFor(slots, 9, 2, live, targetOf, born) == -1);
        DDMG_CHECK(MakeWayFor(slots, 42, 1, live, targetOf, born) == -1);
    }
    {
        using namespace std::chrono_literals;
        StreamDetector streams;
        const auto t0 = Clock::now();
        DDMG_CHECK(!streams.Touch(1, 9, t0, 150ms));
        // flames every frame
        DDMG_CHECK(streams.Touch(1, 9, t0 + 16ms, 150ms));
        DDMG_CHECK(streams.Touch(1, 9, t0 + 32ms, 150ms));
        // a different attacker or target is its own stream
        DDMG_CHECK(!streams.Touch(2, 9, t0 + 40ms, 150ms));
        DDMG_CHECK(!streams.Touch(1, 8, t0 + 40ms, 150ms));
        // swings half a second apart are separate hits
        DDMG_CHECK(!streams.Touch(1, 9, t0 + 600ms, 150ms));
        // a stamp from another thread slightly in the future still counts
        DDMG_CHECK(streams.Touch(1, 9, t0 + 590ms, 150ms));
        // fills up and recycles the oldest without losing new pairs
        for (std::uint32_t i = 100; i < 100 + StreamDetector::kCapacity * 2; ++i) (void)streams.Touch(i, 9, t0 + 1s, 150ms);
        DDMG_CHECK(!streams.Touch(500, 9, t0 + 1s, 150ms));
        DDMG_CHECK(streams.Touch(500, 9, t0 + 1s + 16ms, 150ms));
        streams.Clear();
        DDMG_CHECK(!streams.Touch(500, 9, t0 + 1s + 32ms, 150ms));
    }
    {
        using namespace std::chrono_literals;
        HitMarker marker;
        const auto t0 = Clock::now();
        DDMG_CHECK(!marker.Evaluate(t0, 0.25F).visible);
        marker.Trigger(false, t0, 0.25F);
        auto frame = marker.Evaluate(t0, 0.25F);
        DDMG_CHECK(frame.visible && !frame.kill && frame.alpha == 1.0F && frame.scale == 1.8F);
        DDMG_CHECK(marker.Evaluate(t0, 0.25F, 2.5F).scale == 2.5F);
        DDMG_CHECK(marker.Evaluate(t0, 0.25F, 1.0F).scale == 1.0F);
        // shrinks, then sits on the crosshair while it fades
        const auto mid = marker.Evaluate(t0 + 50ms, 0.25F);
        DDMG_CHECK(mid.scale > 1.0F && mid.scale < 1.8F && mid.alpha == 1.0F);
        frame = marker.Evaluate(t0 + 200ms, 0.25F);
        DDMG_CHECK(frame.visible && frame.alpha > 0.0F && frame.alpha < 1.0F && frame.scale == 1.0F);
        DDMG_CHECK(!marker.Evaluate(t0 + 260ms, 0.25F).visible);
        // a hit right after a kill doesn't turn it white
        marker.Trigger(true, t0 + 300ms, 0.25F);
        DDMG_CHECK(marker.Evaluate(t0 + 310ms, 0.25F).kill);
        marker.Trigger(false, t0 + 320ms, 0.25F);
        DDMG_CHECK(marker.Evaluate(t0 + 330ms, 0.25F).kill);
        marker.Trigger(false, t0 + 900ms, 0.25F);
        DDMG_CHECK(!marker.Evaluate(t0 + 910ms, 0.25F).kill);
        marker.Clear();
        DDMG_CHECK(!marker.Evaluate(t0 + 920ms, 0.25F).visible);

        // Flames: a slice every frame pulses the marker about once a second, not every frame
        HitMarker stream;
        const auto s0 = t0 + 10s;
        int pulses = 0;
        // three seconds at 60 fps, both ends included: 0, 1, 2 and 3 s
        for (int tick = 0; tick <= 180; ++tick) {
            if (stream.Pulse(s0 + std::chrono::milliseconds(tick * 1000 / 60), 0.25F)) ++pulses;
        }
        DDMG_CHECK(pulses == 4);
        DDMG_CHECK(stream.Evaluate(s0 + 3s, 0.25F).visible);
        // a real hit counts too, so the next pulse waits a full second after it
        stream.Trigger(false, s0 + 3500ms, 0.25F);
        DDMG_CHECK(!stream.Pulse(s0 + 4400ms, 0.25F));
        DDMG_CHECK(stream.Pulse(s0 + 4500ms, 0.25F));
        // but a real hit is never held back by a pulse
        stream.Trigger(false, s0 + 4510ms, 0.25F);
        DDMG_CHECK(stream.Evaluate(s0 + 4520ms, 0.25F).visible);
        // a pulse right after a kill keeps it red
        stream.Trigger(true, s0 + 6s, 0.25F);
        DDMG_CHECK(stream.Pulse(s0 + 7s, 0.25F) && !stream.Evaluate(s0 + 7010ms, 0.25F).kill);
        DDMG_CHECK(!stream.Pulse(s0 + 7100ms, 0.25F));
        // after a load the first slice shows straight away
        stream.Clear();
        DDMG_CHECK(stream.Pulse(s0 + 7200ms, 0.25F));
        const auto defaults = Config::Defaults();
        DDMG_CHECK(defaults.showHitMarker && defaults.hitMarkerDurationSeconds == 0.25F && defaults.hitMarkerStartScale == 1.8F);
        DDMG_CHECK(defaults.killMarker.r == 255 && defaults.killMarker.g == 45);
    }
    {
        using namespace std::chrono_literals;
        Stats stats;
        const auto t0 = Clock::now();
        const auto hit = [&](std::uint32_t target, std::uint32_t attacker, float amount, bool kill, std::chrono::milliseconds at,
                             const char* source = "Iron Sword") {
            StatHit h;
            h.target = target;
            h.attacker = attacker;
            h.targetName = target == 0x14 ? "Prisoner" : "Bandit";
            h.attackerName = attacker == 0x14 ? "Prisoner" : (attacker ? "Bandit" : "");
            h.sourceName = source;
            h.amount = amount;
            h.kill = kill;
            h.targetIsPlayer = target == 0x14;
            h.attackerIsPlayer = attacker == 0x14;
            h.when = t0 + at;
            stats.Record(h);
        };
        hit(0x100, 0x14, 20.0F, false, 0ms);
        hit(0x100, 0x14, 35.0F, true, 500ms, "Ebony Bow");
        hit(0x14, 0x101, 12.0F, false, 600ms, "");
        // a burn with no attacker still counts as taken
        hit(0x14, 0, 3.0F, false, 700ms, "");
        // zero and negative amounts are ignored
        hit(0x100, 0x14, 0.0F, false, 800ms);

        const auto& totals = stats.Totals();
        DDMG_CHECK(totals.dealt == 55.0 && totals.hits == 2 && totals.kills == 1);
        DDMG_CHECK(totals.taken == 15.0 && totals.hitsTaken == 2);
        DDMG_CHECK(totals.biggestHit == 35.0F && totals.biggestHitSource == "Ebony Bow" && totals.biggestHitTarget == "Bandit");

        const auto* bandit = stats.Find(0x100);
        DDMG_CHECK(bandit && bandit->taken == 55.0 && bandit->hitsTaken == 2 && bandit->killed);
        DDMG_CHECK(bandit->lastHitSource == "Ebony Bow" && bandit->lastHitBy == "Prisoner");
        const auto* player = stats.Find(0x14);
        DDMG_CHECK(player && player->dealt == 55.0 && player->kills == 1 && player->taken == 15.0 && player->hitsTaken == 2);
        DDMG_CHECK(player->lastHitSource.empty() && player->lastHitBy.empty());
        DDMG_CHECK(stats.Find(0x101)->dealt == 12.0);
        DDMG_CHECK(!stats.Find(0x999));

        const auto json = stats.ActorsJson(2, t0 + 1s);
        DDMG_CHECK(json.front() == '[' && json.back() == ']');
        DDMG_CHECK(json.find("\"formId\":\"0x00000014\"") != std::string::npos);
        DDMG_CHECK(json.find("\"formId\":\"0x00000100\"") != std::string::npos);
        // limited to two, so the third actor is left out
        DDMG_CHECK(json.find("0x00000101") == std::string::npos);
        DDMG_CHECK(stats.ActorsJson(0, t0) == "[]");
        DDMG_CHECK(JsonEscape("a\"b\\c\n") == "a\\\"b\\\\c\\n");

        // full table recycles the actor seen longest ago
        for (std::uint32_t i = 0; i < Stats::kMaxActors; ++i) hit(0x1000 + i, 0, 1.0F, false, 2s + std::chrono::milliseconds(i));
        DDMG_CHECK(stats.ActorCount() == Stats::kMaxActors);
        DDMG_CHECK(!stats.Find(0x100) && stats.Find(0x1000 + Stats::kMaxActors - 1));
        // totals don't depend on the table
        DDMG_CHECK(stats.Totals().dealt == 55.0);
        stats.Clear();
        DDMG_CHECK(stats.ActorCount() == 0 && stats.Totals().dealt == 0.0 && stats.Totals().biggestHitSource.empty());
    }
    {
        const std::string ini = "[General]\r\nbEnabled = true\r\n; a comment\r\nbShowHealing=true\r\n\r\n[Display]\r\nfFontSize = 22.0\r\n";
        // only the value changes, comments, spacing and CRLF stay
        DDMG_CHECK(SetIniValue(ini, "Display", "fFontSize", "30") ==
               "[General]\r\nbEnabled = true\r\n; a comment\r\nbShowHealing=true\r\n\r\n[Display]\r\nfFontSize = 30\r\n");
        DDMG_CHECK(SetIniValue(ini, "General", "bshowhealing", "false").find("bShowHealing=false\r\n") != std::string::npos);
        // a commented-out key isn't touched, the new key goes at the end of its section
        const auto added = SetIniValue("[General]\n;bEnabled = false\nbFollowActors = true\n\n[Display]\nfOpacity = 1\n", "General",
                                       "bEnabled", "true");
        DDMG_CHECK(added == "[General]\n;bEnabled = false\nbFollowActors = true\nbEnabled = true\n\n[Display]\nfOpacity = 1\n");
        DDMG_CHECK(SetIniValue("[General]\nbEnabled = true\n", "HitMarker", "fHitMarkerSize", "2") ==
               "[General]\nbEnabled = true\n\n[HitMarker]\nfHitMarkerSize = 2\n");
        DDMG_CHECK(SetIniValue("", "General", "bEnabled", "false") == "[General]\nbEnabled = false\n");
        // the shipped INI round-trips through the loader
        const auto path = std::filesystem::temp_directory_path() / "dovah-damage-ini-test.ini";
        { std::ofstream(path, std::ios::binary) << SetIniValue(SetIniValue(ini, "Display", "fFontSize", "30"), "HitMarker", "fHitMarkerSize", "2"); }
        const auto loaded = Config::Load(path);
        DDMG_CHECK(loaded.fontSize == 30.0F && loaded.hitMarkerSize == 2.0F && loaded.showHealing);
        std::filesystem::remove(path);
    }
    {
        Config config;
        const auto schema = HubSettingsSchema(config);
        DDMG_CHECK(schema.find("\"title\":\"Damage\"") != std::string::npos);
        DDMG_CHECK(schema.find("\"key\":\"fHitMarkerStartScale\"") != std::string::npos);
        DDMG_CHECK(schema.find("\"key\":\"sLanguage\"") != std::string::npos);
        // DDA-6 and DDA-8: the choice stores codes and shows each language in its own name, all ten of them
        DDMG_CHECK(schema.find("{\"label\":\"Espa\xC3\xB1ol\",\"value\":\"es\"}") != std::string::npos);
        DDMG_CHECK(schema.find("{\"label\":\"\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\",\"value\":\"ja\"}") != std::string::npos);
        DDMG_CHECK(schema.find(R"({"label":"Fade","value":"Fade"})") != std::string::npos);
        DDMG_CHECK(HubSettingsValues(config).find(R"("sLanguage":"en")") != std::string::npos);
        // the suite labels its translations as machine translations
        DDMG_CHECK(schema.find("Translations other than English are machine translations; corrections welcome.") != std::string::npos);
        // DDA-16: healing, crit labels and the elemental split do something now, so they're on the page
        DDMG_CHECK(schema.find("bShowHealing") != std::string::npos && schema.find("bShowCriticalLabels") != std::string::npos &&
               schema.find("bShowElementalDamage") != std::string::npos);
        DDMG_CHECK(HubSettingsValues(config).find("\"fOpacity\":1.0") != std::string::npos);
        {
            // DDA-8: labels, notes, units and choices in the chosen language; the keys and values stay as they are
            Config german;
            german.language = Language::German;
            const auto translated = HubSettingsSchema(german);
            DDMG_CHECK(translated.find("Schadenszahlen anzeigen") != std::string::npos && translated.find("Show damage numbers") == std::string::npos);
            DDMG_CHECK(translated.find(R"("unit":"Einheiten")") != std::string::npos && translated.find(R"({"label":"Schweben","value":"Float"})") != std::string::npos);
            DDMG_CHECK(translated.find("Korrekturen sind willkommen") != std::string::npos && translated.find("\"key\":\"bEnabled\"") != std::string::npos);
        }

        HubSettingChange change;
        DDMG_CHECK(ApplyHubSetting(R"({"key":"fFontSize","value":30})", config, change).empty());
        DDMG_CHECK(config.fontSize == 30.0F && change.section == "Display" && change.key == "fFontSize" && change.iniValue == "30");
        DDMG_CHECK(ApplyHubSetting(R"({"key":"fHitMarkerDuration","value":0.15})", config, change).empty());
        DDMG_CHECK(change.iniValue == "0.15");
        DDMG_CHECK(ApplyHubSetting(R"({"key":"bShowPlayerDamage","value":false})", config, change).empty());
        DDMG_CHECK(!config.showPlayerDamage && change.iniValue == "false");
        DDMG_CHECK(ApplyHubSetting(R"({"key":"sAnimation","value":"Pop"})", config, change).empty());
        DDMG_CHECK(config.animation == AnimationPreset::Pop && change.iniValue == "Pop");
        DDMG_CHECK(ApplyHubSetting(R"({"key":"sLanguage","value":"de"})", config, change).empty());
        DDMG_CHECK(config.language == Language::German && change.section == "General" && change.iniValue == "de");
        // an older page sending the name still works, and the code is what's written
        DDMG_CHECK(ApplyHubSetting(R"({"key":"sLanguage","value":"Italian"})", config, change).empty());
        DDMG_CHECK(config.language == Language::Italian && change.iniValue == "it");
        DDMG_CHECK(ApplyHubSetting(R"({"key":"sLanguage","value":"ja"})", config, change).empty());
        DDMG_CHECK(config.language == Language::Japanese && change.iniValue == "ja");
        DDMG_CHECK(ApplyHubSetting(R"({"key":"sLanguage","value":"Polish"})", config, change).empty() && change.iniValue == "pl");
        // refused, and nothing changes
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"fFontSize","value":400})", config, change).empty());
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"fFontSize","value":"big"})", config, change).empty());
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"bNoSuchSetting","value":true})", config, change).empty());
        // DDA-16: the healing switch is a real setting now
        DDMG_CHECK(ApplyHubSetting(R"({"key":"bShowHealing","value":false})", config, change).empty() && !config.showHealing &&
               change.section == "General" && change.iniValue == "false");
        config.showHealing = true;
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"sAnimation","value":"Spin"})", config, change).empty());
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"sLanguage","value":"Klingon"})", config, change).empty());
        DDMG_CHECK(!ApplyHubSetting("not json", config, change).empty());
        DDMG_CHECK(config.fontSize == 30.0F);
    }
    {
        using namespace std::chrono_literals;
        History history;
        const auto t0 = Clock::now();
        const auto at = [&](std::chrono::milliseconds offset, double days = 10.25) {
            return GameMoment{ days, "17th of Last Seed", "Bleak Falls Barrow", t0 + offset };
        };
        const auto hit = [&](std::uint32_t target, std::uint32_t attacker, float amount, bool kill) {
            StatHit h;
            h.target = target;
            h.attacker = attacker;
            h.targetName = target == 0x14 ? "Prisoner" : target == 0x200 ? "Lydia" : "Draugr";
            h.attackerName = attacker == 0x14 ? "Prisoner" : attacker == 0x200 ? "Lydia" : "Draugr";
            h.sourceName = "Iron Sword";
            h.amount = amount;
            h.kill = kill;
            h.targetIsPlayer = target == 0x14;
            h.attackerIsPlayer = attacker == 0x14;
            h.targetIsFollower = target == 0x200;
            h.attackerIsFollower = attacker == 0x200;
            return h;
        };

        // combat that never came to blows leaves nothing
        history.Update(true, at(0ms));
        history.Update(false, at(1s));
        history.Update(false, at(7s));
        DDMG_CHECK(!history.OpenFight() && history.Fights().empty());

        // a fight: two draugr, Lydia helps, the player takes a hit
        history.Record(hit(0x100, 0x14, 40.0F, false), at(10s));
        DDMG_CHECK(history.OpenFight());
        history.Record(hit(0x101, 0x14, 25.0F, false), at(11s));
        history.Record(hit(0x14, 0x100, 12.0F, false), at(12s));
        history.Record(hit(0x100, 0x200, 30.0F, false), at(12s));
        history.Record(hit(0x200, 0x101, 8.0F, false), at(13s));
        history.Record(hit(0x100, 0x14, 90.0F, true), at(14s));
        history.Update(true, at(15s));
        history.Update(false, at(18s));
        DDMG_CHECK(history.OpenFight());
        history.Update(false, at(21s));
        DDMG_CHECK(!history.OpenFight() && history.Fights().size() == 1);

        const auto& fight = history.Fights().front();
        DDMG_CHECK(fight.dealt == 155.0 && fight.taken == 12.0 && fight.followerDealt == 30.0);
        DDMG_CHECK(fight.hits == 3 && fight.hitsTaken == 1 && fight.kills == 1);
        DDMG_CHECK(fight.biggestHit == 90.0F && fight.biggestHitTarget == "Draugr" && fight.place == "Bleak Falls Barrow");
        DDMG_CHECK(fight.seconds > 4.9F && fight.seconds < 5.1F);
        DDMG_CHECK(fight.foes.size() == 2 && fight.foes[0].formId == 0x100 && fight.foes[0].taken == 130.0 && fight.foes[0].killed);

        DDMG_CHECK(history.Days().size() == 1 && history.Days().front().day == 10 && history.Days().front().fights == 1);
        DDMG_CHECK(history.Days().front().dealt == 155.0 && history.Days().front().kills == 1);
        DDMG_CHECK(history.Best().biggestHit.value == 90.0 && history.Best().biggestHit.source == "Iron Sword");
        DDMG_CHECK(history.Best().mostDamageFight.value == 155.0 && history.Best().mostKillsFight.value == 1.0);
        DDMG_CHECK(history.Totals().dealt == 155.0 && history.Totals().taken == 12.0 && history.Totals().kills == 1);

        DDMG_CHECK(history.Followers().size() == 1);
        const auto& lydia = history.Followers().front();
        DDMG_CHECK(lydia.name == "Lydia" && lydia.dealt == 30.0 && lydia.taken == 8.0 && lydia.biggestHitTarget == "Draugr");

        // a follower alone doesn't start a fight
        history.Record(hit(0x102, 0x200, 10.0F, false), at(30s));
        DDMG_CHECK(!history.OpenFight());

        // the next day gets its own row, and only 25 fights are kept
        for (int i = 0; i < 30; ++i) {
            const auto start = std::chrono::milliseconds(60'000 + i * 20'000);
            history.Record(hit(0x300, 0x14, 5.0F, false), at(start, 11.5));
            history.Update(false, at(start + 6s, 11.5));
        }
        DDMG_CHECK(history.Fights().size() == History::kMaxFights && history.Days().size() == 2 && history.Days().front().day == 11);

        // round trip through the save, an open fight isn't saved
        history.Record(hit(0x400, 0x14, 7.0F, false), at(1000s, 11.5));
        const auto saved = history.Encode();
        History loaded;
        DDMG_CHECK(loaded.Decode(saved));
        DDMG_CHECK(!loaded.OpenFight() && loaded.Fights().size() == History::kMaxFights && loaded.Days().size() == 2);
        DDMG_CHECK(loaded.Totals().dealt == history.Totals().dealt && loaded.Best().biggestHit.value == 90.0);
        DDMG_CHECK(loaded.Followers().size() == 1 && loaded.Followers().front().dealt == 40.0);
        DDMG_CHECK(loaded.Encode().size() < 32 * 1024);
        loaded.ResolveFollowers([](std::uint32_t) { return 0U; });
        DDMG_CHECK(loaded.Followers().empty());
        DDMG_CHECK(!loaded.Decode("{\"format\":99}") && loaded.Fights().empty());
        DDMG_CHECK(!loaded.Decode("not json"));

        const auto snapshot = history.SnapshotJson(StatTotals{}, t0 + 1002s);
        DDMG_CHECK(snapshot.find("\"open\":{") != std::string::npos && snapshot.find("\"session\":{") != std::string::npos);
        history.Clear();
        DDMG_CHECK(history.Fights().empty() && history.Totals().dealt == 0.0);
    }
    {
        // Save to save: play in save A, then load save B, a save without DovahDamage, or start a new
        // game. What the game does then: kPreLoadGame or kNewGame (Reset/Clear on the capture, the
        // renderer and the session stats), SKSE Revert (History::Clear), Load (History::Decode).
        using namespace std::chrono_literals;
        const auto t0 = Clock::now();
        const auto at = [&](std::chrono::seconds offset, std::string place) {
            return GameMoment{ 20.5, "4E201-08-17", std::move(place), t0 + offset };
        };
        const auto hit = [](std::uint32_t target, std::uint32_t attacker, float amount, bool kill, std::string name) {
            StatHit h;
            h.target = target;
            h.attacker = attacker;
            h.targetName = name;
            h.attackerName = name;
            h.sourceName = "Iron Sword";
            h.amount = amount;
            h.kill = kill;
            h.targetIsPlayer = target == 0x14;
            h.attackerIsPlayer = attacker == 0x14;
            h.targetIsFollower = target == 0x200;
            h.attackerIsFollower = attacker == 0x200;
            return h;
        };

        // save B: one small fight in Riverwood
        History b;
        b.Record(hit(0x500, 0x14, 9.0F, true, "Wolf"), at(0s, "Riverwood"));
        b.Update(false, at(10s, "Riverwood"));
        const auto saveB = b.Encode();

        // save A: a big fight with a follower, and a second one still going
        History a;
        a.Record(hit(0x100, 0x14, 400.0F, true, "Draugr"), at(0s, "Bleak Falls Barrow"));
        a.Record(hit(0x100, 0x200, 50.0F, false, "Lydia"), at(1s, "Bleak Falls Barrow"));
        a.Update(false, at(10s, "Bleak Falls Barrow"));
        a.Record(hit(0x101, 0x14, 30.0F, false, "Draugr"), at(20s, "Bleak Falls Barrow"));
        DDMG_CHECK(a.OpenFight() && a.Fights().size() == 1 && a.Followers().size() == 1);

        // load B: Revert, then B's record
        a.Clear();
        DDMG_CHECK(a.Decode(saveB));
        DDMG_CHECK(a.Encode() == saveB);
        DDMG_CHECK(!a.OpenFight() && a.Fights().size() == 1 && a.Fights().front().place == "Riverwood");
        DDMG_CHECK(a.Followers().empty() && a.Best().biggestHit.value == 9.0 && a.Totals().dealt == 9.0);
        // A's half-done fight can't close into B later
        a.Update(false, at(60s, "Bleak Falls Barrow"));
        DDMG_CHECK(a.Fights().size() == 1);
        const auto snapshotB = a.SnapshotJson(StatTotals{}, t0 + 61s);
        DDMG_CHECK(snapshotB.find("Bleak Falls Barrow") == std::string::npos && snapshotB.find("Lydia") == std::string::npos);

        // B's record replaces everything even if Revert hadn't run first
        History c;
        c.Record(hit(0x100, 0x14, 400.0F, true, "Draugr"), at(0s, "Bleak Falls Barrow"));
        c.Record(hit(0x100, 0x200, 50.0F, false, "Lydia"), at(1s, "Bleak Falls Barrow"));
        DDMG_CHECK(c.Decode(saveB) && c.Encode() == saveB && !c.OpenFight());

        // a save without DovahDamage, or a new game: Revert and no record
        History d;
        d.Record(hit(0x100, 0x14, 400.0F, true, "Draugr"), at(0s, "Bleak Falls Barrow"));
        d.Update(false, at(10s, "Bleak Falls Barrow"));
        d.Record(hit(0x101, 0x200, 5.0F, false, "Lydia"), at(20s, "Bleak Falls Barrow"));
        d.Clear();
        DDMG_CHECK(d.Encode() == History{}.Encode());
        DDMG_CHECK(d.SnapshotJson(StatTotals{}, t0 + 30s) == History{}.SnapshotJson(StatTotals{}, t0 + 30s));

        // "Since you loaded" and the 256-actor table
        Stats stats;
        for (std::uint32_t id = 0x1000; id < 0x1000 + Stats::kMaxActors + 20; ++id) {
            stats.Record(hit(id, 0x14, 3.0F, true, "Bandit"));
        }
        DDMG_CHECK(stats.ActorCount() == Stats::kMaxActors && stats.Totals().kills > 0);
        stats.Clear();
        DDMG_CHECK(stats.ActorCount() == 0 && !stats.Find(0x1000) && stats.Totals().dealt == 0.0 && stats.Totals().kills == 0);
        DDMG_CHECK(stats.Totals().biggestHitTarget.empty() && stats.ActorsJson(10, t0) == Stats{}.ActorsJson(10, t0));

        // the overlay's queues: nothing from A shows up after the load
        Aggregator aggregator(8);
        DDMG_CHECK(aggregator.Enqueue(Event(0x100, 12.0F)));
        aggregator.Clear();
        DDMG_CHECK(aggregator.QueueDepth() == 0);
        TickAccumulator ticks;
        (void)ticks.Add(Event(0x100, 2.0F, DamageType::Fire));
        ticks.Clear();
        DDMG_CHECK(ticks.ActiveBuckets() == 0);
        ImpactTable impacts;
        impacts.Record(0x100, 0x14, BodyPart::Head, t0);
        impacts.Clear();
        DDMG_CHECK(impacts.Take(0x100, 0x14, t0 + 10ms, 150ms) == BodyPart::Unknown);
        StreamDetector streams;
        (void)streams.Touch(0x100, 9, t0, 150ms);
        streams.Clear();
        DDMG_CHECK(!streams.Touch(0x100, 9, t0 + 16ms, 150ms));
        HitMarker marker;
        marker.Trigger(true, t0, 0.3F);
        marker.Clear();
        DDMG_CHECK(!marker.Evaluate(t0 + 10ms, 0.3F).visible);
    }
    {
        // a frame's game work handed to the game thread: one task at a time, however many frames ask
        TaskGate gate;
        DDMG_CHECK(!gate.Queued() && gate.TryQueue() && gate.Queued());
        for (int frame = 0; frame < 100; ++frame) DDMG_CHECK(!gate.TryQueue());
        gate.Ran();
        DDMG_CHECK(!gate.Queued() && gate.TryQueue());
        gate.Ran();
    }
    {
        // the pump's queue as DovahDamage uses it: posting order, and a frame runs only what was queued
        // when it started, so the counters' update posted from inside a frame waits for the next one
        using DovahGameThread::detail::Job;
        DovahGameThread::detail::Queue queue;
        struct Context
        {
            DovahGameThread::detail::Queue* queue;
            std::vector<int>* ran;
            int id;
        };
        std::vector<int> ran;
        Context first{ &queue, &ran, 1 }, second{ &queue, &ran, 2 };
        const auto record = [](void* ctx) {
            auto* c = static_cast<Context*>(ctx);
            c->ran->push_back(c->id);
        };
        const auto repost = [](void* ctx) {
            auto* c = static_cast<Context*>(ctx);
            c->ran->push_back(c->id);
            // posted while the frame drains
            static Context again{ nullptr, nullptr, 3 };
            again = { c->queue, c->ran, 3 };
            c->queue->Push(Job{ [](void* x) { auto* y = static_cast<Context*>(x); y->ran->push_back(y->id); }, &again, "again" });
        };
        queue.Push(Job{ record, &first, "first" });
        queue.Push(Job{ repost, &second, "second" });
        const auto frame1 = queue.Drain();
        DDMG_CHECK(frame1.ran == 2 && ran == (std::vector<int>{ 1, 2 }) && queue.Size() == 1);
        const auto frame2 = queue.Drain();
        DDMG_CHECK(frame2.ran == 1 && ran == (std::vector<int>{ 1, 2, 3 }) && queue.Size() == 0);
        DDMG_CHECK(queue.Drain().ran == 0);

        // with the gate in front, a hundred frames asking still post one
        TaskGate gate;
        int posted = 0;
        for (int frame = 0; frame < 100; ++frame) {
            if (gate.TryQueue()) {
                ++posted;
                queue.Push(Job{ [](void* g) { static_cast<TaskGate*>(g)->Ran(); }, &gate, "the overlay's counters" });
            }
        }
        DDMG_CHECK(posted == 1 && queue.Size() == 1);
        (void)queue.Drain();
        DDMG_CHECK(!gate.Queued() && gate.TryQueue());
    }
    {
        // DDA-32: with no pump to run game work, one worker forwards the jobs and never executes them.
        using namespace std::chrono_literals;
        std::mutex lock;
        std::condition_variable changed;
        std::vector<NextFrameFallback::Work> held;
        std::thread::id worker;
        const auto gameThread = std::this_thread::get_id();
        bool forward = false;
        std::vector<std::size_t> ran;
        NextFrameFallback fallback([&](const char*, NextFrameFallback::Work work) {
            std::unique_lock guard(lock);
            if (held.empty()) worker = std::this_thread::get_id();
            DDMG_CHECK(worker == std::this_thread::get_id() && worker != gameThread);
            held.push_back(std::move(work));
            changed.notify_one();
            changed.wait(guard, [&] { return forward; });
        });
        const auto push = [&](std::size_t id) {
            return fallback.Push("next frame", [&, id] {
                DDMG_CHECK(std::this_thread::get_id() == gameThread);
                ran.push_back(id);
            });
        };
        DDMG_CHECK(push(0));
        {
            std::unique_lock guard(lock);
            DDMG_CHECK(changed.wait_for(guard, 5s, [&] { return held.size() == 1; }));
        }
        for (std::size_t i = 1; i <= NextFrameFallback::kCapacity; ++i) DDMG_CHECK(push(i));
        DDMG_CHECK(!push(NextFrameFallback::kCapacity + 1));
        {
            std::unique_lock guard(lock);
            forward = true;
            changed.notify_one();
            DDMG_CHECK(changed.wait_for(guard, 5s, [&] { return held.size() == NextFrameFallback::kCapacity + 1; }));
        }
        DDMG_CHECK(push(NextFrameFallback::kCapacity + 1));
        {
            std::unique_lock guard(lock);
            DDMG_CHECK(changed.wait_for(guard, 5s, [&] { return held.size() == NextFrameFallback::kCapacity + 2; }));
        }
        DDMG_CHECK(ran.empty());
        for (const auto& work : held) work();
        for (std::size_t i = 0; i < ran.size(); ++i) DDMG_CHECK(ran[i] == i);
    }
    {
        // DDA-29: the next frame and later listeners still run; both self-test recovery branches can be taken.
        int frames = 0;
        int listeners = 0;
        int reports = 0;
        const auto report = [&](const std::exception* error) {
            ++reports;
            DDMG_CHECK(error && std::string_view(error->what()) == "test failure");
            throw std::runtime_error("diagnostic failed");
        };
        DDMG_CHECK(!RunGuarded([] { throw std::runtime_error("test failure"); }, report));
        DDMG_CHECK(RunGuarded([&] { ++frames; }, report));
        DDMG_CHECK(!RunGuarded([] { throw std::runtime_error("test failure"); }, report));
        DDMG_CHECK(RunGuarded([&] { ++listeners; }, report));
        DDMG_CHECK(frames == 1 && listeners == 1 && reports == 2);

        bool active = true;
        bool cleaningUp = false;
        int finished = 0;
        const auto selfTestTick = [&] {
            if (!RunGuarded([] { throw 1; }, [](const std::exception* error) { DDMG_CHECK(error == nullptr); })) {
                selftest::RecoverAfterException(cleaningUp, active, [&] { cleaningUp = true; }, [&] { ++finished; });
            }
        };
        selfTestTick();
        DDMG_CHECK(active && cleaningUp && finished == 0);
        selfTestTick();
        DDMG_CHECK(!active && finished == 1);
        active = true;
        DDMG_CHECK(RunGuarded([] {}, report));
        DDMG_CHECK(active && finished == 1);
    }
    {
        // DDA-12: the tab's settings page has every key of the shipped INI, in its sections, and each kind
        // of control applies, writes and refuses
        using json = nlohmann::json;
        Config config;
        const auto options = json::parse(OptionsSchema(config));
        std::vector<std::string> listed;
        std::vector<std::string> sections;
        for (const auto& group : options["sections"]) {
            sections.push_back(group["id"].get<std::string>());
            DDMG_CHECK(!group["title"].get<std::string>().empty() && group["title"].get<std::string>().find("group.") == std::string::npos);
            for (const auto& row : group["rows"]) {
                listed.push_back(row["key"].get<std::string>());
                const auto label = row["label"].get<std::string>();
                DDMG_CHECK(!label.empty() && label.find("setting.") == std::string::npos);
                const auto type = row["type"].get<std::string>();
                DDMG_CHECK(type == "toggle" || type == "range" || type == "choice" || type == "colour");
                if (type == "range") DDMG_CHECK(row["min"].get<double>() < row["max"].get<double>() && row["step"].get<double>() > 0.0);
                if (type == "choice" || type == "colour") DDMG_CHECK(!row["options"].empty());
            }
        }
        DDMG_CHECK((sections == std::vector<std::string>{ "General", "Display", "HitMarker", "Colours", "Limits", "Debug" }));
        DDMG_CHECK(listed.size() == OptionCount());
        std::size_t iniKeys = 0;
        for (std::size_t start = 0; start < dovah::kDefaultIni.size();) {
            auto end = dovah::kDefaultIni.find('\n', start);
            if (end == std::string_view::npos) end = dovah::kDefaultIni.size();
            auto line = dovah::kDefaultIni.substr(start, end - start);
            start = end + 1;
            const auto equals = line.find('=');
            if (line.empty() || line.front() == ';' || line.front() == '[' || equals == std::string_view::npos) continue;
            auto key = line.substr(0, equals);
            while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.remove_suffix(1);
            ++iniKeys;
            DDMG_CHECK(std::ranges::find(listed, std::string(key)) != listed.end());
        }
        DDMG_CHECK(iniKeys == OptionCount());
        // every shipped value is offered as it is, so the page shows the INI's own values
        for (const auto& group : options["sections"]) {
            for (const auto& row : group["rows"]) {
                if (row["type"] == "range") DDMG_CHECK(row["value"].get<double>() >= row["min"].get<double>() && row["value"].get<double>() <= row["max"].get<double>());
                if (row["type"] == "colour" || row["type"] == "choice") {
                    bool offered = false;
                    for (const auto& option : row["options"]) offered = offered || option["value"] == row["value"];
                    DDMG_CHECK(offered);
                }
            }
        }
        // what needs a restart says so, and nothing else does
        for (const auto& group : options["sections"]) {
            for (const auto& row : group["rows"]) {
                const auto key = row["key"].get<std::string>();
                const bool restart = key == "iMaxQueuedEvents" || key == "bShowLocationLabels" || key == "bArrowImpactProbe";
                DDMG_CHECK(row.value("restart", false) == restart);
            }
        }
        // DovahHub's own section keeps its 18
        // DDA-16 put the crit, healing and element switches on DovahHub's own Settings too
        DDMG_CHECK(json::parse(HubSettingsSchema(config))["settings"].size() == 21);
        DDMG_CHECK(json::parse(HubSettingsSchema(config)).dump().find("sFireColour") == std::string::npos);

        HubSettingChange change;
        DDMG_CHECK(ApplyHubSetting(R"({"key":"sFireColour","value":"#50DCFF"})", config, change).empty());
        DDMG_CHECK(config.fire.r == 0x50 && config.fire.g == 0xDC && config.fire.b == 0xFF && config.fire.a == 0xFF);
        DDMG_CHECK(change.section == "Colours" && change.iniValue == "#FF50DCFF");
        DDMG_CHECK(OptionValue(config, "sFireColour") == "\"#50DCFF\"");
        // a colour the INI set by hand is offered under its own value
        DDMG_CHECK(ApplyHubSetting(R"({"key":"sFireColour","value":"#123456"})", config, change).empty());
        DDMG_CHECK(OptionsSchema(config).find("\"value\":\"#123456\"") != std::string::npos);
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"sFireColour","value":"#12345"})", config, change).empty());
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"sFireColour","value":"red"})", config, change).empty());
        DDMG_CHECK(ApplyHubSetting(R"({"key":"sAggregation","value":"TargetAndType"})", config, change).empty());
        DDMG_CHECK(config.aggregation == AggregationMode::TargetAndType && change.iniValue == "TargetAndType" && change.section == "Display");
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"sAggregation","value":"Everything"})", config, change).empty());
        DDMG_CHECK(ApplyHubSetting(R"({"key":"iMaxNumbersPerActor","value":6})", config, change).empty());
        DDMG_CHECK(config.maxNumbersPerActor == 6 && change.iniValue == "6" && change.section == "Limits");
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"iMaxNumbersPerActor","value":2.5})", config, change).empty());
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"iMaxNumbersPerActor","value":0})", config, change).empty());
        DDMG_CHECK(ApplyHubSetting(R"({"key":"fOffsetX","value":-40})", config, change).empty() && config.offsetX == -40.0F && change.iniValue == "-40");
        DDMG_CHECK(ApplyHubSetting(R"({"key":"bArrowImpactProbe","value":true})", config, change).empty() && change.section == "Debug");
        // the colour thresholds must keep rising: medium above heavy is refused and nothing changes
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"fMediumDamageThreshold","value":80})", config, change).empty());
        DDMG_CHECK(config.mediumDamageThreshold == 20.0F);
        DDMG_CHECK(ApplyHubSetting(R"({"key":"fMediumDamageThreshold","value":30})", config, change).empty() && config.mediumDamageThreshold == 30.0F);
        // the page's words in another language
        Config french;
        french.language = Language::French;
        const auto translated = OptionsSchema(french);
        DDMG_CHECK(translated.find("\"title\":\"Couleurs\"") != std::string::npos && translated.find("\"label\":\"Feu\"") != std::string::npos);
        DDMG_CHECK(translated.find("Colours") == std::string::npos || translated.find("\"id\":\"Colours\"") != std::string::npos);
    }
    {
        // DDA-3: the save's per-race records, the closed-fight signal for listeners, and the co-save round trip
        using namespace std::chrono_literals;
        using json = nlohmann::json;
        const auto t0 = Clock::now();
        const auto at = [&](std::chrono::seconds offset, double days = 3.5) { return GameMoment{ days, "4E201-08-17", "Bleak Falls Barrow", t0 + offset }; };
        const auto hit = [](std::uint32_t target, std::uint32_t attacker, float amount, bool kill, std::uint32_t race, std::string raceName) {
            StatHit h;
            h.target = target;
            h.attacker = attacker;
            h.targetName = "Draugr";
            h.attackerName = "Draugr";
            h.amount = amount;
            h.kill = kill;
            h.targetIsPlayer = target == 0x14;
            h.attackerIsPlayer = attacker == 0x14;
            if (h.attackerIsPlayer) {
                h.targetRace = race;
                h.targetRaceName = raceName;
            } else {
                h.attackerRace = race;
                h.attackerRaceName = raceName;
            }
            return h;
        };
        History history;
        DDMG_CHECK(history.ClosedFights() == 0 && history.LatestFightJson() == "null");
        history.Record(hit(0x100, 0x14, 40.0F, false, 0xD53, "Draugr"), at(0s));
        history.Record(hit(0x14, 0x100, 12.0F, false, 0xD53, "Draugr"), at(1s));
        history.Record(hit(0x100, 0x14, 60.0F, true, 0xD53, "Draugr"), at(2s));
        history.Record(hit(0x200, 0x14, 25.0F, true, 0x1320, "Skeever"), at(3s));
        DDMG_CHECK(history.Races().size() == 2);
        const auto& draugr = *std::ranges::find(history.Races(), 0xD53u, &RaceTotals::formId);
        DDMG_CHECK(draugr.kills == 1 && draugr.dealt == 100.0 && draugr.taken == 12.0 && draugr.hits == 2 && draugr.biggestHit == 60.0F);
        DDMG_CHECK(draugr.firstKillDate == "4E201-08-17" && draugr.name == "Draugr");
        // the listener's signal: nothing until the fight closes, then exactly once
        history.Update(false, at(4s));
        DDMG_CHECK(history.ClosedFights() == 0);
        history.Update(false, at(10s));
        DDMG_CHECK(history.ClosedFights() == 1);
        const auto ended = json::parse(history.LatestFightJson());
        DDMG_CHECK(ended["kills"] == 2 && ended["dealt"].get<double>() == 125.0 && ended["date"] == "4E201-08-17");
        history.Update(false, at(20s));
        DDMG_CHECK(history.ClosedFights() == 1);
        // most kills first, then the most damage; the limit holds
        const auto races = json::parse(history.RacesJson(10));
        DDMG_CHECK(races.size() == 2 && races[0]["name"] == "Draugr" && races[1]["name"] == "Skeever");
        DDMG_CHECK(json::parse(history.RacesJson(1)).size() == 1);
        // the co-save keeps them, and a load order change can drop one
        History loaded;
        DDMG_CHECK(loaded.Decode(history.Encode()) && loaded.Races().size() == 2 && loaded.Encode() == history.Encode());
        loaded.ResolveRaces([](std::uint32_t formId) { return formId == 0x1320 ? 0U : formId + 0x01000000; });
        DDMG_CHECK(loaded.Races().size() == 1 && loaded.Races().front().formId == 0x01000D53);
        // a save from before 0.4.5 has no races and still loads
        auto old = json::parse(history.Encode());
        old.erase("races");
        History older;
        DDMG_CHECK(older.Decode(old.dump()) && older.Races().empty() && older.Fights().size() == 1);
        // bounded: the race fought longest ago makes room
        History many;
        for (std::uint32_t i = 0; i < History::kMaxRaces + 10; ++i) {
            many.Record(hit(0x1000 + i, 0x14, 5.0F, false, 0x5000 + i, "Race"), at(std::chrono::seconds(i), 1.0 + i));
        }
        DDMG_CHECK(many.Races().size() == History::kMaxRaces);
        DDMG_CHECK(std::ranges::find(many.Races(), 0x5000u, &RaceTotals::formId) == many.Races().end());
        // without a race nothing is added
        History none;
        none.Record(hit(0x100, 0x14, 5.0F, false, 0, ""), at(0s));
        DDMG_CHECK(none.Races().empty());
        history.Clear();
        DDMG_CHECK(history.Races().empty());
    }
    {
        // DDA-14: the self-test's step list
        namespace st = dovah::core::selftest;
        using json = nlohmann::json;
        std::set<std::string_view> seen;
        for (const auto step : st::kSteps) {
            DDMG_CHECK(st::ValidStepId(step));
            DDMG_CHECK(seen.insert(step).second);
        }
        DDMG_CHECK(st::kSteps.size() == 17 && st::kSteps.front() == "hit-physical" && st::kSteps.back() == "cleanup");
        const auto position = [](std::string_view step) { return std::ranges::find(st::kSteps, step) - st::kSteps.begin(); };
        DDMG_CHECK(position("hit-critical") < position("heal") && position("heal") < position("numbers"));
        // the hits come first, then the 0.4.2 count, then the rest in the card's order
        for (const auto kind : st::kKinds) DDMG_CHECK(position("hit-" + std::string(kind)) < position("numbers"));
        DDMG_CHECK(position("numbers") < position("threads") && position("threads") < position("font-pl"));
        DDMG_CHECK(position("font-ko") < position("api") && position("api") < position("settings") && position("settings") < position("cleanup"));
        for (const auto code : st::kFontLanguages) {
            DDMG_CHECK(seen.contains("font-" + std::string(code)));
            // each has a label font of its own, and label text to draw in it
            const auto language = ParseLanguage(code);
            DDMG_CHECK(LanguageCode(language) == code && !LabelFont(language).empty());
            DDMG_CHECK(!st::LabelCharacters(TextJson(language, "label.")).empty());
        }
        DDMG_CHECK(!st::ValidStepId("") && !st::ValidStepId("hit fire") && !st::ValidStepId(std::string(49, 'a')) && st::ValidStepId("font-zh-CN"));

        // the lines, in the shared format
        st::Report report;
        DDMG_CHECK(report.Add("hit-fire", st::Result::Pass, "1 hit, 1 number") == "SELFTEST DovahDamage hit-fire PASS 1 hit, 1 number");
        DDMG_CHECK(report.Add("hit-fire", st::Result::Fail, "again").empty());
        DDMG_CHECK(report.Add("settings", st::Result::Skip, "DovahHub isn't\ninstalled  ") == "SELFTEST DovahDamage settings SKIP DovahHub isn't installed");
        DDMG_CHECK(report.Add("numbers", st::Result::Fail, "") == "SELFTEST DovahDamage numbers FAIL");
        DDMG_CHECK(report.Count(st::Result::Pass) == 1 && report.Count(st::Result::Fail) == 1 && report.Count(st::Result::Skip) == 1);
        DDMG_CHECK(report.DoneLine(4321) == "SELFTEST DovahDamage DONE pass=1 fail=1 skip=1 ms=4321");
        DDMG_CHECK(report.Missing().size() == st::kSteps.size() - 3 && report.Missing().front() == "hit-physical");
        const auto line = json::parse(st::Report::Json(report.Steps().front()));
        DDMG_CHECK(line["step"] == "hit-fire" && line["result"] == "pass" && line["detail"] == "1 hit, 1 number");
        DDMG_CHECK(!json::parse(st::Report::Json(report.Steps().back())).contains("detail"));
        // details stay on one line and within DovahHub's 200 characters, cut at a whole character
        DDMG_CHECK(st::CleanDetail(std::string(250, 'x')).size() == 200);
        std::string wide;
        for (int i = 0; i < 210; ++i) wide += "\xE6\x97\xA5";
        const auto cut = st::CleanDetail(wide);
        DDMG_CHECK(cut.size() == 600 && cut.substr(597) == "\xE6\x97\xA5");

        // hits against numbers: the 0.4.2 case fails
        DDMG_CHECK(st::HitVerdict("fire", { 0, 0, 0, 0 }, "unknown").result == st::Result::Fail);
        const auto fault = st::HitVerdict("fire", { 3, 3, 0, 0 }, "unknown");
        DDMG_CHECK(fault.result == st::Result::Fail && fault.step == "hit-fire" && fault.detail.find("0.4.2") != std::string::npos);
        DDMG_CHECK(st::HitVerdict("frost", { 2, 2, 2, 1 }, "unknown").result == st::Result::Fail);
        const auto fine = st::HitVerdict("physical", { 1, 1, 1, 1 }, "physical");
        DDMG_CHECK(fine.result == st::Result::Pass && fine.detail == "1 hit, 1 number in the overlay, coloured as physical");
        // a poison's ticks are summed, so fewer numbers than hits still passes
        DDMG_CHECK(st::HitVerdict("poison", { 40, 40, 3, 3 }, "unknown").result == st::Result::Pass);
        DDMG_CHECK(st::NumbersVerdict({ 9, 9, 0, 0 }).detail.starts_with("hits > 0, numbers = 0"));
        DDMG_CHECK(st::NumbersVerdict({ 0, 0, 0, 0 }).result == st::Result::Fail);
        DDMG_CHECK(st::NumbersVerdict({ 9, 9, 5, 5 }).result == st::Result::Pass);

        // the threads the overlay's updates came on
        st::FrameCount frames{ 7, 100, 0, 100, 100, {} };
        DDMG_CHECK(st::ThreadVerdict(frames).result == st::Result::Pass);
        frames = { 7, 0, 250, 250, 240, { 12, 13 } };
        const auto elsewhere = st::ThreadVerdict(frames);
        DDMG_CHECK(elsewhere.result == st::Result::Pass && elsewhere.detail.find("250 on other threads (12, 13)") != std::string::npos);
        DDMG_CHECK(st::ThreadVerdict({ 7, 0, 0, 0, 0, {} }).result == st::Result::Fail);
        DDMG_CHECK(st::ThreadVerdict({ 7, 0, 30, 0, 30, { 12 } }).result == st::Result::Fail);
        // drawn, but the game thread prepared nothing: the numbers would be stale or empty
        const auto unprepared = st::ThreadVerdict({ 7, 0, 30, 30, 0, { 12 } });
        DDMG_CHECK(unprepared.result == st::Result::Fail && unprepared.detail.ends_with("the game thread prepared none"));

        // the font probe: three characters, then U+E000, then the same three in a font the movie lacks
        const std::u32string abc = U"\u0105\u0119\u017C";
        const std::string none = "0,-,-,-,-;0,-,-,-,-;0,-,-,-,-";
        const auto boxed = [](double width, double h) { return std::format("{},1,2,{},{}", width, width - 2, h); };
        const auto answer = [&](std::string a, std::string b, std::string c, std::string missing) {
            return a + ";" + b + ";" + c + ";" + missing + "#" + none;
        };
        DDMG_CHECK(st::ParseGlyphProbe(answer(boxed(9, 12), boxed(9, 12), boxed(8, 15), boxed(11, 16)), 3).has_value());
        DDMG_CHECK(!st::ParseGlyphProbe(answer(boxed(9, 12), boxed(9, 12), boxed(8, 15), boxed(11, 16)), 4).has_value());
        DDMG_CHECK(!st::ParseGlyphProbe("9,-,-,-,-", 1).has_value());
        DDMG_CHECK(st::GlyphVerdict("pl", "DovahDamage Latin", abc, answer(boxed(9, 12), boxed(9, 12), boxed(8, 15), boxed(11, 16))).result == st::Result::Pass);
        // with the bounds, a character drawn exactly as the missing glyph is missing
        const auto boxedMissing = st::GlyphVerdict("pl", "DovahDamage Latin", abc, answer(boxed(9, 12), boxed(11, 16), boxed(8, 15), boxed(11, 16)));
        DDMG_CHECK(boxedMissing.result == st::Result::Fail && boxedMissing.step == "font-pl" && boxedMissing.detail.find("\xC4\x99") != std::string::npos);
        // without them, the same width as the missing glyph can't be told apart (CJK glyphs all share one)
        DDMG_CHECK(st::GlyphVerdict("ja", "DovahDamage JP", abc, answer("22,-,-,-,-", "22,-,-,-,-", "22,-,-,-,-", "22,-,-,-,-")).result == st::Result::Skip);
        // unless a missing glyph draws nothing
        DDMG_CHECK(st::GlyphVerdict("ja", "DovahDamage JP", abc, answer("22,-,-,-,-", "22,-,-,-,-", "22,-,-,-,-", "0,-,-,-,-")).result == st::Result::Pass);
        DDMG_CHECK(st::GlyphVerdict("ja", "DovahDamage JP", abc, answer("22,-,-,-,-", "0,-,-,-,-", "22,-,-,-,-", "0,-,-,-,-")).result == st::Result::Fail);
        // nothing at all: the font isn't in the movie
        DDMG_CHECK(st::GlyphVerdict("ko", "DovahDamage KR", abc, answer("0,-,-,-,-", "0,-,-,-,-", "0,-,-,-,-", "0,-,-,-,-")).detail.starts_with("nothing drew"));
        // the same as a font the movie doesn't have: a stand-in drew them
        const auto standIn = st::GlyphVerdict("tr", "DovahDamage Latin", abc, "9,-,-,-,-;8,-,-,-,-;7,-,-,-,-;0,-,-,-,-#9,-,-,-,-;8,-,-,-,-;7,-,-,-,-");
        DDMG_CHECK(standIn.result == st::Result::Fail && standIn.detail.find("wasn't used") != std::string::npos);
        DDMG_CHECK(st::GlyphVerdict("zh-CN", "DovahDamage SC", abc, "").detail.find("didn't answer") != std::string::npos);
        DDMG_CHECK(st::LabelCharacters(R"({"label.a":"AB A","label.b":"\u65E5B"})") == U"AB\u65E5");
        DDMG_CHECK(st::Utf8(U"a\u0105\u65E5") == "a\xC4\x85\xE6\x97\xA5");

        // the stats API's view of the test fight
        DDMG_CHECK(st::ApiVerdict({}, 3).result == st::Result::Fail);
        DDMG_CHECK(st::ApiVerdict({ true, true, 5, 90.0, 5, 5 }, 5).result == st::Result::Pass);
        DDMG_CHECK(st::ApiVerdict({ true, true, 5, 90.0, 5, 0 }, 5).result == st::Result::Fail);
        DDMG_CHECK(st::ApiVerdict({ true, false, 0, 0.0, 0, 0 }, 5).result == st::Result::Fail);
        DDMG_CHECK(st::ApiVerdict({ true, false, 0, 0.0, 0, 0 }, 0).result == st::Result::Skip);

        // bSelfTest: off unless asked, read from the INI, and on the Settings page
        DDMG_CHECK(!Config::Defaults().selfTest);
        const auto ini = std::filesystem::temp_directory_path() / "dovahdamage-dda14.ini";
        std::ofstream(ini, std::ios::binary) << "[Debug]\nbSelfTest = true\n";
        DDMG_CHECK(Config::Load(ini).selfTest);
        std::filesystem::remove(ini);
        DDMG_CHECK(OptionValue(Config::Defaults(), "bSelfTest") == "false");
    }
    {
        // DDA-15: the game thread hands the overlay whole snapshots through a triple buffer
        TripleBuffer<int> buffer;
        DDMG_CHECK(buffer.Latest() == 0 && buffer.Published() == 0);
        buffer.Back() = 1;
        buffer.Publish();
        buffer.Back() = 2;
        buffer.Publish();
        // the reader gets the newest, and keeps it until there's a newer one
        DDMG_CHECK(buffer.Latest() == 2 && buffer.Latest() == 2 && buffer.Published() == 2);
        buffer.Back() = 3;
        buffer.Publish();
        DDMG_CHECK(buffer.Latest() == 3);

        // one thread writing, one reading: every value read is one that was published whole, in order
        struct Pair
        {
            std::uint64_t a{};
            std::uint64_t b{};
        };
        TripleBuffer<Pair> pairs;
        std::atomic<bool> stop{ false };
        std::atomic<bool> torn{ false };
        std::atomic<bool> backwards{ false };
        std::thread reader([&] {
            std::uint64_t last = 0;
            while (!stop.load()) {
                const auto value = pairs.Latest();
                if (value.b != value.a * 3) torn = true;
                if (value.a < last) backwards = true;
                last = value.a;
            }
        });
        for (std::uint64_t i = 1; i <= 200000; ++i) {
            auto& back = pairs.Back();
            back.a = i;
            back.b = i * 3;
            pairs.Publish();
        }
        stop = true;
        reader.join();
        DDMG_CHECK(!torn && !backwards && pairs.Latest().a == 200000);

        // what the overlay does to its movie for a snapshot
        using namespace dovah::core::overlay;
        Snapshot snapshot;
        Drawn drawn;
        Actions actions;
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 0);
        // a new number: created, then placed
        snapshot.numbers[3] = { 7, 0x1234, "12", "", "", 0xFFFFFF, true, false, 0.5F, 0.5F, 0.0F, 0.0F, 1.0F, 1.0F };
        snapshot.marker.visible = true;
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 3);
        DDMG_CHECK(actions.list[0].step == Step::Create && actions.list[0].slot == 3);
        DDMG_CHECK(actions.list[1].step == Step::Place && actions.list[1].slot == 3);
        DDMG_CHECK(actions.list[2].step == Step::ShowMarker);
        DDMG_CHECK(drawn.serial[3] == 7 && drawn.marker);
        // the same number next frame: placed again, not created again
        snapshot.marker.visible = false;
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 2 && actions.list[0].step == Step::Place && actions.list[1].step == Step::HideMarker && !drawn.marker);
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 1);
        // too far away: hidden, still in the movie
        snapshot.numbers[3].visible = false;
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 1 && actions.list[0].step == Step::Hide);
        // a newer number takes the slot: created again, no remove needed
        snapshot.numbers[3].serial = 8;
        snapshot.numbers[3].visible = true;
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 2 && actions.list[0].step == Step::Create && drawn.serial[3] == 8);
        // gone (expired, a clear, a load, the map): removed once
        snapshot.numbers[3].serial = 0;
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 1 && actions.list[0].step == Step::Remove && drawn.serial[3] == 0);
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 0);
        // a skipped snapshot loses nothing: the plan compares with what the movie holds, not the last frame
        for (std::size_t i = 0; i < kSlots; ++i) snapshot.numbers[i] = { static_cast<std::uint32_t>(100 + i), 1, "5", "", "", 0, true };
        snapshot.marker.visible = true;
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == kSlots * 2 + 1);
        for (auto& number : snapshot.numbers) number.serial = 0;
        snapshot.marker.visible = false;
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == kSlots + 1 && actions.list[kSlots].step == Step::HideMarker);
    }
    {
        // DDA-16: the elemental split, from a spell's own effects
        const std::array<EffectInfo, 3> firebolt{ { { true, Resist::Fire, 0.0F }, { false, Resist::None, 0.0F }, { false, Resist::None, 15.0F } } };
        DDMG_CHECK(ElementOf(firebolt) == DamageType::Fire && DamageSeconds(firebolt) == 0.0F);
        const std::array<EffectInfo, 1> spit{ { { true, Resist::Poison, 5.0F } } };
        DDMG_CHECK(ElementOf(spit) == DamageType::Poison && DamageSeconds(spit) == 5.0F);
        // two elements, no damage, or damage only Magic Resistance stops: no element
        const std::array<EffectInfo, 2> mixed{ { { true, Resist::Fire, 0.0F }, { true, Resist::Frost, 0.0F } } };
        DDMG_CHECK(ElementOf(mixed) == DamageType::Unknown);
        const std::array<EffectInfo, 1> calm{ { { false, Resist::Fire, 0.0F } } };
        DDMG_CHECK(ElementOf(calm) == DamageType::Unknown);
        const std::array<EffectInfo, 1> plain{ { { true, Resist::None, 0.0F } } };
        DDMG_CHECK(ElementOf(plain) == DamageType::Unknown);
        const std::array<EffectInfo, 1> disease{ { { true, Resist::Other, 0.0F } } };
        DDMG_CHECK(ElementOf(disease) == DamageType::Unknown);

        ElementTable table;
        DDMG_CHECK(table.Find(0x12FD0).type == DamageType::Unknown && !table.Ready());
        table.Build({ { 0x2B96C, { DamageType::Frost, 0.0F } }, { 0x12FD0, { DamageType::Fire, 0.0F } }, { 0x12EB7, { DamageType::Physical, 0.0F } },
                      { 0x12FD0, { DamageType::Shock, 0.0F } } });
        DDMG_CHECK(table.Ready() && table.Size() == 3);
        DDMG_CHECK(table.Find(0x12FD0).type == DamageType::Fire && table.Find(0x2B96C).type == DamageType::Frost);
        DDMG_CHECK(table.Find(0x12EB7).type == DamageType::Physical && table.Find(0x1).type == DamageType::Unknown && table.Find(0).type == DamageType::Unknown);

        // a damage-over-time tick takes its element only from one matching hit still running
        DamageOverTime ticks;
        const auto t0 = Clock::now();
        const auto ms = [](int n) { return std::chrono::milliseconds(n); };
        DDMG_CHECK(ticks.Inherit(1, 2, t0) == DamageType::Unknown);
        // a poison spell whose own effect runs 4.5 s (and half a second for the last tick)
        ticks.Note(1, 2, DamageType::Poison, t0, 4.5F);
        DDMG_CHECK(ticks.Inherit(1, 2, t0 + std::chrono::seconds(3)) == DamageType::Poison);
        DDMG_CHECK(ticks.Inherit(1, 2, t0 + std::chrono::seconds(6)) == DamageType::Unknown);
        DDMG_CHECK(ticks.Inherit(1, 3, t0) == DamageType::Unknown && ticks.Inherit(9, 2, t0) == DamageType::Unknown);
        // two different elements on the same pair: no guessing
        ticks.Note(1, 2, DamageType::Fire, t0, 4.5F);
        DDMG_CHECK(ticks.Inherit(1, 2, t0) == DamageType::Unknown);
        ticks.Clear();
        DDMG_CHECK(ticks.Inherit(1, 2, t0) == DamageType::Unknown);

        // DDA-18: a single fire hit, then a burn with no hit event of its own (the town run's Firebolt)
        ticks.Note(1, 2, DamageType::Fire, t0, 0.0F);
        DDMG_CHECK(ticks.Inherit(1, 2, t0 + ms(30)) == DamageType::Fire);
        DDMG_CHECK(ticks.Inherit(1, 3, t0 + ms(30)) == DamageType::Unknown);   // someone else's tick
        DDMG_CHECK(ticks.Inherit(9, 2, t0 + ms(30)) == DamageType::Unknown);   // on someone else
        // a burn ticking every 30 ms keeps its colour for its 3.6 s
        bool burning = true;
        for (int at = 60; at <= 3600; at += 30) burning = burning && ticks.Inherit(1, 2, t0 + ms(at)) == DamageType::Fire;
        DDMG_CHECK(burning);
        // a gap longer than the linger ends it
        DDMG_CHECK(ticks.Inherit(1, 2, t0 + ms(3600) + kElementLinger + ms(1)) == DamageType::Unknown);
        ticks.Clear();
        // with no tick, the linger runs out on its own
        ticks.Note(1, 2, DamageType::Shock, t0, 0.0F);
        DDMG_CHECK(ticks.Inherit(1, 2, t0 + kElementLinger + ms(1)) == DamageType::Unknown);
        ticks.Clear();
        // a tick that never stops still stops taking the colour at the cap
        ticks.Note(1, 2, DamageType::Fire, t0, 0.0F);
        for (auto at = t0 + ms(100); at < t0 + kElementLingerCap; at += ms(100)) burning = burning && ticks.Inherit(1, 2, at) == DamageType::Fire;
        DDMG_CHECK(burning);
        DDMG_CHECK(ticks.Inherit(1, 2, t0 + kElementLingerCap + ms(1)) == DamageType::Unknown);
        ticks.Clear();
        // a spell whose own effect outlasts the cap keeps its colour for the effect
        ticks.Note(1, 2, DamageType::Frost, t0, 20.0F);
        DDMG_CHECK(ticks.Inherit(1, 2, t0 + std::chrono::seconds(15)) == DamageType::Frost);
        ticks.Clear();
        // a fire hit then a frost hit just after: both linger, so the ticks stay grey
        ticks.Note(1, 2, DamageType::Fire, t0, 0.0F);
        ticks.Note(1, 2, DamageType::Frost, t0 + ms(200), 0.0F);
        DDMG_CHECK(ticks.Inherit(1, 2, t0 + ms(300)) == DamageType::Unknown);
        // and once the fire has run out, the frost alone colours them
        DDMG_CHECK(ticks.Inherit(1, 2, t0 + ms(1100)) == DamageType::Frost);
        ticks.Clear();
        // the 14 Nov self-test: Firebolt with a burn, then Ice Spike from the same caster on the same target. The
        // frost hit has its own event, so it's frost whatever is lingering; the burn's ticks after it are left grey
        const ElementInfo fireHit{ DamageType::Fire, 0.0F };
        const ElementInfo frostHit{ DamageType::Frost, 0.0F };
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, true, fireHit, t0) == DamageType::Fire);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, false, {}, t0 + ms(500)) == DamageType::Fire);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, true, frostHit, t0 + ms(900)) == DamageType::Frost);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, false, {}, t0 + ms(950)) == DamageType::Unknown);
        ticks.Clear();
        // fire, then frost, then shock, on one target from one caster: every hit shows its own element, the burn's
        // ticks show fire only until another element lands, and ticks with two elements lingering stay grey
        const ElementInfo shockHit{ DamageType::Shock, 0.0F };
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, true, fireHit, t0) == DamageType::Fire);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, false, {}, t0 + ms(30)) == DamageType::Fire);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, true, frostHit, t0 + ms(400)) == DamageType::Frost);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, false, {}, t0 + ms(430)) == DamageType::Unknown);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, true, shockHit, t0 + ms(800)) == DamageType::Shock);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, true, shockHit, t0 + ms(830)) == DamageType::Shock);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, false, {}, t0 + ms(860)) == DamageType::Unknown);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, true, fireHit, t0 + ms(900)) == DamageType::Fire);
        // once the others have run out, the last hit's element (the fire at 900 ms) alone colours the ticks
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, false, {}, t0 + ms(1850)) == DamageType::Fire);
        ticks.Clear();
        // the same with the hits spaced out, as the self-test now runs them: each step's ticks take its element
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, true, fireHit, t0) == DamageType::Fire);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, false, {}, t0 + ms(500)) == DamageType::Fire);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, true, frostHit, t0 + ms(3000)) == DamageType::Frost);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, false, {}, t0 + ms(3500)) == DamageType::Frost);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, true, shockHit, t0 + ms(6000)) == DamageType::Shock);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, false, {}, t0 + ms(6500)) == DamageType::Shock);
        // another caster's fire on the same target lends nothing to this caster's ticks
        DDMG_CHECK(ElementForDamage(ticks, 1, 3, true, fireHit, t0 + ms(6600)) == DamageType::Fire);
        DDMG_CHECK(ElementForDamage(ticks, 1, 2, false, {}, t0 + ms(6700)) == DamageType::Shock);
        ticks.Clear();
        // which hit event a damage call may take: same target, and the same attacker when the event names one
        static_assert(EventFits(1, 2, 1, 2));
        static_assert(!EventFits(1, 3, 1, 2));   // another actor's fire event, a moment before the player's shock
        static_assert(!EventFits(9, 2, 1, 2));
        static_assert(EventFits(1, 0, 1, 2));    // an event with no attacker (a trap) still fits
        static_assert(!EventFits(1, 2, 1, 0));   // damage with no attacker doesn't take an actor's event
        // a hit whose event names something with no element stays unknown, and starts no linger
        DDMG_CHECK(ElementForDamage(ticks, 7, 2, true, ElementInfo{ DamageType::Unknown, 0.0F }, t0) == DamageType::Unknown);
        DDMG_CHECK(ElementForDamage(ticks, 7, 2, false, {}, t0 + ms(100)) == DamageType::Unknown);
        // nor does a weapon's physical hit: the ticks after a sword stay unknown
        DDMG_CHECK(ElementForDamage(ticks, 8, 2, true, ElementInfo{ DamageType::Physical, 0.0F }, t0) == DamageType::Physical);
        DDMG_CHECK(ElementForDamage(ticks, 8, 2, false, {}, t0 + ms(100)) == DamageType::Unknown);
        ticks.Clear();

        // healing: a rise that isn't the maximum going up
        DDMG_CHECK(HealthGain(50.0F, 100.0F, 80.0F, 100.0F) == 30.0F);
        DDMG_CHECK(HealthGain(50.0F, 100.0F, 70.0F, 120.0F) == 0.0F);
        DDMG_CHECK(HealthGain(50.0F, 100.0F, 90.0F, 120.0F) == 20.0F);
        DDMG_CHECK(HealthGain(80.0F, 100.0F, 50.0F, 100.0F) == 0.0F);
        HealingTracker healing;
        const auto window = std::chrono::milliseconds(500);
        // the first sample only sets where it starts
        DDMG_CHECK(healing.Sample(7, 50.0F, 100.0F, true, t0, window, 5.0F) == 0.0F);
        // a heal is summed over the window, then shown once
        DDMG_CHECK(healing.Sample(7, 60.0F, 100.0F, true, t0 + std::chrono::milliseconds(100), window, 5.0F) == 0.0F);
        DDMG_CHECK(healing.Sample(7, 75.0F, 100.0F, true, t0 + std::chrono::milliseconds(300), window, 5.0F) == 0.0F);
        const float healed = healing.Sample(7, 75.0F, 100.0F, true, t0 + std::chrono::milliseconds(650), window, 5.0F);
        DDMG_CHECK(healed > 24.9F && healed < 25.1F);
        DDMG_CHECK(healing.Sample(7, 75.0F, 100.0F, true, t0 + std::chrono::milliseconds(700), window, 5.0F) == 0.0F);
        // regeneration under the minimum stays quiet
        DDMG_CHECK(healing.Sample(7, 76.0F, 100.0F, true, t0 + std::chrono::milliseconds(800), window, 5.0F) == 0.0F);
        DDMG_CHECK(healing.Sample(7, 76.0F, 100.0F, true, t0 + std::chrono::milliseconds(1400), window, 5.0F) == 0.0F);
        // a Fortify Health isn't healing, and the dead don't heal
        DDMG_CHECK(healing.Sample(7, 96.0F, 120.0F, true, t0 + std::chrono::milliseconds(2000), window, 5.0F) == 0.0F);
        DDMG_CHECK(healing.Sample(7, 96.0F, 120.0F, true, t0 + std::chrono::milliseconds(2600), window, 5.0F) == 0.0F);
        DDMG_CHECK(healing.Sample(7, 120.0F, 120.0F, false, t0 + std::chrono::milliseconds(2700), window, 5.0F) == 0.0F);
        DDMG_CHECK(healing.Sample(7, 120.0F, 120.0F, false, t0 + std::chrono::milliseconds(3300), window, 5.0F) == 0.0F);
        // more actors than it keeps: the one seen longest ago makes room, and starts again when it's back
        for (std::uint32_t i = 100; i < 100 + HealingTracker::kActors; ++i) healing.Sample(i, 10.0F, 10.0F, true, t0 + std::chrono::seconds(4), window, 5.0F);
        DDMG_CHECK(healing.Sample(7, 200.0F, 200.0F, true, t0 + std::chrono::seconds(5), window, 5.0F) == 0.0F);

        // crit labels only from a last-hit record that names this hit
        LastHitFacts facts{ 0x11, 0x22, 0x12EB7, 18.0F, 1.0F, 2.0F, 3.0F, kHitCritical };
        DDMG_CHECK(MatchLastHit(facts, 0x11, 0x22, 0x12EB7, nullptr) == LastHitMatch::Matched);
        DDMG_CHECK(MatchLastHit(facts, 0x11, 0x22, 0, nullptr) == LastHitMatch::NoWeapon);
        DDMG_CHECK(MatchLastHit(facts, 0x12, 0x22, 0x12EB7, nullptr) == LastHitMatch::OtherHit);
        DDMG_CHECK(MatchLastHit(facts, 0x11, 0x23, 0x12EB7, nullptr) == LastHitMatch::OtherHit);
        DDMG_CHECK(MatchLastHit(facts, 0x11, 0x22, 0x13135, nullptr) == LastHitMatch::OtherHit);
        // the record an earlier number used isn't read again; a new hit's record is
        DDMG_CHECK(MatchLastHit(facts, 0x11, 0x22, 0x12EB7, &facts) == LastHitMatch::Stale);
        auto next = facts;
        next.x = 5.0F;
        DDMG_CHECK(MatchLastHit(next, 0x11, 0x22, 0x12EB7, &facts) == LastHitMatch::Matched);
        // the log names every outcome, and logs the first hits of a session whatever bDebugLogging says
        DDMG_CHECK(std::string_view(LastHitMatchName(LastHitMatch::Matched)) == "matched" &&
               std::string_view(LastHitMatchName(LastHitMatch::OtherHit)) == "another hit" &&
               std::string_view(LastHitMatchName(LastHitMatch::Stale)) == "already used" && kLastHitLogFirst == 50);

        // crowds: stacking, shrinking, merging and making room
        using namespace dovah::core::crowd;
        DDMG_CHECK(StackAlpha(0) == 1.0F && StackAlpha(1) > 0.84F && StackAlpha(1) < 0.86F && StackAlpha(9) == kStackFadeFloor);
        DDMG_CHECK(DistanceScale(0.0F, 5000.0F) == 1.0F && DistanceScale(5000.0F, 5000.0F) == 0.65F && DistanceScale(2500.0F, 5000.0F) > 0.82F);
        DDMG_CHECK(DistanceScale(9000.0F, 5000.0F) == 0.65F && DistanceScale(100.0F, 0.0F) == 1.0F);
        struct Slot
        {
            bool live{};
            std::uint32_t target{};
            std::uint32_t kind{};
            bool mine{};
            int born{};
        };
        std::array<Slot, 6> slots{ { { true, 1, 4, true, 1 }, { true, 1, 4, true, 3 }, { true, 1, 6, true, 2 }, { true, 2, 4, false, 0 }, {}, {} } };
        const auto live = [](const Slot& s) { return s.live; };
        const auto target = [](const Slot& s) { return s.target; };
        const auto kind = [](const Slot& s) { return s.kind; };
        const auto born = [](const Slot& s) { return s.born; };
        const auto mine = [](const Slot& s) { return s.mine; };
        // target 1 shows 3: at a cap of 3 a hit of kind 4 joins the newest kind-4 number; under the cap it's a new number
        DDMG_CHECK(MergeInto(slots, 1, 4, 3, live, target, kind, born) == 1);
        DDMG_CHECK(MergeInto(slots, 1, 4, 4, live, target, kind, born) == -1);
        DDMG_CHECK(MergeInto(slots, 1, 9, 3, live, target, kind, born) == -1);
        // a full screen: the player's own newcomer pushes off the oldest that isn't the player's; others aren't shown
        DDMG_CHECK(GiveWayTo(slots, true, 6, live, mine, born) == -2);
        DDMG_CHECK(GiveWayTo(slots, true, 4, live, mine, born) == 3);
        DDMG_CHECK(GiveWayTo(slots, false, 4, live, mine, born) == -1);
        slots[3].mine = true;
        DDMG_CHECK(GiveWayTo(slots, true, 4, live, mine, born) == -1);

        // the self-test's new verdicts
        namespace st = dovah::core::selftest;
        DDMG_CHECK(st::HitVerdict("fire", { 1, 1, 1, 1 }, "fire", "fire").result == st::Result::Pass);
        const auto wrongColour = st::HitVerdict("fire", { 1, 1, 1, 1 }, "unknown", "fire");
        DDMG_CHECK(wrongColour.result == st::Result::Fail && wrongColour.detail.ends_with("coloured as unknown, not fire"));
        // DDA-19: a hit the step sent itself after the projectile missed still passes, and says so
        st::KindCount sentShock{ 1, 1, 1, 1 };
        sentShock.sent = true;
        const auto sentPass = st::HitVerdict("shock", sentShock, "shock", "shock");
        DDMG_CHECK(sentPass.result == st::Result::Pass && sentPass.detail.find("the projectile missed") != std::string::npos);
        DDMG_CHECK(st::HitVerdict("shock", { 1, 1, 1, 1 }, "shock", "shock").detail.find("missed") == std::string::npos);
        sentShock.hits = 0;
        const auto sentNone = st::HitVerdict("shock", sentShock, "nothing (none queued)", "shock");
        DDMG_CHECK(sentNone.result == st::Result::Fail && sentNone.detail.find("not even the one the step sent") != std::string::npos);
        DDMG_CHECK(st::HealVerdict({ 0, 1, 1, 1 }, "healing").result == st::Result::Pass);
        DDMG_CHECK(st::HealVerdict({ 0, 0, 0, 0 }, "nothing (none queued)").result == st::Result::Fail);
        DDMG_CHECK(st::HealVerdict({ 0, 1, 0, 0 }, "healing").result == st::Result::Fail);
        DDMG_CHECK(st::HealVerdict({ 0, 1, 1, 1 }, "unknown").result == st::Result::Fail);

        // DDA-20: shock, then a heal, on one target (the 14 Nov rerun). The heal step's first counted number is the
        // heal, whatever shock lands on the skeever meanwhile, from the player or from anyone else
        {
            struct Queued
            {
                st::Source source;
                DamageType type;
                std::string_view text;
            };
            constexpr std::array<Queued, 5> healStep{ {
                { st::Source::OtherDamage, DamageType::Shock, "7" },    // another actor's shock, queued first
                { st::Source::PlayerDamage, DamageType::Shock, "1" },   // the player's last shock tick
                { st::Source::Healing, DamageType::Healing, "+60" },    // the heal
                { st::Source::OtherDamage, DamageType::Shock, "8" },
                { st::Source::OtherDamage, DamageType::Unknown, "9" },
            } };
            std::optional<DamageType> first;
            std::uint32_t queued = 0;
            std::uint32_t drawn = 0;
            for (const auto& number : healStep) {
                if (st::CountsFor(true, number.source)) {
                    ++queued;
                    if (!first) first = number.type;
                }
                if (st::DrawnCountsFor(true, number.text)) ++drawn;
            }
            DDMG_CHECK(first == DamageType::Healing && queued == 1 && drawn == 1);
            DDMG_CHECK(st::HealVerdict({ 0, queued, drawn, drawn }, "healing").result == st::Result::Pass);
            // and a damage step counts only the player's damage, never a heal drawn on the skeever
            DDMG_CHECK(st::CountsFor(false, st::Source::PlayerDamage) && !st::CountsFor(false, st::Source::OtherDamage) &&
                   !st::CountsFor(false, st::Source::Healing));
            DDMG_CHECK(st::DrawnCountsFor(false, "22") && !st::DrawnCountsFor(false, "+60") && !st::DrawnCountsFor(true, "") &&
                   !st::DrawnCountsFor(true, "60"));
            // the shock before it lingers for that attacker's ticks, which a heal never goes through
            DamageOverTime shocked;
            const ElementInfo shockFirst{ DamageType::Shock, 0.0F };
            DDMG_CHECK(ElementForDamage(shocked, 1, 2, true, shockFirst, t0) == DamageType::Shock);
            DDMG_CHECK(ElementForDamage(shocked, 1, 2, false, {}, t0 + std::chrono::milliseconds(100)) == DamageType::Shock);
            // a heal is drawn in the healing colour, never an element's
            const Colour healColour{ 1, 2, 3, 255 };
            const Colour shock{ 9, 9, 9, 255 };
            DDMG_CHECK(ColourFor(DamageType::Healing, {}, {}, {}, shock, {}, healColour, {}).ToARGB() == healColour.ToARGB());
        }
        DDMG_CHECK(st::CritVerdict({ 2, 1, 1, 0 }).result == st::Result::Pass);
        DDMG_CHECK(st::CritVerdict({ 1, 1, 0, 0 }).result == st::Result::Skip);
        DDMG_CHECK(st::CritVerdict({ 0, 0, 0, 0 }).result == st::Result::Skip);

        // DDA-21: the cleanup's part about combat. The run draws no one into a fight and leaves none.
        {
            // the hoped-for run: no fight at all, everyone out of combat at once
            const auto quiet = st::CombatCleanup({});
            DDMG_CHECK(quiet.problems.empty() && quiet.note.empty() && quiet.done == "party out of combat");
            // the 14 Nov 06:34 run (0.4.13): the Firebolt's hit put the player's side and the skeever in combat, the
            // test ended it, no one else was drawn in. That passes, and says so (0.4.13 failed it on hostility)
            st::CombatCount fireboltRun;
            fireboltRun.fights = 1;
            const auto ended = st::CombatCleanup(fireboltRun);
            DDMG_CHECK(ended.problems.empty() && ended.done == "party out of combat" && ended.note == "1 fight on the skeever ended by the test");
            fireboltRun.fights = 4;
            DDMG_CHECK(st::CombatCleanup(fireboltRun).note == "4 fights on the skeever ended by the test");
            // the 14 Nov 05:54 run (0.4.12), had the guard been there: followers drawn in fails, even once stopped
            st::CombatCount drawn;
            drawn.fights = 1;
            drawn.drawnIn = 7;
            const auto followers = st::CombatCleanup(drawn);
            DDMG_CHECK(followers.problems.size() == 1 && followers.problems[0] == "7 actors drawn into a fight with the skeever (stopped); it should draw no one in");
            drawn.drawnIn = 1;
            DDMG_CHECK(st::CombatCleanup(drawn).problems[0].starts_with("1 actor drawn into"));
            // the 14 Nov 15:03 run (0.4.14): 000846DC was already in a fight nearby (000DC54E hit it before the skeever
            // drew anyone) and kept turning on the skeever. Not the test's doing: noted, not failed
            st::CombatCount bystander;
            bystander.fights = 3;
            bystander.nearby = 1;
            const auto nearby = st::CombatCleanup(bystander);
            DDMG_CHECK(nearby.problems.empty() && nearby.done == "party out of combat");
            DDMG_CHECK(nearby.note == "3 fights on the skeever ended by the test; 1 actor fighting nearby turned on the skeever (stopped; not the test's)");
            bystander.drawnIn = 1;  // someone the test did draw in still fails, beside a bystander
            DDMG_CHECK(st::CombatCleanup(bystander).problems.size() == 1);
            // still fighting something else after the wait: said, not failed
            st::CombatCount elsewhere;
            elsewhere.playerFighting = true;
            elsewhere.followersFighting = 3;
            elsewhere.fightingBefore = true;
            elsewhere.waitedMs = 10000;
            const auto other = st::CombatCleanup(elsewhere);
            DDMG_CHECK(other.problems.empty() && other.done.empty());
            DDMG_CHECK(other.note == "still in combat after 10 s with something else: the player and 3 followers (in combat before the test)");
            elsewhere.playerFighting = false;
            elsewhere.followersFighting = 1;
            elsewhere.fightingBefore = false;
            elsewhere.fights = 2;
            DDMG_CHECK(st::CombatCleanup(elsewhere).note == "2 fights on the skeever ended by the test; still in combat after 10 s with something else: 1 follower");
            // a fight still on the skeever when the wait ran out fails, and isn't called something else
            st::CombatCount stuck;
            stuck.stillOnSkeever = true;
            stuck.playerFighting = true;
            const auto onIt = st::CombatCleanup(stuck);
            DDMG_CHECK(onIt.problems.size() == 1 && onIt.problems[0] == "a fight on the skeever outlasted the 10 s wait" && onIt.note.empty());

            // the line: problems first, then what was done, then the notes, then the hits when they fit
            const std::vector<std::string> cleaned{ "settings put back", "font probe removed", "skeever removed", "party out of combat" };
            const auto pass = st::CleanupDetail({}, cleaned, ended.note, 254);
            DDMG_CHECK(pass.shown == pass.full && pass.shown.size() <= st::kDetailLimit);
            DDMG_CHECK(pass.shown == "settings put back, font probe removed, skeever removed, party out of combat; 1 fight on the skeever ended by the test; "
                                 "not undone: 254 test hits stay in this save's record");
            // the 15:03 run's line, with the bystander: everything but the hits fits, and the hits go to the log
            const auto busy = st::CleanupDetail({}, cleaned, nearby.note, 1254);
            DDMG_CHECK(busy.shown.size() <= st::kDetailLimit && busy.full.size() > st::kDetailLimit && busy.full.starts_with(busy.shown));
            DDMG_CHECK(busy.shown.ends_with("(stopped; not the test's)") && st::CleanDetail(busy.shown) == busy.shown);
            // a problem leads, so DovahHub's cut never takes it (0.4.13's second problem was cut off)
            const auto fail = st::CleanupDetail({ "a fight on the skeever outlasted the 10 s wait" }, { "settings put back" }, {}, 0);
            DDMG_CHECK(fail.shown == "a fight on the skeever outlasted the 10 s wait; settings put back" && fail.full == fail.shown);
            DDMG_CHECK(st::CleanupDetail({}, {}, {}, 0).shown == "nothing to clean up");
            DDMG_CHECK(st::CleanupDetail({}, {}, {}, 1).shown == "nothing to clean up; not undone: 1 test hit stays in this save's record");
            static_assert(st::kCalmSeconds > 0.0 && st::kCalmSeconds < st::kBudgetSeconds);
        }

        // DDA-22: a fight's place, by the first that exists (the live 0.4.14 Fights tab showed "Somewhere")
        {
            const PlaceWords english{ Text(Language::English, "place.near"), Text(Language::English, "place.nearOnly"),
                                      Text(Language::English, "place.wilds") };
            PlaceFacts wilds;
            wilds.marker = "Riverwood";
            wilds.hold = "Whiterun Hold";
            wilds.world = "Skyrim";
            wilds.tamriel = true;
            // 3. the nearest map marker and its hold, the PO's example
            DDMG_CHECK(PlaceName(wilds, english) == "Near Riverwood, Whiterun Hold");
            // 1. the location wins over everything, 2. the cell's own name over the map
            PlaceFacts named = wilds;
            named.location = "Western Watchtower";
            named.cell = "Whiterun Watchtower";
            DDMG_CHECK(PlaceName(named, english) == "Western Watchtower");
            named.location.clear();
            DDMG_CHECK(PlaceName(named, english) == "Whiterun Watchtower");
            named.cell = "   ";  // spaces are no name
            DDMG_CHECK(PlaceName(named, english) == "Near Riverwood, Whiterun Hold");
            // 4. no marker: the hold's wilds; outside Tamriel, the worldspace
            PlaceFacts noMarker = wilds;
            noMarker.marker.clear();
            DDMG_CHECK(PlaceName(noMarker, english) == "Wilds of Whiterun Hold");
            PlaceFacts solstheim;
            solstheim.world = "Solstheim";
            DDMG_CHECK(PlaceName(solstheim, english) == "Solstheim");
            solstheim.marker = "Raven Rock";
            DDMG_CHECK(PlaceName(solstheim, english) == "Near Raven Rock, Solstheim");
            // Tamriel's name is no region: a marker with no hold is just "Near ..."; with neither, nothing
            PlaceFacts tamriel;
            tamriel.world = "Skyrim";
            tamriel.tamriel = true;
            DDMG_CHECK(PlaceName(tamriel, english).empty());
            tamriel.marker = "Riverwood";
            DDMG_CHECK(PlaceName(tamriel, english) == "Near Riverwood");
            // 5. nothing known: empty, which the page shows as "Unknown place" in its own language. Never "Somewhere"
            DDMG_CHECK(PlaceName({}, english).empty());
            DDMG_CHECK(Text(Language::English, "page.unknownPlace") == "Unknown place");
            for (const auto language : kLanguages) {
                const PlaceWords words{ Text(language, "place.near"), Text(language, "place.nearOnly"), Text(language, "place.wilds") };
                const auto near = PlaceName(wilds, words);
                DDMG_CHECK(near.find("Riverwood") != std::string::npos && near.find("Whiterun Hold") != std::string::npos && near.find('{') == std::string::npos);
                DDMG_CHECK(PlaceName(noMarker, words).find("Whiterun Hold") != std::string::npos);
                DDMG_CHECK(Text(language, "page.unknownPlace") != "page.unknownPlace" && Text(language, "page.somewhere") == "page.somewhere");
            }
            // the Chinese order puts the hold first
            DDMG_CHECK(PlaceName(wilds, { Text(Language::ChineseSimplified, "place.near"), {}, {} }).starts_with("Whiterun Hold"));
        }

        // the new settings: read from the INI, kept in range
        const auto ini = std::filesystem::temp_directory_path() / "dovahdamage-dda16.ini";
        std::ofstream(ini, std::ios::binary) << "[Display]\nfMinimumHealing = 12\nbScaleWithDistance = false\n[General]\nbShowHealing = false\n";
        const auto loaded = Config::Load(ini);
        DDMG_CHECK(loaded.minimumHealing == 12.0F && !loaded.scaleWithDistance && !loaded.showHealing);
        std::filesystem::remove(ini);
        auto wild = Config::Defaults();
        wild.minimumHealing = -3.0F;
        DDMG_CHECK(!wild.Validate() && wild.Sanitised().minimumHealing == Config::Defaults().minimumHealing);
        DDMG_CHECK(OptionValue(Config::Defaults(), "fMinimumHealing") == "5" || OptionValue(Config::Defaults(), "fMinimumHealing") == "5.0");
    }
    {
        // DDA-34: nan and inf never become settings, bad hex never becomes a colour, and keys match in any case
        const auto ini = std::filesystem::temp_directory_path() / "dovahdamage-dda34.ini";
        std::ofstream(ini, std::ios::binary) << "[Display]\nfOpacity = nan\nfFontSize = inf\nfOffsetX = -inf\nfAggregationWindowMs = NaN\n"
                                                 "sFireColour = 1G2G3G\nsFrostColour = #12ZZ56\n[General]\nbenabled = false\nFFADEDURATION = 0.25\n";
        const auto loaded = Config::Load(ini);
        const auto defaults = Config::Defaults();
        DDMG_CHECK(loaded.opacity == defaults.opacity && loaded.fontSize == defaults.fontSize && loaded.offsetX == defaults.offsetX);
        DDMG_CHECK(loaded.aggregationWindowMs == defaults.aggregationWindowMs);
        DDMG_CHECK(loaded.fire.ToARGB() == defaults.fire.ToARGB() && loaded.frost.ToARGB() == defaults.frost.ToARGB());
        DDMG_CHECK(!loaded.enabled && loaded.fadeDurationSeconds == 0.25F);
        DDMG_CHECK(loaded.Validate());
        std::filesystem::remove(ini);

        // and a NaN or infinity set some other way fails Validate, and Sanitised puts the default back
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();
        const auto bad = [&](auto change) {
            auto config = Config::Defaults();
            change(config);
            DDMG_CHECK(!config.Validate());
            DDMG_CHECK(config.Sanitised().Validate());
        };
        bad([&](Config& c) { c.opacity = nan; });
        bad([&](Config& c) { c.aggregationWindowMs = nan; });
        bad([&](Config& c) { c.aggregationWindowMs = inf; });
        bad([&](Config& c) { c.hitMarkerStartScale = nan; });
        bad([&](Config& c) { c.hitMarkerDurationSeconds = nan; });
        bad([&](Config& c) { c.hitMarkerSize = inf; });
        bad([&](Config& c) { c.fadeDurationSeconds = nan; });
        bad([&](Config& c) { c.fadeDurationSeconds = inf; });
        bad([&](Config& c) { c.minimumDamage = nan; });
        bad([&](Config& c) { c.minimumHealing = nan; });
        bad([&](Config& c) { c.smallDamageWindowMs = nan; });
        bad([&](Config& c) { c.fontSize = inf; });
        bad([&](Config& c) { c.displayDurationSeconds = inf; });
        bad([&](Config& c) { c.renderDistance = inf; });
        bad([&](Config& c) { c.offsetX = nan; });
        bad([&](Config& c) { c.offsetY = inf; });
        bad([&](Config& c) { c.offsetZ = -inf; });
        bad([&](Config& c) { c.massiveDamageThreshold = inf; });
        auto offsets = Config::Defaults();
        offsets.offsetX = nan;
        offsets.offsetZ = inf;
        const auto fixed = offsets.Sanitised();
        DDMG_CHECK(fixed.offsetX == Config::Defaults().offsetX && fixed.offsetZ == Config::Defaults().offsetZ);
    }
    {
        // DDA-33: a value inside the page's rounding slack is put back inside the range and saved, never refused
        const auto apply = [](std::string_view payload, Config& config) {
            HubSettingChange change;
            const auto error = ApplyHubSetting(payload, config, change);
            return std::pair{ error, change };
        };
        auto config = Config::Defaults();
        auto [error, change] = apply(R"({"key":"fOpacity","value":1.0005})", config);
        DDMG_CHECK(error.empty() && config.opacity == 1.0F && change.iniValue == "1");
        std::tie(error, change) = apply(R"({"key":"fHitMarkerStartScale","value":0.9995})", config);
        DDMG_CHECK(error.empty() && config.hitMarkerStartScale == 1.0F && config.Validate());
        std::tie(error, change) = apply(R"({"key":"fFadeDuration","value":-0.0005})", config);
        DDMG_CHECK(error.empty() && config.fadeDurationSeconds == 0.0F && change.iniValue == "0");
        // beyond the slack it's still refused, and nothing changes
        const auto before = config;
        std::tie(error, change) = apply(R"({"key":"fOpacity","value":1.01})", config);
        DDMG_CHECK(error == "out of range" && config.opacity == before.opacity);
    }
    {
        using namespace std::chrono_literals;
        // DDA-30: a merged hit keeps CRIT, SNEAK and the newest known body part, in all three merges
        PresentationEvent into = Event(1, 5.0F);
        PresentationEvent from = Event(1, 5.0F);
        from.critical = true;
        from.part = BodyPart::Head;
        MergeLabels(into, from);
        DDMG_CHECK(into.critical && !into.sneak && into.part == BodyPart::Head);
        PresentationEvent unknown = Event(1, 5.0F);
        unknown.sneak = true;
        MergeLabels(into, unknown);
        DDMG_CHECK(into.critical && into.sneak && into.part == BodyPart::Head);

        // the aggregator: a sneak hit with a part joins a plain one, and its labels stay
        Aggregator aggregator(8);
        auto first = Event(1, 10.0F);
        auto second = Event(1, 12.0F);
        second.timestamp = first.timestamp + 50ms;
        second.sneak = true;
        second.part = BodyPart::Leg;
        DDMG_CHECK(aggregator.Enqueue(first) && aggregator.Enqueue(second));
        AggregationResult out[4]{};
        DDMG_CHECK(aggregator.Flush(second.timestamp, AggregationMode::Target, 150ms, 4, out, 4) == 1);
        DDMG_CHECK(out[0].event.amount == 22.0F && out[0].event.sneak && out[0].event.part == BodyPart::Leg);
        DDMG_CHECK(out[0].event.timestamp == second.timestamp);

        // out of order: the older hit queued second still joins when the two are close, and the time stays the newer one's
        auto late = Event(2, 4.0F);
        auto early = Event(2, 6.0F);
        early.timestamp = late.timestamp - 40ms;
        DDMG_CHECK(aggregator.Enqueue(late) && aggregator.Enqueue(early));
        // flushed long after both, which the old age (now - candidate) would have counted as too old to join
        DDMG_CHECK(aggregator.Flush(late.timestamp + 5s, AggregationMode::Target, 150ms, 4, out, 4) == 1);
        DDMG_CHECK(out[0].event.amount == 10.0F && out[0].event.timestamp == late.timestamp);
        // and two hits far apart, out of order, stay apart
        auto lateApart = Event(3, 4.0F);
        auto earlyApart = Event(3, 6.0F);
        earlyApart.timestamp = lateApart.timestamp - 400ms;
        DDMG_CHECK(aggregator.Enqueue(lateApart) && aggregator.Enqueue(earlyApart));
        DDMG_CHECK(aggregator.Flush(lateApart.timestamp, AggregationMode::Target, 150ms, 4, out, 4) == 2);

        // the tick buckets: a small CRIT hit with a part keeps both when it's summed
        TickAccumulator ticks;
        auto tick = Event(4, 0.4F);
        auto crit = Event(4, 0.4F);
        crit.critical = true;
        crit.part = BodyPart::Arm;
        DDMG_CHECK(ticks.Add(tick) && ticks.Add(crit) && ticks.ActiveBuckets() == 1);
        std::array<PresentationEvent, 4> released{};
        DDMG_CHECK(ticks.Collect(tick.timestamp + 600ms, 500ms, 0.5F, 2000ms, released.data(), released.size()) == 1);
        DDMG_CHECK(released[0].critical && released[0].part == BodyPart::Arm && released[0].amount > 0.79F);
    }
    {
        using namespace std::chrono_literals;
        // DDA-36: combat begins just before midnight, the first blow lands just after; the fight counts on the new day
        History history;
        const auto t0 = Clock::now();
        const auto at = [&](std::chrono::milliseconds offset, double days) { return GameMoment{ days, "", "Riverwood", t0 + offset }; };
        StatHit blow;
        blow.target = 0x100;
        blow.attacker = 0x14;
        blow.attackerIsPlayer = true;
        blow.amount = 30.0F;
        history.Update(true, at(0ms, 10.999));
        history.Record(blow, at(2s, 11.001));
        history.Update(false, at(3s, 11.001));
        history.Update(false, at(9s, 11.002));
        DDMG_CHECK(history.Fights().size() == 1 && history.Days().size() == 1);
        DDMG_CHECK(history.Days().front().day == 11 && history.Days().front().fights == 1);

        // a fight on a day that has its own entry still counts there, not on a later one
        history.Record(blow, at(20s, 12.5));
        history.Update(false, at(30s, 12.6));
        history.Update(true, at(31s, 11.9));
        history.Record(blow, at(32s, 11.9));
        history.Update(false, at(40s, 11.9));
        DDMG_CHECK(history.Fights().size() == 3);
        const auto day11 = std::ranges::find(history.Days(), 11, &DayTotals::day);
        const auto day12 = std::ranges::find(history.Days(), 12, &DayTotals::day);
        DDMG_CHECK(day11 != history.Days().end() && day11->fights == 2 && day12 != history.Days().end() && day12->fights == 1);
    }
    {
        // DDA-38: the stats API's JSON is always UTF-8: good sequences pass, each bad byte becomes U+FFFD
        DDMG_CHECK(JsonEscape("\xC3\x9C" "ber \xE4\xB8\xAD \xF0\x9F\x90\x89") == "\xC3\x9C" "ber \xE4\xB8\xAD \xF0\x9F\x90\x89");
        DDMG_CHECK(JsonEscape("Caf\xE9") == "Caf\xEF\xBF\xBD");
        DDMG_CHECK(JsonEscape("\xC3") == "\xEF\xBF\xBD");                         // cut short
        DDMG_CHECK(JsonEscape("\xC0\xAF") == "\xEF\xBF\xBD\xEF\xBF\xBD");         // overlong
        DDMG_CHECK(JsonEscape("\xED\xA0\x80") == "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD");  // a surrogate
        DDMG_CHECK(JsonEscape("\xF4\x90\x80\x80").starts_with("\xEF\xBF\xBD"));   // past U+10FFFF
        DDMG_CHECK(JsonEscape("a\"b\\\n") == "a\\\"b\\\\\\n");
        // and a strict reader takes the actors' JSON with such a name in it
        Stats stats;
        StatHit hit;
        hit.target = 0x100;
        hit.attacker = 0x14;
        hit.attackerIsPlayer = true;
        hit.targetName = "Bandit Chie\xE9";
        hit.attackerName = "Prisoner";
        hit.sourceName = "Ebony Bow \xFF";
        hit.amount = 10.0F;
        hit.when = Clock::now();
        stats.Record(hit);
        const auto actors = nlohmann::json::parse(stats.ActorsJson(10, Clock::now()), nullptr, false);
        DDMG_CHECK(!actors.is_discarded());
        const auto target = std::ranges::find_if(actors, [](const auto& actor) { return actor["formId"] == "0x00000100"; });
        DDMG_CHECK(target != actors.end());
        DDMG_CHECK((*target)["name"] == "Bandit Chie\xEF\xBF\xBD");
        DDMG_CHECK((*target)["lastHitSource"] == "Ebony Bow \xEF\xBF\xBD");
    }
    {
        // DDA-31: a new movie starts with nothing drawn; with the drawn record forgotten, a number already showing is
        // created again in it, not only moved (which the new movie would ignore)
        using namespace dovah::core::overlay;
        Snapshot snapshot;
        Drawn drawn;
        Actions actions;
        snapshot.numbers[5] = { 9, 0x1234, "40", "", "", 0xFFFFFF, true, false, 0.5F, 0.5F, 0.0F, 0.0F, 1.0F, 1.0F };
        Plan(snapshot, drawn, actions);
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 1 && actions.list[0].step == Step::Place);
        drawn = {};
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 2 && actions.list[0].step == Step::Create && actions.list[0].slot == 5 && actions.list[1].step == Step::Place);
    }
    {
        // DDA-40: BLOCKED comes last, only when asked for, in the chosen language, and survives a merge
        DDMG_CHECK(FormatLabels(false, false, BodyPart::Unknown, true, true, true, Language::English, true, true) == "BLOCKED");
        DDMG_CHECK(FormatLabels(false, false, BodyPart::Unknown, true, true, true, Language::English, true, false).empty());
        DDMG_CHECK(FormatLabels(true, true, BodyPart::Head, true, true, true, Language::English, true, true) == "HEAD  CRIT  SNEAK  BLOCKED");
        DDMG_CHECK(FormatLabels(false, false, BodyPart::Unknown, true, true, true, Language::French, true, true) == "PAR\xC3\x89");
        PresentationEvent into = Event(1, 5.0F);
        PresentationEvent from = Event(1, 5.0F);
        from.blocked = true;
        MergeLabels(into, from);
        DDMG_CHECK(into.blocked);
        MergeLabels(into, Event(1, 5.0F));
        DDMG_CHECK(into.blocked);
        // all five new options are off by default, so the overlay looks as it did
        const auto defaults = Config::Defaults();
        DDMG_CHECK(!defaults.showBlockedLabels && defaults.emphasisScale == 1.0F && !defaults.markPlayerDamage && !defaults.separateTargets &&
               !defaults.alternateArc);
    }
    {
        // DDA-41: the emphasis factor, its second-reason step and its cap; 1 and NaN are off; the taken mark
        using dovah::core::crowd::EmphasisFactor;
        DDMG_CHECK(EmphasisFactor(false, false, false, false, 1.3F) == 1.0F);
        DDMG_CHECK(EmphasisFactor(true, false, false, false, 1.0F) == 1.0F);
        DDMG_CHECK(EmphasisFactor(true, false, false, false, std::numeric_limits<float>::quiet_NaN()) == 1.0F);
        DDMG_CHECK(std::abs(EmphasisFactor(true, false, false, false, 1.3F) - 1.3F) < 1e-5F);
        DDMG_CHECK(std::abs(EmphasisFactor(true, false, true, false, 1.3F) - 1.45F) < 1e-5F);
        DDMG_CHECK(EmphasisFactor(true, true, true, true, 2.0F) == dovah::core::crowd::kEmphasisCap);
        // A newer, larger hit needs more than the ordinary 20-pixel step above it, including its label.
        using namespace dovah::core::crowd;
        std::array<StackNumber, 5> stack{ {
            { true, false, 1, 10, 1, -20.0F, NumberHeight(1.0F, false) },
            { true, true, 1, 20, 3, 0.0F, NumberHeight(1.3F, true) },
            { true, false, 1, 20, 2, 0.0F, NumberHeight(1.0F, false) },
            { true, false, 2, 10, 4, -20.0F, NumberHeight(1.0F, false) },
            { false, true, 2, 20, 5, 0.0F, NumberHeight(2.5F, true) },
        } };
        const auto clearAbove = [](const StackNumber& older, const StackNumber& newer) {
            return newer.y - older.y >= (older.height + newer.height) * 0.5F + 1.99F;
        };
        FitEmphasizedStacks(stack);
        DDMG_CHECK(stack[1].y == 0.0F && clearAbove(stack[2], stack[1]) && clearAbove(stack[0], stack[2]));
        DDMG_CHECK(stack[3].y == -20.0F && stack[4].y == 0.0F);

        // The emphatic hit can be older, and an existing wider gap stays as it was.
        std::array<StackNumber, 3> earlierEmphasis{ {
            { true, true, 1, 10, 1, -35.0F, NumberHeight(2.5F, true) },
            { true, false, 1, 20, 2, 0.0F, NumberHeight(1.0F, false) },
            { true, false, 1, 5, 3, -200.0F, NumberHeight(1.0F, false) },
        } };
        FitEmphasizedStacks(earlierEmphasis);
        DDMG_CHECK(clearAbove(earlierEmphasis[0], earlierEmphasis[1]) && earlierEmphasis[2].y == -200.0F);
        DDMG_CHECK(MarkTaken("40") == "-40");
        // the taken number drifts down along the same path
        const auto up = EvaluateAnimation(AnimationPreset::Float, 0.5F, 1.0F);
        const auto down = EvaluateAnimation(AnimationPreset::Float, 0.5F, 1.0F, -1.0F, 1.0F, true);
        DDMG_CHECK(up.y < 0.0F && down.y == -up.y && down.alpha == up.alpha);
    }
    {
        // DDA-42: Arc bends either way, every other serial when asked
        const auto right = EvaluateAnimation(AnimationPreset::Arc, 0.5F, 1.0F);
        const auto left = EvaluateAnimation(AnimationPreset::Arc, 0.5F, 1.0F, -1.0F, -1.0F);
        DDMG_CHECK(right.x > 0.0F && left.x == -right.x && left.y == right.y);
        DDMG_CHECK(ArcSide(true, 2) == -1.0F && ArcSide(true, 3) == 1.0F && ArcSide(false, 2) == 1.0F);
        // numbers of different targets move apart, the newer making way; one target's own are left to stack
        using namespace dovah::core::crowd;
        std::array<Box, 64> boxes{};
        std::array<std::uint8_t, 64> order{};
        std::array<float, 64> lift{};
        boxes[0] = { true, 1, 100.0F, 100.0F, 40.0F, 26.0F };
        boxes[1] = { true, 2, 110.0F, 100.0F, 40.0F, 26.0F };
        boxes[2] = { true, 3, 105.0F, 100.0F, 40.0F, 26.0F };
        order[0] = 0;
        order[1] = 1;
        order[2] = 2;
        SeparateGroups(boxes, order, 2, 2.0F, 100.0F, lift);
        DDMG_CHECK(lift[0] == 0.0F && lift[1] == 28.0F);
        // a third climbs above both
        SeparateGroups(boxes, order, 3, 2.0F, 100.0F, lift);
        DDMG_CHECK(lift[0] == 0.0F && lift[1] == 28.0F && lift[2] == 56.0F);
        // never more than the cap
        SeparateGroups(boxes, order, 3, 2.0F, 10.0F, lift);
        DDMG_CHECK(lift[1] == 10.0F && lift[2] == 10.0F);
        // the same target, or far enough apart: nothing moves
        boxes[1].group = 1;
        boxes[2].x = 400.0F;
        SeparateGroups(boxes, order, 3, 2.0F, 100.0F, lift);
        DDMG_CHECK(lift[1] == 0.0F && lift[2] == 0.0F);
        // by target: a target's stack moves as one block and keeps its order, the newer target making way
        {
            std::array<Box, 64> numbers{};
            std::array<std::int64_t, 64> rank{};
            std::array<float, 64> targetLift{};
            numbers[0] = { true, 1, 100.0F, 100.0F, 40.0F, 26.0F };  // target 1, oldest
            numbers[1] = { true, 1, 100.0F, 80.0F, 40.0F, 26.0F };   // its stack, overlapping it as stacks do
            numbers[2] = { true, 2, 120.0F, 95.0F, 40.0F, 26.0F };   // target 2, newer, over both
            numbers[3] = { true, 2, 120.0F, 75.0F, 40.0F, 26.0F };
            rank[0] = 1, rank[1] = 3, rank[2] = 2, rank[3] = 4;
            SeparateTargets(numbers, rank, 2.0F, 200.0F, targetLift);
            // target 1's box spans 67..113; target 2's 62..108 moves above 67 with the gap: 108 - 65 = 43
            DDMG_CHECK(targetLift[0] == 0.0F && targetLift[1] == 0.0F);
            DDMG_CHECK(targetLift[2] == 43.0F && targetLift[3] == 43.0F);
            // one target alone, however its numbers overlap: nothing moves
            numbers[2].live = numbers[3].live = false;
            SeparateTargets(numbers, rank, 2.0F, 200.0F, targetLift);
            DDMG_CHECK(targetLift[0] == 0.0F && targetLift[1] == 0.0F && targetLift[2] == 0.0F);
        }
        DDMG_CHECK(EaseToward(0.0F, 28.0F, 6.0F) == 6.0F && EaseToward(28.0F, 0.0F, 6.0F) == 22.0F && EaseToward(25.0F, 28.0F, 6.0F) == 28.0F);
        DDMG_CHECK(TextUnits("HEAD") == 4 && TextUnits("\xE5\xA4\xB4\xE9\x83\xA8") == 4 && TextUnits("T\xC3\x8ATE") == 4);
    }
    {
        // DDA-44: a refusal says which rule; the thresholds' order is told apart for the page
        auto config = Config::Defaults();
        HubSettingChange change;
        const auto error = ApplyHubSetting(R"({"key":"fHighDamageThreshold","value":15})", config, change);
        DDMG_CHECK(error.find("Damage thresholds") != std::string::npos && RefusalKind(error) == "order");
        DDMG_CHECK(config.highDamageThreshold == 50.0F);
        DDMG_CHECK(RefusalKind("out of range") == "value");
        DDMG_CHECK(ApplyHubSetting(R"({"key":"fEmphasisScale","value":1.5})", config, change).empty() && config.emphasisScale == 1.5F);
        DDMG_CHECK(!ApplyHubSetting(R"({"key":"fEmphasisScale","value":2.5})", config, change).empty());
        // and the INI's fEmphasisScale is held to 1..2
        auto wide = Config::Defaults();
        wide.emphasisScale = 3.0F;
        DDMG_CHECK(!wide.Validate() && wide.Sanitised().emphasisScale == 1.0F);
    }
    {
        // DDA-43: Reset to defaults puts every option back but the language, and gets the thresholds back whatever
        // order they need
        auto config = Config::Defaults();
        config.language = Language::German;
        config.fontSize = 30.0F;
        config.separateTargets = true;
        config.mediumDamageThreshold = 5.0F;
        config.highDamageThreshold = 10.0F;
        config.massiveDamageThreshold = 20.0F;
        DDMG_CHECK(config.Validate());
        const auto changes = ResetToDefaults(config);
        const auto defaults = Config::Defaults();
        DDMG_CHECK(config.language == Language::German);
        DDMG_CHECK(config.fontSize == defaults.fontSize && !config.separateTargets);
        DDMG_CHECK(config.mediumDamageThreshold == 20.0F && config.highDamageThreshold == 50.0F && config.massiveDamageThreshold == 100.0F);
        DDMG_CHECK(changes.size() == 5);
        std::set<std::string> keys;
        for (const auto& c : changes) {
            DDMG_CHECK(c.key != "sLanguage");
            keys.insert(c.key);
        }
        DDMG_CHECK(keys.size() == changes.size() && keys.contains("fFontSize") && keys.contains("bSeparateTargets"));
        // nothing to do when everything is at its default
        auto clean = Config::Defaults();
        DDMG_CHECK(ResetToDefaults(clean).empty());
    }
    {
        // the new keys load from the INI, in any case
        const auto path = std::filesystem::temp_directory_path() / "dovahdamage-0421-keys.ini";
        {
            std::ofstream file(path, std::ios::binary);
            file << "[General]\r\nbshowblockedlabels = true\r\nbMarkPlayerDamage = true\r\n[Display]\r\nfEmphasisScale = 1.4\r\n"
                    "bSeparateTargets = true\r\nbAlternateArc = true\r\n";
        }
        const auto loaded = Config::Load(path);
        std::filesystem::remove(path);
        DDMG_CHECK(loaded.showBlockedLabels && loaded.markPlayerDamage && loaded.separateTargets && loaded.alternateArc);
        DDMG_CHECK(std::abs(loaded.emphasisScale - 1.4F) < 1e-5F);
    }
    {
        // DDA-45: a fight's active seconds leave out paused time and the out-of-combat tail; DPS is dealt over them, with a
        // floor; the fastest fight is a record. DDA-46: the player's weapons and spells, never a guessed one.
        using namespace std::chrono_literals;
        History history;
        const auto t0 = Clock::now();
        const auto at = [&](std::chrono::milliseconds offset) { return GameMoment{ 10.25, "4E201-08-17", "Bleak Falls Barrow", t0 + offset }; };
        const auto hit = [](std::uint32_t target, float amount, bool kill, std::uint32_t source, const char* sourceName) {
            StatHit h;
            h.target = target;
            h.attacker = 0x14;
            h.attackerIsPlayer = true;
            h.targetName = "Draugr";
            h.amount = amount;
            h.kill = kill;
            h.source = source;
            h.sourceName = sourceName;
            return h;
        };
        history.Record(hit(0x100, 60.0F, false, 0x1A, "Iron Sword"), at(0ms));
        // a frame every 100 ms for six seconds, two of them paused
        for (int ms = 100; ms <= 6000; ms += 100) history.Update(true, at(std::chrono::milliseconds(ms)), ms > 2000 && ms <= 4000);
        history.Record(hit(0x100, 90.0F, true, 0x1A, "Iron Sword"), at(6000ms));
        history.Record(hit(0x101, 30.0F, false, 0, ""), at(6000ms));
        for (int ms = 6100; ms <= 12100; ms += 100) history.Update(false, at(std::chrono::milliseconds(ms)));
        DDMG_CHECK(!history.OpenFight() && history.Fights().size() == 1);
        const auto& fight = history.Fights().front();
        DDMG_CHECK(fight.seconds > 5.9F && fight.seconds < 6.1F);
        DDMG_CHECK(fight.active > 3.85F && fight.active < 3.95F);
        DDMG_CHECK(std::abs(FightDps(fight) - 180.0 / fight.active) < 1e-6);
        DDMG_CHECK(std::abs(history.Best().highestDps.value - FightDps(fight)) < 1e-6 && history.Best().highestDps.what == "Bleak Falls Barrow");
        // one blow is never hundreds a second: the floor
        Fight blow;
        blow.dealt = 300.0;
        DDMG_CHECK(FightDps(blow) == 100.0);
        // a fight saved before active seconds were counted uses its length
        Fight old;
        old.dealt = 200.0;
        old.seconds = 10.0F;
        DDMG_CHECK(FightDps(old) == 20.0);

        DDMG_CHECK(history.Arsenal().size() == 1);
        const auto& sword = history.Arsenal().front();
        DDMG_CHECK(sword.formId == 0x1A && sword.name == "Iron Sword" && sword.dealt == 150.0 && sword.hits == 2 && sword.kills == 1 && sword.biggestHit == 90.0F);
        // full: the one that has done least makes room
        for (std::uint32_t i = 0; i < History::kMaxArms; ++i) history.Record(hit(0x100, static_cast<float>(i + 1), false, 0x1000 + i, "Spell"), at(20000ms));
        DDMG_CHECK(history.Arsenal().size() == History::kMaxArms);
        DDMG_CHECK(std::ranges::find(history.Arsenal(), 0x1000U, &ArmsTotals::formId) == history.Arsenal().end());
        DDMG_CHECK(std::ranges::find(history.Arsenal(), 0x1AU, &ArmsTotals::formId) != history.Arsenal().end());

        // the co-save keeps it all, and a save from before 0.4.22 loads without it
        History loaded;
        DDMG_CHECK(loaded.Decode(history.Encode()));
        DDMG_CHECK(loaded.Arsenal().size() == History::kMaxArms && loaded.Fights().front().active == fight.active);
        DDMG_CHECK(loaded.Best().highestDps.value == history.Best().highestDps.value);
        DDMG_CHECK(loaded.Decode(R"({"format":1,"fights":[{"date":"4E201-08-17","seconds":12,"dealt":240}],"records":{}})"));
        DDMG_CHECK(loaded.Arsenal().empty() && loaded.Fights().front().active == 0.0F && FightDps(loaded.Fights().front()) == 20.0);
        // a weapon from a plugin that has gone is dropped
        History resolved;
        DDMG_CHECK(resolved.Decode(history.Encode()));
        resolved.ResolveArsenal([](std::uint32_t id) { return id == 0x1A ? 0U : id; });
        DDMG_CHECK(resolved.Arsenal().size() == History::kMaxArms - 1);

        // the tab's snapshot: fights with their DPS, the Foes rows with "date" for the language, the Arsenal by damage
        const auto snapshot = nlohmann::json::parse(history.SnapshotJson({}, Clock::now()));
        DDMG_CHECK(snapshot["fights"][0].contains("dps") && snapshot["records"].contains("highestDps"));
        DDMG_CHECK(snapshot["arsenal"].size() == History::kMaxArms && snapshot["arsenal"][0]["formId"] == 0x1A);
        DDMG_CHECK(snapshot["races"].is_array());
    }
    {
        // DDA-47: the style presets set their look settings and nothing else, leave nothing of another preset behind, and
        // the page is told which one the settings match
        DDMG_CHECK((PresetNames() == std::vector<std::string>{ "Default", "Minimal", "Arcade", "HighContrast" }));
        auto config = Config::Defaults();
        config.language = Language::German;
        config.renderDistance = 3000.0F;
        DDMG_CHECK(MatchingPreset(config) == "Default");
        auto changes = ApplyPreset("Minimal", config);
        DDMG_CHECK(!changes.empty() && config.fontSize == 18.0F && config.animation == AnimationPreset::Minimal && !config.showSneakLabels &&
               !config.showLocationLabels && std::abs(config.hitMarkerSize - 0.8F) < 1e-5F);
        DDMG_CHECK(MatchingPreset(config) == "Minimal");
        // not a look setting: left alone
        DDMG_CHECK(config.language == Language::German && config.renderDistance == 3000.0F);
        changes = ApplyPreset("Arcade", config);
        DDMG_CHECK(config.fontSize == 26.0F && config.animation == AnimationPreset::Pop && config.showSneakLabels && config.showLocationLabels &&
               config.separateTargets && config.showBlockedLabels && std::abs(config.emphasisScale - 1.4F) < 1e-5F);
        DDMG_CHECK(MatchingPreset(config) == "Arcade");
        changes = ApplyPreset("HighContrast", config);
        DDMG_CHECK(config.fire.r == 0xE6 && config.fire.g == 0x9F && config.fire.b == 0x00 && config.healing.r == 0xCC && config.massiveDamage.r == 0xD5);
        DDMG_CHECK(config.fontSize == 22.0F && !config.separateTargets && MatchingPreset(config) == "HighContrast");
        changes = ApplyPreset("Default", config);
        DDMG_CHECK(MatchingPreset(config) == "Default" && config.fire.r == Config::Defaults().fire.r && config.emphasisScale == 1.0F);
        // a change of one's own makes it Custom; an unknown name changes nothing
        HubSettingChange change;
        DDMG_CHECK(ApplyHubSetting(R"({"key":"fFontSize","value":30})", config, change).empty() && MatchingPreset(config) == "Custom");
        const auto before = config.fontSize;
        DDMG_CHECK(ApplyPreset("Neon", config).empty() && config.fontSize == before);
        // the options reply carries the presets and the match
        const auto options = nlohmann::json::parse(OptionsSchema(config));
        DDMG_CHECK(options["style"] == "Custom" && options["presets"].size() == 4 && options["presets"][0]["value"] == "Default");
        DDMG_CHECK(options["presets"][0]["label"].is_string() && !options["presets"][0]["label"].get<std::string>().empty());
    }
    {
        // DDA-45: the readout's step: drawn while it shows, hidden once when it stops, then nothing; its figures and its
        // fixed-size text
        using namespace dovah::core::overlay;
        Snapshot snapshot;
        Drawn drawn;
        Actions actions;
        snapshot.readout.visible = true;
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 1 && actions.list[0].step == Step::ShowReadout);
        snapshot.readout.visible = false;
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 1 && actions.list[0].step == Step::HideReadout);
        Plan(snapshot, drawn, actions);
        DDMG_CHECK(actions.count == 0);
        // every slot new, the marker and the readout still fit the action list
        for (std::size_t i = 0; i < kSlots; ++i) snapshot.numbers[i] = { static_cast<std::uint32_t>(i + 1), 1, "1", "", "", 0, true };
        snapshot.marker.visible = true;
        snapshot.readout.visible = true;
        Drawn fresh;
        Plan(snapshot, fresh, actions);
        DDMG_CHECK(actions.count == kSlots * 2 + 2);
        DDMG_CHECK(ReadoutValue(45.6) == "46" && ReadoutValue(-3.0) == "0");
        DDMG_CHECK(ReadoutDetail(3410.4, 102.9F) == "3410 / 1:42" && ReadoutDetail(0.0, 0.0F) == "0 / 0:00");
        std::array<char, 4> small{};
        SetText(small, "DPS!");
        DDMG_CHECK(std::string_view(small.data()) == "DPS");
    }
    std::cout << "DovahDamage core tests passed\n";
}
