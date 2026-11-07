#include "pch.h"
#include "UiText.h"
#include "NativeText.h"
using DovahHub::Ui;

// The UI host is PrismaUI. The Meridian preview headers stay for now; their APIs are never
// acquired, so those paths stay off.
#include "MeridianUIAPI/NifSceneDllLoader.h"
#include "MeridianUIAPI/NifViewDllLoader.h"
#include "MeridianUIAPI/RenderLayerDllLoader.h"
#include "host/HostView.h"
#include "BodyArmor.h"
#include "JsEscape.h"
#include "BodySkin.h"
#include "PreviewAppearance.h"
#include "CreaturePreview.h"
#include "Dismiss.h"
#include "Family.h"
#include "LibraryBookReturn.h"
#include "Biography.h"
#include "Together.h"
#include "Scrapbook.h"
#include "Talk.h"
#include "Homes.h"
#include "JourneyText.h"
#include "CharacterChoices.h"
#include "MilestoneTable.h"
#include "PlayerOutfits.h"
#include "OStimInterface.h"
#include "RuntimeCompatibility.h"
#include "VanillaStats.h"
#include "WebAccess.h"
#include "ModuleHost.h"
#include "api/DovahWheel_API.h"
#include "WorldMap.h"
#include "plugin.h"
#include "third_party/miniz/miniz.h"
#include "third_party/nlohmann/json.hpp"

#include <d3d11_1.h>

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <atomic>
#include <cctype>
#include <cwctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <compare>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <shobjidl.h>

// shobjidl.h's Windows.h chain defines GetObject -> GetObjectA, which collides with
// RE::BGSDefaultObjectManager::GetObject<T>(). Undef it right after the include.
#undef GetObject

SKSE_PLUGIN_VERSION = Plugin::RuntimeCompatibility::MakePluginVersionData();

namespace
{
    constexpr std::uint32_t kDefaultOpenScanCode = 0x31; // N
    constexpr std::uint32_t kEscapeScanCode = 0x01;

    Host::View::IViewAPI* g_viewApi = nullptr;
    Host::View::ViewHandle g_view = Host::View::INVALID_VIEW_HANDLE;
    bool g_isOpen = false;
    // The page is on screen somewhere: the in-game menu, or a browser connected to web access.
    bool PageShowing() { return g_isOpen || DovahHub::Web::Clients() > 0; }
    // The page may only show a 3D surface between the start of an open and the start of a close;
    // a late request could otherwise leave a model drawn over the game after closing.
    std::atomic<bool> g_surfacesAllowed{ false };
    bool g_closePending = false;
    std::atomic<bool> g_personBoxVisible{ false };
    DovahHub::LibraryBookReturn g_libraryBookReturn;
    std::atomic<std::uint64_t> g_obodyPresetRequest{ 0 };
    // A save has finished loading (or a new game started), so the world is safe to read.
    // Cleared before every load and revert. Shared by the OBody preset lookup and Your Story.
    std::atomic<bool> g_saveReady{ false };
    std::atomic<std::uint64_t> g_storyUiRequest{0};
    // Goes up on every save change, so work queued for the last character is dropped.
    std::atomic<std::uint64_t> g_characterGeneration{ 1 };

    void ClearCharacterFileState();
    // This character's choices, kept in the co-save. Written by game-thread work (rank and wardrobe
    // saves from the page's tasks and the module API, which refuses other threads, and the legacy
    // import) and by the co-save load and revert callbacks; read by those and the save callback.
    // SKSE runs the co-save callbacks on the thread the game saves or loads on, which need not be
    // the game thread, so every access takes g_saveChoicesMutex.
    std::mutex g_saveChoicesMutex;
    std::string g_saveWardrobe = "{}";
    std::string g_saveRanks;
    // The last choices record that encoded (read from this save or written by the last save).
    std::string g_lastGoodChoices;
    DovahHub::CharacterChoices::State SaveChoices()
    {
        const std::lock_guard lock{ g_saveChoicesMutex };
        return { g_saveWardrobe, g_saveRanks };
    }
    void SetSaveWardrobe(std::string a_wardrobe)
    {
        const std::lock_guard lock{ g_saveChoicesMutex };
        g_saveWardrobe = std::move(a_wardrobe);
    }
    constexpr std::uint32_t kChoicesRecord = 'CHCS';
    constexpr std::size_t kMaxChoicesBytes = 4 * 1024 * 1024;

    // Native item-preview rendering. Both extensions are optional; without them the page shows
    // its own placeholder.
    Meridian::UI::RenderLayer::IRenderLayerAPI* g_renderLayerApi = nullptr;
    Meridian::UI::NifView::INifViewAPI* g_nifViewApi = nullptr;
    Meridian::UI::RenderLayer::SurfaceHandle g_previewSurface = Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE;

    // Second surface for the People page's live 3D portrait (Meridian.NifScene/4, optional).
    Meridian::UI::NifScene::INifSceneAPI4* g_nifSceneApi = nullptr;
    // Meridian.NifScene/5 (forked): item previews by form, so alternate textures (book covers
    // etc.) apply. Null on stock Meridian, where the preview falls back to the bare .nif.
    Meridian::UI::NifScene::INifSceneAPI5* g_nifSceneApi5 = nullptr;
    // Meridian.NifScene/6 (forked): save a surface to PNG, used for FaceGen portraits. Null elsewhere.
    Meridian::UI::NifScene::INifSceneAPI6* g_nifSceneApi6 = nullptr;
    Meridian::UI::RenderLayer::SurfaceHandle g_peopleSurface = Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE;

    // Controller support through Meridian.Input/1 (optional; without it the menu is
    // keyboard/mouse only) and the open controls. The keyboard key is read by the input sink on
    // the game thread, hence atomic; so is the controller combo, read from the game's gamepad events.
    bool g_openComboArmed = false;
    std::atomic<std::uint32_t> g_openScanCode{ kDefaultOpenScanCode };

    // Portrait metadata (id -> filename in the portrait directory), shared by Companions and
    // People. Loaded and saved only from the main-thread task queue.
    std::unordered_map<std::string, std::string> g_portraitMap;
    std::atomic<bool> g_portraitPickerOpen{ false };

    // Per-person notes (id -> text). Main-thread only, like the portraits.
    std::unordered_map<std::string, std::string> g_noteMap;
    // Player's own choices per person (the game is never changed): a relationship rank shown
    // instead of the game's, and people excluded from People and Relationships. Saved to
    // ranks.txt beside notes.txt.
    struct PersonPrefs
    {
        std::string rank;
        bool excluded = false;
    };
    std::unordered_map<std::string, PersonPrefs> g_personPrefs;
    // Custom rank names ("#rank<TAB>name" lines first in ranks.txt, so they're backed up with
    // the choices).
    std::vector<std::string> g_customRanks;
    // Rank order, highest first: the "#rank" lines in file order, game ranks among them.
    // Empty means the default: custom ranks above the game's ladder.
    std::vector<std::string> g_rankOrder;

    using DovahHub::JsEscape::EscapeJavaScriptString;


    // Where a field's value starts in a small, flat inbound JSON payload: just past the colon
    // after the key, or npos. Only a quoted name followed by a colon counts as a key, since a
    // string value can match a field name (the view state sends "route":"magic" before its own
    // "magic" field).
    std::size_t FindJsonFieldValue(const std::string& text, std::string_view field)
    {
        const std::string needle = "\"" + std::string(field) + "\"";
        for (auto pos = text.find(needle); pos != std::string::npos; pos = text.find(needle, pos + 1)) {
            auto after = pos + needle.size();
            while (after < text.size() && std::isspace(static_cast<unsigned char>(text[after]))) {
                ++after;
            }
            if (after < text.size() && text[after] == ':') {
                ++after;
                while (after < text.size() && std::isspace(static_cast<unsigned char>(text[after]))) {
                    ++after;
                }
                return after;
            }
        }
        return std::string::npos;
    }

    // One string field from a small, flat inbound JSON payload (e.g. {"id":"Inigo.esp|000B6D09"}).
    // Not a general parser, only the shapes our listeners send. Non-strings read as empty.
    std::string ExtractJsonStringField(const char* payload, std::string_view field)
    {
        if (!payload) {
            return {};
        }

        const std::string text(payload);
        auto pos = FindJsonFieldValue(text, field);
        if (pos == std::string::npos || pos >= text.size() || text[pos] != '"') {
            return {};
        }
        ++pos;

        const auto appendUtf8 = [](std::string& out, std::uint32_t cp) {
            if (cp < 0x80) {
                out.push_back(static_cast<char>(cp));
            } else if (cp < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        };
        const auto readHex4 = [&text](std::size_t at, std::uint32_t& out) {
            if (at + 4 > text.size()) {
                return false;
            }
            const auto result = std::from_chars(text.data() + at, text.data() + at + 4, out, 16);
            return result.ec == std::errc{} && result.ptr == text.data() + at + 4;
        };

        std::string result;
        while (pos < text.size() && text[pos] != '"') {
            if (text[pos] != '\\' || pos + 1 >= text.size()) {
                result.push_back(text[pos++]);
                continue;
            }
            const char escape = text[pos + 1];
            pos += 2;
            switch (escape) {
            case 'n': result.push_back('\n'); break;
            case 't': result.push_back('\t'); break;
            case 'r': result.push_back('\r'); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'u': {
                std::uint32_t cp = 0;
                if (!readHex4(pos, cp)) {
                    break;
                }
                pos += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= text.size() && text[pos] == '\\' && text[pos + 1] == 'u') {
                    std::uint32_t low = 0;
                    if (readHex4(pos + 2, low) && low >= 0xDC00 && low <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        pos += 6;
                    }
                }
                appendUtf8(result, cp);
                break;
            }
            default: result.push_back(escape); break; // \" \\ \/ and anything else literal
            }
        }
        return result;
    }

    // One numeric field from the same payload shape. nullopt if missing, null or unparseable;
    // callers treat that as "not provided".
    std::optional<double> ExtractJsonNumberField(const char* payload, std::string_view field)
    {
        if (!payload) {
            return std::nullopt;
        }

        const std::string text(payload);
        const auto pos = FindJsonFieldValue(text, field);
        if (pos == std::string::npos) {
            return std::nullopt;
        }

        double value = 0.0;
        const auto* begin = text.data() + pos;
        const auto* end = text.data() + text.size();
        const auto result = std::from_chars(begin, end, value);
        if (result.ec != std::errc{}) {
            return std::nullopt;
        }
        return value;
    }

    // Extracts one boolean field's value the same way. Returns a_default if
    // the field is missing or not literally `true`/`false`.
    bool ExtractJsonBoolField(const char* payload, std::string_view field, bool a_default)
    {
        if (!payload) {
            return a_default;
        }

        const std::string text(payload);
        const auto pos = FindJsonFieldValue(text, field);
        if (pos == std::string::npos) {
            return a_default;
        }

        if (text.compare(pos, 4, "true") == 0) {
            return true;
        }
        if (text.compare(pos, 5, "false") == 0) {
            return false;
        }
        return a_default;
    }

    std::string ResolvePlayerName()
    {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return "Unknown";
        }

        const auto* name = player->GetName();
        if (!name || *name == '\0') {
            return "Unknown";
        }

        return name;
    }

    // In-game clock and date from RE::Calendar, shared by the bottom-bar
    // player summary and the Loot history so both word them the same way.
    std::string FormatGameClock(float hour)
    {
        if (!std::isfinite(hour) || hour < 0.0f) {
            return {};
        }
        const auto totalMinutes = static_cast<int>(hour * 60.0f) % (24 * 60);
        const int hours24 = totalMinutes / 60;
        const int minutes = totalMinutes % 60;
        const int hours12 = hours24 % 12 == 0 ? 12 : hours24 % 12;
        char buffer[16]{};
        std::snprintf(buffer, sizeof(buffer), "%d:%02d %s", hours12, minutes, hours24 < 12 ? "AM" : "PM");
        return buffer;
    }

    // The game's localised GMST string, or the fallback. Checked on purpose: CommonLib's
    // Calendar::GetMonthName and GetOrdinalSuffix dereference the same lookups unchecked.
    std::string GameSettingString(const char* name, const char* fallback)
    {
        auto* gmst = RE::GameSettingCollection::GetSingleton();
        auto* setting = gmst ? gmst->GetSetting(name) : nullptr;
        if (setting && setting->GetType() == RE::Setting::Type::kString) {
            if (const char* value = setting->GetString(); value && value[0] != '\0') {
                return value;
            }
        }
        return fallback;
    }

    std::string FormatGameDateFields(std::uint32_t a_dayOfWeek, std::uint32_t a_month, int a_day);

    // e.g. "Morndas, 17th of Last Seed". Day of week follows RE::Calendar's
    // own rule (whole days passed, mod 7, Sundas first).
    std::string FormatGameDate(const RE::Calendar& calendar)
    {
        return FormatGameDateFields(calendar.GetDayOfWeek() % 7, calendar.GetMonth() % 12, static_cast<int>(calendar.GetDay()));
    }

    // The date a_days (days passed, as the calendar counts them) fell on: counted back from today,
    // with the game's month lengths.
    std::string FormatGameDateOfDays(const RE::Calendar& calendar, double a_days)
    {
        static constexpr int kMonthDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        const auto back = static_cast<int>(std::floor(calendar.GetDaysPassed()) - std::floor(a_days));
        int month = static_cast<int>(calendar.GetMonth() % 12);
        int day = static_cast<int>(calendar.GetDay());
        for (int i = 0; i < back && i < 400 * 365; ++i) {
            if (--day < 1) {
                month = (month + 11) % 12;
                day = kMonthDays[month];
            }
        }
        const int dayOfWeek = ((static_cast<int>(calendar.GetDayOfWeek() % 7) - back) % 7 + 7) % 7;
        return FormatGameDateFields(static_cast<std::uint32_t>(dayOfWeek), static_cast<std::uint32_t>(month), day);
    }

    std::string FormatGameDateFields(std::uint32_t a_dayOfWeek, std::uint32_t a_month, int a_day)
    {
        static constexpr const char* kDays[7][2] = {
            { "sDaySunday", "Sundas" }, { "sDayMonday", "Morndas" }, { "sDayTuesday", "Tirdas" },
            { "sDayWednesday", "Middas" }, { "sDayThursday", "Turdas" }, { "sDayFriday", "Fredas" },
            { "sDaySaturday", "Loredas" }
        };
        static constexpr const char* kMonths[12][2] = {
            { "sMonthJanuary", "Morning Star" }, { "sMonthFebruary", "Sun's Dawn" }, { "sMonthMarch", "First Seed" },
            { "sMonthApril", "Rain's Hand" }, { "sMonthMay", "Second Seed" }, { "sMonthJune", "Midyear" },
            { "sMonthJuly", "Sun's Height" }, { "sMonthAugust", "Last Seed" }, { "sMonthSeptember", "Hearthfire" },
            { "sMonthOctober", "Frostfall" }, { "sMonthNovember", "Sun's Dusk" }, { "sMonthDecember", "Evening Star" }
        };

        const auto dayOfWeek = a_dayOfWeek % 7;
        const auto month = a_month % 12;
        const int day = a_day;
        const char* suffixSetting = "sDefaultOrdSuffix";
        const char* suffixFallback = "th";
        if (day == 1 || day == 21 || day == 31) {
            suffixSetting = "sFirstOrdSuffix";
            suffixFallback = "st";
        } else if (day == 2 || day == 22) {
            suffixSetting = "sSecondOrdSuffix";
            suffixFallback = "nd";
        } else if (day == 3 || day == 23) {
            suffixSetting = "sThirdOrdSuffix";
            suffixFallback = "rd";
        }

        return GameSettingString(kDays[dayOfWeek][0], kDays[dayOfWeek][1]) + ", " + std::to_string(day) +
               GameSettingString(suffixSetting, suffixFallback) + " of " +
               GameSettingString(kMonths[month][0], kMonths[month][1]);
    }

    // One inventory read shared by refreshes that run together (on open and after an action).
    // A refresh given none reads its own.
    using InventoryMap = RE::TESObjectREFR::InventoryItemMap;

    const InventoryMap& InventoryOf(RE::PlayerCharacter* player, const InventoryMap* shared, std::optional<InventoryMap>& own)
    {
        return shared ? *shared : own.emplace(player->GetInventory());
    }

    std::string JsonNumber(float value);  // defined with the character sheet below

    void RefreshPlayerName(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr)
    {
        logger::info("DovahHub: player name refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: player name send failed because the Meridian view is invalid");
            return;
        }

        const auto playerName = ResolvePlayerName();
        logger::info("DovahHub: player name resolved ({})", playerName);

        // Level and gold for the bottom bar, read only once the player is in the world (this also
        // runs at the main menu before any save loads).
        std::string level = "null";
        std::string gold = "null";
        std::string carry = "null";
        std::string time = "null";
        std::string date = "null";
        if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Is3DLoaded()) {
            level = std::to_string(player->GetLevel());
            // Not Actor::GetGoldAmount(): in this CommonLib it dereferences
            // BGSDefaultObjectManager::GetObject<TESObjectMISC>(kGold) unchecked, and that lookup returns
            // null on AE 1.6.1170, which crashed on open. Summing gold entries from GetInventory() is safe.
            std::int64_t goldCount = 0;
            std::optional<InventoryMap> ownInventory;
            for (const auto& [object, entry] : InventoryOf(player, sharedInventory, ownInventory)) {
                if (object && object->IsGold() && entry.first > 0) {
                    goldCount += entry.first;
                }
            }
            gold = std::to_string(goldCount);
            // Carried and maximum weight, the same actor values the Character tab shows.
            carry = "{\"current\":" + JsonNumber(player->GetActorValue(RE::ActorValue::kInventoryWeight)) +
                    ",\"max\":" + JsonNumber(player->GetActorValue(RE::ActorValue::kCarryWeight)) + "}";
            logger::info("DovahHub: player level {} and gold {} resolved", level, gold);
            if (auto* calendar = RE::Calendar::GetSingleton()) {
                time = EscapeJavaScriptString(FormatGameClock(calendar->GetHour()));
                date = EscapeJavaScriptString(FormatGameDate(*calendar));
            }
        }

        const auto script =
            std::string("window.dovahhubSetPlayer({\"name\":") +
            EscapeJavaScriptString(playerName) + ",\"level\":" + level + ",\"carry\":" + carry + ",\"gold\":" + gold +
            ",\"time\":" + time + ",\"date\":" + date + "});";
        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: player name sent to page");
        } else {
            logger::error("DovahHub: player name send failed because Meridian rejected the dispatch");
        }
    }

    // Hard-coded match to vanilla's inventory categories: Weapons, Apparel, Potions (poisons
    // included), Scrolls, Food, Ingredients, Books, Keys, then Misc. Only used to order the
    // snapshot sent to the page.
    int InventoryCategoryRank(RE::TESBoundObject* object)
    {
        if (!object) {
            return 8;
        }

        switch (object->GetFormType()) {
        case RE::FormType::Weapon:
        case RE::FormType::Ammo:  // arrows and bolts sit under Weapons in the game's menu
            return 0;
        case RE::FormType::Armor:
            return 1;
        case RE::FormType::AlchemyItem:
            if (const auto* alchemy = object->As<RE::AlchemyItem>(); alchemy && alchemy->IsFood()) {
                return 4;
            }
            return 2;
        case RE::FormType::Scroll:
            return 3;
        case RE::FormType::Ingredient:
            return 5;
        case RE::FormType::Book:
        case RE::FormType::Note:
            return 6;
        case RE::FormType::KeyMaster:
            return 7;
        default:
            return 8;
        }
    }

    // Labels matching the ranks returned by InventoryCategoryRank above.
    // Kept as a fixed lookup, not a generic category registry.
    const char* InventoryCategoryLabel(int categoryRank)
    {
        switch (categoryRank) {
        case 0:
            return "Weapons";
        case 1:
            return "Apparel";
        case 2:
            return "Potions";
        case 3:
            return "Scrolls";
        case 4:
            return "Food";
        case 5:
            return "Ingredients";
        case 6:
            return "Books";
        case 7:
            return "Keys";
        default:
            return "Misc";
        }
    }

    // --- Inventory actions. The item kind decides which actions native allows; the page only
    // draws what native lists, and native re-checks everything when an action arrives. ---
    enum class ItemKind
    {
        Other,
        OneHandedWeapon, // sword, dagger, war axe, mace, staff: can also go in the left hand
        Weapon,
        Armor,
        Ammo,
        Torch,
        Scroll,
        Consumable,      // potions, food, ingredients
        Poison,
        Book
    };

    // A body's own armour (BodyArmor.h): never loot, gear or an outfit piece.
    bool IsBodyArmor(const RE::TESObjectARMO* a_armor)
    {
        if (!a_armor) {
            return true;
        }
        const char* name = a_armor->GetName();
        DovahHub::BodyArmor::Record record;
        record.nonPlayable = (a_armor->formFlags & RE::TESObjectARMO::RecordFlags::kNonPlayable) != 0;
        record.named = name && name[0] != '\0';
        record.hasModel = !a_armor->armorAddons.empty();
        record.slots = static_cast<std::uint32_t>(a_armor->GetSlotMask().underlying());
        record.value = a_armor->value;
        record.weight = a_armor->weight;
        record.rating = static_cast<float>(a_armor->armorRating) / 100.0f;  // the record's own rating
        return DovahHub::BodyArmor::IsBodyPart(record);
    }

    ItemKind ClassifyItem(RE::TESBoundObject* object)
    {
        if (!object) {
            return ItemKind::Other;
        }
        if (auto* weapon = object->As<RE::TESObjectWEAP>()) {
            if (weapon->weaponData.flags.any(RE::TESObjectWEAP::Data::Flag::kNonPlayable) || weapon->IsBound()) {
                return ItemKind::Other;
            }
            switch (weapon->GetWeaponType()) {
            case RE::WEAPON_TYPE::kOneHandSword:
            case RE::WEAPON_TYPE::kOneHandDagger:
            case RE::WEAPON_TYPE::kOneHandAxe:
            case RE::WEAPON_TYPE::kOneHandMace:
            case RE::WEAPON_TYPE::kStaff:
                return ItemKind::OneHandedWeapon;
            case RE::WEAPON_TYPE::kHandToHandMelee:
                return ItemKind::Other;
            default:
                return ItemKind::Weapon;
            }
        }
        if (auto* armor = object->As<RE::TESObjectARMO>()) {
            return IsBodyArmor(armor) ? ItemKind::Other : ItemKind::Armor;
        }
        if (object->GetFormType() == RE::FormType::Ammo) {
            return ItemKind::Ammo;
        }
        if (auto* light = object->As<RE::TESObjectLIGH>()) {
            return light->CanBeCarried() ? ItemKind::Torch : ItemKind::Other;
        }
        if (object->GetFormType() == RE::FormType::Scroll) {
            return ItemKind::Scroll;
        }
        if (auto* alchemy = object->As<RE::AlchemyItem>()) {
            return alchemy->IsPoison() ? ItemKind::Poison : ItemKind::Consumable;
        }
        if (object->GetFormType() == RE::FormType::Ingredient) {
            return ItemKind::Consumable;
        }
        if (object->As<RE::TESObjectBOOK>()) {
            return ItemKind::Book;
        }
        return ItemKind::Other;
    }

    bool IsEquippable(ItemKind kind)
    {
        switch (kind) {
        case ItemKind::OneHandedWeapon:
        case ItemKind::Weapon:
        case ItemKind::Armor:
        case ItemKind::Ammo:
        case ItemKind::Torch:
        case ItemKind::Scroll:
            return true;
        default:
            return false;
        }
    }

    // One carried item split into its instances. GetInventory() copies each InventoryEntryData,
    // but the ExtraDataList pointers inside are the game's own, so they can go straight to the
    // equip/drop calls. Instances without extra data are only counted (plainCount).
    struct ItemInstances
    {
        std::int32_t total = 0;
        std::int32_t wornCount = 0;
        std::int32_t plainCount = 0;
        RE::ExtraDataList* wornRight = nullptr;
        RE::ExtraDataList* wornLeft = nullptr;
        std::vector<std::pair<RE::ExtraDataList*, std::int32_t>> unworn;
    };

    ItemInstances InspectInstances(const RE::InventoryEntryData& entry, std::int32_t total)
    {
        ItemInstances out;
        out.total = total;
        std::int32_t listed = 0;
        if (entry.extraLists) {
            for (auto* xList : *entry.extraLists) {
                if (!xList) {
                    continue;
                }
                const std::int32_t count = std::max<std::int32_t>(1, xList->GetCount());
                listed += count;
                const bool right = xList->HasType<RE::ExtraWorn>();
                const bool left = xList->HasType<RE::ExtraWornLeft>();
                if (right || left) {
                    out.wornCount += count;
                    if (right && !out.wornRight) {
                        out.wornRight = xList;
                    }
                    if (left && !out.wornLeft) {
                        out.wornLeft = xList;
                    }
                } else {
                    out.unworn.emplace_back(xList, count);
                }
            }
        }
        out.plainCount = std::max<std::int32_t>(0, total - listed);
        return out;
    }

    // The player's real InventoryEntryData for an object (favourites must be
    // set on the game's own entry, not on GetInventory()'s copy).
    RE::InventoryEntryData* FindRealInventoryEntry(RE::PlayerCharacter* player, RE::TESBoundObject* object)
    {
        auto* changes = player ? player->GetInventoryChanges() : nullptr;
        if (!changes || !changes->entryList) {
            return nullptr;
        }
        for (auto* entry : *changes->entryList) {
            if (entry && entry->object == object) {
                return entry;
            }
        }
        return nullptr;
    }

    // Vanilla's LeftHand equip slot (Skyrim.esm 00013F43), resolved and
    // type-checked at kDataLoaded; "Equip Left" is hidden if it isn't found.
    RE::BGSEquipSlot* g_leftHandSlot = nullptr;
    RE::BGSEquipSlot* g_rightHandSlot = nullptr;  // Skyrim.esm 00013F42

    std::vector<std::string> AllowedItemActions(ItemKind kind, const ItemInstances& inst, bool quest, bool favorite, bool hasRealEntry)
    {
        std::vector<std::string> actions;
        const std::int32_t unwornCount = inst.total - inst.wornCount;
        if (IsEquippable(kind)) {
            if (inst.wornCount > 0) {
                actions.emplace_back("unequip");
            }
            // Left hand specifically (controller LT), for when both hands
            // hold a copy and plain "unequip" would take the right one.
            if (inst.wornLeft && kind == ItemKind::OneHandedWeapon && g_leftHandSlot) {
                actions.emplace_back("unequipLeft");
            }
            // The only copy is in one hand: move it to the other (LT / RT, as
            // the vanilla menu does) -- unequip, then equip on the next task.
            if (unwornCount == 0 && kind == ItemKind::OneHandedWeapon && g_leftHandSlot) {
                if (inst.wornRight && !inst.wornLeft) {
                    actions.emplace_back("moveLeft");
                } else if (inst.wornLeft && !inst.wornRight) {
                    actions.emplace_back("moveRight");
                }
            }
            if (unwornCount > 0) {
                actions.emplace_back("equip");
                if (kind == ItemKind::OneHandedWeapon && g_leftHandSlot) {
                    actions.emplace_back("equipLeft");
                }
            }
        }
        if (kind == ItemKind::Consumable) {
            actions.emplace_back("use");
        }
        if (kind == ItemKind::Book) {
            actions.emplace_back("read");
        }
        if (hasRealEntry) {
            actions.emplace_back(favorite ? "unfavorite" : "favorite");
        }
        if (!quest && unwornCount > 0) {
            actions.emplace_back("drop");
        }
        return actions;
    }

    // --- Legacy of the Dragonborn museum markers. The Curator's Companion quest script
    // TCC_IconSetScript holds three form lists: dbmNew (needed), dbmFound (found, not displayed)
    // and dbmDisp (on display). Legacy fills them with FormList.AddForm, so most entries live in
    // scriptAddedTempForms. Read-only. ---

    // A copy of DovahHubSettings::museumMarkers, set when the settings load
    // or change (game thread).
    bool g_museumMarkers = false;

    enum class MuseumLookup
    {
        kNotSearched,
        kFound,
        kNotFound
    };

    struct MuseumLists
    {
        RE::BGSListForm* needed = nullptr;    // dbmNew
        RE::BGSListForm* found = nullptr;     // dbmFound
        RE::BGSListForm* displayed = nullptr; // dbmDisp
    };

    MuseumLookup g_museumLookup = MuseumLookup::kNotSearched;
    MuseumLists g_museumLists;

    // At kPostLoadGame and kNewGame: search again after the next load, once
    // its scripts are bound.
    void ResetMuseumLists()
    {
        g_museumLookup = MuseumLookup::kNotSearched;
        g_museumLists = {};
    }

    RE::BGSListForm* MuseumListProperty(RE::BSScript::Object& script, const char* name)
    {
        const auto* variable = script.GetProperty(name);
        if (!variable || !variable->IsObject()) {
            return nullptr;
        }
        return variable->Unpack<RE::BGSListForm*>();
    }

    std::size_t MuseumListSize(const RE::BGSListForm* list)
    {
        return list->forms.size() + (list->scriptAddedTempForms ? list->scriptAddedTempForms->size() : 0);
    }

    // Once per load, on the game thread: find the quest carrying TCC_IconSetScript and read its
    // three list properties. No hard-coded FormIDs.
    void FindMuseumLists()
    {
        if (g_museumLookup != MuseumLookup::kNotSearched) {
            return;
        }
        g_museumLookup = MuseumLookup::kNotFound;

        const auto started = std::chrono::steady_clock::now();
        const auto elapsedMs = [&started]() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        };
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!policy || !dataHandler) {
            logger::warn("DovahHub: museum lists not searched because the script VM or data handler is unavailable");
            return;
        }

        RE::BSTSmartPointer<RE::BSScript::Object> script;
        RE::TESQuest* owner = nullptr;
        for (auto* quest : dataHandler->GetFormArray<RE::TESQuest>()) {
            if (!quest) {
                continue;
            }
            const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
            if (handle == policy->EmptyHandle()) {
                continue;
            }
            if (vm->FindBoundObject(handle, "TCC_IconSetScript", script) && script) {
                owner = quest;
                break;
            }
        }
        if (!owner) {
            logger::info("DovahHub: museum lists not found because no quest has TCC_IconSetScript ({} ms)", elapsedMs());
            return;
        }

        const MuseumLists lists{
            MuseumListProperty(*script, "dbmNew"),
            MuseumListProperty(*script, "dbmFound"),
            MuseumListProperty(*script, "dbmDisp"),
        };
        const char* missing = !lists.needed ? "dbmNew" : !lists.found ? "dbmFound" : !lists.displayed ? "dbmDisp" : nullptr;
        if (missing) {
            logger::warn("DovahHub: museum lists not found because {} on quest {:08X} is missing or not a form list", missing, owner->GetFormID());
            return;
        }

        g_museumLists = lists;
        g_museumLookup = MuseumLookup::kFound;
        logger::info("DovahHub: museum lists found on quest {:08X} in {} ms (needed {}, found {}, displayed {})",
                     owner->GetFormID(), elapsedMs(), MuseumListSize(lists.needed), MuseumListSize(lists.found),
                     MuseumListSize(lists.displayed));
    }

    using MuseumStates = std::unordered_map<RE::FormID, const char*>;

    // FormID -> state map per snapshot; empty when markers are off or the lists weren't found.
    // An item on several lists takes the later state (displayed > found > needed).
    MuseumStates BuildMuseumStates()
    {
        MuseumStates states;
        if (!g_museumMarkers) {
            return states;
        }
        FindMuseumLists();
        if (g_museumLookup != MuseumLookup::kFound) {
            return states;
        }
        const auto add = [&states](const RE::BGSListForm* list, const char* state) {
            for (const auto* form : list->forms) {
                if (form) {
                    states[form->GetFormID()] = state;
                }
            }
            if (list->scriptAddedTempForms) {
                for (const auto id : *list->scriptAddedTempForms) {
                    states[id] = state;
                }
            }
        };
        add(g_museumLists.needed, "needed");
        add(g_museumLists.found, "found");
        add(g_museumLists.displayed, "displayed");
        return states;
    }

    // The row's "museum" value: "needed", "found", "displayed" or null.
    std::string MuseumStateJson(const MuseumStates& states, RE::FormID id)
    {
        const auto it = states.find(id);
        return it != states.end() ? EscapeJavaScriptString(it->second) : "null";
    }

    // --- Museum tab. Everything on Legacy's three lists, sent when the tab opens: on display,
    // carried now, found but elsewhere, and still needed. ---
    const char* MuseumItemType(const RE::TESForm* a_form)
    {
        switch (a_form->GetFormType()) {
        case RE::FormType::Weapon: return "Weapon";
        case RE::FormType::Armor: return "Apparel";
        case RE::FormType::Book: return "Book";
        case RE::FormType::Ingredient: return "Ingredient";
        case RE::FormType::AlchemyItem: return "Potion";
        case RE::FormType::Scroll: return "Scroll";
        case RE::FormType::SoulGem: return "Soul gem";
        case RE::FormType::KeyMaster: return "Key";
        case RE::FormType::Ammo: return "Ammo";
        case RE::FormType::Light: return "Light";
        case RE::FormType::Misc: return "Misc";
        default: return "Item";
        }
    }

    // Forms carry their plugin filename, not a mod title. Keep the filename in the payload but
    // give a readable label for a few bundled files with awkward names.
    std::string_view MuseumSourceName(std::string_view a_plugin)
    {
        struct SourceName
        {
            std::string_view plugin;
            std::string_view name;
        };
        constexpr std::array<SourceName, 6> names{{
            { "Skyrim.esm", "Skyrim" },
            { "Update.esm", "Skyrim Update" },
            { "Dawnguard.esm", "Dawnguard" },
            { "HearthFires.esm", "Hearthfire" },
            { "Dragonborn.esm", "Dragonborn" },
            { "LegacyoftheDragonborn.esm", "Legacy of the Dragonborn" },
        }};
        for (const auto& entry : names) {
            if (a_plugin == entry.plugin) {
                return entry.name;
            }
        }
        if (a_plugin == "ccbgssse001-fish.esm") {
            return "Fishing";
        }
        return {};
    }

    // Legacy's lists include craftable replicas. A replica isn't a findable original, so it's
    // left out of this view (Legacy's lists are untouched).
    bool IsMuseumReplica(std::string_view a_name)
    {
        constexpr std::string_view marker = "(replica)";
        return std::search(a_name.begin(), a_name.end(), marker.begin(), marker.end(),
                           [](unsigned char left, unsigned char right) {
                               return std::tolower(left) == std::tolower(right);
                           }) != a_name.end();
    }

    // A page's script stays under this: Magelight 1.7's page thread dropped the 400-item pages
    // (about 66 KB) without a word, every time.
    constexpr std::size_t kMuseumPageBytes = 24 * 1024;
    // The last museum send, page by page: the page asks for each next one (and again for one that
    // didn't arrive), since Magelight drops calls sent in the same frame. Game thread.
    std::vector<std::string> g_museumPages;
    std::uint32_t g_museumSend = 0;
    Host::View::ViewHandle g_museumView = Host::View::INVALID_VIEW_HANDLE;

    void SendMuseum(Host::View::ViewHandle a_view = Host::View::INVALID_VIEW_HANDLE)
    {
        const auto view = a_view == Host::View::INVALID_VIEW_HANDLE ? g_view : a_view;
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            return;
        }
        FindMuseumLists();
        if (g_museumLookup != MuseumLookup::kFound) {
            g_viewApi->ExecuteJavaScript(view, "window.dovahhubSetMuseum && window.dovahhubSetMuseum({\"available\":false,\"items\":[]});");
            return;
        }
        const auto started = std::chrono::steady_clock::now();
        MuseumStates states;  // displayed over found, found over needed
        const auto add = [&states](const RE::BGSListForm* a_list, const char* a_state) {
            for (const auto* form : a_list->forms) {
                if (form) {
                    states[form->GetFormID()] = a_state;
                }
            }
            if (a_list->scriptAddedTempForms) {
                for (const auto id : *a_list->scriptAddedTempForms) {
                    states[id] = a_state;
                }
            }
        };
        add(g_museumLists.needed, "needed");
        add(g_museumLists.found, "found");
        add(g_museumLists.displayed, "displayed");

        std::unordered_set<RE::FormID> carried;
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            for (const auto& [object, entry] : player->GetInventory()) {
                if (object && entry.first > 0) {
                    carried.insert(object->GetFormID());
                }
            }
        }

        std::vector<std::string> items;
        items.reserve(states.size());
        std::size_t unnamed = 0, replicas = 0;
        std::array<std::size_t, 4> counts{};  // displayed, carried, found, needed
        for (const auto& [id, state] : states) {
            const auto* form = RE::TESForm::LookupByID(id);
            const char* name = form ? form->GetName() : nullptr;
            if (!form || !name || name[0] == '\0') {
                ++unnamed;
                continue;
            }
            if (IsMuseumReplica(name)) {
                ++replicas;
                continue;
            }
            std::string status = state;
            if (status != "displayed" && carried.contains(id)) {
                status = "carried";
            }
            counts[status == "displayed" ? 0 : status == "carried" ? 1 : status == "found" ? 2 : 3]++;
            const auto* file = form->GetFile(0);
            const std::string plugin = file ? std::string(file->GetFilename()) : std::string();
            const std::string_view namedSource = MuseumSourceName(plugin);
            const std::string source = namedSource.empty() ? plugin : std::string(namedSource);
            items.push_back("{\"id\":\"" + std::format("{:08X}", id) + "\",\"name\":" + EscapeJavaScriptString(name) +
                            ",\"type\":" + EscapeJavaScriptString(MuseumItemType(form)) + ",\"plugin\":" + EscapeJavaScriptString(plugin) +
                            ",\"source\":" + EscapeJavaScriptString(source) +
                            ",\"state\":" + EscapeJavaScriptString(status) + "}");
        }
        // In pages of at most kMuseumPageBytes: Magelight drops a big call without a word. The first
        // page goes now; the page asks for the rest one at a time and keeps the list back until it has
        // them all.
        ++g_museumSend;
        g_museumView = view;
        g_museumPages.clear();
        std::vector<std::pair<std::size_t, std::size_t>> ranges;  // [first, last) of items
        for (std::size_t first = 0, bytes = 0, i = 0; i <= items.size(); ++i) {
            if (i == items.size() || (i > first && bytes + items[i].size() + 1 > kMuseumPageBytes - 160)) {
                ranges.emplace_back(first, i);
                first = i;
                bytes = 0;
            }
            if (i < items.size()) {
                bytes += items[i].size() + 1;
            }
        }
        const std::size_t pages = ranges.size();
        for (std::size_t page = 0; page < pages; ++page) {
            std::string script = std::format("window.dovahhubSetMuseum && window.dovahhubSetMuseum({{\"available\":true,\"send\":{},\"page\":{},\"pages\":{},\"items\":[",
                                             g_museumSend, page, pages);
            for (auto i = ranges[page].first; i < ranges[page].second; ++i) {
                script += i > ranges[page].first ? "," : "";
                script += items[i];
            }
            script += "]});";
            g_museumPages.push_back(std::move(script));
        }
        g_viewApi->ExecuteJavaScript(view, g_museumPages.front().c_str());
        logger::info("DovahHub: museum page 1 of {} sent ({} bytes, send {})", pages, g_museumPages.front().size(), g_museumSend);
        logger::info("DovahHub: museum sent in {} page(s): {} displayed, {} carried, {} found elsewhere, {} needed ({} replicas and {} unnamed left out) in {} ms",
                     pages, counts[0], counts[1], counts[2], counts[3], replicas, unnamed,
                     std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    }

    void OnWebGetMuseum(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([]() { SendMuseum(); });
    }

    // Page: {send, page}: the next page of that send, or one that didn't arrive.
    void OnWebMuseumPage(const char* a_payload)
    {
        logger::info("DovahHub: museum page request received: {}", a_payload ? a_payload : "");
        const auto send = static_cast<std::uint32_t>(ExtractJsonNumberField(a_payload, "send").value_or(0.0));
        const auto page = static_cast<std::size_t>((std::max)(0.0, ExtractJsonNumberField(a_payload, "page").value_or(0.0)));
        SKSE::GetTaskInterface()->AddTask([send, page]() {
            if (send != g_museumSend || page >= g_museumPages.size() || !g_viewApi || !g_viewApi->IsValid(g_museumView)) {
                logger::info("DovahHub: museum page {} of send {} not sent (current send {}, {} page(s))", page + 1, send, g_museumSend, g_museumPages.size());
                return;
            }
            g_viewApi->ExecuteJavaScript(g_museumView, g_museumPages[page].c_str());
            logger::info("DovahHub: museum page {} of {} sent ({} bytes, send {})", page + 1, g_museumPages.size(), g_museumPages[page].size(), send);
        });
    }

    struct InventoryRow
    {
        int categoryRank;
        std::string name;
        std::int32_t count;
        std::string modelPath;
        std::string formId;
        std::string equipped; // "", "right", "left", "both"
        bool favorite = false;
        bool quest = false;
        bool poison = false;
        bool read = false; // a book the player has read (the game's own kHasBeenRead flag)
        std::int32_t dropCount = 0;
        std::vector<std::string> actions;
        const char* compareSlot = nullptr;
        float compareValue = 0.0f;
        const char* subtype = "";
        std::int32_t value = 0;
        float weight = 0.0f;
        bool enchanted = false;
        // Ammo damage and kind, and armour class, straight from the record.
        float ammoDamage = -1.0f;
        const char* ammoKind = "";   // arrow | bolt
        const char* armorClass = ""; // light | heavy | clothing
        std::string museum = "null"; // as JSON
    };

    // Finer item kind for the list icon and tooltip: weapon animation type, main armour slot or
    // a few misc kinds. Empty means use the category icon.
    const char* ItemSubtype(RE::TESBoundObject* object)
    {
        if (auto* weapon = object->As<RE::TESObjectWEAP>()) {
            switch (weapon->GetWeaponType()) {
            case RE::WEAPON_TYPE::kOneHandSword: return "sword";
            case RE::WEAPON_TYPE::kOneHandDagger: return "dagger";
            case RE::WEAPON_TYPE::kOneHandAxe: return "waraxe";
            case RE::WEAPON_TYPE::kOneHandMace: return "mace";
            case RE::WEAPON_TYPE::kTwoHandSword: return "greatsword";
            case RE::WEAPON_TYPE::kTwoHandAxe: return weapon->HasKeywordString("WeapTypeWarhammer") ? "warhammer" : "battleaxe";
            case RE::WEAPON_TYPE::kBow: return "bow";
            case RE::WEAPON_TYPE::kCrossbow: return "crossbow";
            case RE::WEAPON_TYPE::kStaff: return "staff";
            default: return "";
            }
        }
        if (auto* armor = object->As<RE::TESObjectARMO>()) {
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            if (armor->IsShield()) return "shield";
            if (armor->HasPartOf(Slot::kBody)) return "body";
            if (armor->HasPartOf(Slot::kHead) || armor->HasPartOf(Slot::kHair) || armor->HasPartOf(Slot::kCirclet)) return "head";
            if (armor->HasPartOf(Slot::kHands)) return "hands";
            if (armor->HasPartOf(Slot::kFeet)) return "feet";
            if (armor->HasPartOf(Slot::kRing)) return "ring";
            if (armor->HasPartOf(Slot::kAmulet)) return "amulet";
            return "";
        }
        if (object->IsAmmo()) return "ammo";
        if (object->IsSoulGem()) return "soulgem";
        if (object->IsLockpick()) return "lockpick";
        if (const auto* alchemy = object->As<RE::AlchemyItem>(); alchemy && alchemy->IsPoison()) return "poison";
        return "";
    }

    std::string HexFormId(RE::FormID id)
    {
        char buffer[9]{};
        std::snprintf(buffer, sizeof(buffer), "%08X", id);
        return buffer;
    }

    // Load-order-independent key for a form: plugin and local FormID ("Skyrim.esm|0001A2B3").
    // Location and quest notes are stored under it with a prefix.
    std::string FormKey(const RE::TESForm* form)
    {
        std::string plugin = "Unknown";
        if (auto* file = form->GetFile(0)) {
            plugin = std::string(file->GetFilename());
        }
        return plugin + "|" + HexFormId(form->GetLocalFormID());
    }

    std::string FormatRecordValue(float value)
    {
        char buffer[32]{};
        const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::general, 6);
        return error == std::errc{} ? std::string(buffer, end) : std::string("0");
    }

    // Equipment slot a weapon or armour piece competes for, using Loot's "best held" classes
    // (one-handed, two-handed, ranged, shield, head, body, hands, feet). Staffs, bound and
    // non-playable weapons, and unarmoured clothing or jewellery have no slot.
    const char* CompareSlotOf(RE::TESBoundObject* object)
    {
        if (const auto* weapon = object->As<RE::TESObjectWEAP>()) {
            if (weapon->weaponData.flags.any(RE::TESObjectWEAP::Data::Flag::kNonPlayable) || weapon->IsBound()) {
                return nullptr;
            }
            switch (weapon->GetWeaponType()) {
            case RE::WEAPON_TYPE::kOneHandSword:
            case RE::WEAPON_TYPE::kOneHandDagger:
            case RE::WEAPON_TYPE::kOneHandAxe:
            case RE::WEAPON_TYPE::kOneHandMace:
                return "oneHanded";
            case RE::WEAPON_TYPE::kTwoHandSword:
            case RE::WEAPON_TYPE::kTwoHandAxe:
                return "twoHanded";
            case RE::WEAPON_TYPE::kBow:
            case RE::WEAPON_TYPE::kCrossbow:
                return "ranged";
            default:
                return nullptr;
            }
        }
        if (auto* armor = object->As<RE::TESObjectARMO>()) {
            if (IsBodyArmor(armor) || !(armor->GetArmorRating() > 0.0f)) {
                return nullptr;
            }
            if (armor->IsShield()) {
                return "shield";
            }
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            if (armor->HasPartOf(Slot::kBody)) {
                return "body";
            }
            if (armor->HasPartOf(Slot::kHead) || armor->HasPartOf(Slot::kHair)) {
                return "head";
            }
            if (armor->HasPartOf(Slot::kHands)) {
                return "hands";
            }
            if (armor->HasPartOf(Slot::kFeet)) {
                return "feet";
            }
        }
        return nullptr;
    }

    void RefreshInventory(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr)
    {
        logger::info("DovahHub: inventory refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: inventory send failed because the Meridian view is invalid");
            return;
        }

        const auto museum = BuildMuseumStates();
        std::vector<InventoryRow> rows;

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            logger::warn("DovahHub: inventory unavailable because the player reference is unavailable");
        } else {
            std::optional<InventoryMap> ownInventory;
            const auto& inventory = InventoryOf(player, sharedInventory, ownInventory);
            const auto* playerBase = player->GetActorBase();
            const int playerSex = playerBase && playerBase->GetSex() == RE::SEXES::kFemale ?
                RE::TESBipedModelForm::Sexes::kFemale : RE::TESBipedModelForm::Sexes::kMale;
            std::unordered_set<RE::TESBoundObject*> realEntries;
            if (auto* changes = player->GetInventoryChanges(); changes && changes->entryList) {
                for (auto* realEntry : *changes->entryList) {
                    if (realEntry && realEntry->object) {
                        realEntries.insert(realEntry->object);
                    }
                }
            }
            for (const auto& [object, entry] : inventory) {
                if (!object || entry.first <= 0 || !entry.second) {
                    continue;
                }

                const char* displayName = entry.second->GetDisplayName();
                if (!displayName || displayName[0] == '\0') {
                    continue;
                }

                InventoryRow row{ InventoryCategoryRank(object), displayName, entry.first, {}, {} };
                if (const auto* model = object->As<RE::TESModel>()) {
                    if (const char* modelPath = model->GetModel(); modelPath && modelPath[0] != '\0') {
                        row.modelPath = modelPath;
                    }
                } else if (const auto* biped = object->As<RE::TESBipedModelForm>()) {
                    // Armour has no TESModel; its ground models are the per-sex world models. Prefer the
                    // player's sex, then the other (many items only fill the male one).
                    for (const int sex : { playerSex, 1 - playerSex }) {
                        if (const char* modelPath = biped->worldModels[sex].GetModel(); modelPath && modelPath[0] != '\0') {
                            row.modelPath = modelPath;
                            break;
                        }
                    }
                }
                // Name + category isn't unique (two mods can share both). The runtime FormID is unique
                // within a snapshot and is what the page keys selection on.
                row.formId = std::to_string(object->GetFormID());
                row.museum = MuseumStateJson(museum, object->GetFormID());

                const auto kind = ClassifyItem(object);
                const auto instances = InspectInstances(*entry.second, entry.first);
                row.equipped = instances.wornRight && instances.wornLeft ? "both" : instances.wornRight ? "right" : instances.wornLeft ? "left" : "";
                row.favorite = entry.second->IsFavorited();
                row.quest = entry.second->IsQuestObject();
                row.poison = kind == ItemKind::Poison;
                if (const auto* book = object->As<RE::TESObjectBOOK>()) {
                    row.read = book->IsRead();
                }
                row.dropCount = row.quest ? 0 : std::max<std::int32_t>(0, instances.total - instances.wornCount);
                row.actions = AllowedItemActions(kind, instances, row.quest, row.favorite, realEntries.contains(object));
                // The value the vanilla Inventory menu shows (perks, smithing and enchantment included).
                row.subtype = ItemSubtype(object);
                row.value = entry.second->GetValue();
                row.weight = entry.second->GetWeight();
                row.enchanted = entry.second->IsEnchanted();
                if (const auto* ammo = object->As<RE::TESAmmo>()) {
                    const auto& data = ammo->GetRuntimeData().data;
                    // Damage as the inventory shows it, perks included (record values can differ, e.g. arrows).
                    // PlayerCharacter::GetDamage (40253) handles weapons and ammo and returns 0 otherwise;
                    // the record value is the fallback.
                    const float shown = player->GetDamage(entry.second.get());
                    row.ammoDamage = std::isfinite(shown) && shown > 0.0f ? shown : data.damage;
                    row.ammoKind = data.flags.any(RE::AMMO_DATA::Flag::kNonBolt) ? "arrow" : "bolt";
                } else if (auto* armor = object->As<RE::TESObjectARMO>()) {
                    // Rings, necklaces and circlets without an armour rating are jewellery: no class.
                    using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
                    const bool jewellery = !(armor->GetArmorRating() > 0.0f) &&
                                           (armor->HasPartOf(Slot::kRing) || armor->HasPartOf(Slot::kAmulet) || armor->HasPartOf(Slot::kCirclet));
                    row.armorClass = armor->IsHeavyArmor() ? "heavy" : armor->IsLightArmor() ? "light" :
                                     jewellery ? "" : armor->IsClothing() ? "clothing" : "";
                }
                if (const char* slot = CompareSlotOf(object)) {
                    row.compareSlot = slot;
                    row.compareValue = object->IsWeapon() ? player->GetDamage(entry.second.get()) : player->GetArmorValue(entry.second.get());
                }
                rows.push_back(std::move(row));
            }
        }

        std::stable_sort(rows.begin(), rows.end(), [](const InventoryRow& a, const InventoryRow& b) {
            if (a.categoryRank != b.categoryRank) {
                return a.categoryRank < b.categoryRank;
            }
            return std::lexicographical_compare(
                a.name.begin(), a.name.end(), b.name.begin(), b.name.end(),
                [](unsigned char lhs, unsigned char rhs) {
                    return std::tolower(lhs) < std::tolower(rhs);
                });
        });

        std::string script = "window.dovahhubSetInventory([";
        bool firstItem = true;
        for (const auto& row : rows) {
            if (!firstItem) {
                script.push_back(',');
            }
            script += "{\"name\":";
            script += EscapeJavaScriptString(row.name);
            script += ",\"count\":";
            script += std::to_string(row.count);
            script += ",\"category\":";
            script += EscapeJavaScriptString(InventoryCategoryLabel(row.categoryRank));
            script += ",\"modelPath\":";
            script += row.modelPath.empty() ? "null" : EscapeJavaScriptString(row.modelPath);
            script += ",\"formId\":";
            script += EscapeJavaScriptString(row.formId);
            script += ",\"museum\":";
            script += row.museum;
            script += ",\"equipped\":";
            script += EscapeJavaScriptString(row.equipped);
            script += ",\"favorite\":";
            script += row.favorite ? "true" : "false";
            script += ",\"quest\":";
            script += row.quest ? "true" : "false";
            script += ",\"poison\":";
            script += row.poison ? "true" : "false";
            script += ",\"read\":";
            script += row.read ? "true" : "false";
            script += ",\"dropCount\":";
            script += std::to_string(row.dropCount);
            script += ",\"subtype\":\"";
            script += row.subtype;
            script += "\",\"value\":";
            script += std::to_string(row.value);
            script += ",\"weight\":";
            script += std::isfinite(row.weight) && row.weight >= 0.0f ? FormatRecordValue(std::round(row.weight * 10.0f) / 10.0f) : "null";
            script += ",\"enchanted\":";
            script += row.enchanted ? "true" : "false";
            if (row.ammoKind[0] != '\0' && std::isfinite(row.ammoDamage) && row.ammoDamage >= 0.0f) {
                script += ",\"ammo\":{\"kind\":\"";
                script += row.ammoKind;
                script += "\",\"damage\":";
                script += FormatRecordValue(std::round(row.ammoDamage * 10.0f) / 10.0f);
                script += '}';
            }
            if (row.armorClass[0] != '\0') {
                script += ",\"armorClass\":\"";
                script += row.armorClass;
                script += '"';
            }
            if (row.compareSlot && std::isfinite(row.compareValue)) {
                script += ",\"compare\":{\"slot\":\"";
                script += row.compareSlot;
                script += "\",\"value\":";
                script += FormatRecordValue(std::round(row.compareValue * 10.0f) / 10.0f);
                script += '}';
            }
            script += ",\"actions\":[";
            for (std::size_t i = 0; i < row.actions.size(); ++i) {
                if (i) {
                    script.push_back(',');
                }
                script += EscapeJavaScriptString(row.actions[i]);
            }
            script += "]}";
            firstItem = false;
        }
        script += "]);";

        logger::info("DovahHub: inventory snapshot resolved with item count {}", rows.size());
        if (rows.empty()) {
            logger::info("DovahHub: inventory snapshot is empty");
        }

        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: inventory sent to page");
        } else {
            logger::error("DovahHub: inventory send failed because Meridian rejected the dispatch");
        }
    }

    // Spell skill -> school bucket. Spells without a clear school fall back to Powers.
    const char* SchoolCategory(RE::ActorValue skill)
    {
        switch (skill) {
        case RE::ActorValue::kAlteration:
            return "Alteration";
        case RE::ActorValue::kConjuration:
            return "Conjuration";
        case RE::ActorValue::kDestruction:
            return "Destruction";
        case RE::ActorValue::kIllusion:
            return "Illusion";
        case RE::ActorValue::kRestoration:
            return "Restoration";
        default:
            return "Powers";
        }
    }

    struct SpellRow
    {
        std::string name;
        std::string category;
        std::string type;
        std::int32_t cost;
        bool equipped;
        std::string description;
        std::string formId;  // stable key and action target
        std::string slot;             // "right", "left", "both", "voice" or ""
        bool favorite = false;
        std::vector<std::string> actions;
        // Skill level: the highest minimum skill among the spell's effects, -1 if none.
        std::int32_t skillLevel = -1;
    };

    // --- Magic actions. Favourites are the game's own MagicFavorites list; allowed actions
    // depend on the spell type. ---
    bool IsMagicFavorite(const RE::TESForm* form)
    {
        auto* favorites = RE::MagicFavorites::GetSingleton();
        if (!favorites || !form) {
            return false;
        }
        for (const auto* favorite : favorites->spells) {
            if (favorite == form) {
                return true;
            }
        }
        return false;
    }

    std::vector<std::string> AllowedSpellActions(RE::SpellItem* spell, bool right, bool left, bool voice, bool favorite)
    {
        std::vector<std::string> actions;
        switch (spell->GetSpellType()) {
        case RE::MagicSystem::SpellType::kSpell:
            if (spell->IsTwoHanded()) {
                if (!(right && left)) {
                    actions.emplace_back("equipBoth");
                }
            } else {
                if (g_rightHandSlot && !right) {
                    actions.emplace_back("equipRight");
                }
                if (g_leftHandSlot && !left) {
                    actions.emplace_back("equipLeft");
                }
            }
            actions.emplace_back(favorite ? "unfavorite" : "favorite");
            break;
        case RE::MagicSystem::SpellType::kPower:
        case RE::MagicSystem::SpellType::kLesserPower:
            if (!voice) {
                actions.emplace_back("equipPower");
            }
            actions.emplace_back(favorite ? "unfavorite" : "favorite");
            break;
        default:
            // Abilities are always on; voice powers are shout internals.
            break;
        }
        return actions;
    }

    // GetDescription re-reads the plugin/strings file every call, which made a spell refresh take
    // 60-100 ms with hundreds of spells. Descriptions don't change in play, so cache them per form
    // until a save loads. Created (0xFF) forms aren't cached since their IDs get reused.
    std::mutex g_descriptionMutex;
    std::unordered_map<RE::FormID, std::string> g_descriptionCache;

    // The game tags numbers in composed descriptions; with "<" and ">" as tags that reads "<25>%".
    // Keep the number, drop the brackets. Only a bracketed plain number is touched.
    std::string StripNumberTags(const std::string& text)
    {
        std::string out;
        out.reserve(text.size());
        for (std::size_t i = 0; i < text.size();) {
            if (text[i] == '<') {
                std::size_t j = i + 1;
                bool digit = false;
                while (j < text.size() && (std::isdigit(static_cast<unsigned char>(text[j])) || text[j] == '.' || text[j] == '-')) {
                    digit = digit || std::isdigit(static_cast<unsigned char>(text[j]));
                    ++j;
                }
                if (digit && j < text.size() && text[j] == '>') {
                    out.append(text, i + 1, j - i - 1);
                    i = j + 1;
                    continue;
                }
            }
            out.push_back(text[i++]);
        }
        return out;
    }

    std::string DescriptionOf(RE::TESDescription* description, RE::TESForm* form)
    {
        const RE::FormID id = form ? form->GetFormID() : 0;
        const bool cacheable = id != 0 && (id >> 24) != 0xFF;
        if (cacheable) {
            const std::lock_guard lock{ g_descriptionMutex };
            if (const auto it = g_descriptionCache.find(id); it != g_descriptionCache.end()) {
                return it->second;
            }
        }
        RE::BSString text;
        description->GetDescription(text, form);
        std::string result = text.data() ? text.data() : "";
        // Many mod spells have no description; the Magic menu builds one from the effects. Ask the
        // game for the same text, without number tags (engine call 11299/11427).
        if (result.empty() && form) {
            if (auto* magic = form->As<RE::MagicItem>()) {
                RE::BSString built;
                RE::MagicSystem::GetMagicItemDescription(built, magic, "", "");
                result = built.data() ? built.data() : "";
            }
        }
        result = StripNumberTags(result);
        if (cacheable) {
            const std::lock_guard lock{ g_descriptionMutex };
            g_descriptionCache.emplace(id, result);
        }
        return result;
    }

    void ClearDescriptionCache()
    {
        const std::lock_guard lock{ g_descriptionMutex };
        g_descriptionCache.clear();
    }

    class SpellVisitor final : public RE::Actor::ForEachSpellVisitor
    {
    public:
        SpellVisitor(RE::Actor* actor, std::vector<SpellRow>& rows) :
            actor_(actor), rows_(rows)
        {}

        RE::BSContainer::ForEachResult Visit(RE::SpellItem* spell) override
        {
            if (!spell) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            // Race, base-NPC and added spell lists can overlap; list each once.
            if (!seen_.insert(spell->GetFormID()).second) {
                ++duplicates;
                return RE::BSContainer::ForEachResult::kContinue;
            }

            const char* name = spell->GetName();
            if (!name || name[0] == '\0') {
                return RE::BSContainer::ForEachResult::kContinue;
            }

            SpellRow row;
            row.name = name;
            row.cost = static_cast<std::int32_t>(spell->CalculateMagickaCost(actor_));
            row.description = DescriptionOf(spell, spell);

            switch (spell->GetSpellType()) {
            case RE::MagicSystem::SpellType::kSpell:
                row.type = "Spell";
                row.category = SchoolCategory(spell->GetAssociatedSkill());
                for (const auto* effect : spell->effects) {
                    if (effect && effect->baseEffect) {
                        row.skillLevel = (std::max)(row.skillLevel, effect->baseEffect->GetMinimumSkillLevel());
                    }
                }
                break;
            case RE::MagicSystem::SpellType::kPower:
                row.type = "Power";
                row.category = "Powers";
                break;
            case RE::MagicSystem::SpellType::kLesserPower:
                row.type = "Lesser Power";
                row.category = "Powers";
                break;
            case RE::MagicSystem::SpellType::kVoicePower:
                // A shout's internals -- the game lists the shout, not these.
                ++voicePowers;
                return RE::BSContainer::ForEachResult::kContinue;
            case RE::MagicSystem::SpellType::kAbility:
                // Always-on abilities (race, perks, mods) aren't in the game's Magic menu; their visible
                // effects show under Active Effects instead.
                ++abilities;
                return RE::BSContainer::ForEachResult::kContinue;
            default:
                // Diseases/poisons/enchantments etc. surfaced via VisitSpells
                // are not meaningful in a spell list; skip them.
                return RE::BSContainer::ForEachResult::kContinue;
            }

            const bool right = actor_->GetEquippedObject(false) == spell;
            const bool left = actor_->GetEquippedObject(true) == spell;
            const bool voice = actor_->GetActorRuntimeData().selectedPower == spell;
            row.equipped = right || left || voice;
            row.slot = right && left ? "both" : right ? "right" : left ? "left" : voice ? "voice" : "";
            row.formId = std::to_string(spell->GetFormID());
            row.favorite = IsMagicFavorite(spell);
            row.actions = AllowedSpellActions(spell, right, left, voice, row.favorite);

            rows_.push_back(std::move(row));
            return RE::BSContainer::ForEachResult::kContinue;
        }

        std::size_t abilities = 0;
        std::size_t voicePowers = 0;
        std::size_t duplicates = 0;

    private:
        RE::Actor* actor_;
        std::vector<SpellRow>& rows_;
        std::unordered_set<RE::FormID> seen_;
    };

    void RefreshSpells(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: spell refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: spell send failed because the Meridian view is invalid");
            return;
        }

        std::vector<SpellRow> rows;

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            logger::warn("DovahHub: spells unavailable because the player reference is unavailable");
        } else {
            SpellVisitor visitor{ player, rows };
            player->VisitSpells(visitor);
            std::size_t powers = 0;
            for (const auto& row : rows) {
                if (row.category == "Powers") {
                    ++powers;
                }
            }
            logger::info("DovahHub: spells listed {} (powers {}); left out {} abilities, {} voice powers, {} repeats",
                rows.size(), powers, visitor.abilities, visitor.voicePowers, visitor.duplicates);

            if (auto* dataHandler = RE::TESDataHandler::GetSingleton()) {
                // What's equipped is the voice slot (Actor::selectedPower: a power or a shout).
                // GetCurrentShout() reads the shout being performed, not the equipped one.
                const auto* voiceForm = player->GetActorRuntimeData().selectedPower;
                for (auto* shout : dataHandler->GetFormArray<RE::TESShout>()) {
                    if (!shout || !shout->GetKnown()) {
                        continue;
                    }

                    const char* name = shout->GetName();
                    if (!name || name[0] == '\0') {
                        continue;
                    }

                    SpellRow row;
                    row.name = name;
                    row.category = "Shouts";
                    row.type = "Shout";
                    row.cost = 0;
                    row.equipped = (shout == voiceForm);
                    row.description = DescriptionOf(shout, shout);
                    row.formId = std::to_string(shout->GetFormID());
                    row.slot = row.equipped ? "voice" : "";
                    row.favorite = IsMagicFavorite(shout);
                    if (!row.equipped) {
                        row.actions.emplace_back("equipShout");
                    }
                    row.actions.emplace_back(row.favorite ? "unfavorite" : "favorite");
                    rows.push_back(std::move(row));
                }
            }

            if (auto* magicTarget = player->AsMagicTarget()) {
                if (auto* activeEffects = magicTarget->GetActiveEffectList()) {
                    // Match the game's Active Effects menu: hide "Hide in UI" effects (perk/mod bookkeeping),
                    // effects whose conditions aren't met, and dispelled ones. Exact repeats from the same
                    // source are listed once.
                    std::unordered_set<std::string> seenEffects;
                    for (auto* activeEffect : *activeEffects) {
                        if (!activeEffect || !activeEffect->effect || !activeEffect->effect->baseEffect) {
                            continue;
                        }

                        auto* baseEffect = activeEffect->effect->baseEffect;
                        if (baseEffect->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHideInUI) ||
                            activeEffect->flags.any(RE::ActiveEffect::Flag::kInactive, RE::ActiveEffect::Flag::kDispelled) ||
                            activeEffect->conditionStatus.get() == RE::ActiveEffect::ConditionStatus::kFalse) {
                            continue;
                        }

                        const char* name = baseEffect->GetName();
                        if (!name || name[0] == '\0') {
                            continue;
                        }
                        const auto dedupeKey = std::to_string(baseEffect->GetFormID()) + "|" +
                                               std::to_string(activeEffect->spell ? activeEffect->spell->GetFormID() : 0);
                        if (!seenEffects.insert(dedupeKey).second) {
                            continue;
                        }

                        SpellRow row;
                        row.name = name;
                        row.category = "Active Effects";
                        row.type = "Effect";
                        row.cost = 0;
                        row.equipped = false;
                        if (auto* sourceSpell = activeEffect->spell ? activeEffect->spell->As<RE::SpellItem>() : nullptr) {
                            row.description = DescriptionOf(sourceSpell, sourceSpell);
                        }
                        rows.push_back(std::move(row));
                    }
                }
            }
        }

        std::string script = "window.dovahhubSetSpells([";
        bool firstSpell = true;
        for (const auto& row : rows) {
            if (!firstSpell) {
                script.push_back(',');
            }
            script += "{\"name\":";
            script += EscapeJavaScriptString(row.name);
            script += ",\"category\":";
            script += EscapeJavaScriptString(row.category);
            script += ",\"type\":";
            script += EscapeJavaScriptString(row.type);
            script += ",\"cost\":";
            script += std::to_string(row.cost);
            script += ",\"equipped\":";
            script += (row.equipped ? "true" : "false");
            script += ",\"description\":";
            script += EscapeJavaScriptString(row.description);
            script += ",\"formId\":";
            script += EscapeJavaScriptString(row.formId);
            script += ",\"slot\":";
            script += EscapeJavaScriptString(row.slot);
            script += ",\"favorite\":";
            script += row.favorite ? "true" : "false";
            if (row.skillLevel >= 0) {
                script += ",\"level\":";
                script += std::to_string(row.skillLevel);
            }
            script += ",\"actions\":[";
            for (std::size_t i = 0; i < row.actions.size(); ++i) {
                if (i) {
                    script.push_back(',');
                }
                script += EscapeJavaScriptString(row.actions[i]);
            }
            script += "]}";
            firstSpell = false;
        }
        script += "]);";

        logger::info("DovahHub: spell snapshot resolved with entry count {}", rows.size());
        if (rows.empty()) {
            logger::info("DovahHub: spell snapshot is empty");
        }

        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: spells sent to page");
        } else {
            logger::error("DovahHub: spell send failed because Meridian rejected the dispatch");
        }
    }

    // Best-effort mapping from vanilla LocType keywords to location buckets.
    std::string LocationCategory(RE::BGSLocation* location)
    {
        if (location->HasKeywordByEditorID("LocTypeCity")) {
            return "Cities";
        }
        if (location->HasKeywordByEditorID("LocTypeTown")) {
            return "Towns";
        }
        if (location->HasKeywordByEditorID("LocTypeSettlement")) {
            return "Settlements";
        }
        if (location->HasAnyKeywordByEditorID(
                { "LocTypeCamp", "LocTypeGiantCamp", "LocTypeOrcStronghold", "LocTypeBanditCamp" })) {
            return "Camps";
        }
        if (location->HasAnyKeywordByEditorID({ "LocTypeMilitaryFort", "LocTypeFort", "LocTypeCastle" })) {
            return "Fortresses";
        }
        if (location->HasAnyKeywordByEditorID({ "LocTypeDungeon", "LocTypeCave", "LocTypeDraugrCrypt",
                "LocTypeMine", "LocTypeShipwreck", "LocTypeWarZone", "LocTypeCombatHideout",
                "LocTypeClearable" })) {
            return "Dungeons";
        }
        return "Other";
    }

    // The game's quest type, one category each, grouped as the vanilla journal does.
    // Quests without a type go under "Other".
    std::string QuestCategory(RE::QUEST_DATA::Type type)
    {
        using Type = RE::QUEST_DATA::Type;
        switch (type) {
        case Type::kMainQuest: return "Main Quest";
        case Type::kMagesGuild: return "College of Winterhold";
        case Type::kThievesGuild: return "Thieves Guild";
        case Type::kDarkBrotherhood: return "Dark Brotherhood";
        case Type::kCompanionsQuest: return "Companions";
        case Type::kMiscellaneous: return "Miscellaneous";
        case Type::kDaedric: return "Daedric";
        case Type::kSideQuest: return "Side Quest";
        case Type::kCivilWar: return "Civil War";
        case Type::kDLC01_Vampire: return "Dawnguard";
        case Type::kDLC02_Dragonborn: return "Dragonborn";
        default: return "Other";
        }
    }

    struct QuestObjectiveRow
    {
        std::string text;
        bool completed;
    };

    struct QuestRow
    {
        std::string id;
        std::string name;
        std::string category;
        bool completed;
        bool tracked = false;  // the journal's "active" tick
        std::string journal;
        std::vector<QuestObjectiveRow> objectives;
        std::string noteId;
        std::string note;
    };

    // Quest text carries substitution tokens ("<Alias=Target>", "<Alias.ShortName=Target>",
    // "<Global=Count>" ...) that the game fills in at display time. Resolve reference aliases
    // through the quest's alias map and globals by editor ID. Anything else (location aliases,
    // empty aliases) falls back to the alias name, spaced out, so a raw token never shows.
    bool EqualsIgnoreCase(std::string_view a, std::string_view b)
    {
        return a.size() == b.size() &&
               std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                   return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
               });
    }

    // "BanditLeader" -> "Bandit Leader", "Mine_Boss" -> "Mine Boss".
    std::string HumanizeAliasName(std::string_view name)
    {
        std::string out;
        for (std::size_t i = 0; i < name.size(); ++i) {
            const char c = name[i];
            if (c == '_') {
                out.push_back(' ');
                continue;
            }
            if (i > 0 && std::isupper(static_cast<unsigned char>(c)) && std::islower(static_cast<unsigned char>(name[i - 1]))) {
                out.push_back(' ');
            }
            out.push_back(c);
        }
        return out;
    }

    std::string ResolveAliasToken(RE::TESQuest* quest, std::string_view aliasName, std::string_view modifier)
    {
        RE::TESObjectREFR* ref = nullptr;
        if (quest) {
            for (auto* alias : quest->aliases) {
                if (!alias || !EqualsIgnoreCase(alias->aliasName.c_str(), aliasName)) {
                    continue;
                }
                if (std::string_view(alias->GetTypeString().c_str()) == std::string_view("Ref")) {
                    ref = static_cast<RE::BGSRefAlias*>(alias)->GetReference();
                }
                break;
            }
        }

        const bool pronoun = modifier.starts_with("Pronoun");
        if (ref) {
            auto* actor = ref->As<RE::Actor>();
            auto* npc = actor ? actor->GetActorBase() : nullptr;
            if (pronoun && npc) {
                const bool female = npc->IsFemale();
                std::string word = "they";
                if (modifier.find("PosObj") != std::string_view::npos) {
                    word = female ? "hers" : "his";
                } else if (modifier.find("Pos") != std::string_view::npos) {
                    word = female ? "her" : "his";
                } else if (modifier.find("Obj") != std::string_view::npos) {
                    word = female ? "her" : "him";
                } else if (modifier.find("Ref") != std::string_view::npos) {
                    word = female ? "herself" : "himself";
                } else {
                    word = female ? "she" : "he";
                }
                if (modifier.find("Cap") != std::string_view::npos && !word.empty()) {
                    word[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
                }
                return word;
            }
            if (modifier == std::string_view("ShortName") && npc && !npc->shortName.empty()) {
                return npc->shortName.c_str();
            }
            if (const char* name = ref->GetDisplayFullName(); name && name[0] != '\0') {
                return name;
            }
        }
        if (pronoun) {
            if (modifier.find("PosObj") != std::string_view::npos) return "theirs";
            if (modifier.find("Pos") != std::string_view::npos) return "their";
            if (modifier.find("Obj") != std::string_view::npos) return "them";
            if (modifier.find("Ref") != std::string_view::npos) return "themselves";
            return "they";
        }
        return HumanizeAliasName(aliasName);
    }

    std::string ResolveQuestText(RE::TESQuest* quest, std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        std::size_t pos = 0;
        while (pos < text.size()) {
            const auto open = text.find('<', pos);
            const auto close = open == std::string_view::npos ? std::string_view::npos : text.find('>', open);
            if (open == std::string_view::npos || close == std::string_view::npos) {
                out.append(text.substr(pos));
                break;
            }
            out.append(text.substr(pos, open - pos));
            const auto token = text.substr(open + 1, close - open - 1);
            const auto equals = token.find('=');
            const auto kind = equals == std::string_view::npos ? std::string_view{} : token.substr(0, equals);
            const auto name = equals == std::string_view::npos ? std::string_view{} : token.substr(equals + 1);

            if (kind == std::string_view("Global") && !name.empty()) {
                auto* global = RE::TESForm::LookupByEditorID<RE::TESGlobal>(name);
                if (global && std::isfinite(global->value)) {
                    char buffer[32]{};
                    if (global->value == std::floor(global->value)) {
                        std::snprintf(buffer, sizeof(buffer), "%.0f", global->value);
                    } else {
                        std::snprintf(buffer, sizeof(buffer), "%.1f", global->value);
                    }
                    out += buffer;
                } else {
                    out += '?';
                }
            } else if (kind.starts_with("Alias") && !name.empty() && (kind.size() == 5 || kind[5] == '.')) {
                out += ResolveAliasToken(quest, name, kind.size() > 5 ? kind.substr(6) : std::string_view{});
            } else {
                // Not a substitution token (e.g. literal angle brackets): keep it.
                out.append(text.substr(open, close - open + 1));
            }
            pos = close + 1;
        }
        return out;
    }

    void RefreshQuests(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: quest refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: quest send failed because the Meridian view is invalid");
            return;
        }

        std::vector<QuestRow> rows;

        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!player || !dataHandler) {
            logger::warn("DovahHub: quests unavailable because the player or data handler is unavailable");
        } else {
            // Per-playthrough objective state comes from here (BGSQuestObjective::state isn't reliable).
            // Built once per refresh.
            std::unordered_map<RE::BGSQuestObjective*, RE::QUEST_OBJECTIVE_STATE> objectiveStates;
            for (const auto& instanced : player->GetPlayerRuntimeData().objectives) {
                if (instanced.Objective) {
                    objectiveStates[instanced.Objective] = instanced.InstanceState;
                }
            }

            // Quests the journal knows about. TESQuest::IsActive() is the journal's tracked flag, not
            // "running", so it can't filter on its own. Only objectives the journal actually shows count
            // (displayed, or completed/failed and still displayed); otherwise hidden quests such as
            // My Time of Need slip in.
            std::unordered_set<const RE::TESQuest*> journalQuests;
            for (const auto& [objective, state] : objectiveStates) {
                using State = RE::QUEST_OBJECTIVE_STATE;
                const bool shown = state == State::kDisplayed || state == State::kCompletedDisplayed || state == State::kFailedDisplayed;
                if (objective->ownerQuest && shown) {
                    journalQuests.insert(objective->ownerQuest);
                }
            }

            for (auto* quest : dataHandler->GetFormArray<RE::TESQuest>()) {
                if (!quest) {
                    continue;
                }
                const bool inJournal = quest->IsEnabled() && journalQuests.contains(quest);
                if (!(inJournal || quest->IsActive() || quest->IsCompleted())) {
                    continue;
                }

                const char* name = quest->GetFullName();
                if (!name || name[0] == '\0') {
                    continue;
                }

                QuestRow row;
                row.id = std::to_string(quest->GetFormID());
                row.name = ResolveQuestText(quest, name);
                row.category = QuestCategory(quest->GetType());
                row.completed = quest->IsCompleted();
                row.tracked = !row.completed && quest->IsActive();
                row.noteId = "quest:" + FormKey(quest);
                if (const auto it = g_noteMap.find(row.noteId); it != g_noteMap.end()) {
                    row.note = it->second;
                }

                // Current journal text comes from the player's quest log (a static stage read has no link
                // back to log text). The entry from the highest stage reached is the latest. Many misc
                // quests have none; the page shows the objectives instead.
                std::vector<RE::TESQuestStageItem*> logItems;
                for (auto* item : player->GetQuestLog()) {
                    if (item && item->owner == quest && item->hasLogEntry) {
                        logItems.push_back(item);
                    }
                }
                std::stable_sort(logItems.begin(), logItems.end(), [](const RE::TESQuestStageItem* a, const RE::TESQuestStageItem* b) {
                    const auto stageOf = [](const RE::TESQuestStageItem* item) { return item->owningStage ? item->owningStage->data.index : 0; };
                    return stageOf(a) > stageOf(b);
                });
                for (auto* item : logItems) {
                    if (const char* logText = item->GetLogEntry(quest); logText && logText[0] != '\0') {
                        row.journal = ResolveQuestText(quest, logText);
                        break;
                    }
                }

                for (auto* objective : quest->objectives) {
                    if (!objective) {
                        continue;
                    }

                    const char* rawObjectiveText = objective->displayText.c_str();
                    if (!rawObjectiveText || rawObjectiveText[0] == '\0') {
                        continue;
                    }
                    const std::string objectiveText = ResolveQuestText(quest, rawObjectiveText);

                    const auto stateIt = objectiveStates.find(objective);
                    if (stateIt == objectiveStates.end()) {
                        // No runtime instance for this objective: show it as completed only if the quest is done,
                        // otherwise skip rather than guess.
                        if (row.completed) {
                            row.objectives.push_back({ objectiveText, true });
                        }
                        continue;
                    }

                    switch (stateIt->second) {
                    case RE::QUEST_OBJECTIVE_STATE::kDisplayed:
                        row.objectives.push_back({ objectiveText, false });
                        break;
                    case RE::QUEST_OBJECTIVE_STATE::kCompleted:
                    case RE::QUEST_OBJECTIVE_STATE::kCompletedDisplayed:
                    case RE::QUEST_OBJECTIVE_STATE::kFailed:
                    case RE::QUEST_OBJECTIVE_STATE::kFailedDisplayed:
                        row.objectives.push_back({ objectiveText, true });
                        break;
                    default:
                        // kDormant: not yet revealed to the player, skip.
                        break;
                    }
                }

                rows.push_back(std::move(row));
            }
        }

        std::string script = "window.dovahhubSetQuests({\"quests\":[";
        bool firstQuest = true;
        for (const auto& row : rows) {
            if (!firstQuest) {
                script.push_back(',');
            }
            script += "{\"id\":";
            script += EscapeJavaScriptString(row.id);
            script += ",\"name\":";
            script += EscapeJavaScriptString(row.name);
            script += ",\"category\":";
            script += EscapeJavaScriptString(row.category);
            script += ",\"completed\":";
            script += (row.completed ? "true" : "false");
            script += ",\"tracked\":";
            script += (row.tracked ? "true" : "false");
            script += ",\"journal\":";
            script += EscapeJavaScriptString(row.journal);
            script += ",\"noteId\":";
            script += EscapeJavaScriptString(row.noteId);
            script += ",\"note\":";
            script += EscapeJavaScriptString(row.note);
            script += ",\"objectives\":[";
            bool firstObjective = true;
            for (const auto& objective : row.objectives) {
                if (!firstObjective) {
                    script.push_back(',');
                }
                script += "{\"text\":";
                script += EscapeJavaScriptString(objective.text);
                script += ",\"completed\":";
                script += (objective.completed ? "true" : "false");
                script += '}';
                firstObjective = false;
            }
            script += "]}";
            firstQuest = false;
        }
        script += "]});";

        const auto openQuests = std::ranges::count_if(rows, [](const QuestRow& row) { return !row.completed; });
        logger::info("DovahHub: quest snapshot resolved with count {} ({} open, {} completed)", rows.size(), openQuests, rows.size() - static_cast<std::size_t>(openQuests));
        if (rows.empty()) {
            logger::info("DovahHub: quest snapshot is empty");
        }

        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: quest snapshot sent");
        } else {
            logger::error("DovahHub: quest send failed because Meridian rejected the dispatch");
        }
    }

    // --- Portrait storage. Portraits and their metadata live in the page's own folder so the
    // page can load them by relative URL. ---

    std::filesystem::path GetDovahHubModuleDirectory()
    {
        HMODULE module = nullptr;
        GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(&GetDovahHubModuleDirectory),
            &module);

        wchar_t buffer[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(module, buffer, MAX_PATH);
        if (length == 0 || length == MAX_PATH) {
            return {};
        }
        return std::filesystem::path(buffer).parent_path();
    }

    // The folder Meridian really serves mod://wayframe/ from. Meridian canonicalises the folder
    // and 404s anything outside it; under MO2 the game's new files land in overwrite/, so files
    // the page loads are written to the same canonical folder. Resolved from index.html (a
    // file, always in our own mod folder) rather than the folder itself, which MO2 may redirect
    // to overwrite/ and never recover from.
    std::filesystem::path GetServedWebDirectory()
    {
        // .../Data/SKSE/Plugins -> Data. PrismaUI serves pages from Data/PrismaUI/views/.
        const auto virtualDir = GetDovahHubModuleDirectory().parent_path().parent_path() / "PrismaUI" / "views" / "DovahHub";
        std::error_code error;
        const auto page = std::filesystem::canonical(virtualDir / "index.html", error);
        if (!error && !page.empty()) {
            return page.parent_path();
        }
        auto canonical = std::filesystem::weakly_canonical(virtualDir, error);
        if (error || canonical.empty()) {
            return virtualDir;
        }
        return canonical;
    }

    // If the canonical folder isn't where index.html is, another copy (overwrite/ under MO2) has
    // taken priority and the page will 404, so log it plainly and tell the player in game once
    // a save has loaded.
    std::string g_servedFolderWarning;

    void CheckServedWebDirectory()
    {
        // PrismaUI's folder. A copy in MO2's overwrite (portraits and maps go there) is fine since
        // PrismaUI reads each file through MO2; only a second DovahHub mod is a problem.
        const auto virtualDir = GetDovahHubModuleDirectory().parent_path().parent_path() / "PrismaUI" / "views" / "DovahHub";
        std::error_code error;
        const auto folder = std::filesystem::weakly_canonical(virtualDir, error);
        const auto served = GetServedWebDirectory();
        const auto utf8 = [](const std::filesystem::path& path) {
            const auto text = path.u8string();
            return std::string(text.begin(), text.end());
        };
        // ...\mods\<name>\PrismaUI\views\DovahHub, or ...\overwrite\PrismaUI\views\DovahHub.
        const auto owner = !error ? utf8(folder.parent_path().parent_path().parent_path().filename()) : std::string{};
        if (!error && folder != served && owner == "overwrite") {
            logger::info("DovahHub: page folder is {} (Mod Organizer's overwrite also has one: fine under PrismaUI)", utf8(served));
        } else if (!error && folder != served) {
            g_servedFolderWarning = Ui("DovahHub can't open its page: more than one DovahHub mod is enabled ({0} is also installed). In Mod Organizer, untick the older DovahHub, then restart the game.", owner);
            logger::error("DovahHub: two DovahHub page folders: {} and {}. Untick the older DovahHub mod.",
                          utf8(folder), utf8(served));
        } else {
            logger::info("DovahHub: page folder is {}", utf8(served));
        }
    }

    // Shown once per session after a save loads (the HUD isn't up at data load). Uses the game's
    // MessageBoxMenu::Create (ID 442726); "OK" is the fallback when sOk is missing.
    void ShowServedFolderWarning()
    {
        static bool shown = false;
        if (g_servedFolderWarning.empty() || shown) {
            return;
        }
        shown = true;
        SKSE::GetTaskInterface()->AddTask([]() {
            const char* ok = "OK";
            if (auto* settings = RE::GameSettingCollection::GetSingleton()) {
                if (auto* setting = settings->GetSetting("sOk")) {
                    if (const char* text = setting->GetString(); text && text[0] != '\0') {
                        ok = text;
                    }
                }
            }
            RE::BSString message(DovahHub::NativeText::Text(g_servedFolderWarning).c_str());
            RE::BSTArray<RE::BSString> buttons;
            buttons.push_back(RE::BSString(ok));
            const RE::BSTSmartPointer<RE::IMessageBoxCallback> callback;
            const bool created = RE::MessageBoxMenu::Create(message, callback, 0, 4, 10, buttons);
            logger::info("DovahHub: served-folder warning shown in game ({})", created ? "ok" : "not created");
        });
    }

    // Files made while the game runs (portraits, maps) go through the game's own Data path. Under
    // MO2 that's the VFS, which records new files in overwrite/ so PrismaUI can load them at once.
    // Writing to the mod folder directly hid them until the next start.
    std::filesystem::path GetWritableWebDirectory()
    {
        return GetDovahHubModuleDirectory().parent_path().parent_path() / "PrismaUI" / "views" / "DovahHub";
    }

    // Portraits, saved heads, notes, ranks and the wardrobe are about the game's people, not one
    // save, so every save shares one folder.
    std::filesystem::path GetPortraitDirectory()
    {
        return GetWritableWebDirectory() / "portraits";
    }

    // --- Modules. The core is the companion and social screens (People, Companions,
    // Relationships, Wardrobe, Journey, Character, Loot, Bestiary, Library, Settings). Other
    // screens are optional, each installed by an add-on that drops a marker file at
    // PrismaUI/views/DovahHub/modules/<name>.module. Without it the tab is hidden, nothing is
    // read for it, and the game's own menus are used. ---
    enum class Module : std::size_t
    {
        Inventory,
        Magic,
        Map,
        Quests,
        Skills,
        Crafting,
        Containers,
        Mods,
        Story,
        Count
    };
    constexpr std::array<std::string_view, static_cast<std::size_t>(Module::Count)> kModuleNames{
        "inventory", "magic", "map", "quests", "skills", "crafting", "containers", "mods", "story"
    };
    std::array<std::atomic_bool, static_cast<std::size_t>(Module::Count)> g_moduleOn{};

    bool ModuleOn(Module a_module)
    {
        return g_moduleOn[static_cast<std::size_t>(a_module)].load();
    }

    void DetectModules()
    {
        std::string found;
        for (std::size_t i = 0; i < kModuleNames.size(); ++i) {
            std::error_code error;
            const auto marker = GetWritableWebDirectory() / "modules" / (std::string(kModuleNames[i]) + ".module");
            const bool on = std::filesystem::exists(marker, error) && !error;
            g_moduleOn[i].store(on);
            if (on) {
                found += found.empty() ? "" : ", ";
                found += kModuleNames[i];
            }
        }
        logger::info("DovahHub: modules installed: {}", found.empty() ? std::string("none (the social core only)") : found);
    }

    // ["inventory","map",...]: the installed modules, for the page.
    std::string ModuleListJson()
    {
        std::string json = "[";
        for (std::size_t i = 0; i < kModuleNames.size(); ++i) {
            if (g_moduleOn[i].load()) {
                json += json.size() > 1 ? "," : "";
                json += "\"" + std::string(kModuleNames[i]) + "\"";
            }
        }
        // Modules other plugins registered (DovahHub_API.h) gate their tabs the same way.
        for (const auto& id : DovahHub::ModuleHost::RegisteredIds()) {
            json += json.size() > 1 ? "," : "";
            json += "\"" + id + "\"";
        }
        return json + "]";
    }

    // A second copy of portraits, chosen pictures, portraits.txt and notes.txt outside the mod
    // folder (beside DovahHub.log), so removing a version in MO2 can't lose them. Restored at
    // data load (CarryOverPortraits).
    std::filesystem::path GetPortraitStore()
    {
        const auto logs = SKSE::log::log_directory();
        return logs ? *logs / "DovahHub" / "portraits" : std::filesystem::path{};
    }

    std::filesystem::path GetCharacterCardDirectory()
    {
        const auto logs = SKSE::log::log_directory();
        return logs ? *logs / "DovahHub" / "Cards" : std::filesystem::path{};
    }

    // Some builds kept these files in a folder per save (save-*, new-*, unbound), so they seemed
    // to vanish whenever another save loaded. Fold anything new in those folders back into the
    // shared one: pictures it lacks are moved in, notes / ranks / portrait entries it lacks are
    // added, and the newer wardrobe.json wins (the other is kept as wardrobe.json.bak-<folder>).
    // Each folded folder is renamed <name>.merged, so this runs once.
    void FoldPerSaveFolders(const std::filesystem::path& a_root)
    {
        namespace fs = std::filesystem;
        std::error_code error;
        if (a_root.empty() || !fs::is_directory(a_root, error)) {
            return;
        }
        std::vector<fs::path> folders;
        for (const auto& entry : fs::directory_iterator(a_root, error)) {
            std::error_code entryError;
            const auto name = entry.path().filename().string();
            if (entry.is_directory(entryError) && !name.ends_with(".merged") &&
                (name == "unbound" || name.starts_with("save-") || name.starts_with("new-"))) {
                folders.push_back(entry.path());
            }
        }
        const auto readLines = [](const fs::path& a_path) {
            std::vector<std::string> lines;
            std::ifstream file(a_path, std::ios::binary);
            for (std::string line; std::getline(file, line);) {
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (!line.empty()) {
                    lines.push_back(std::move(line));
                }
            }
            return lines;
        };
        // A line's identity: the id before the first tab, or the whole line for "#rank" lines.
        const auto keyOf = [](const std::string& a_line) {
            const auto tab = a_line.find('\t');
            return a_line.starts_with("#") || tab == std::string::npos ? a_line : a_line.substr(0, tab);
        };
        for (const auto& folder : folders) {
            std::size_t moved = 0, merged = 0;
            for (const auto& entry : fs::directory_iterator(folder, error)) {
                std::error_code fileError;
                if (!entry.is_regular_file(fileError)) {
                    continue;
                }
                const auto name = entry.path().filename().string();
                const auto target = a_root / entry.path().filename();
                if (name == "portraits.txt" || name == "notes.txt" || name == "ranks.txt") {
                    auto lines = readLines(target);
                    std::set<std::string> keys;
                    for (const auto& line : lines) {
                        keys.insert(keyOf(line));
                    }
                    bool changed = false;
                    for (auto& line : readLines(entry.path())) {
                        if (!keys.insert(keyOf(line)).second) {
                            continue;
                        }
                        // "#rank" lines stay together at the top, in order.
                        if (line.starts_with("#")) {
                            const auto last = std::find_if(lines.rbegin(), lines.rend(), [](const std::string& a_l) { return a_l.starts_with("#"); });
                            lines.insert(last.base(), std::move(line));
                        } else {
                            lines.push_back(std::move(line));
                        }
                        changed = true;
                        ++merged;
                    }
                    if (changed) {
                        std::ofstream out(target, std::ios::binary | std::ios::trunc);
                        for (const auto& line : lines) {
                            out << line << '\n';
                        }
                    }
                    continue;
                }
                if (name == "wardrobe.json") {
                    const bool shared = fs::exists(target, fileError);
                    if (!shared || fs::last_write_time(entry.path(), fileError) > fs::last_write_time(target, fileError)) {
                        if (shared) {
                            fs::copy_file(target, a_root / ("wardrobe.json.bak-" + folder.filename().string()), fs::copy_options::overwrite_existing, fileError);
                        }
                        fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing, fileError);
                        ++merged;
                    }
                    continue;
                }
                if (fs::exists(target, fileError)) {
                    continue;
                }
                fs::rename(entry.path(), target, fileError);
                if (fileError) {
                    fileError.clear();
                    fs::copy_file(entry.path(), target, fileError);
                }
                if (!fileError) {
                    ++moved;
                }
            }
            auto done = folder;
            done += ".merged";
            std::error_code renameError;
            fs::rename(folder, done, renameError);
            logger::info("DovahHub: folded {} into the shared portrait folder ({} pictures moved, {} entries merged)",
                         folder.filename().string(), moved, merged);
        }
    }

    void BackUpPortraitFile(const std::string& a_name)
    {
        const auto store = GetPortraitStore();
        if (store.empty() || a_name.empty()) {
            return;
        }
        std::error_code error;
        std::filesystem::create_directories(store, error);
        std::filesystem::copy_file(GetPortraitDirectory() / a_name, store / a_name,
                                   std::filesystem::copy_options::overwrite_existing, error);
        if (error) {
            logger::warn("DovahHub: backing up {} failed ({})", a_name, error.message());
        }
    }

    // Carry over files from the old Wayframe name, once per start. Nothing already present is
    // replaced and the old files are left in place:
    // - Data/SKSE/Plugins/Wayframe.ini -> DovahHub.ini (only if it has a key only we write)
    // - <SKSE log folder>/Wayframe/{portraits,Stories} -> .../DovahHub/...
    // - Data/PrismaUI/views/Wayframe/{portraits,maps} -> .../DovahHub/...
    std::filesystem::path GetSettingsPath();

    void CarryOverFromWayframe()
    {
        std::error_code error;
        const auto plugins = GetDovahHubModuleDirectory();
        const auto oldIni = plugins / "Wayframe.ini";
        const auto newIni = GetSettingsPath();
        if (!std::filesystem::exists(newIni, error) && std::filesystem::exists(oldIni, error)) {
            std::ifstream in(oldIni);
            const std::string text{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
            if (text.find("StoneTextures=") != std::string::npos || text.find("[Session]") != std::string::npos) {
                std::filesystem::copy_file(oldIni, newIni, error);
                logger::info("DovahHub: settings carried over from Wayframe.ini ({})", error ? error.message() : "ok");
            }
        }
        // Files already there are skipped before any copy is tried: copy with skip_existing tries
        // each copy first and fails it as "file exists", one failed call per file per start.
        std::string carried;
        const auto copyFolder = [&carried](const std::filesystem::path& a_from, const std::filesystem::path& a_to) {
            std::error_code e;
            if (!std::filesystem::is_directory(a_from, e)) {
                return;
            }
            std::size_t copied = 0;
            std::size_t present = 0;
            std::size_t failed = 0;
            for (auto it = std::filesystem::recursive_directory_iterator(a_from, e); !e && it != std::filesystem::recursive_directory_iterator(); it.increment(e)) {
                std::error_code fileError;
                if (!it->is_regular_file(fileError)) {
                    continue;
                }
                const auto target = a_to / std::filesystem::relative(it->path(), a_from, fileError);
                if (fileError) {
                    ++failed;
                    continue;
                }
                if (std::filesystem::exists(target, fileError)) {
                    ++present;
                    continue;
                }
                std::filesystem::create_directories(target.parent_path(), fileError);
                if (std::filesystem::copy_file(it->path(), target, fileError) && !fileError) {
                    ++copied;
                } else {
                    ++failed;
                }
            }
            carried += std::format("{}{} {} copied, {} already there, {} failed{}", carried.empty() ? "" : "; ", a_from.parent_path().filename().string() + "/" + a_from.filename().string(),
                                   copied, present, failed, e ? " (listing stopped: " + e.message() + ")" : std::string());
        };
        if (const auto logs = SKSE::log::log_directory()) {
            for (const char* folder : { "portraits", "Stories" }) {
                copyFolder(*logs / "Wayframe" / folder, *logs / "DovahHub" / folder);
            }
        }
        const auto oldWeb = plugins.parent_path().parent_path() / "PrismaUI" / "views" / "Wayframe";
        for (const char* folder : { "portraits", "maps" }) {
            copyFolder(oldWeb / folder, GetWritableWebDirectory() / folder);
        }
        if (!carried.empty()) {
            logger::info("DovahHub: carried over from Wayframe: {}", carried);
        }
    }

    // Older builds wrote portraits, portraits.txt and notes.txt to Data/MeridianUI/wayframe/portraits,
    // which under MO2 lands in overwrite/. At data load, copy anything at that old path into the
    // served folder without replacing existing files. Without a VFS both paths are the same.
    void MigratePortraitFolder()
    {
        const auto legacy = GetDovahHubModuleDirectory().parent_path().parent_path() / "MeridianUI" / "wayframe" / "portraits";
        const auto served = GetPortraitDirectory();
        std::error_code error;
        if (!std::filesystem::is_directory(legacy, error)) {
            return;
        }
        const auto legacyCanonical = std::filesystem::weakly_canonical(legacy, error);
        if (!error && legacyCanonical == served) {
            return;
        }
        std::filesystem::create_directories(served, error);
        if (error) {
            logger::warn("DovahHub: portrait folder could not be created for the move from the old location");
            return;
        }
        std::size_t copied = 0;
        try {
            for (const auto& entry : std::filesystem::directory_iterator(legacy, error)) {
                std::error_code fileError;
                if (!entry.is_regular_file(fileError)) {
                    continue;
                }
                const auto target = served / entry.path().filename();
                if (std::filesystem::exists(target, fileError)) {
                    continue;
                }
                if (std::filesystem::copy_file(entry.path(), target, fileError) && !fileError) {
                    ++copied;
                }
            }
        } catch (const std::exception&) {
            logger::warn("DovahHub: listing the old portrait folder failed part-way; {} file(s) moved", copied);
        }
        if (copied > 0) {
            logger::info("DovahHub: copied {} portrait/note file(s) from the Meridian build's folder (left in place)", copied);
        }
    }

    // --- Pictures made while the game runs. Under MO2, Meridian finds mod:// files through the
    // file list built at start-up, so a map or portrait made this session 404s until restart.
    // The page asks for it here and gets a data: URL. Only maps/<name> and portraits/<name> with
    // a plain file name and a .png/.jpg/.jpeg extension are served, and only from our folder. ---
    std::string Base64(const std::vector<unsigned char>& data)
    {
        static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        out.reserve((data.size() + 2) / 3 * 4);
        std::size_t i = 0;
        for (; i + 2 < data.size(); i += 3) {
            const std::uint32_t n = (static_cast<std::uint32_t>(data[i]) << 16) | (static_cast<std::uint32_t>(data[i + 1]) << 8) | data[i + 2];
            out.push_back(kAlphabet[(n >> 18) & 63]);
            out.push_back(kAlphabet[(n >> 12) & 63]);
            out.push_back(kAlphabet[(n >> 6) & 63]);
            out.push_back(kAlphabet[n & 63]);
        }
        if (i < data.size()) {
            const bool two = i + 1 < data.size();
            const std::uint32_t n = (static_cast<std::uint32_t>(data[i]) << 16) | (two ? static_cast<std::uint32_t>(data[i + 1]) << 8 : 0u);
            out.push_back(kAlphabet[(n >> 18) & 63]);
            out.push_back(kAlphabet[(n >> 12) & 63]);
            out.push_back(two ? kAlphabet[(n >> 6) & 63] : '=');
            out.push_back('=');
        }
        return out;
    }

    void OnWebGetImage(const char* a_payload)
    {
        const std::string path = ExtractJsonStringField(a_payload, "path");
        const auto slash = path.find('/');
        const std::string folder = slash == std::string::npos ? std::string() : path.substr(0, slash);
        const std::string name = slash == std::string::npos ? std::string() : path.substr(slash + 1);
        const bool plainName = !name.empty() && name.size() <= 200 && name.front() != '.' &&
                               name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == std::string::npos;
        std::string extension = plainName && name.rfind('.') != std::string::npos ? name.substr(name.rfind('.')) : std::string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const char* mime = extension == ".png" ? "image/png" : (extension == ".jpg" || extension == ".jpeg") ? "image/jpeg" : nullptr;
        if ((folder != "maps" && folder != "portraits") || !plainName || !mime) {
            logger::warn("DovahHub: picture request rejected ({})", path.substr(0, 120));
            return;
        }

        // Read and encode off the CEF thread; hand the script to the game
        // thread, where every other ExecuteJavaScript call runs.
        const auto generation = g_characterGeneration.load();
        const auto directory = folder == "portraits" ? GetPortraitDirectory() : GetWritableWebDirectory() / folder;
        std::thread([path, folder, name, mime = std::string(mime), directory, generation]() {
            constexpr std::uintmax_t kMaxBytes = 16u << 20;
            std::string dataUrl;
            std::error_code error;
            const auto file = directory / name;
            const auto size = std::filesystem::file_size(file, error);
            if (!error && size > 0 && size <= kMaxBytes) {
                std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
                std::ifstream in(file, std::ios::binary);
                if (in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
                    dataUrl = "data:" + mime + ";base64," + Base64(bytes);
                }
            }
            logger::info("DovahHub: picture {} sent to the page directly ({})", path,
                dataUrl.empty() ? "not found" : std::to_string(size) + " bytes");
            std::string script = "window.dovahhubImageData({\"path\":" + EscapeJavaScriptString(path) + ",\"dataUrl\":";
            script += dataUrl.empty() ? std::string("null") : "\"" + dataUrl + "\"";
            script += "});";
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([script = std::move(script), generation]() {
                    if (generation != g_characterGeneration.load()) return;
                    if (g_viewApi && g_viewApi->IsValid(g_view)) {
                        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
                    }
                });
            }
        }).detach();
    }

    // --- Skills. View-only: the 18 vanilla skills (actor values, PlayerSkills progress,
    // legendary counts, the game's perk trees) and every Custom Skills Framework skill. CSF has
    // no C++ API, but its skills are data: SKSE/Plugins/CustomSkills/*.json names the globals
    // for each skill's level, progress, legendary count and perk points, and its perk tree.
    // Nothing here changes the game. ---
    struct CustomSkillNode
    {
        std::string id;
        RE::FormID perk = 0;
        float x = 0.0f;
        float y = 0.0f;
        std::vector<std::string> links;
    };

    struct CustomSkillDef
    {
        std::string file;
        std::string id;
        std::string name;
        std::string description;
        RE::FormID level = 0;
        RE::FormID ratio = 0;
        RE::FormID legendary = 0;
        RE::FormID perkPoints = 0;
        std::vector<CustomSkillNode> nodes;
    };

    std::vector<CustomSkillDef> g_customSkills;

    // A plugin's form by its local ID -> the runtime FormID, or 0.
    RE::FormID LookupPluginForm(const std::string& plugin, std::uint32_t local)
    {
        if (plugin.empty() || local == 0) {
            return 0;
        }
        auto* handler = RE::TESDataHandler::GetSingleton();
        auto* form = handler ? handler->LookupForm(local & 0xFFFFFF, plugin) : nullptr;
        return form ? form->GetFormID() : 0;
    }

    // "Plugin.esp|4949B" -> the form's runtime FormID, or 0.
    RE::FormID ResolveFormRef(const nlohmann::json& value)
    {
        if (!value.is_string()) {
            return 0;
        }
        const auto text = value.get<std::string>();
        const auto bar = text.find('|');
        if (bar == std::string::npos || bar == 0 || bar + 1 >= text.size()) {
            return 0;
        }
        std::uint32_t local = 0;
        const char* begin = text.data() + bar + 1;
        const char* end = text.data() + text.size();
        if (begin + 2 <= end && begin[0] == '0' && (begin[1] == 'x' || begin[1] == 'X')) {
            begin += 2;
        }
        const auto [stop, error] = std::from_chars(begin, end, local, 16);
        if (error != std::errc{} || stop != end) {
            return 0;
        }
        return LookupPluginForm(text.substr(0, bar), local);
    }

    // CSF's JSON skills. Files that don't parse or aren't CSF format
    // version 1 are logged and skipped.
    void LoadCustomSkillsJson()
    {
        const auto folder = GetDovahHubModuleDirectory() / "CustomSkills";
        std::error_code error;
        if (!std::filesystem::is_directory(folder, error)) {
            return;
        }
        std::vector<std::filesystem::path> files;
        try {
            for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
                std::error_code fileError;
                if (entry.is_regular_file(fileError) && entry.path().extension() == ".json") {
                    files.push_back(entry.path());
                }
            }
        } catch (const std::exception&) {
        }
        std::sort(files.begin(), files.end());

        for (const auto& path : files) {
            const auto fileName = path.filename().string();
            std::ifstream in(path, std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            const auto root = nlohmann::json::parse(text, nullptr, false, true);
            if (root.is_discarded() || !root.is_object() || root.value("version", 0) != 1 || !root.contains("skills") ||
                !root["skills"].is_array()) {
                logger::warn("DovahHub: custom skills file {} skipped (not Custom Skills Framework version 1 JSON)", fileName);
                continue;
            }
            const auto perkPoints = root.contains("perkPoints") ? ResolveFormRef(root["perkPoints"]) : 0;
            for (const auto& skill : root["skills"]) {
                if (!skill.is_object()) {
                    continue;
                }
                CustomSkillDef def;
                def.file = fileName;
                def.id = skill.value("id", std::string());
                def.name = skill.contains("name") && skill["name"].is_string() ? skill["name"].get<std::string>() : def.id;
                def.description = skill.contains("description") && skill["description"].is_string() ? skill["description"].get<std::string>() : "";
                def.level = skill.contains("level") ? ResolveFormRef(skill["level"]) : 0;
                def.ratio = skill.contains("ratio") ? ResolveFormRef(skill["ratio"]) : 0;
                def.legendary = skill.contains("legendary") ? ResolveFormRef(skill["legendary"]) : 0;
                def.perkPoints = perkPoints;
                if (skill.contains("nodes") && skill["nodes"].is_array()) {
                    for (const auto& node : skill["nodes"]) {
                        if (!node.is_object()) {
                            continue;
                        }
                        CustomSkillNode entry;
                        entry.id = node.value("id", std::string());
                        entry.perk = node.contains("perk") ? ResolveFormRef(node["perk"]) : 0;
                        entry.x = node.contains("x") && node["x"].is_number() ? node["x"].get<float>() : 0.0f;
                        entry.y = node.contains("y") && node["y"].is_number() ? node["y"].get<float>() : 0.0f;
                        if (node.contains("links") && node["links"].is_array()) {
                            for (const auto& link : node["links"]) {
                                if (link.is_string()) {
                                    entry.links.push_back(link.get<std::string>());
                                }
                            }
                        }
                        def.nodes.push_back(std::move(entry));
                    }
                }
                if (def.id.empty()) {
                    continue;
                }
                logger::info("DovahHub: custom skill {} from {} ({} tree nodes)", def.id, fileName, def.nodes.size());
                g_customSkills.push_back(std::move(def));
            }
        }
    }

    // CSF legacy skills: the older Custom Skills Menu format CSF still reads,
    // CustomSkill.<id>.config.txt in NetScriptFramework/Plugins (or SKSE/Plugins). Flat
    // `Key = value` lines with # comments. Node0 is the perk-less root. A JSON skill with the
    // same id wins.
    std::string TrimConfigText(std::string_view text)
    {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string_view::npos) {
            return {};
        }
        const auto last = text.find_last_not_of(" \t\r\n");
        return std::string(text.substr(first, last - first + 1));
    }

    std::unordered_map<std::string, std::string> ReadLegacySkillConfig(const std::filesystem::path& path)
    {
        std::unordered_map<std::string, std::string> values;
        std::ifstream in(path, std::ios::binary);
        std::string line;
        bool firstLine = true;
        while (std::getline(in, line)) {
            if (firstLine && line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
            firstLine = false;
            const auto trimmed = TrimConfigText(line);
            if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') {
                continue;
            }
            const auto equals = trimmed.find('=');
            if (equals == std::string::npos) {
                continue;
            }
            auto key = TrimConfigText(std::string_view(trimmed).substr(0, equals));
            auto value = TrimConfigText(std::string_view(trimmed).substr(equals + 1));
            if (value.size() >= 2 && value.front() == '"') {
                const auto close = value.find('"', 1);
                value = close == std::string::npos ? value.substr(1) : value.substr(1, close - 1);
            } else if (const auto hash = value.find('#'); hash != std::string::npos) {
                value = TrimConfigText(std::string_view(value).substr(0, hash));
            }
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            values[key] = value;
        }
        return values;
    }

    // "0x800" (hex) or "2048" (decimal) -> the number, or 0.
    std::uint32_t ParseConfigFormId(const std::string& text)
    {
        const char* begin = text.data();
        const char* end = text.data() + text.size();
        int base = 10;
        if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
            begin += 2;
            base = 16;
        }
        std::uint32_t value = 0;
        const auto [stop, error] = std::from_chars(begin, end, value, base);
        return error == std::errc{} && stop == end ? value : 0;
    }

    float ParseConfigFloat(const std::string& text)
    {
        float value = 0.0f;
        const auto [stop, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc{} && std::isfinite(value) ? value : 0.0f;
    }

    void LoadCustomSkillsLegacy()
    {
        const auto data = GetDovahHubModuleDirectory().parent_path().parent_path();
        std::vector<std::filesystem::path> files;
        for (const auto& folder : { data / "NetScriptFramework" / "Plugins", data / "SKSE" / "Plugins" }) {
            std::error_code error;
            if (!std::filesystem::is_directory(folder, error)) {
                continue;
            }
            try {
                for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
                    std::error_code fileError;
                    const auto name = entry.path().filename().string();
                    if (entry.is_regular_file(fileError) && name.size() > 23 && name.starts_with("CustomSkill.") &&
                        name.ends_with(".config.txt")) {
                        files.push_back(entry.path());
                    }
                }
            } catch (const std::exception&) {
            }
        }

        for (const auto& path : files) {
            const auto fileName = path.filename().string();
            const auto id = fileName.substr(12, fileName.size() - 12 - 11);
            if (std::any_of(g_customSkills.begin(), g_customSkills.end(), [&](const CustomSkillDef& d) { return d.id == id; })) {
                continue;
            }
            const auto values = ReadLegacySkillConfig(path);
            const auto get = [&](const std::string& key) {
                const auto it = values.find(key);
                return it == values.end() ? std::string() : it->second;
            };
            const auto form = [&](const std::string& prefix) {
                return LookupPluginForm(get(prefix + "file"), ParseConfigFormId(get(prefix + "id")));
            };
            CustomSkillDef def;
            def.file = fileName;
            def.id = id;
            def.name = get("name").empty() ? id : get("name");
            def.description = get("description");
            def.level = form("level");
            def.ratio = form("ratio");
            def.legendary = form("legendary");
            def.perkPoints = form("perkpoints");
            // Node numbers aren't guaranteed contiguous, so every NodeN.Enable
            // key found is a node.
            std::vector<int> numbers;
            for (const auto& [key, value] : values) {
                if (key.starts_with("node") && key.ends_with(".enable")) {
                    int number = -1;
                    const auto digits = std::string_view(key).substr(4, key.size() - 4 - 7);
                    const auto [stop, error] = std::from_chars(digits.data(), digits.data() + digits.size(), number);
                    if (error == std::errc{} && stop == digits.data() + digits.size() && number >= 0) {
                        numbers.push_back(number);
                    }
                }
            }
            std::sort(numbers.begin(), numbers.end());
            for (const int number : numbers) {
                const auto prefix = "node" + std::to_string(number) + ".";
                auto enabled = get(prefix + "enable");
                std::transform(enabled.begin(), enabled.end(), enabled.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (enabled != "true" && enabled != "1") {
                    continue;
                }
                CustomSkillNode entry;
                entry.id = std::to_string(number);
                entry.perk = LookupPluginForm(get(prefix + "perkfile"), ParseConfigFormId(get(prefix + "perkid")));
                entry.x = ParseConfigFloat(get(prefix + "gridx")) + ParseConfigFloat(get(prefix + "x"));
                entry.y = ParseConfigFloat(get(prefix + "gridy")) + ParseConfigFloat(get(prefix + "y"));
                std::istringstream links(get(prefix + "links"));
                std::string link;
                while (links >> link) {
                    entry.links.push_back(link);
                }
                def.nodes.push_back(std::move(entry));
            }
            logger::info("DovahHub: custom skill {} from legacy config {} ({} tree nodes)", def.id, fileName, def.nodes.size());
            g_customSkills.push_back(std::move(def));
        }
    }

    // Once at data load (forms exist by then).
    void LoadCustomSkills()
    {
        g_customSkills.clear();
        LoadCustomSkillsJson();
        LoadCustomSkillsLegacy();
        logger::info("DovahHub: {} Custom Skills Framework skills loaded", g_customSkills.size());
    }

    // A "$Key" name through the game's translation table (the one CSF and the menus use);
    // anything else as is. Loose translation files (Data\Interface\Translations, UTF-16 LE
    // "$key<TAB>text" lines) are read once, keyed lower-case.
    const std::unordered_map<std::wstring, std::wstring>& LooseTranslations()
    {
        static std::unordered_map<std::wstring, std::wstring> table;
        static std::once_flag once;
        std::call_once(once, []() {
            std::string language = "ENGLISH";
            if (auto* ini = RE::INISettingCollection::GetSingleton()) {
                if (auto* setting = ini->GetSetting("sLanguage:General"); setting && setting->GetString() && *setting->GetString()) {
                    language = setting->GetString();
                }
            }
            std::transform(language.begin(), language.end(), language.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            std::error_code ec;
            for (const auto& file : std::filesystem::directory_iterator("Data/Interface/Translations", ec)) {
                auto name = file.path().filename().string();
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                if (!name.ends_with("_" + language + ".TXT")) {
                    continue;
                }
                std::ifstream in(file.path(), std::ios::binary);
                const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (bytes.size() < 2 || static_cast<unsigned char>(bytes[0]) != 0xFF || static_cast<unsigned char>(bytes[1]) != 0xFE) {
                    continue;
                }
                std::wstring content((bytes.size() - 2) / 2, L'\0');
                std::memcpy(content.data(), bytes.data() + 2, content.size() * 2);
                std::size_t start = 0;
                while (start < content.size()) {
                    auto stop = content.find(L'\n', start);
                    if (stop == std::wstring::npos) {
                        stop = content.size();
                    }
                    std::wstring line = content.substr(start, stop - start);
                    start = stop + 1;
                    if (!line.empty() && line.back() == L'\r') {
                        line.pop_back();
                    }
                    const auto tab = line.find(L'\t');
                    if (tab == std::wstring::npos || line.empty() || line[0] != L'$') {
                        continue;
                    }
                    std::wstring key = line.substr(0, tab);
                    for (auto& c : key) {
                        c = static_cast<wchar_t>(std::towlower(c));
                    }
                    table.emplace(std::move(key), line.substr(tab + 1));
                }
            }
            logger::info("DovahHub: translations: {} strings from loose {} files", table.size(), language);
        });
        return table;
    }

    // "$Key" -> the text the game shows. First the game's own translator, called the way its
    // text fields call it (GFxTranslator::Translate into a stack buffer, so nothing is allocated
    // across modules); this works whatever translator is installed. Then a case-insensitive walk
    // of the BSScaleformTranslator table if there is one (its find() misses keys), then the
    // loose files.
    std::string TranslateUiText(const std::string& text)
    {
        if (text.empty() || text[0] != '$') {
            return text;
        }
        const int wideLength = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring wide(static_cast<std::size_t>((std::max)(wideLength, 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), wideLength);
        const auto lower = [](std::wstring a_text) {
            for (auto& c : a_text) {
                c = static_cast<wchar_t>(std::towlower(c));
            }
            return a_text;
        };
        const auto toUtf8 = [](std::wstring_view a_value) {
            const int length = WideCharToMultiByte(CP_UTF8, 0, a_value.data(), static_cast<int>(a_value.size()), nullptr, 0, nullptr, nullptr);
            std::string out(static_cast<std::size_t>((std::max)(length, 0)), '\0');
            WideCharToMultiByte(CP_UTF8, 0, a_value.data(), static_cast<int>(a_value.size()), out.data(), length, nullptr, nullptr);
            return out;
        };

        auto* manager = RE::BSScaleformManager::GetSingleton();
        auto* loader = manager ? manager->loader : nullptr;
        auto* translator = loader ? loader->GetStateAddRef<RE::GFxTranslator>(RE::GFxState::StateType::kTranslator) : nullptr;
        std::wstring found;
        if (translator) {
            static RE::GFxWStringBuffer::Reserve<4096> reserve;  // game thread only
            static std::mutex translateMutex;
            const std::lock_guard lock{ translateMutex };
            RE::GFxWStringBuffer buffer(reserve);
            RE::GFxTranslator::TranslateInfo info;
            info.key = wide.c_str();
            info.result = &buffer;
            translator->Translate(&info);
            if (buffer.c_str() && buffer.length() > 0 && buffer.length() < 4096) {
                const std::wstring result(buffer.c_str(), buffer.length());
                if (result != wide) {
                    found = result;
                }
            }
            static bool logged = false;
            if (!logged) {
                logged = true;
                logger::info("DovahHub: translations: the game's translator {} ({} -> {})",
                             skyrim_cast<RE::BSScaleformTranslator*>(translator) ? "is the game's own" : "is another kind",
                             text, found.empty() ? std::string("(nothing)") : toUtf8(found));
            }
        }
        if (found.empty()) {
            if (auto* scaleform = translator ? skyrim_cast<RE::BSScaleformTranslator*>(translator) : nullptr) {
                static std::unordered_map<std::wstring, std::wstring> cache;
                static std::size_t cachedFrom = 0;
                static std::mutex cacheMutex;
                const std::lock_guard lock{ cacheMutex };
                const auto size = scaleform->translator.translationMap.size();
                if (size != cachedFrom) {
                    cache.clear();
                    for (const auto& [key, entry] : scaleform->translator.translationMap) {
                        if (key.c_str() && entry.c_str()) {
                            cache.emplace(lower(key.c_str()), entry.c_str());
                        }
                    }
                    cachedFrom = size;
                }
                if (const auto it = cache.find(lower(wide)); it != cache.end()) {
                    found = it->second;
                }
            }
        }
        if (translator) {
            translator->Release();
        }
        if (found.empty()) {
            const auto& loose = LooseTranslations();
            if (const auto it = loose.find(lower(wide)); it != loose.end()) {
                found = it->second;
            }
        }
        return found.empty() ? text.substr(1) : toUtf8(found);
    }

    std::optional<float> GlobalFormValue(RE::FormID id)
    {
        if (auto* global = id ? RE::TESForm::LookupByID<RE::TESGlobal>(id) : nullptr) {
            return global->value;
        }
        return std::nullopt;
    }

    // "Smithing 30" from a perk's conditions when they are plain
    // GetBaseActorValue >= N checks on skills; anything else is "other".
    std::string PerkRequirementText(const RE::BGSPerk* perk, bool& hasOther)
    {
        hasOther = false;
        std::string text;
        for (auto* item = perk->perkConditions.head; item; item = item->next) {
            const auto& data = item->data;
            const auto function = data.functionData.function.get();
            const auto av = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(data.functionData.params[0]));
            const bool skillCheck = function == RE::FUNCTION_DATA::FunctionID::kGetBaseActorValue && !data.flags.global &&
                                    data.flags.opCode == RE::CONDITION_ITEM_DATA::OpCode::kGreaterThanOrEqualTo &&
                                    av >= static_cast<std::uint32_t>(RE::ActorValue::kOneHanded) &&
                                    av <= static_cast<std::uint32_t>(RE::ActorValue::kEnchanting);
            const auto* info = skillCheck ? RE::ActorValueList::GetActorValueInfo(static_cast<RE::ActorValue>(av)) : nullptr;
            const char* skillName = info ? info->GetFullName() : nullptr;
            if (!skillName || skillName[0] == '\0') {
                hasOther = true;
                continue;
            }
            if (!text.empty()) {
                text += ", ";
            }
            text += std::string(skillName) + " " + std::to_string(static_cast<int>(std::lround(data.comparisonValue.f)));
        }
        return text;
    }

    // One perk tree node: ranks through the nextPerk chain, how many the
    // player has, and whether the next rank's own conditions pass now.
    nlohmann::json PerkNodeJson(RE::PlayerCharacter* player, RE::BGSPerk* first, const std::string& id, float x, float y,
                                const std::vector<std::string>& links, bool parentsTaken, int& takenRanks, int& totalRanks)
    {
        std::vector<RE::BGSPerk*> ranks;
        for (auto* perk = first; perk && ranks.size() < 16; perk = perk->nextPerk) {
            if (std::find(ranks.begin(), ranks.end(), perk) != ranks.end()) {
                break;
            }
            ranks.push_back(perk);
        }
        int taken = 0;
        for (auto* perk : ranks) {
            if (player->HasPerk(perk)) {
                ++taken;
            }
        }
        takenRanks = taken;
        totalRanks = static_cast<int>(ranks.size());
        auto* shown = taken < totalRanks ? ranks[static_cast<std::size_t>(taken)] : ranks.back();
        const bool conditionsMet = taken < totalRanks && shown->perkConditions.IsTrue(player, player);
        bool hasOther = false;
        const auto requirement = taken < totalRanks ? PerkRequirementText(shown, hasOther) : std::string();
        const char* name = first->GetFullName();

        nlohmann::json node;
        node["id"] = id;
        node["name"] = name && name[0] != '\0' ? name : "Perk";
        node["description"] = DescriptionOf(shown, shown);
        node["x"] = x;
        node["y"] = y;
        node["links"] = links;
        node["ranks"] = totalRanks;
        node["taken"] = taken;
        node["state"] = taken >= totalRanks ? "taken" : (conditionsMet && parentsTaken ? "available" : (taken > 0 ? "partial" : "locked"));
        node["requirement"] = requirement;
        node["otherRequirements"] = hasOther;
        return node;
    }

    const char* VanillaSkillCategory(RE::ActorValue av)
    {
        switch (av) {
        case RE::ActorValue::kOneHanded:
        case RE::ActorValue::kTwoHanded:
        case RE::ActorValue::kArchery:
        case RE::ActorValue::kBlock:
        case RE::ActorValue::kSmithing:
        case RE::ActorValue::kHeavyArmor:
            return "Combat";
        case RE::ActorValue::kAlteration:
        case RE::ActorValue::kConjuration:
        case RE::ActorValue::kDestruction:
        case RE::ActorValue::kIllusion:
        case RE::ActorValue::kRestoration:
        case RE::ActorValue::kEnchanting:
            return "Magic";
        default:
            return "Stealth";
        }
    }

    void RefreshSkills(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        nlohmann::json payload;
        payload["available"] = false;
        payload["skills"] = nlohmann::json::array();
        auto* skillData = player ? player->GetPlayerRuntimeData().skills : nullptr;
        if (player && player->Is3DLoaded() && skillData && skillData->data) {
            auto* data = skillData->data;
            payload["available"] = true;
            payload["character"] = {
                { "level", player->GetLevel() },
                { "xp", std::isfinite(data->xp) ? data->xp : 0.0f },
                { "threshold", std::isfinite(data->levelThreshold) ? data->levelThreshold : 0.0f },
                { "perkPoints", player->GetPlayerRuntimeData().perkCount }
            };

            // Vanilla: actor values 6 (One-Handed) to 23 (Enchanting) match
            // PlayerSkills slots 0-17.
            for (auto av = static_cast<std::uint32_t>(RE::ActorValue::kOneHanded); av <= static_cast<std::uint32_t>(RE::ActorValue::kEnchanting); ++av) {
                const auto value = static_cast<RE::ActorValue>(av);
                auto* info = RE::ActorValueList::GetActorValueInfo(value);
                if (!info) {
                    continue;
                }
                const auto slot = av - static_cast<std::uint32_t>(RE::ActorValue::kOneHanded);
                const auto& progress = data->skills[slot];
                nlohmann::json skill;
                const char* name = info->GetFullName();
                skill["id"] = "av:" + std::to_string(av);
                skill["name"] = name && name[0] != '\0' ? name : "Skill";
                skill["category"] = VanillaSkillCategory(value);
                skill["source"] = "Skyrim";
                skill["description"] = DescriptionOf(info, info);
                skill["level"] = player->AsActorValueOwner()->GetBaseActorValue(value);
                skill["current"] = player->AsActorValueOwner()->GetActorValue(value);
                skill["progress"] = progress.levelThreshold > 0.0f && std::isfinite(progress.xp) ? (std::clamp)(progress.xp / progress.levelThreshold, 0.0f, 1.0f) : 0.0f;
                skill["legendary"] = data->legendaryLevels[slot];

                // The game's own tree: walk from the (perk-less) root.
                nlohmann::json nodes = nlohmann::json::array();
                int perksTaken = 0;
                int perksTotal = 0;
                std::vector<RE::BGSSkillPerkTreeNode*> queue;
                std::unordered_set<RE::BGSSkillPerkTreeNode*> seen;
                if (info->perkTree) {
                    queue.push_back(info->perkTree);
                    seen.insert(info->perkTree);
                }
                for (std::size_t i = 0; i < queue.size() && queue.size() < 512; ++i) {
                    auto* node = queue[i];
                    std::vector<std::string> links;
                    for (auto* child : node->children) {
                        if (!child) {
                            continue;
                        }
                        if (child->perk) {
                            links.push_back(std::to_string(child->index));
                        }
                        if (seen.insert(child).second) {
                            queue.push_back(child);
                        }
                    }
                    if (!node->perk) {
                        continue;
                    }
                    bool rootLevel = true;
                    bool parentTaken = false;
                    for (auto* parent : node->parents) {
                        if (parent && parent->perk) {
                            rootLevel = false;
                            parentTaken = parentTaken || player->HasPerk(parent->perk);
                        }
                    }
                    int taken = 0;
                    int total = 0;
                    nodes.push_back(PerkNodeJson(player, node->perk, std::to_string(node->index),
                        static_cast<float>(node->perkGridX) + node->horizontalPosition,
                        static_cast<float>(node->perkGridY) + node->verticalPosition,
                        links, rootLevel || parentTaken, taken, total));
                    perksTaken += taken > 0 ? 1 : 0;
                    ++perksTotal;
                }
                skill["nodes"] = std::move(nodes);
                skill["perksTaken"] = perksTaken;
                skill["perksTotal"] = perksTotal;
                payload["skills"].push_back(std::move(skill));
            }

            // Custom Skills Framework.
            for (const auto& def : g_customSkills) {
                nlohmann::json skill;
                skill["id"] = "csf:" + def.id;
                skill["name"] = TranslateUiText(def.name);
                skill["category"] = "Custom";
                skill["source"] = def.file;
                skill["description"] = TranslateUiText(def.description);
                const auto level = GlobalFormValue(def.level);
                const auto ratio = GlobalFormValue(def.ratio);
                const auto legendary = GlobalFormValue(def.legendary);
                const auto points = GlobalFormValue(def.perkPoints);
                skill["level"] = level ? nlohmann::json(*level) : nlohmann::json(nullptr);
                skill["current"] = skill["level"];
                skill["progress"] = ratio && std::isfinite(*ratio) ? nlohmann::json((std::clamp)(*ratio, 0.0f, 1.0f)) : nlohmann::json(nullptr);
                skill["legendary"] = legendary ? nlohmann::json(static_cast<int>(*legendary)) : nlohmann::json(nullptr);
                skill["perkPoints"] = points ? nlohmann::json(static_cast<int>(*points)) : nlohmann::json(nullptr);

                // Parents come from the other nodes' links.
                std::unordered_map<std::string, std::vector<const CustomSkillNode*>> parents;
                for (const auto& node : def.nodes) {
                    for (const auto& link : node.links) {
                        parents[link].push_back(&node);
                    }
                }
                nlohmann::json nodes = nlohmann::json::array();
                int perksTaken = 0;
                int perksTotal = 0;
                for (const auto& node : def.nodes) {
                    auto* perk = node.perk ? RE::TESForm::LookupByID<RE::BGSPerk>(node.perk) : nullptr;
                    if (!perk) {
                        continue;
                    }
                    bool rootLevel = true;
                    bool parentTaken = false;
                    if (const auto it = parents.find(node.id); it != parents.end()) {
                        for (const auto* parent : it->second) {
                            auto* parentPerk = parent->perk ? RE::TESForm::LookupByID<RE::BGSPerk>(parent->perk) : nullptr;
                            if (parentPerk) {
                                rootLevel = false;
                                parentTaken = parentTaken || player->HasPerk(parentPerk);
                            }
                        }
                    }
                    int taken = 0;
                    int total = 0;
                    nodes.push_back(PerkNodeJson(player, perk, node.id, node.x, node.y, node.links, rootLevel || parentTaken, taken, total));
                    perksTaken += taken > 0 ? 1 : 0;
                    ++perksTotal;
                }
                skill["nodes"] = std::move(nodes);
                skill["perksTaken"] = perksTaken;
                skill["perksTotal"] = perksTotal;
                payload["skills"].push_back(std::move(skill));
            }
        }

        const std::string script = "window.dovahhubSetSkills(" +
                                   payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
        logger::info("DovahHub: skills resolved ({} skills, {} custom)", payload["skills"].size(), g_customSkills.size());
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: skills send failed because Meridian rejected the dispatch");
        }
    }

    std::string SanitizeFilenameComponent(std::string_view value)
    {
        std::string result;
        result.reserve(value.size());
        for (const char character : value) {
            if (std::isalnum(static_cast<unsigned char>(character)) || character == '.' ||
                character == '_' || character == '-') {
                result.push_back(character);
            } else {
                result.push_back('_');
            }
        }
        if (result.empty()) {
            return "companion";
        }

        // Belt and braces: a sanitised component is always one path segment, so ".." can't
        // traverse anyway, but collapse runs of dots too.
        std::string collapsed;
        collapsed.reserve(result.size());
        for (std::size_t i = 0; i < result.size(); ++i) {
            if (result[i] == '.' && i + 1 < result.size() && result[i + 1] == '.') {
                collapsed.push_back('_');
                while (i + 1 < result.size() && result[i + 1] == '.') {
                    ++i;
                }
            } else {
                collapsed.push_back(result[i]);
            }
        }
        return collapsed;
    }

    void LoadPortraitMetadata()
    {
        g_portraitMap.clear();

        std::ifstream file(GetPortraitDirectory() / "portraits.txt");
        if (!file.is_open()) {
            return;
        }

        std::string line;
        while (std::getline(file, line)) {
            const auto tab = line.find('\t');
            if (tab == std::string::npos) {
                continue;
            }
            std::string id = line.substr(0, tab);
            std::string filename = line.substr(tab + 1);
            if (!id.empty() && !filename.empty()) {
                g_portraitMap[id] = filename;
            }
        }

        if (file.bad()) {
            logger::error("DovahHub: portrait metadata load failed; continuing with empty metadata");
            g_portraitMap.clear();
        }
    }

    void SavePortraitMetadata()
    {
        const auto dir = GetPortraitDirectory();
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec) {
            logger::error("DovahHub: portrait metadata save failed because the portrait directory could not be created");
            return;
        }

        std::ofstream file(dir / "portraits.txt", std::ios::trunc);
        if (!file.is_open()) {
            logger::error("DovahHub: portrait metadata save failed");
            return;
        }

        for (const auto& [id, filename] : g_portraitMap) {
            file << id << '\t' << filename << '\n';
        }
        file.close();
        BackUpPortraitFile("portraits.txt");
    }

    // --- Per-person notes. Flat text beside portraits.txt: one `id<TAB>note` line per person,
    // with backslash, tab and newline escaped. Main-thread only; a missing file is a first run;
    // corruption is logged and treated as empty. ---

    constexpr std::size_t kMaxNoteBytes = 4000;

    std::string EscapeNote(std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        for (const char c : text) {
            switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': break;
            default: out.push_back(c); break;
            }
        }
        return out;
    }

    std::string UnescapeNote(std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] != '\\' || i + 1 >= text.size()) {
                out.push_back(text[i]);
                continue;
            }
            const char next = text[++i];
            out.push_back(next == 'n' ? '\n' : next == 't' ? '\t' : next);
        }
        return out;
    }

    void LoadNotes()
    {
        g_noteMap.clear();

        std::ifstream file(GetPortraitDirectory() / "notes.txt");
        if (!file.is_open()) {
            return;
        }

        std::string line;
        while (std::getline(file, line)) {
            const auto tab = line.find('\t');
            if (tab == std::string::npos || tab == 0) {
                continue;
            }
            std::string note = UnescapeNote(std::string_view(line).substr(tab + 1));
            if (!note.empty()) {
                g_noteMap[line.substr(0, tab)] = std::move(note);
            }
        }

        if (file.bad()) {
            logger::error("DovahHub: notes load failed; continuing with empty notes");
            g_noteMap.clear();
        }
    }

    void SaveNotes()
    {
        const auto dir = GetPortraitDirectory();
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec) {
            logger::error("DovahHub: notes save failed because the portrait directory could not be created");
            return;
        }

        std::ofstream file(dir / "notes.txt", std::ios::trunc);
        if (!file.is_open()) {
            logger::error("DovahHub: notes save failed");
            return;
        }

        for (const auto& [id, note] : g_noteMap) {
            file << id << '\t' << EscapeNote(note) << '\n';
        }
        file.close();
        BackUpPortraitFile("notes.txt");
    }

    void OnWebSetNote(const char* a_payload)
    {
        const std::string id = ExtractJsonStringField(a_payload, "id");
        if (id.empty() || id.find_first_of("\t\r\n") != std::string::npos) {
            logger::warn("DovahHub: note save rejected because the id was missing or malformed");
            return;
        }
        std::string note = ExtractJsonStringField(a_payload, "note");
        if (note.size() > kMaxNoteBytes) {
            note.resize(kMaxNoteBytes);
        }

        const auto generation = g_characterGeneration.load();
        SKSE::GetTaskInterface()->AddTask([id, note, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            LoadNotes();
            if (note.empty()) {
                g_noteMap.erase(id);
            } else {
                g_noteMap[id] = note;
            }
            SaveNotes();
            logger::info("DovahHub: note saved for {}", id);
        });
    }


    // Per-person choices: `id<TAB>rank<TAB>excluded` lines in ranks.txt (rank may be empty;
    // excluded is 1 or 0), kept and backed up like notes.txt.
    bool IsRelationshipRankName(std::string_view a_rank)
    {
        for (const char* name : { "Lover", "Ally", "Confidant", "Friend", "Acquaintance", "Rival", "Foe", "Enemy", "Archnemesis" }) {
            if (a_rank == name) {
                return true;
            }
        }
        return false;
    }

    // A custom rank name: 1-40 bytes, no control characters, not a game rank or filter name.
    bool IsValidCustomRankName(std::string_view a_rank)
    {
        if (a_rank.empty() || a_rank.size() > 40 || a_rank.front() == '#' || a_rank.front() == ' ' || a_rank.back() == ' ' ||
            IsRelationshipRankName(a_rank)) {
            return false;
        }
        if (std::ranges::any_of(a_rank, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; })) {
            return false;
        }
        std::string lowered(a_rank);
        std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return lowered != "all" && lowered != "other" && lowered != "hidden";
    }

    bool IsKnownRank(std::string_view a_rank)
    {
        return IsRelationshipRankName(a_rank) || std::ranges::find(g_customRanks, a_rank) != g_customRanks.end();
    }

    void LoadPersonPrefs()
    {
        g_personPrefs.clear();
        g_customRanks.clear();
        g_rankOrder.clear();
        std::istringstream file(SaveChoices().ranks);
        std::string line;
        std::vector<std::pair<std::string, PersonPrefs>> people;
        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            const auto tab = line.find('\t');
            if (tab == std::string::npos || tab == 0) {
                continue;
            }
            const auto tab2 = line.find('\t', tab + 1);
            PersonPrefs prefs;
            prefs.rank = line.substr(tab + 1, tab2 == std::string::npos ? std::string::npos : tab2 - tab - 1);
            prefs.excluded = tab2 != std::string::npos && line.substr(tab2 + 1) == "1";
            if (line.compare(0, tab, "#rank") == 0) {
                if (std::ranges::find(g_rankOrder, prefs.rank) != g_rankOrder.end()) {
                    continue;
                }
                if (IsValidCustomRankName(prefs.rank)) {
                    g_customRanks.push_back(prefs.rank);
                    g_rankOrder.push_back(prefs.rank);
                } else if (IsRelationshipRankName(prefs.rank)) {
                    g_rankOrder.push_back(prefs.rank);
                }
                continue;
            }
            people.emplace_back(line.substr(0, tab), std::move(prefs));
        }
        for (auto& [id, prefs] : people) {
            if (!IsKnownRank(prefs.rank)) {
                prefs.rank.clear();
            }
            if (!prefs.rank.empty() || prefs.excluded) {
                g_personPrefs[id] = std::move(prefs);
            }
        }
    }

    void SavePersonPrefs()
    {
        std::ostringstream file;
        for (const auto& name : g_rankOrder.empty() ? g_customRanks : g_rankOrder) {
            file << "#rank\t" << name << "\t0\n";
        }
        for (const auto& [id, prefs] : g_personPrefs) {
            file << id << '\t' << prefs.rank << '\t' << (prefs.excluded ? '1' : '0') << '\n';
        }
        const std::lock_guard lock{ g_saveChoicesMutex };
        g_saveRanks = file.str();
    }

    // Page: {id, rank} (rank "" goes back to the game's own) and/or
    // {id, excluded}. Fields not sent are left as they are.
    void OnWebSetPersonPrefs(const char* a_payload)
    {
        const std::string id = ExtractJsonStringField(a_payload, "id");
        const bool hasRank = std::string_view(a_payload ? a_payload : "").find("\"rank\"") != std::string_view::npos;
        const std::string rank = ExtractJsonStringField(a_payload, "rank");
        const bool hasExcluded = std::string_view(a_payload ? a_payload : "").find("\"excluded\"") != std::string_view::npos;
        const bool excluded = ExtractJsonBoolField(a_payload, "excluded", false);
        if (id.empty() || id.front() == '#' || id.find_first_of("\t\r\n") != std::string::npos ||
            (!rank.empty() && !IsRelationshipRankName(rank) && !IsValidCustomRankName(rank))) {
            logger::warn("DovahHub: person choice rejected (id or rank malformed)");
            return;
        }
        const auto generation = g_characterGeneration.load();
        SKSE::GetTaskInterface()->AddTask([id, hasRank, rank, hasExcluded, excluded, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            LoadPersonPrefs();
            if (hasRank && !rank.empty() && !IsKnownRank(rank)) {
                logger::warn("DovahHub: {}: relationship '{}' is not a rank (yet); ignored", id, rank);
                return;
            }
            auto prefs = g_personPrefs[id];
            if (hasRank) {
                prefs.rank = rank;
            }
            if (hasExcluded) {
                prefs.excluded = excluded;
            }
            if (prefs.rank.empty() && !prefs.excluded) {
                g_personPrefs.erase(id);
            } else {
                g_personPrefs[id] = prefs;
            }
            SavePersonPrefs();
            logger::info("DovahHub: {}: relationship {}, {}", id, prefs.rank.empty() ? "the game's own" : prefs.rank,
                         prefs.excluded ? "excluded" : "listed");
        });
    }

    // Page: {names: "A\nB"}, the whole rank order, highest first (custom names and game ranks).
    // Anyone given a name that's no longer listed goes back to the default.
    void OnWebSetCustomRanks(const char* a_payload)
    {
        const std::string joined = ExtractJsonStringField(a_payload, "names");
        std::vector<std::string> order;
        std::vector<std::string> names;
        std::size_t start = 0;
        while (start <= joined.size()) {
            const auto stop = (std::min)(joined.find('\n', start), joined.size());
            const std::string name = joined.substr(start, stop - start);
            start = stop + 1;
            if (std::ranges::find(order, name) != order.end()) {
                continue;
            }
            if (IsValidCustomRankName(name) && names.size() < 32) {
                names.push_back(name);
                order.push_back(name);
            } else if (IsRelationshipRankName(name)) {
                order.push_back(name);
            }
        }
        const auto generation = g_characterGeneration.load();
        SKSE::GetTaskInterface()->AddTask([names, order, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            LoadPersonPrefs();
            g_customRanks = names;
            g_rankOrder = order;
            std::size_t cleared = 0;
            for (auto it = g_personPrefs.begin(); it != g_personPrefs.end();) {
                if (!it->second.rank.empty() && !IsKnownRank(it->second.rank)) {
                    it->second.rank.clear();
                    ++cleared;
                }
                it = it->second.rank.empty() && !it->second.excluded ? g_personPrefs.erase(it) : std::next(it);
            }
            SavePersonPrefs();
            logger::info("DovahHub: rank order now {} rank(s), {} of them yours ({} person choice(s) back to the default)",
                         g_rankOrder.size(), g_customRanks.size(), cleared);
        });
    }

    void RefreshCompanions(Host::View::ViewHandle view);
    void RefreshPeople(Host::View::ViewHandle view);
    void RefreshFamily(Host::View::ViewHandle view);

    void ImportPortrait(const std::string& companionId, const std::wstring& sourcePath)
    {
        if (sourcePath.empty()) {
            logger::info("DovahHub: portrait picker cancelled");
            return;
        }

        namespace fs = std::filesystem;
        const fs::path source(sourcePath);
        std::error_code ec;
        if (!fs::exists(source, ec) || ec) {
            logger::error("DovahHub: portrait import failed because the source file does not exist");
            return;
        }

        std::string extension = source.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        if (extension != ".png" && extension != ".jpg" && extension != ".jpeg") {
            logger::error("DovahHub: portrait import failed because the file type is not supported");
            return;
        }

        const fs::path portraitDir = GetPortraitDirectory();
        fs::create_directories(portraitDir, ec);
        if (ec) {
            logger::error("DovahHub: portrait import failed because the portrait directory could not be created");
            return;
        }

        const std::string filename = SanitizeFilenameComponent(companionId) + extension;
        fs::copy_file(source, portraitDir / filename, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            logger::error("DovahHub: portrait import failed while copying the file");
            return;
        }
        BackUpPortraitFile(filename);

        logger::info("DovahHub: portrait imported for {}", companionId);

        LoadPortraitMetadata();
        g_portraitMap[companionId] = filename;
        SavePortraitMetadata();
        logger::info("DovahHub: portrait mapping saved");

        if (g_viewApi && g_viewApi->IsValid(g_view)) {
            RefreshCompanions(g_view);
            RefreshPeople(g_view);
            RefreshFamily(g_view);
        }
    }

    void RemovePortrait(const std::string& companionId)
    {
        LoadPortraitMetadata();
        const auto it = g_portraitMap.find(companionId);
        if (it == g_portraitMap.end()) {
            logger::info("DovahHub: portrait remove requested but no mapping existed for {}", companionId);
            return;
        }

        std::error_code ec;
        std::filesystem::remove(GetPortraitDirectory() / it->second, ec);

        g_portraitMap.erase(it);
        SavePortraitMetadata();
        logger::info("DovahHub: portrait removed for {}", companionId);

        if (g_viewApi && g_viewApi->IsValid(g_view)) {
            RefreshCompanions(g_view);
            RefreshPeople(g_view);
            RefreshFamily(g_view);
        }
    }

    // Own thread so the game keeps running while the OS dialog is open. Only the chosen path
    // (empty on cancel) crosses back, as one AddTask; the real work stays on the main thread.
    void OpenPortraitPicker(std::string companionId)
    {
        bool expected = false;
        if (!g_portraitPickerOpen.compare_exchange_strong(expected, true)) {
            logger::info("DovahHub: portrait picker already open, ignoring request");
            return;
        }

        logger::info("DovahHub: portrait picker opened");

        const auto generation = g_characterGeneration.load();
        std::thread([companionId = std::move(companionId), generation]() mutable {
            std::wstring chosenPath;
            const HRESULT coInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (SUCCEEDED(coInit) || coInit == RPC_E_CHANGED_MODE) {
                IFileOpenDialog* dialog = nullptr;
                if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                        IID_IFileOpenDialog, reinterpret_cast<void**>(&dialog)))) {
                    static COMDLG_FILTERSPEC filters[] = {
                        { L"Image files (*.png, *.jpg, *.jpeg)", L"*.png;*.jpg;*.jpeg" }
                    };
                    dialog->SetFileTypes(1, filters);
                    dialog->SetTitle(L"Select Companion Portrait");

                    if (SUCCEEDED(dialog->Show(nullptr))) {
                        IShellItem* item = nullptr;
                        if (SUCCEEDED(dialog->GetResult(&item))) {
                            PWSTR path = nullptr;
                            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                                chosenPath = path;
                                CoTaskMemFree(path);
                            }
                            item->Release();
                        }
                    }
                    dialog->Release();
                }
                if (SUCCEEDED(coInit)) {
                    CoUninitialize();
                }
            }

            SKSE::GetTaskInterface()->AddTask([companionId = std::move(companionId), chosenPath, generation]() {
                g_portraitPickerOpen.store(false);
                if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                ImportPortrait(companionId, chosenPath);
            });
        }).detach();
    }

    void OnWebSetPortrait(const char* a_payload)
    {
        const std::string id = ExtractJsonStringField(a_payload, "id");
        if (id.empty()) {
            logger::warn("DovahHub: set-portrait request had no companion id");
            return;
        }
        logger::info("DovahHub: portrait picker requested for {}", id);
        OpenPortraitPicker(id);
    }

    void OnWebRemovePortrait(const char* a_payload)
    {
        const std::string id = ExtractJsonStringField(a_payload, "id");
        if (id.empty()) {
            logger::warn("DovahHub: remove-portrait request had no companion id");
            return;
        }
        const auto generation = g_characterGeneration.load();
        SKSE::GetTaskInterface()->AddTask([id, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            RemovePortrait(id);
        });
    }

    // --- Inventory item native preview. Uses Meridian.RenderLayer/1 + Meridian.NifView/1 to
    // render the real mesh through the game's model loader and Meridian's D3D11 renderer. ---

    // Screen coordinates come from our own page, but this is still an exposed bridge and a
    // non-finite or out-of-range double is UB when cast to int32_t, so reject it.
    bool IsSaneScreenValue(double value)
    {
        return std::isfinite(value) && std::abs(value) <= 1'000'000.0;
    }

    // Shared by the Inventory item preview and the People portrait: both are
    // RenderLayer surfaces the page positions over one of its own boxes.
    void ApplySurfaceRect(Meridian::UI::RenderLayer::SurfaceHandle surface, const char* a_payload, const char* what)
    {
        if (!g_renderLayerApi || surface == Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            return;
        }

        const auto x = ExtractJsonNumberField(a_payload, "x");
        const auto y = ExtractJsonNumberField(a_payload, "y");
        const auto width = ExtractJsonNumberField(a_payload, "width");
        const auto height = ExtractJsonNumberField(a_payload, "height");
        bool visible = ExtractJsonBoolField(a_payload, "visible", false);
        if (visible && !g_surfacesAllowed.load()) {
            logger::info("DovahHub: {} kept hidden: DovahHub isn't open", what);
            visible = false;
        }

        if (visible) {
            if (!x || !y || !width || !height ||
                !IsSaneScreenValue(*x) || !IsSaneScreenValue(*y) ||
                !IsSaneScreenValue(*width) || !IsSaneScreenValue(*height) ||
                *width <= 0 || *height <= 0) {
                logger::warn("DovahHub: {} rect request rejected because the rect was incomplete or invalid", what);
                return;
            }
            g_renderLayerApi->SetRect(surface,
                static_cast<std::int32_t>(*x), static_cast<std::int32_t>(*y),
                static_cast<std::int32_t>(*width), static_cast<std::int32_t>(*height));
        }
        g_renderLayerApi->SetVisible(surface, visible);
    }

    // NifView::SetCamera drives any surface's preview renderer, including a NifScene actor scene.
    void ApplySurfaceCamera(Meridian::UI::RenderLayer::SurfaceHandle surface, const char* a_payload)
    {
        if (!g_nifViewApi || surface == Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            return;
        }

        Meridian::UI::NifView::CameraState camera{};
        if (const auto yaw = ExtractJsonNumberField(a_payload, "yawDegrees")) {
            camera.yawDegrees = static_cast<float>(*yaw);
        }
        if (const auto pitch = ExtractJsonNumberField(a_payload, "pitchDegrees")) {
            camera.pitchDegrees = static_cast<float>(*pitch);
        }
        // Zoom (the People full-body view) is clamped here too, so a bad
        // payload can never push the camera inside or far away from a model.
        if (const auto distance = ExtractJsonNumberField(a_payload, "distanceScale"); distance && std::isfinite(*distance)) {
            camera.distanceScale = static_cast<float>(std::clamp(*distance, 0.5, 2.0));
        }
        if (surface == g_previewSurface) {
            // Items read best brightly lit, closer to the vanilla inventory than Meridian's Neutral rig.
            camera.lightingPreset = Meridian::UI::NifView::LightingPreset::Bright;
            camera.exposureStops = 0.5f;
        }
        g_nifViewApi->SetCamera(surface, &camera);
    }

    const char* SurfaceStatusName(Meridian::UI::NifView::Status status)
    {
        switch (status) {
        case Meridian::UI::NifView::Status::Empty:
            return "Empty";
        case Meridian::UI::NifView::Status::Loading:
            return "Loading";
        case Meridian::UI::NifView::Status::Ready:
            return "Ready";
        case Meridian::UI::NifView::Status::Failed:
            return "Failed";
        case Meridian::UI::NifView::Status::Unsupported:
            return "Unsupported";
        case Meridian::UI::NifView::Status::InvalidSurface:
            return "InvalidSurface";
        case Meridian::UI::NifView::Status::ShuttingDown:
            return "ShuttingDown";
        }
        return "Unavailable";
    }

    // Loads are queued to the game's task thread and there's no completion event, so the page
    // polls. Each request carries a generation number so stale answers can be dropped.
    void SendSurfaceStatus(const char* callback, const char* a_payload, const char* statusName)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }

        const double generation = ExtractJsonNumberField(a_payload, "generation").value_or(0.0);
        std::string script = "window.";
        script += callback;
        script += "({\"generation\":";
        script += std::to_string(generation);
        script += ",\"status\":";
        script += EscapeJavaScriptString(statusName);
        script += "});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    void OnWebSetPreviewRect(const char* a_payload)
    {
        ApplySurfaceRect(g_previewSurface, a_payload, "preview");
    }

    // --- Item preview drawn by the game itself. The vanilla item menus draw their 3D through
    // Inventory3DManager (real item, engine lighting and enchantment shaders). With the game
    // renderer setting on, an invisible menu of ours calls Inventory3DManager to render from its
    // PostDisplay, the selected entry is loaded into it, and the page cuts a see-through hole
    // over the preview box. Calls used: Begin3D 51754, End3D 51755, LoadInventoryItem 51757,
    // Render 51758, UnloadInventoryItem 51760, singleton 403559. ---
    std::atomic_bool g_nativeItem3D{ false };
    std::atomic_bool g_containerTest{ false };  // experimental
    std::atomic_bool g_barterTest{ false };  // experimental
    std::atomic_bool g_improveTest{ false };  // experimental
    std::atomic_bool g_alchemyScreen{ false };  // experimental
    std::atomic_bool g_enchantTest{ false };  // experimental
    std::atomic_bool g_giftTest{ false };  // experimental
    std::atomic_bool g_giftHidden{ false };     // the game's gift screen is hidden behind DovahHub
    std::atomic_bool g_improveHidden{ false };  // the game's smithing screen is hidden behind DovahHub
    std::atomic_bool g_improveVisit{ false };   // this crafting menu visit is the improve test's
    std::atomic_bool g_item3DActive{ false };
    std::atomic<std::uint32_t> g_item3DPostDisplays{ 0 };
    constexpr const char* kItem3DMenuName = "DovahHubItem3DMenu";

    // Where the item's middle should be (menu-camera space) and how wide it
    // should look; set by PlaceNativeItem3D from the preview box.
    struct Item3DTarget
    {
        RE::NiPoint3 centre{};
        float pxPerUnit = 0.0f;
        float diameterPx = 0.0f;
        float scale = 1.4f;
        bool valid = false;
    };
    Item3DTarget g_item3DTarget;
    constexpr float kItem3DRadiusPerScale = 13.8f / 1.4f;

    struct Item3DSavedPose
    {
        RE::NiPoint3 posCopy{};
        RE::NiPoint3 pos{};
        float scaleCopy = 1.0f;
        float scale = 1.0f;
        bool valid = false;
    };
    Item3DSavedPose g_item3DSavedPose;  // game thread

    // Every frame before the game draws. The model follows itemPosCopy / itemScaleCopy (0x14 /
    // 0x2C); writing itemPos / itemScale does nothing. The game already centres the bounding
    // sphere on that position, so place it on the box centre and scale until the sphere fills
    // the target (a sphere covers the item at any rotation).
    void FitNativeItem3D(RE::Inventory3DManager& a_manager)
    {
        if (!g_item3DTarget.valid) {
            return;
        }
        // The game normalises items to the same bounding radius per unit of scale (about 9.86), so
        // one fixed scale fits any item. Correcting from each frame's bounds ran away, because many
        // items don't refresh their bounds every frame.
        a_manager.itemPosCopy = g_item3DTarget.centre;
        a_manager.itemPos = g_item3DTarget.centre;
        a_manager.itemScaleCopy = g_item3DTarget.scale;
        a_manager.itemScale = g_item3DTarget.scale;
    }

    void PaintItem3DBackdrop();
    bool PortraitCapturePending();

    // The game draws every 3D view (items and people) through this menu; see the game-3D section below.
    void Game3DBeforeRender(RE::Inventory3DManager& a_manager);
    void Game3DAfterRender(RE::Inventory3DManager& a_manager);
    void RemovePerson(bool a_reloadItem);
    bool PersonShown();
    void ResetItemFit();
    std::uint32_t g_lastItemRequest = 0;  // the item the page last asked to show

    class Item3DMenu final : public RE::IMenu
    {
    public:
        Item3DMenu()
        {
            // Drawn after the HUD, widgets and minimap, just under the UI host's focus menu, which is
            // where the host draws its pages: PrismaUI's is 13, Magelight's 10. Over the page, the box's
            // shading and backdrop washed out the portrait frame. At 0 a later menu painted over it.
            // Magelight draws its pages in the game's UI pass through its overlay menu (depth 9 in 1.7.1),
            // under its focus menu (10); a menu at the overlay's depth opened after it draws on top.
            const std::string_view host = g_viewApi ? g_viewApi->Name() : std::string_view();
            depthPriority = host.starts_with("Magelight") ? 8 : 12;
            auto* ui = RE::UI::GetSingleton();
            for (const char* name : { g_viewApi ? g_viewApi->FocusMenuName() : "", "MagelightOverlay" }) {
                if (const auto menu = ui && *name ? ui->GetMenu(name) : RE::GPtr<RE::IMenu>{}; menu && menu->depthPriority > 1) {
                    depthPriority = (std::min)(depthPriority, static_cast<std::int8_t>(menu->depthPriority - 1));
                }
            }
            logger::info("DovahHub: game 3D menu at depth {} (under {}'s pages)", depthPriority, host);
            // UI3DSceneManager's render (52727) only draws while some open menu has kDisablePauseMenu
            // (UI counter at +0x168); the vanilla item menus carry it. kUsesBlurredBackground gives the
            // box the same soft blurred backdrop as the game's own item menus.
            menuFlags.set(RE::UI_MENU_FLAGS::kAllowSaving, RE::UI_MENU_FLAGS::kDisablePauseMenu,
                          RE::UI_MENU_FLAGS::kUsesBlurredBackground);
            inputContext = Context::kNone;
        }

        static RE::IMenu* Create() { return new Item3DMenu(); }

        RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& a_message) override
        {
            switch (*a_message.type) {
            case RE::UI_MESSAGE_TYPE::kShow:
            case RE::UI_MESSAGE_TYPE::kHide:
                return RE::UI_MESSAGE_RESULTS::kHandled;
            default:
                return RE::UI_MESSAGE_RESULTS::kPassOn;
            }
        }

        void AdvanceMovie(float, std::uint32_t) override {}

        void PostDisplay() override
        {
            const auto calls = ++g_item3DPostDisplays;
            if (calls == 1 || calls % 600 == 0) {
                logger::info("DovahHub: item 3D menu PostDisplay call {}", calls);
            }
            if (g_item3DActive.load()) {
                if (auto* manager = RE::Inventory3DManager::GetSingleton()) {
                    FitNativeItem3D(*manager);
                    Game3DBeforeRender(*manager);
                    PaintItem3DBackdrop();
                    manager->Render();
                    Game3DAfterRender(*manager);
                }
            }
        }
    };

    // Placement. The menu camera (UI3DSceneManager, singleton 403560) sits at the origin;
    // itemPos is (x = screen left, y = -depth, z = up), and the frustum's fTop is tan(half the
    // vertical view). At depth D a world unit spans (H / 2) / (fTop * D) pixels. At scale 1.4 and
    // D = 500 items stand about 360 px tall: about 13.5 units per unit of scale.
    struct Item3DBox
    {
        double x = 0, y = 0, w = 0, h = 0, viewW = 0, viewH = 0;
        float backdrop[4]{ 0.078f, 0.059f, 0.063f, 1.0f };
        bool paintBackdrop = true;  // off at stations: the world shows, as vanilla
        float shade = 0.0f;  // with no backdrop, how much to darken the world in the box
        bool valid = false;
    };
    Item3DBox g_item3DBox;  // game thread only
    constexpr float kItem3DDepth = 500.0f;
    constexpr float kItem3DUnitsPerScale = 13.5f;
    constexpr float kItem3DFill = 0.82f;

    void PlaceNativeItem3D()
    {
        auto* manager = RE::Inventory3DManager::GetSingleton();
        auto* scene = RE::UI3DSceneManager::GetSingleton();
        if (!g_item3DActive.load() || !manager || !scene || !g_item3DBox.valid) {
            return;
        }
        const float top = std::abs(scene->viewFrustum.fTop);
        if (!(top > 0.001f) || g_item3DBox.viewH <= 0 || g_item3DBox.viewW <= 0) {
            return;
        }
        const double pxPerUnit = (g_item3DBox.viewH / 2.0) / (top * kItem3DDepth);
        const double cx = g_item3DBox.x + g_item3DBox.w / 2.0;
        const double cy = g_item3DBox.y + g_item3DBox.h / 2.0;
        manager->itemPos = RE::NiPoint3{
            static_cast<float>(-(cx - g_item3DBox.viewW / 2.0) / pxPerUnit),
            -kItem3DDepth,
            static_cast<float>((g_item3DBox.viewH / 2.0 - cy) / pxPerUnit) };
        g_item3DTarget.centre = manager->itemPos;
        g_item3DTarget.pxPerUnit = static_cast<float>(pxPerUnit);
        g_item3DTarget.diameterPx = static_cast<float>(0.9 * (std::min)(g_item3DBox.w, g_item3DBox.h));
        g_item3DTarget.scale = std::clamp(
            g_item3DTarget.diameterPx / (2.0f * kItem3DRadiusPerScale * g_item3DTarget.pxPerUnit), 0.05f, 20.0f);
        g_item3DTarget.valid = true;
        manager->itemScale = static_cast<float>(std::clamp(
            kItem3DFill * (std::min)(g_item3DBox.w, g_item3DBox.h) / (kItem3DUnitsPerScale * pxPerUnit), 0.05, 20.0));
        manager->itemPosCopy = manager->itemPos;
        manager->itemScaleCopy = manager->itemScale;
    }

    // The page shades the world around the menu but cuts a hole where the game draws its 3D, so
    // without a backdrop the world showed at full brightness inside the frame. Before the game
    // draws, darken that rectangle by the page's shade value: a full-screen triangle scissored
    // to the box, blended to keep (1 - shade). Shaders are compiled once with d3dcompiler_47;
    // the context state is saved and restored around the draw. Render thread only.
    struct ShadePass
    {
        bool tried = false;
        ID3D11VertexShader* vs = nullptr;
        ID3D11PixelShader* ps = nullptr;
        ID3D11BlendState* blend = nullptr;
        ID3D11RasterizerState* raster = nullptr;
        ID3D11DepthStencilState* depth = nullptr;
        bool Ready() const { return vs && ps && blend && raster && depth; }
    };
    ShadePass g_shadePass;

    bool EnsureShadePass(ID3D11Device* a_device)
    {
        if (g_shadePass.tried) {
            return g_shadePass.Ready();
        }
        g_shadePass.tried = true;
        using D3DCompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
        const HMODULE compiler = LoadLibraryW(L"d3dcompiler_47.dll");
        const auto compile = compiler ? reinterpret_cast<D3DCompileFn>(GetProcAddress(compiler, "D3DCompile")) : nullptr;
        if (!a_device || !compile) {
            logger::warn("DovahHub: 3D frame shading unavailable (no device or d3dcompiler_47.dll)");
            return false;
        }
        static constexpr char kSource[] =
            "float4 vs_main(uint id : SV_VertexID) : SV_Position {\n"
            "  float2 uv = float2((id << 1) & 2, id & 2);\n"
            "  return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);\n"
            "}\n"
            "float4 ps_main() : SV_Target { return float4(0, 0, 0, 1); }\n";
        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        ID3DBlob* errors = nullptr;
        const bool compiled =
            SUCCEEDED(compile(kSource, sizeof(kSource) - 1, "dovahhub-shade", nullptr, nullptr, "vs_main", "vs_4_0", 0, 0, &vsBlob, &errors)) &&
            SUCCEEDED(compile(kSource, sizeof(kSource) - 1, "dovahhub-shade", nullptr, nullptr, "ps_main", "ps_4_0", 0, 0, &psBlob, &errors));
        if (!compiled) {
            logger::warn("DovahHub: 3D frame shading shaders did not compile ({})",
                errors ? std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize()) : std::string("no message"));
        } else {
            a_device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_shadePass.vs);
            a_device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_shadePass.ps);
            D3D11_BLEND_DESC blend{};
            auto& target = blend.RenderTarget[0];
            target.BlendEnable = TRUE;
            target.SrcBlend = D3D11_BLEND_ZERO;
            target.DestBlend = D3D11_BLEND_BLEND_FACTOR;  // keep (1 - shade) of the colour
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = D3D11_BLEND_ONE;  // alpha unchanged
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            a_device->CreateBlendState(&blend, &g_shadePass.blend);
            D3D11_RASTERIZER_DESC raster{};
            raster.FillMode = D3D11_FILL_SOLID;
            raster.CullMode = D3D11_CULL_NONE;
            raster.DepthClipEnable = TRUE;
            raster.ScissorEnable = TRUE;
            a_device->CreateRasterizerState(&raster, &g_shadePass.raster);
            D3D11_DEPTH_STENCIL_DESC depth{};
            depth.DepthEnable = FALSE;
            depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
            depth.StencilEnable = FALSE;
            a_device->CreateDepthStencilState(&depth, &g_shadePass.depth);
        }
        if (vsBlob) vsBlob->Release();
        if (psBlob) psBlob->Release();
        if (errors) errors->Release();
        logger::info("DovahHub: 3D frame shading {}", g_shadePass.Ready() ? "ready" : "unavailable");
        return g_shadePass.Ready();
    }

    void ShadeItem3DBox()
    {
        const float shade = g_item3DBox.shade;
        if (!g_item3DBox.valid || !(shade > 0.0f) || g_item3DBox.viewW <= 0 || g_item3DBox.viewH <= 0) {
            return;
        }
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        auto* device = renderer ? reinterpret_cast<ID3D11Device*>(renderer->GetRuntimeData().forwarder) : nullptr;
        auto* context = renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context) : nullptr;
        if (!device || !context || !EnsureShadePass(device)) {
            return;
        }
        ID3D11RenderTargetView* target = nullptr;
        context->OMGetRenderTargets(1, &target, nullptr);
        if (!target) {
            return;
        }
        D3D11_TEXTURE2D_DESC desc{};
        {
            ID3D11Resource* resource = nullptr;
            target->GetResource(&resource);
            ID3D11Texture2D* texture = nullptr;
            if (resource && SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) && texture) {
                texture->GetDesc(&desc);
                texture->Release();
            }
            if (resource) {
                resource->Release();
            }
        }
        target->Release();
        if (!desc.Width || !desc.Height) {
            return;
        }
        const double sx = desc.Width / g_item3DBox.viewW;
        const double sy = desc.Height / g_item3DBox.viewH;
        const D3D11_RECT rect{
            static_cast<LONG>(std::floor(g_item3DBox.x * sx)),
            static_cast<LONG>(std::floor(g_item3DBox.y * sy)),
            static_cast<LONG>(std::ceil((g_item3DBox.x + g_item3DBox.w) * sx)),
            static_cast<LONG>(std::ceil((g_item3DBox.y + g_item3DBox.h) * sy)) };

        // Save what the draw changes.
        ID3D11InputLayout* oldLayout = nullptr;
        D3D11_PRIMITIVE_TOPOLOGY oldTopology{};
        ID3D11VertexShader* oldVs = nullptr;
        ID3D11PixelShader* oldPs = nullptr;
        ID3D11GeometryShader* oldGs = nullptr;
        ID3D11HullShader* oldHs = nullptr;
        ID3D11DomainShader* oldDs = nullptr;
        ID3D11RasterizerState* oldRaster = nullptr;
        ID3D11BlendState* oldBlend = nullptr;
        FLOAT oldFactor[4]{};
        UINT oldMask = 0;
        ID3D11DepthStencilState* oldDepth = nullptr;
        UINT oldStencilRef = 0;
        D3D11_VIEWPORT oldViewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
        UINT viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        D3D11_RECT oldScissors[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
        UINT scissorCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        context->IAGetInputLayout(&oldLayout);
        context->IAGetPrimitiveTopology(&oldTopology);
        context->VSGetShader(&oldVs, nullptr, nullptr);
        context->PSGetShader(&oldPs, nullptr, nullptr);
        context->GSGetShader(&oldGs, nullptr, nullptr);
        context->HSGetShader(&oldHs, nullptr, nullptr);
        context->DSGetShader(&oldDs, nullptr, nullptr);
        context->RSGetState(&oldRaster);
        context->RSGetViewports(&viewportCount, oldViewports);
        context->RSGetScissorRects(&scissorCount, oldScissors);
        context->OMGetBlendState(&oldBlend, oldFactor, &oldMask);
        context->OMGetDepthStencilState(&oldDepth, &oldStencilRef);

        const D3D11_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(desc.Width), static_cast<float>(desc.Height), 0.0f, 1.0f };
        const float keep = 1.0f - std::clamp(shade, 0.0f, 0.95f);
        const FLOAT factor[4]{ keep, keep, keep, 1.0f };
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(g_shadePass.vs, nullptr, 0);
        context->PSSetShader(g_shadePass.ps, nullptr, 0);
        context->GSSetShader(nullptr, nullptr, 0);
        context->HSSetShader(nullptr, nullptr, 0);
        context->DSSetShader(nullptr, nullptr, 0);
        context->RSSetState(g_shadePass.raster);
        context->RSSetViewports(1, &viewport);
        context->RSSetScissorRects(1, &rect);
        context->OMSetBlendState(g_shadePass.blend, factor, 0xFFFFFFFF);
        context->OMSetDepthStencilState(g_shadePass.depth, 0);
        context->Draw(3, 0);

        // Put it all back.
        context->IASetInputLayout(oldLayout);
        context->IASetPrimitiveTopology(oldTopology);
        context->VSSetShader(oldVs, nullptr, 0);
        context->PSSetShader(oldPs, nullptr, 0);
        context->GSSetShader(oldGs, nullptr, 0);
        context->HSSetShader(oldHs, nullptr, 0);
        context->DSSetShader(oldDs, nullptr, 0);
        context->RSSetState(oldRaster);
        context->RSSetViewports(viewportCount, oldViewports);
        context->RSSetScissorRects(scissorCount, oldScissors);
        context->OMSetBlendState(oldBlend, oldFactor, oldMask);
        context->OMSetDepthStencilState(oldDepth, oldStencilRef);
        for (IUnknown* held : std::initializer_list<IUnknown*>{ oldLayout, oldVs, oldPs, oldGs, oldHs, oldDs, oldRaster, oldBlend, oldDepth }) {
            if (held) {
                held->Release();
            }
        }
    }

    // Solid backdrop under the game's item: just before it draws, ClearView the preview box with
    // the panel colour so the page's hole shows the item on that instead of the world. A portrait
    // being saved always gets it, so the picture doesn't carry whatever the world or another menu
    // drew under the head.
    void ShadeItem3DBox();

    void PaintItem3DBackdrop()
    {
        if (g_item3DBox.valid && !g_item3DBox.paintBackdrop && !PortraitCapturePending()) {
            ShadeItem3DBox();
            return;
        }
        if (!g_item3DBox.valid) {
            return;
        }
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        auto* context = renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context) : nullptr;
        if (!context) {
            return;
        }
        ID3D11DeviceContext1* context1 = nullptr;
        if (FAILED(context->QueryInterface(__uuidof(ID3D11DeviceContext1), reinterpret_cast<void**>(&context1))) || !context1) {
            return;
        }
        ID3D11RenderTargetView* target = nullptr;
        context->OMGetRenderTargets(1, &target, nullptr);
        if (target) {
            ID3D11Resource* resource = nullptr;
            target->GetResource(&resource);
            ID3D11Texture2D* texture = nullptr;
            if (resource && SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) && texture) {
                D3D11_TEXTURE2D_DESC desc{};
                texture->GetDesc(&desc);
                const double sx = desc.Width / g_item3DBox.viewW;
                const double sy = desc.Height / g_item3DBox.viewH;
                const D3D11_RECT rect{
                    static_cast<LONG>(std::floor(g_item3DBox.x * sx)),
                    static_cast<LONG>(std::floor(g_item3DBox.y * sy)),
                    static_cast<LONG>(std::ceil((g_item3DBox.x + g_item3DBox.w) * sx)),
                    static_cast<LONG>(std::ceil((g_item3DBox.y + g_item3DBox.h) * sy)) };
                context1->ClearView(target, g_item3DBox.backdrop, &rect, 1);
                texture->Release();
            }
            if (resource) {
                resource->Release();
            }
            target->Release();
        }
        context1->Release();
    }

    void StartNativeItem3D()
    {
        if (!g_nativeItem3D.load() || g_item3DActive.load()) {
            return;
        }
        auto* manager = RE::Inventory3DManager::GetSingleton();
        auto* queue = RE::UIMessageQueue::GetSingleton();
        if (!manager || !queue) {
            logger::warn("DovahHub: item 3D test: Inventory3DManager or the UI message queue is unavailable");
            return;
        }
        // The pose fields are shared with the game's own item menus: keep the
        // originals and put them back on stop.
        g_item3DSavedPose = { manager->itemPosCopy, manager->itemPos, manager->itemScaleCopy, manager->itemScale, true };
        queue->AddMessage(kItem3DMenuName, RE::UI_MESSAGE_TYPE::kShow, nullptr);
        manager->Begin3D(RE::INTERFACE_LIGHT_SCHEME::kInventory);
        g_item3DActive.store(true);
        logger::info("DovahHub: item 3D test: started (light scheme Inventory)");
    }

    // The item the game's renderer holds now, so asking for it again (list refresh, focus back)
    // keeps the loaded model instead of reloading the same mesh.
    std::uint32_t g_item3DLoadedForm = 0;

    // a_endSession false: a game menu sharing the item 3D stays open after we close, so its 3D
    // session must keep running. Ending it under the open menu crashed the game the next time
    // that menu showed an item.
    void StopNativeItem3D(bool a_endSession = true)
    {
        if (!g_item3DActive.exchange(false)) {
            return;
        }
        RemovePerson(false);
        if (auto* manager = RE::Inventory3DManager::GetSingleton()) {
            manager->UnloadInventoryItem();
            g_item3DLoadedForm = 0;
            if (a_endSession) {
                manager->End3D();
            } else {
                logger::info("DovahHub: item 3D test: the game's menu stays open, so its 3D session is left running");
            }
            if (g_item3DSavedPose.valid) {
                manager->itemPosCopy = g_item3DSavedPose.posCopy;
                manager->itemPos = g_item3DSavedPose.pos;
                manager->itemScaleCopy = g_item3DSavedPose.scaleCopy;
                manager->itemScale = g_item3DSavedPose.scale;
                g_item3DSavedPose.valid = false;
            }
        }
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(kItem3DMenuName, RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }
        logger::info("DovahHub: item 3D test: stopped after {} PostDisplay calls", g_item3DPostDisplays.load());
    }

    // Game thread. The real inventory entry is used, so its extra data (enchantments, tempering)
    // reaches the renderer. Only items with a model file the inventory 3D would load are passed;
    // books with inventory art (INAM) use that model. Unrolled leveled lists (LVLI) in a body's
    // inventory are skipped: previewing one crashed inside the game's loader.
    bool IsNonPlayableItem(RE::TESBoundObject* a_object);

    bool IsCarriableItemType(const RE::TESBoundObject* a_object)
    {
        switch (a_object->GetFormType()) {
        case RE::FormType::Weapon:
        case RE::FormType::Armor:
        case RE::FormType::Ammo:
        case RE::FormType::Book:
        case RE::FormType::Ingredient:
        case RE::FormType::AlchemyItem:
        case RE::FormType::Misc:
        case RE::FormType::KeyMaster:
        case RE::FormType::Scroll:
        case RE::FormType::SoulGem:
        case RE::FormType::Light:
            return true;
        default:
            return false;
        }
    }

    std::string ItemModelFileFor(RE::TESBoundObject* a_object)
    {
        std::string path;
        if (const auto* book = a_object->As<RE::TESObjectBOOK>(); book && book->inventoryModel) {
            if (const char* p = book->inventoryModel->GetModel(); p && p[0]) {
                path = p;
            }
        } else if (const auto* model = a_object->As<RE::TESModel>(); model && model->GetModel() && model->GetModel()[0]) {
            path = model->GetModel();
        } else if (const auto* biped = a_object->As<RE::TESBipedModelForm>()) {
            for (const int sex : { 0, 1 }) {
                if (const char* p = biped->worldModels[sex].GetModel(); p && p[0]) {
                    path = p;
                    break;
                }
            }
        }
        if (path.empty()) {
            return path;
        }
        std::string full = path;
        if (_strnicmp(full.c_str(), "meshes\\", 7) != 0 && _strnicmp(full.c_str(), "meshes/", 7) != 0) {
            full = "meshes\\" + full;
        }
        RE::BSResourceNiBinaryStream stream(full);
        return stream.good() ? path : std::string{};
    }

    void LoadNativeItem3D(std::uint32_t a_formId)
    {
        auto* manager = RE::Inventory3DManager::GetSingleton();
        if (!g_item3DActive.load() || !manager) {
            return;
        }
        g_lastItemRequest = a_formId;
        // A late/background item request cannot evict a visible person.
        // Retain it for the normal item-box handoff when that view returns.
        if (PersonShown() && g_personBoxVisible.load()) {
            logger::info("DovahHub: item preview {:08X} deferred while the person preview owns the scene", a_formId);
            return;
        }
        if (PersonShown()) {
            RemovePerson(false);  // an item replaces a person
        }
        if (a_formId != 0 && a_formId == g_item3DLoadedForm && !manager->GetRuntimeData().loadedModels.empty()) {
            return;
        }
        manager->UnloadInventoryItem();
        g_item3DLoadedForm = 0;
        if (a_formId == 0) {
            return;
        }
        RE::TESBoundObject* object = nullptr;
        RE::ExtraDataList* extra = nullptr;
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            if (auto* changes = player->GetInventoryChanges(); changes && changes->entryList) {
                for (auto* entry : *changes->entryList) {
                    if (entry && entry->object && entry->object->GetFormID() == a_formId) {
                        object = entry->object;
                        if (entry->extraLists && !entry->extraLists->empty()) {
                            extra = entry->extraLists->front();
                        }
                        break;
                    }
                }
            }
        }
        // An item in the open container: its own entry's extra data, as the game's menu would pass.
        if (!object) {
            RE::TESObjectREFRPtr target;
            if (RE::UI::GetSingleton() && RE::UI::GetSingleton()->IsMenuOpen(RE::ContainerMenu::MENU_NAME)) {
                RE::LookupReferenceByHandle(RE::ContainerMenu::GetTargetRefHandle(), target);
            }
            if (auto* changes = target ? target->GetInventoryChanges() : nullptr; changes && changes->entryList) {
                for (auto* entry : *changes->entryList) {
                    if (entry && entry->object && entry->object->GetFormID() == a_formId) {
                        object = entry->object;
                        if (entry->extraLists && !entry->extraLists->empty()) {
                            extra = entry->extraLists->front();
                        }
                        break;
                    }
                }
            }
        }
        if (!object) {
            object = RE::TESForm::LookupByID<RE::TESBoundObject>(a_formId);
        }
        if (!object || !IsCarriableItemType(object)) {
            logger::warn("DovahHub: item 3D test: form {:08X} is not an item", a_formId);
            return;
        }
        const char* objectName = object->GetName();
        // A book with inventory art held in a chest, passed with no extra data, made the game read a
        // null while loading it (51758 -> 51794). Such books aren't handed over without extra data.
        if (const auto* book = object->As<RE::TESObjectBOOK>(); book && book->inventoryModel && !extra) {
            logger::info("DovahHub: item 3D test: {:08X} ({}) is a book with inventory art and no extra data; no preview",
                         a_formId, objectName && objectName[0] ? objectName : "no name");
            return;
        }
        const std::string modelFile = ItemModelFileFor(object);
        if (modelFile.empty()) {
            logger::warn("DovahHub: item 3D test: {:08X} ({}) has no model file; no preview", a_formId,
                         objectName && objectName[0] ? objectName : "no name");
            return;
        }
        // Logged before the game loads it, so a crash in its loader names the item.
        logger::info("DovahHub: item 3D test: loading {:08X} ({}) model {}, extra data {}", a_formId,
                     objectName && objectName[0] ? objectName : "no name", modelFile, extra ? "yes" : "no");
        manager->LoadInventoryItem(object, extra);
        g_item3DLoadedForm = a_formId;
        ResetItemFit();
        PlaceNativeItem3D();
        logger::info("DovahHub: item 3D test: loaded {:08X} ({}) extra {}, itemPos ({:.1f}, {:.1f}, {:.1f}) scale {:.2f}, models held {}",
                     a_formId, object->GetName(), extra ? "yes" : "no",
                     manager->itemPos.x, manager->itemPos.y, manager->itemPos.z, manager->itemScale,
                     manager->GetRuntimeData().loadedModels.size());
        if (g_viewApi && g_viewApi->IsValid(g_view)) {
            const std::string script = std::format(
                "window.dovahhubItem3DPose && window.dovahhubItem3DPose({{\"x\":{:.2f},\"y\":{:.2f},\"z\":{:.2f},\"scale\":{:.3f}}});",
                manager->itemPos.x, manager->itemPos.y, manager->itemPos.z, manager->itemScale);
            g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        }
    }

    // The page's panel colour for the backdrop, as r, g, b out of 255.
    void ReadBackdropColour(const char* a_payload, Item3DBox& a_box)
    {
        static constexpr const char* kNames[] = { "r", "g", "b" };
        for (int channel = 0; channel < 3; ++channel) {
            if (const auto value = ExtractJsonNumberField(a_payload, kNames[channel]); value && std::isfinite(*value)) {
                a_box.backdrop[channel] = static_cast<float>(std::clamp(*value / 255.0, 0.0, 1.0));
            }
        }
    }

    void OnWebSetItem3DBox(const char* a_payload)
    {
        // No 3D view on screen. The game's 3D session keeps running while DovahHub is open, so
        // without this the last box stayed shaded on every other tab. A person on screen keeps theirs.
        if (ExtractJsonBoolField(a_payload, "hide", false)) {
            SKSE::GetTaskInterface()->AddTask([]() {
                if (!(PersonShown() && g_personBoxVisible.load())) {
                    g_item3DBox.valid = false;
                }
            });
            return;
        }
        Item3DBox box;
        box.x = ExtractJsonNumberField(a_payload, "x").value_or(0.0);
        box.y = ExtractJsonNumberField(a_payload, "y").value_or(0.0);
        box.w = ExtractJsonNumberField(a_payload, "w").value_or(0.0);
        box.h = ExtractJsonNumberField(a_payload, "h").value_or(0.0);
        box.viewW = ExtractJsonNumberField(a_payload, "viewW").value_or(0.0);
        box.viewH = ExtractJsonNumberField(a_payload, "viewH").value_or(0.0);
        box.valid = box.w > 4 && box.h > 4 && box.viewW > 0 && box.viewH > 0 &&
                    IsSaneScreenValue(box.x) && IsSaneScreenValue(box.y);
        box.paintBackdrop = ExtractJsonBoolField(a_payload, "backdrop", true);
        if (const auto shade = ExtractJsonNumberField(a_payload, "shade"); shade && std::isfinite(*shade)) {
            box.shade = static_cast<float>(std::clamp(*shade, 0.0, 0.95));
        }
        ReadBackdropColour(a_payload, box);
        SKSE::GetTaskInterface()->AddTask([box]() {
            // The page sends the item box only while an item view shows, so a person still shown gives way.
            if (PersonShown()) {
                RemovePerson(true);
            }
            g_item3DBox = box;
            PlaceNativeItem3D();
            logger::info("DovahHub: item 3D box ({:.0f}, {:.0f}, {:.0f} x {:.0f}) in {:.0f} x {:.0f}", box.x, box.y, box.w, box.h,
                         box.viewW, box.viewH);
        });
    }

    // Turns the game's item: yaw about the camera's up axis, pitch about its
    // horizontal axis, in degrees (stick or drag deltas from the page).
    void OnWebRotateItem3D(const char* a_payload)
    {
        const float yaw = static_cast<float>(ExtractJsonNumberField(a_payload, "yaw").value_or(0.0));
        const float pitch = static_cast<float>(ExtractJsonNumberField(a_payload, "pitch").value_or(0.0));
        if (!std::isfinite(yaw) || !std::isfinite(pitch) || (yaw == 0.0f && pitch == 0.0f)) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([yaw, pitch]() {
            auto* manager = RE::Inventory3DManager::GetSingleton();
            if (!g_item3DActive.load() || !manager) {
                return;
            }
            auto& models = manager->GetRuntimeData().loadedModels;
            if (models.empty() || !models.back().spModel) {
                return;
            }
            constexpr float toRadians = 3.14159265f / 180.0f;
            const RE::NiMatrix3 turn(pitch * toRadians, 0.0f, yaw * toRadians);
            auto& model = *models.back().spModel;
            model.local.rotate = turn * model.local.rotate;
        });
    }

    // Test tool: move and size the game's item. The page sends the box and
    // viewport so each log line is a calibration sample.
    void OnWebSetItem3DPose(const char* a_payload)
    {
        const auto x = ExtractJsonNumberField(a_payload, "x");
        const auto y = ExtractJsonNumberField(a_payload, "y");
        const auto z = ExtractJsonNumberField(a_payload, "z");
        const auto scale = ExtractJsonNumberField(a_payload, "scale");
        if (!x || !y || !z || !scale || !std::isfinite(*x) || !std::isfinite(*y) || !std::isfinite(*z) || !std::isfinite(*scale)) {
            return;
        }
        const auto box = std::format("box ({:.0f}, {:.0f}, {:.0f} x {:.0f}) in view {:.0f} x {:.0f}",
            ExtractJsonNumberField(a_payload, "boxX").value_or(0.0), ExtractJsonNumberField(a_payload, "boxY").value_or(0.0),
            ExtractJsonNumberField(a_payload, "boxW").value_or(0.0), ExtractJsonNumberField(a_payload, "boxH").value_or(0.0),
            ExtractJsonNumberField(a_payload, "viewW").value_or(0.0), ExtractJsonNumberField(a_payload, "viewH").value_or(0.0));
        const RE::NiPoint3 position{ static_cast<float>(*x), static_cast<float>(*y), static_cast<float>(*z) };
        const float size = static_cast<float>(std::clamp(*scale, 0.05, 20.0));
        SKSE::GetTaskInterface()->AddTask([position, size, box]() {
            auto* manager = RE::Inventory3DManager::GetSingleton();
            if (!g_item3DActive.load() || !manager) {
                return;
            }
            manager->itemPos = position;
            manager->itemScale = size;
            logger::info("DovahHub: item 3D test: pose ({:.1f}, {:.1f}, {:.1f}) scale {:.2f}; {}",
                         position.x, position.y, position.z, size, box);
        });
    }

    void OnWebLoadPreviewModel(const char* a_payload)
    {
        if (g_nativeItem3D.load()) {
            const auto formId = ExtractJsonStringField(a_payload, "formId");
            std::uint32_t formValue = 0;
            const auto [end, error] = std::from_chars(formId.data(), formId.data() + formId.size(), formValue);
            const std::uint32_t id = error == std::errc{} && end == formId.data() + formId.size() ? formValue : 0;
            SKSE::GetTaskInterface()->AddTask([id]() { LoadNativeItem3D(id); });
            return;
        }
        if (!g_nifViewApi || g_previewSurface == Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            return;
        }

        const std::string modelPath = ExtractJsonStringField(a_payload, "modelPath");
        if (modelPath.empty()) {
            g_nifViewApi->ClearModel(g_previewSurface);
            return;
        }

        if (g_nifSceneApi5) {
            const auto formId = ExtractJsonStringField(a_payload, "formId");
            std::uint32_t formValue = 0;
            const auto [end, error] = std::from_chars(formId.data(), formId.data() + formId.size(), formValue);
            if (error == std::errc{} && end == formId.data() + formId.size() && formValue != 0) {
                const auto* player = RE::PlayerCharacter::GetSingleton();
                const auto* base = player ? player->GetActorBase() : nullptr;
                Meridian::UI::NifScene::FormModelSceneLoadInfo scene{};
                scene.surface = g_previewSurface;
                scene.formID = formValue;
                scene.sex = base && base->GetSex() == RE::SEXES::kFemale ?
                    Meridian::UI::NifScene::Sex::Female : Meridian::UI::NifScene::Sex::Male;
                scene.frameOnLoad = true;
                if (g_nifSceneApi5->ReplaceFormModelScene(&scene)) {
                    return;
                }
                logger::warn("DovahHub: form preview rejected for {:08X}; loading the bare model", formValue);
            }
        }

        const std::string virtualPath = "meshes\\" + modelPath;
        Meridian::UI::NifView::NifLoadInfo load{};
        load.surface = g_previewSurface;
        load.modelPath = virtualPath.c_str();
        load.frameOnLoad = true;
        if (!g_nifViewApi->LoadModel(&load)) {
            logger::warn("DovahHub: preview model load rejected for {}", modelPath);
        }
    }

    void OnWebSetPreviewCamera(const char* a_payload)
    {
        ApplySurfaceCamera(g_previewSurface, a_payload);
    }

    void OnWebGetPreviewStatus(const char* a_payload)
    {
        const char* statusName = "Unavailable";
        if (g_nifViewApi && g_previewSurface != Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            statusName = SurfaceStatusName(g_nifViewApi->GetStatus(g_previewSurface));
        }
        SendSurfaceStatus("dovahhubPreviewStatus", a_payload, statusName);
    }

    struct CompanionStat
    {
        float current;
        float max;
    };

    // --- FaceGen heads. Every NPC with a face has its head on disk:
    // meshes\actors\character\FaceGenData\FaceGeom\<plugin>\<8-hex local id>.nif, named after the
    // plugin that first defined the face NPC (templates follow faceNPC to the root). People not
    // loaded nearby show that head; once drawn it can be saved as portraits/fg_<plugin>_<id>.png
    // and used as the portrait wherever none was chosen. ---
    struct FaceGenKey
    {
        std::string plugin;
        std::uint32_t id = 0;
    };

    std::optional<FaceGenKey> FaceGenKeyFor(RE::Actor* a_actor)
    {
        auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base || a_actor->IsPlayerRef()) {
            return std::nullopt;  // the player's face is RaceMenu's, not FaceGen's
        }
        auto* root = base->GetRootFaceNPC();
        if (!root) {
            root = base;
        }
        auto* file = root->GetFile(0);
        if (!file || (root->GetFormID() >> 24) == 0xFF) {
            return std::nullopt;  // made at runtime: no FaceGen file
        }
        return FaceGenKey{ std::string(file->GetFilename()), root->GetLocalFormID() };
    }

    std::string FaceGeomPath(const FaceGenKey& a_key)
    {
        return std::format("meshes\\actors\\character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", a_key.plugin, a_key.id);
    }

    std::string FaceTintPath(const FaceGenKey& a_key)
    {
        return std::format("textures\\actors\\character\\FaceGenData\\FaceTint\\{}\\{:08X}.dds", a_key.plugin, a_key.id);
    }

    // A plain file name (letters, digits, . _ -), as the portrait folder serves. Heads saved under
    // another prefix are ignored, so changing it makes everyone's head again on the next visit:
    // leave it alone, and let people use Remake all when the drawing improves.
    constexpr std::string_view kAutoPortraitPrefix = "pr11_";

    // A saved head, under this prefix or an earlier one (pr<n>_ or fg<n>_), as against a chosen picture.
    bool IsAutoHeadName(const std::string& a_name)
    {
        const auto underscore = a_name.find('_');
        return (a_name.starts_with("pr") || a_name.starts_with("fg")) && underscore != std::string::npos &&
               a_name.find_first_not_of("0123456789", 2) == underscore && a_name.ends_with(".png");
    }

    std::string AutoPortraitName(const FaceGenKey& a_key)
    {
        std::string name(kAutoPortraitPrefix);
        for (const char c : a_key.plugin) {
            name.push_back(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_' ? c : '_');
        }
        return name + std::format("_{:08X}.png", a_key.id);
    }

    // Under MO2 each installed version has its own portrait folder, so a fresh version would start
    // with no saved heads, notes or chosen pictures. At data load, copy what the new folder lacks
    // from sibling DovahHub folders: saved heads with the current prefix, chosen pictures, and
    // notes.txt / portraits.txt from the newest folder that has them. Nothing is overwritten.
    void CarryOverPortraits()
    {
        const auto served = GetPortraitDirectory();
        std::error_code error;
        // .../mods/<this mod>/PrismaUI/views/DovahHub, from the resolved folder (the portrait folder
        // is the game's Data view).
        const auto modFolder = GetServedWebDirectory().parent_path().parent_path().parent_path();
        const auto modsDir = modFolder.parent_path();
        const bool haveMods = !modFolder.empty() && !modsDir.empty() && std::filesystem::is_directory(modsDir, error);
        const auto lower = [](std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        };
        const std::string prefix(kAutoPortraitPrefix);
        std::vector<std::filesystem::path> sources;
        if (const auto store = GetPortraitStore(); !store.empty() && std::filesystem::is_directory(store, error)) {
            sources.push_back(store);
        }
        try {
            for (const auto& entry : (haveMods ? std::filesystem::directory_iterator(modsDir, error) : std::filesystem::directory_iterator())) {
                std::error_code entryError;
                if (!entry.is_directory(entryError) || entry.path() == modFolder) {
                    continue;
                }
                if (const auto name = lower(entry.path().filename().string()); name.rfind("dovahhub", 0) != 0 && name.rfind("wayframe", 0) != 0) {
                    continue;
                }
                // The Meridian build's folder, or another PrismaUI build's.
                for (const auto& portraits : { entry.path() / "MeridianUI" / "wayframe" / "portraits",
                                               entry.path() / "PrismaUI" / "views" / "DovahHub" / "portraits",
                                               entry.path() / "PrismaUI" / "views" / "Wayframe" / "portraits" }) {
                    if (std::filesystem::is_directory(portraits, entryError)) {
                        sources.push_back(portraits);
                    }
                }
            }
        } catch (const std::exception&) {
            logger::warn("DovahHub: listing the other DovahHub mod folders failed part-way");
        }
        std::filesystem::create_directories(served, error);
        // Newest first, so notes and the picture list come from the latest.
        const auto stamp = [](const std::filesystem::path& a_dir) {
            std::error_code e;
            std::filesystem::file_time_type newest{};
            for (const char* name : { "notes.txt", "portraits.txt", "ranks.txt", "wardrobe.json" }) {
                const auto file = a_dir / name;
                if (std::filesystem::exists(file, e)) {
                    newest = (std::max)(newest, std::filesystem::last_write_time(file, e));
                }
            }
            return newest;
        };
        std::sort(sources.begin(), sources.end(), [&](const auto& a, const auto& b) { return stamp(a) > stamp(b); });

        std::size_t heads = 0;
        std::size_t pictures = 0;
        std::size_t lists = 0;
        for (const auto& source : sources) {
            try {
                for (const auto& entry : std::filesystem::directory_iterator(source, error)) {
                    std::error_code fileError;
                    if (!entry.is_regular_file(fileError)) {
                        continue;
                    }
                    const std::string name = entry.path().filename().string();
                    const std::string lowered = lower(name);
                    const bool list = lowered == "notes.txt" || lowered == "portraits.txt" || lowered == "ranks.txt" || lowered == "wardrobe.json";
                    const bool autoHead = IsAutoHeadName(name);
                    if (autoHead && name.rfind(prefix, 0) != 0) {
                        continue;  // an older renderer's head: it will be saved again
                    }
                    const auto target = served / entry.path().filename();
                    if (std::filesystem::exists(target, fileError)) {
                        continue;
                    }
                    if (std::filesystem::copy_file(entry.path(), target, fileError) && !fileError) {
                        ++(list ? lists : autoHead ? heads : pictures);
                    }
                }
            } catch (const std::exception&) {
                logger::warn("DovahHub: copying from {} stopped part-way", source.string());
            }
        }
        if (heads + pictures + lists > 0) {
            logger::info("DovahHub: carried over from the backup and earlier DovahHub mod folders: {} saved head(s), {} picture(s), {} note/list file(s)",
                         heads, pictures, lists);
        }
        // Then everything here that the backup lacks (or is newer here) is
        // copied to it, so it holds what this folder holds.
        std::size_t backedUp = 0;
        if (const auto store = GetPortraitStore(); !store.empty()) {
            std::filesystem::create_directories(store, error);
            try {
                for (const auto& entry : std::filesystem::directory_iterator(served, error)) {
                    std::error_code fileError;
                    if (!entry.is_regular_file(fileError)) {
                        continue;
                    }
                    const auto target = store / entry.path().filename();
                    const bool missing = !std::filesystem::exists(target, fileError);
                    if (!missing && std::filesystem::last_write_time(target, fileError) >= std::filesystem::last_write_time(entry.path(), fileError)) {
                        continue;
                    }
                    if (std::filesystem::copy_file(entry.path(), target, std::filesystem::copy_options::overwrite_existing, fileError) && !fileError) {
                        ++backedUp;
                    }
                }
            } catch (const std::exception&) {
                logger::warn("DovahHub: backing up the portrait folder stopped part-way");
            }
            logger::info("DovahHub: portrait backup at {}: {} file(s) updated", store.string(), backedUp);
        }
    }

    constexpr std::uint32_t kMinPortraitWidth = 128;  // see g_peopleSurfaceSize

    // A saved head's width from its PNG header (0 if unreadable).
    std::uint32_t PngWidth(const std::filesystem::path& a_file)
    {
        std::ifstream file(a_file, std::ios::binary);
        unsigned char header[24]{};
        if (!file.read(reinterpret_cast<char*>(header), sizeof(header)) || header[1] != 'P' || header[2] != 'N' || header[3] != 'G') {
            return 0;
        }
        return (std::uint32_t(header[16]) << 24) | (std::uint32_t(header[17]) << 16) | (std::uint32_t(header[18]) << 8) | header[19];
    }

    // Saved heads (file names), listed once per session and added to as
    // new ones are saved. Main-thread task queue only.
    std::unordered_set<std::string> g_autoPortraits;
    bool g_autoPortraitsListed = false;

    void ListAutoPortraits()
    {
        if (g_autoPortraitsListed) {
            return;
        }
        g_autoPortraitsListed = true;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(GetPortraitDirectory(), ec)) {
            const auto name = entry.path().filename().string();
            if (name.starts_with(kAutoPortraitPrefix) && name.ends_with(".png")) {
                // A tiny one (saved before the surface was sized) counts as not made, so it gets redone.
                if (const auto width = PngWidth(entry.path()); width > 0 && width < kMinPortraitWidth) {
                    logger::info("DovahHub: saved portrait {} is only {} pixels wide; it will be made again", name, width);
                    continue;
                }
                g_autoPortraits.insert(name);
            }
        }
        // A head saved under an earlier prefix is dead weight once the current one exists.
        std::vector<std::filesystem::path> stale;
        for (const auto& entry : std::filesystem::directory_iterator(GetPortraitDirectory(), ec)) {
            const auto name = entry.path().filename().string();
            if (!IsAutoHeadName(name) || name.starts_with(kAutoPortraitPrefix)) {
                continue;
            }
            if (g_autoPortraits.contains(std::string(kAutoPortraitPrefix) + name.substr(name.find('_') + 1))) {
                stale.push_back(entry.path());
            }
        }
        std::size_t removed = 0;
        for (const auto& path : stale) {
            std::error_code removeError;
            removed += std::filesystem::remove(path, removeError) ? 1 : 0;
        }
        logger::info("DovahHub: {} saved FaceGen portrait(s) found, {} older copies removed", g_autoPortraits.size(), removed);
    }

    // People already offered an automatic portrait, as hex ref IDs in portraits/known.txt, so
    // opening People only makes portraits for people met since. A failed try is a "HEX !" line;
    // after three the automatic run leaves that person alone. Main-thread task queue only.
    std::unordered_set<std::uint32_t> g_portraitKnown;
    std::unordered_map<std::uint32_t, int> g_portraitFails;
    constexpr int kMaxPortraitTries = 3;
    bool g_portraitKnownListed = false;
    bool g_portraitKnownStarted = false;  // known.txt exists
    std::atomic_bool g_autoPortraitsOn{ true };  // [People] AutoPortraits
    std::atomic_bool g_liveBodyPreviews{ true };  // [Preview] LiveBodyPreviews
    constexpr std::size_t kMaxPortraitKnown = 65536;

    std::filesystem::path PortraitKnownFile() { return GetPortraitDirectory() / "known.txt"; }

    void ListPortraitKnown()
    {
        if (g_portraitKnownListed) {
            return;
        }
        g_portraitKnownListed = true;
        std::error_code ec;
        g_portraitKnownStarted = std::filesystem::exists(PortraitKnownFile(), ec);
        std::ifstream file(PortraitKnownFile());
        for (std::string line; std::getline(file, line) && g_portraitKnown.size() + g_portraitFails.size() < kMaxPortraitKnown;) {
            std::uint32_t id = 0;
            const auto [end, error] = std::from_chars(line.data(), line.data() + line.size(), id, 16);
            if (error != std::errc{} || !id) {
                continue;
            }
            if (std::string_view(end, line.data() + line.size() - end).find('!') != std::string_view::npos) {
                ++g_portraitFails[id];
            } else {
                g_portraitKnown.insert(id);
            }
        }
    }

    void MarkPortraitKnown(const std::vector<std::uint32_t>& a_ids, const std::vector<std::uint32_t>& a_failed)
    {
        ListPortraitKnown();
        std::error_code ec;
        std::filesystem::create_directories(GetPortraitDirectory(), ec);
        std::ofstream file(PortraitKnownFile(), std::ios::app);
        std::size_t added = 0;
        for (const auto id : a_ids) {
            if (id && g_portraitKnown.size() < kMaxPortraitKnown && g_portraitKnown.insert(id).second) {
                file << HexFormId(id) << '\n';
                ++added;
            }
        }
        for (const auto id : a_failed) {
            if (id && !g_portraitKnown.contains(id) && g_portraitFails.size() < kMaxPortraitKnown && g_portraitFails[id] < kMaxPortraitTries) {
                ++g_portraitFails[id];
                file << HexFormId(id) << " !\n";
            }
        }
        g_portraitKnownStarted = true;
        if (added) {
            logger::info("DovahHub: {} more people offered a portrait", added);
        }
    }

    bool PortraitNew(std::uint32_t a_refId)
    {
        if (g_portraitKnown.contains(a_refId)) {
            return false;
        }
        const auto fails = g_portraitFails.find(a_refId);
        return fails == g_portraitFails.end() || fails->second < kMaxPortraitTries;
    }

    // The head drawing's rules. Raise it when a change should redo the saved heads of the people it
    // touches (HeadRulesTouch says who): each of theirs is made once more, everyone else's is kept,
    // and the prefix stays. Saved heads are stamped in portraits/heads.txt ("name rules" lines); a
    // head without a line was drawn under rules 1.
    constexpr int kHeadRules = 2;  // 2: hoods only when drawn, Serana's hood off indoors
    std::unordered_map<std::string, int> g_headRules;  // main-thread task queue only
    bool g_headRulesListed = false;

    std::filesystem::path HeadRulesFile() { return GetPortraitDirectory() / "heads.txt"; }

    int HeadRulesOf(const std::string& a_name)
    {
        if (!g_headRulesListed) {
            g_headRulesListed = true;
            std::ifstream file(HeadRulesFile());
            std::string name;
            int rules = 0;
            while (file >> name >> rules) {
                g_headRules[name] = rules;
            }
        }
        const auto it = g_headRules.find(a_name);
        return it == g_headRules.end() ? 1 : it->second;
    }

    void StampHeadRules(const std::string& a_name)
    {
        if (HeadRulesOf(a_name) == kHeadRules) {
            return;
        }
        g_headRules[a_name] = kHeadRules;
        std::error_code ec;
        std::filesystem::create_directories(GetPortraitDirectory(), ec);
        std::ofstream(HeadRulesFile(), std::ios::app) << a_name << ' ' << kHeadRules << '\n';
    }

    // Who rules 2 changed: anyone wearing something in a head or hair slot.
    bool HeadRulesTouch(RE::Actor* a_actor)
    {
        using Slot = RE::BIPED_MODEL::BipedObjectSlot;
        for (const auto& [object, entry] : a_actor->GetInventory()) {
            auto* armor = object ? object->As<RE::TESObjectARMO>() : nullptr;
            if (armor && entry.first > 0 && entry.second && entry.second->IsWorn() &&
                armor->bipedModelData.bipedObjectSlots.any(Slot::kHead, Slot::kHair, Slot::kLongHair)) {
                return true;
            }
        }
        return false;
    }

    // "portraits/fg_....png" when this person's head has been saved under the current rules. One
    // saved under older rules that touch this person is dropped and offered again, so the automatic
    // run makes it once more.
    std::string AutoPortraitFor(RE::Actor* a_actor)
    {
        ListAutoPortraits();
        const auto key = FaceGenKeyFor(a_actor);
        if (!key) {
            return {};
        }
        const auto name = AutoPortraitName(*key);
        if (!g_autoPortraits.contains(name)) {
            return {};
        }
        if (const int rules = HeadRulesOf(name); rules < kHeadRules) {
            if (HeadRulesTouch(a_actor)) {
                ListPortraitKnown();
                g_autoPortraits.erase(name);
                g_portraitKnown.erase(a_actor->GetFormID());
                g_portraitFails.erase(a_actor->GetFormID());
                logger::info("DovahHub: person {:08X}: saved head {} drawn under head rules {}, now {}, and wears headgear; it will be made again",
                             a_actor->GetFormID(), name, rules, kHeadRules);
                return {};
            }
            StampHeadRules(name);
        }
        return "portraits/" + name;
    }

    bool GameFileExists(const std::string& a_path)
    {
        RE::BSResourceNiBinaryStream stream(a_path);
        return stream.good();
    }

    // The last head asked for had no head model (People shows a message).
    std::atomic_bool g_peopleNoHead{ false };

    // Smaller side of the People surface as the page last sized it. Until then the surface is the
    // 64 x 64 default, which once produced a 52-pixel portrait.
    std::atomic<double> g_peopleSurfaceSize{ 0.0 };
    constexpr double kMinPortraitSurface = 128.0;

    struct CompanionRow
    {
        std::string id;
        std::string name;
        std::string sourcePlugin;
        std::string formId;
        std::string race;
        std::int32_t level;
        std::string location;
        bool following;
        bool recruitable;
        bool essential;
        CompanionStat health;
        CompanionStat magicka;
        CompanionStat stamina;
        std::vector<std::pair<std::string, int>> equipment; // name, InventoryCategoryRank
        std::string portrait;
        bool portraitAuto = false;  // a saved FaceGen head, not a chosen picture
        // The reference and whether its 3D is loaded, for the full-body view Companions borrows from People.
        RE::FormID refId = 0;
        bool loaded = false;
    };

    void RefreshCompanions(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: companion refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: companion send failed because the Meridian view is invalid");
            return;
        }

        std::vector<CompanionRow> rows;

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            logger::warn("DovahHub: companions unavailable because the player reference is unavailable");
        } else {
            RE::TESFaction* potentialFollowerFaction = nullptr;
            if (auto* defaultObjects = RE::BGSDefaultObjectManager::GetSingleton()) {
                potentialFollowerFaction =
                    defaultObjects->GetObject<RE::TESFaction>(RE::DEFAULT_OBJECT::kPotentialFollowerFaction);
            }

            if (auto* processLists = RE::ProcessLists::GetSingleton()) {
                processLists->ForAllActors([&](RE::Actor* actor) {
                    if (!actor || actor == player) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }

                    // Party only: the game's teammate flag. People who could merely be recruited aren't listed
                    // (People shows "Can be recruited" for anyone).
                    const bool following = actor->IsPlayerTeammate();
                    if (!following) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    const bool recruitable =
                        potentialFollowerFaction && actor->IsInFaction(potentialFollowerFaction);

                    const char* name = PersonName(actor);
                    if (!name || name[0] == '\0') {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }

                    CompanionRow row;
                    row.name = name;
                    row.sourcePlugin = "Unknown";
                    if (auto* file = actor->GetFile(0)) {
                        row.sourcePlugin = std::string(file->GetFilename());
                    }
                    row.formId = HexFormId(actor->GetLocalFormID());
                    row.id = row.sourcePlugin + "|" + row.formId;
                    row.refId = actor->GetFormID();
                    row.loaded = actor->Get3D(false) != nullptr;

                    if (auto* race = actor->GetRace()) {
                        if (const char* raceName = race->GetName(); raceName && raceName[0] != '\0') {
                            row.race = raceName;
                        }
                    }
                    row.level = actor->GetLevel();
                    if (auto* location = actor->GetCurrentLocation()) {
                        if (const char* locationName = location->GetName();
                            locationName && locationName[0] != '\0') {
                            row.location = locationName;
                        }
                    }
                    row.following = following;
                    row.recruitable = recruitable;
                    row.essential = actor->IsEssential();

                    row.health = { actor->GetActorValue(RE::ActorValue::kHealth),
                        actor->GetActorValueMax(RE::ActorValue::kHealth) };
                    row.magicka = { actor->GetActorValue(RE::ActorValue::kMagicka),
                        actor->GetActorValueMax(RE::ActorValue::kMagicka) };
                    row.stamina = { actor->GetActorValue(RE::ActorValue::kStamina),
                        actor->GetActorValueMax(RE::ActorValue::kStamina) };

                    const auto inventory = actor->GetInventory();
                    const std::string missingName = GameSettingString("sMissingName", "Missing Name");
                    for (const auto& [object, entry] : inventory) {
                        // Same rows as the container screen: an entry with no count isn't really carried.
                        if (!object || entry.first <= 0 || !entry.second || !entry.second->IsWorn()) {
                            continue;
                        }
                        // Mods put hidden non-playable items on followers (body parts, effect holders); the game's
                        // menus never show them, so neither do we.
                        if (IsNonPlayableItem(object)) {
                            continue;
                        }
                        const char* itemName = entry.second->GetDisplayName();
                        // Nameless worn pieces (body skins) come back as "<Missing Name>": use the base name if there
                        // is one, else leave them out.
                        if (itemName && missingName == itemName) {
                            itemName = object->GetName();
                            if (!itemName || itemName[0] == '\0') {
                                logger::info("DovahHub: companion {} wears {:08X}, which has no name; not listed",
                                             row.name, object->GetFormID());
                                continue;
                            }
                        }
                        if (itemName && itemName[0] != '\0') {
                            row.equipment.emplace_back(itemName, InventoryCategoryRank(object));
                        }
                    }

                    if (const auto portraitIt = g_portraitMap.find(row.id); portraitIt != g_portraitMap.end()) {
                        row.portrait = "portraits/" + portraitIt->second;
                    } else if (auto saved = AutoPortraitFor(actor); !saved.empty()) {
                        row.portrait = std::move(saved);
                        row.portraitAuto = true;
                    }

                    logger::info("DovahHub: companion {} ({:08X}): third-person 3D {}, portrait {}",
                                 row.name, row.refId, row.loaded,
                                 row.portrait.empty() ? "none" : row.portraitAuto ? "automatic" : "chosen");
                    rows.push_back(std::move(row));
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
        }

        std::string script = "window.dovahhubSetCompanions({\"companions\":[";
        bool firstCompanion = true;
        for (const auto& row : rows) {
            if (!firstCompanion) {
                script.push_back(',');
            }
            script += "{\"id\":";
            script += EscapeJavaScriptString(row.id);
            script += ",\"name\":";
            script += EscapeJavaScriptString(row.name);
            script += ",\"sourcePlugin\":";
            script += EscapeJavaScriptString(row.sourcePlugin);
            script += ",\"formId\":";
            script += EscapeJavaScriptString(row.formId);
            script += ",\"race\":";
            script += EscapeJavaScriptString(row.race);
            script += ",\"level\":";
            script += std::to_string(row.level);
            script += ",\"location\":";
            script += EscapeJavaScriptString(row.location);
            script += ",\"following\":";
            script += (row.following ? "true" : "false");
            script += ",\"recruitable\":";
            script += (row.recruitable ? "true" : "false");
            script += ",\"essential\":";
            script += (row.essential ? "true" : "false");
            script += ",\"health\":{\"current\":";
            script += std::to_string(row.health.current);
            script += ",\"max\":";
            script += std::to_string(row.health.max);
            script += '}';
            script += ",\"magicka\":{\"current\":";
            script += std::to_string(row.magicka.current);
            script += ",\"max\":";
            script += std::to_string(row.magicka.max);
            script += '}';
            script += ",\"stamina\":{\"current\":";
            script += std::to_string(row.stamina.current);
            script += ",\"max\":";
            script += std::to_string(row.stamina.max);
            script += '}';
            script += ",\"refId\":" + std::to_string(row.refId);
            script += row.loaded ? ",\"loaded\":true" : "";
            script += ",\"equipment\":[";
            bool firstItem = true;
            for (const auto& [itemName, categoryRank] : row.equipment) {
                if (!firstItem) {
                    script.push_back(',');
                }
                script += "{\"name\":";
                script += EscapeJavaScriptString(itemName);
                script += ",\"category\":";
                script += EscapeJavaScriptString(InventoryCategoryLabel(categoryRank));
                script += '}';
                firstItem = false;
            }
            script += "]";
            script += ",\"portrait\":";
            script += row.portrait.empty() ? "null" : EscapeJavaScriptString(row.portrait);
            script += row.portraitAuto ? ",\"portraitAuto\":true" : "";
            script += '}';
            firstCompanion = false;
        }
        script += "]});";

        logger::info("DovahHub: companion snapshot resolved with count {}", rows.size());
        if (rows.empty()) {
            logger::info("DovahHub: companion snapshot is empty");
        }

        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: companion snapshot sent");
        } else {
            logger::error("DovahHub: companion send failed because Meridian rejected the dispatch");
        }
    }

    // --- People. "People you've met" = every unique, named NPC reference for which the game's
    // GetTalkedToPC dialogue condition is true. There's no met flag on Actor or TESNPC here, so
    // the condition is evaluated directly, the same check dialogue uses. Unloaded NPCs are only
    // reachable through the global form map (ProcessLists only covers loaded actors). ---

    // A quest can retire an earlier story-stage reference with Disable().
    // Not being loaded is different; deceased people remain part of the list.
    bool IsRetiredLivingPerson(const RE::Actor* actor)
    {
        return actor->IsDisabled() && !actor->IsDead();
    }

    bool HasTalkedToPlayer(RE::Actor* actor, RE::PlayerCharacter* player)
    {
        RE::TESConditionItem condition;
        condition.data.functionData.function = RE::FUNCTION_DATA::FunctionID::kGetTalkedToPC;
        condition.data.comparisonValue.f = 1.0f;
        condition.data.flags.opCode = RE::CONDITION_ITEM_DATA::OpCode::kEqualTo;
        condition.data.object = RE::CONDITIONITEMOBJECT::kSelf;
        RE::ConditionCheckParams params(actor, player);
        return condition.IsTrue(params);
    }

    const char* RelationshipName(RE::BGSRelationship::RELATIONSHIP_LEVEL level)
    {
        using Level = RE::BGSRelationship::RELATIONSHIP_LEVEL;
        switch (level) {
        case Level::kLover:
            return "Lover";
        case Level::kAlly:
            return "Ally";
        case Level::kConfidant:
            return "Confidant";
        case Level::kFriend:
            return "Friend";
        case Level::kAcquaintance:
            return "Acquaintance";
        case Level::kRival:
            return "Rival";
        case Level::kFoe:
            return "Foe";
        case Level::kEnemy:
            return "Enemy";
        case Level::kArchnemesis:
            return "Archnemesis";
        }
        return "Acquaintance";
    }

    // Rank titles are assumed to be in rank order (rank 0 first); CommonLib has no lookup for this.
    std::string FactionRankTitle(RE::TESFaction* faction, std::int32_t rank, bool female)
    {
        std::int32_t index = 0;
        for (const auto* data : faction->rankData) {
            if (index++ != rank || !data) {
                continue;
            }
            const auto& title = female && !data->femaleRankTitle.empty() ? data->femaleRankTitle : data->maleRankTitle;
            return title.empty() ? std::string() : std::string(title.c_str());
        }
        return {};
    }

    // Walk up the location hierarchy to the enclosing hold (holds carry LocTypeHold).
    std::string HoldOf(RE::BGSLocation* location)
    {
        for (auto* current = location; current; current = current->parentLoc) {
            if (current->HasKeywordByEditorID("LocTypeHold")) {
                const char* name = current->GetName();
                return name ? name : "";
            }
        }
        return {};
    }

    // --- Map. The game's own map markers: every reference with ExtraMapMarker, with its name,
    // MARKER_TYPE, position and discovery flags (kVisible = on the map, kCanTravelTo =
    // discovered). Also the player's position, heading and custom marker. Quest targets aren't
    // read (see RefreshMap). Every worldspace is covered: each marker belongs to its root
    // worldspace (walled cities share Tamriel's), and each root gets a terrain picture drawn by
    // WorldMap on a background thread. ---
    struct MapMarkerRow
    {
        std::string name;
        std::uint32_t type;
        float x;
        float y;
        bool known;
        bool canTravel;
        std::string hold;
        std::string world;  // root worldspace's FormKey
        std::string noteId;
        std::string note;
    };

    struct MapPoint
    {
        std::string name;
        float x;
        float y;
    };

    std::string FormatWorldCoordinate(float value)
    {
        char buffer[32]{};
        std::snprintf(buffer, sizeof(buffer), "%.0f", std::isfinite(value) ? value : 0.0f);
        return buffer;
    }

    // A child worldspace using its parent's landscape, LOD or map data (the walled cities) shares
    // the parent's coordinates, so it goes on the parent's map. Markarth's city only borrows the
    // map data, which is also what puts it on the game's world map. The depth cap guards loops.
    RE::TESWorldSpace* RootWorld(RE::TESWorldSpace* world)
    {
        for (int depth = 0; world && world->parentWorld && depth < 8; ++depth) {
            if (!world->parentUseFlags.any(RE::TESWorldSpace::ParentUseFlag::kUseLandData,
                                           RE::TESWorldSpace::ParentUseFlag::kUseLODData,
                                           RE::TESWorldSpace::ParentUseFlag::kUseMapData)) {
                break;
            }
            world = world->parentWorld;
        }
        return world;
    }

    std::string WorldName(RE::TESWorldSpace* world)
    {
        if (const char* name = world->GetFullName(); name && name[0] != '\0') {
            return name;
        }
        if (const char* editorId = world->GetFormEditorID(); editorId && editorId[0] != '\0') {
            return editorId;
        }
        return "Unknown world";
    }

    // Walking every form for map markers is slow (well over 100 ms). Map markers are persistent,
    // so walk once per load and keep their FormIDs (looked up each refresh, never held as pointers).
    std::mutex g_mapMarkerMutex;
    std::optional<std::vector<RE::FormID>> g_mapMarkerIds;

    void ClearMapMarkerCache()
    {
        const std::lock_guard lock{ g_mapMarkerMutex };
        g_mapMarkerIds.reset();
    }

    std::vector<RE::FormID> ScanMapMarkers()
    {
        std::vector<RE::FormID> found;
        const auto& [map, lock] = RE::TESForm::GetAllForms();
        const RE::BSReadLockGuard guard{ lock };
        if (map) {
            for (const auto& entry : *map) {
                auto* form = entry.second;
                if (!form || form->GetFormType() != RE::FormType::Reference) {
                    continue;
                }
                if (auto* ref = form->As<RE::TESObjectREFR>(); ref && ref->extraList.GetByType<RE::ExtraMapMarker>()) {
                    found.push_back(ref->GetFormID());
                }
            }
        }
        return found;
    }

    // Finished terrain pictures by root worldspace FormKey. Written by the WorldMap thread, read by RefreshMap.
    std::mutex g_worldMapMutex;
    std::unordered_map<std::string, WorldMap::Image> g_worldMapImages;

    void RefreshMap(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: map refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: map send failed because the Meridian view is invalid");
            return;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();

        std::vector<MapMarkerRow> markers;
        std::optional<std::pair<RE::NiPoint3, float>> playerPosition;
        std::string playerWorld;
        std::optional<RE::NiPoint3> customMarker;
        std::string customWorld;
        std::vector<MapPoint> questTargets;

        // Root worldspaces in the order first seen, with their FormKeys.
        std::vector<RE::TESWorldSpace*> worlds;
        std::unordered_map<RE::TESWorldSpace*, std::string> worldKeys;
        const auto keyOf = [&](RE::TESWorldSpace* world) -> const std::string& {
            auto [it, added] = worldKeys.try_emplace(world);
            if (added) {
                it->second = FormKey(world);
                worlds.push_back(world);
            }
            return it->second;
        };

        // Collect under the form-map read lock, read the markers after
        // releasing it (location lookups may take the lock again).
        std::vector<RE::FormID> markerIds;
        {
            const std::lock_guard cacheLock{ g_mapMarkerMutex };
            if (!g_mapMarkerIds) {
                g_mapMarkerIds = ScanMapMarkers();
                logger::info("DovahHub: map marker scan found {} markers (cached until the next load)", g_mapMarkerIds->size());
            }
            markerIds = *g_mapMarkerIds;
        }
        std::vector<RE::TESObjectREFR*> markerRefs;
        markerRefs.reserve(markerIds.size());
        for (const auto id : markerIds) {
            if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id)) {
                markerRefs.push_back(ref);
            }
        }

        for (auto* ref : markerRefs) {
            const auto* extra = ref->extraList.GetByType<RE::ExtraMapMarker>();
            const auto* data = extra ? extra->mapData : nullptr;
            auto* world = RootWorld(ref->GetWorldspace());
            if (!data || !world) {
                continue;
            }
            const char* name = data->locationName.GetFullName();
            if (!name || name[0] == '\0') {
                continue;
            }
            const auto position = ref->GetPosition();
            MapMarkerRow row{};
            row.name = name;
            row.type = static_cast<std::uint32_t>(data->type.get());
            row.x = position.x;
            row.y = position.y;
            row.known = data->flags.any(RE::MapMarkerData::Flag::kVisible);
            row.canTravel = data->flags.any(RE::MapMarkerData::Flag::kCanTravelTo);
            row.hold = HoldOf(ref->GetCurrentLocation());
            row.world = keyOf(world);
            row.noteId = "location:" + FormKey(ref);
            if (const auto it = g_noteMap.find(row.noteId); it != g_noteMap.end()) {
                row.note = it->second;
            }
            markers.push_back(std::move(row));
        }

        if (player) {
            // Any exterior worldspace now, including inside the walled
            // cities; interiors have no worldspace and send no position.
            if (auto* world = RootWorld(player->GetWorldspace())) {
                playerPosition = std::make_pair(player->GetPosition(), player->GetAngleZ());
                playerWorld = keyOf(world);
            }

            if (auto marker = player->GetInfoRuntimeData().playerMapMarker.get()) {
                if (auto* world = RootWorld(marker->GetWorldspace())) {
                    customMarker = marker->GetPosition();
                    customWorld = keyOf(world);
                }
            }

            // Quest targets are deliberately not read. Resolving them with TESQuestTarget::GetTrackingRef
            // outside the game's own quest-target code left the player's extra-data lock held for read,
            // and the game froze on its next write.
        }

        std::string script = "window.dovahhubSetMap({\"markers\":[";
        std::size_t knownCount = 0;
        for (std::size_t i = 0; i < markers.size(); ++i) {
            const auto& row = markers[i];
            if (i) {
                script.push_back(',');
            }
            if (row.known) {
                ++knownCount;
            }
            script += "{\"name\":";
            script += EscapeJavaScriptString(row.name);
            script += ",\"type\":";
            script += std::to_string(row.type);
            script += ",\"x\":";
            script += FormatWorldCoordinate(row.x);
            script += ",\"y\":";
            script += FormatWorldCoordinate(row.y);
            script += ",\"known\":";
            script += row.known ? "true" : "false";
            script += ",\"canTravel\":";
            script += row.canTravel ? "true" : "false";
            script += ",\"hold\":";
            script += EscapeJavaScriptString(row.hold);
            script += ",\"world\":";
            script += EscapeJavaScriptString(row.world);
            script += ",\"noteId\":";
            script += EscapeJavaScriptString(row.noteId);
            if (!row.note.empty()) {
                script += ",\"note\":";
                script += EscapeJavaScriptString(row.note);
            }
            script += '}';
        }
        script += "],\"player\":";
        if (playerPosition) {
            script += "{\"x\":" + FormatWorldCoordinate(playerPosition->first.x) +
                      ",\"y\":" + FormatWorldCoordinate(playerPosition->first.y) +
                      ",\"heading\":" + std::to_string(playerPosition->second) +
                      ",\"world\":" + EscapeJavaScriptString(playerWorld) + "}";
        } else {
            script += "null";
        }
        script += ",\"custom\":";
        if (customMarker) {
            script += "{\"x\":" + FormatWorldCoordinate(customMarker->x) + ",\"y\":" + FormatWorldCoordinate(customMarker->y) +
                      ",\"world\":" + EscapeJavaScriptString(customWorld) + "}";
        } else {
            script += "null";
        }
        // Timescale (game seconds per real second) for the travel planner's on-foot estimate. Read
        // through the checked global; Calendar::GetTimescale() dereferences it unchecked.
        script += ",\"timescale\":";
        if (auto* calendar = RE::Calendar::GetSingleton(); calendar && calendar->timeScale && std::isfinite(calendar->timeScale->value)) {
            script += FormatRecordValue(calendar->timeScale->value);
        } else {
            script += "null";
        }
        script += ",\"targets\":[";
        for (std::size_t i = 0; i < questTargets.size(); ++i) {
            if (i) {
                script.push_back(',');
            }
            script += "{\"quest\":" + EscapeJavaScriptString(questTargets[i].name) +
                      ",\"x\":" + FormatWorldCoordinate(questTargets[i].x) +
                      ",\"y\":" + FormatWorldCoordinate(questTargets[i].y) + "}";
        }
        // Each root worldspace, with its terrain picture once drawn (null until then). The picture's
        // edges are world coordinates, so the page places everything with one scale and offset.
        std::size_t picturesReady = 0;
        script += "],\"worlds\":[";
        {
            const std::lock_guard lock{ g_worldMapMutex };
            for (std::size_t i = 0; i < worlds.size(); ++i) {
                if (i) {
                    script.push_back(',');
                }
                const auto& key = worldKeys[worlds[i]];
                script += "{\"id\":" + EscapeJavaScriptString(key) + ",\"name\":" + EscapeJavaScriptString(WorldName(worlds[i])) + ",\"map\":";
                if (const auto it = g_worldMapImages.find(key); it != g_worldMapImages.end()) {
                    const auto& image = it->second;
                    script += "{\"file\":" + EscapeJavaScriptString("maps/" + image.file) +
                              ",\"width\":" + std::to_string(image.width) +
                              ",\"height\":" + std::to_string(image.height) +
                              ",\"left\":" + FormatWorldCoordinate(image.left) +
                              ",\"right\":" + FormatWorldCoordinate(image.right) +
                              ",\"top\":" + FormatWorldCoordinate(image.top) +
                              ",\"bottom\":" + FormatWorldCoordinate(image.bottom) + "}";
                    ++picturesReady;
                } else {
                    script += "null";
                }
                script += '}';
            }
        }
        script += "]});";

        logger::info("DovahHub: map snapshot resolved with {} markers ({} known) in {} worlds ({} pictures ready), player {}, {} quest targets",
                     markers.size(), knownCount, worlds.size(), picturesReady, playerPosition ? "placed" : "not outdoors", questTargets.size());
        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: map snapshot sent");
        } else {
            logger::error("DovahHub: map send failed because Meridian rejected the dispatch");
        }
    }

    // When a terrain picture finishes while the menu is open, resend the map so it appears without
    // reopening. Pictures finishing together share one resend.
    std::atomic<bool> g_mapResendQueued{ false };

    void QueueMapResend()
    {
        if (g_mapResendQueued.exchange(true)) {
            return;
        }
        auto* tasks = SKSE::GetTaskInterface();
        if (!tasks) {
            g_mapResendQueued = false;
            return;
        }
        tasks->AddTask([]() {
            g_mapResendQueued = false;
            if (g_isOpen && g_viewApi && g_viewApi->IsValid(g_view)) {
                RefreshMap(g_view);
            }
        });
    }

    // At kDataLoaded, on the game thread, copy the load order and worldspaces into plain strings,
    // then draw on a low-priority thread that only reads files.
    void StartWorldMapBuild()
    {
        auto* handler = RE::TESDataHandler::GetSingleton();
        const auto dataDirectory = GetDovahHubModuleDirectory().parent_path().parent_path();
        if (!handler || dataDirectory.empty()) {
            logger::warn("DovahHub: map terrain not started (data handler or Data folder unavailable)");
            return;
        }

        WorldMap::Request request;
        request.dataDirectory = dataDirectory;
        request.outputDirectory = GetWritableWebDirectory() / "maps";
        {
            const auto folder = request.outputDirectory.u8string();
            logger::info("DovahHub: map terrain pictures go to {}", std::string(folder.begin(), folder.end()));
        }

        // The engine's file list is in load order but also includes inactive files; keep only the loaded ones.
        std::unordered_set<const RE::TESFile*> loaded;
        for (std::uint32_t i = 0; i < handler->GetLoadedModCount(); ++i) {
            loaded.insert(handler->GetLoadedMods()[i]);
        }
        for (std::uint32_t i = 0; i < handler->GetLoadedLightModCount(); ++i) {
            loaded.insert(handler->GetLoadedLightMods()[i]);
        }
        for (auto* file : handler->files) {
            if (file && loaded.contains(file)) {
                request.loadOrder.emplace_back(file->GetFilename());
            }
        }
        if (request.loadOrder.size() != loaded.size()) {
            logger::warn("DovahHub: map terrain load order has {} of {} loaded plugins", request.loadOrder.size(), loaded.size());
        }

        // Draw each root worldspace that has map markers. If no markers are
        // found this early, draw every root worldspace instead.
        std::vector<RE::TESWorldSpace*> roots;
        const auto addRoot = [&](RE::TESWorldSpace* world) {
            if (world && std::find(roots.begin(), roots.end(), world) == roots.end()) {
                roots.push_back(world);
            }
        };
        const auto markerIds = ScanMapMarkers();
        for (const auto id : markerIds) {
            if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id)) {
                addRoot(RootWorld(ref->GetWorldspace()));
            }
        }
        if (roots.empty()) {
            for (auto* world : handler->GetFormArray<RE::TESWorldSpace>()) {
                if (world && RootWorld(world) == world) {
                    addRoot(world);
                }
            }
        }
        for (auto* world : roots) {
            auto* file = world->GetFile(0);
            if (!file) {
                continue;
            }
            request.worlds.push_back({ FormKey(world), std::string(file->GetFilename()), world->GetLocalFormID() });
        }
        logger::info("DovahHub: map terrain starting for {} worlds ({} markers) over {} plugins",
                     request.worlds.size(), markerIds.size(), request.loadOrder.size());

        std::thread([request = std::move(request)]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            WorldMap::Build(
                request,
                [](const std::string& line) { logger::info("{}", line); },
                [](const WorldMap::Image& image) {
                    {
                        const std::lock_guard lock{ g_worldMapMutex };
                        g_worldMapImages[image.key] = image;
                    }
                    QueueMapResend();
                });
        }).detach();
    }

    struct PersonFaction
    {
        std::string name;
        std::string title;
        bool enemy;
    };

    struct PersonRelated
    {
        std::string name;
        std::string label;
        std::string baseId;
    };

    // OBody NG's read-only Papyrus getter. Needs the DLL loaded and a bound, matching native
    // function; an old or mismatched OBody must not read as "None assigned".
    bool OBodyPresetAvailable()
    {
        if (!g_saveReady.load() || !GetModuleHandleW(L"OBody.dll")) return false;
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
        if (!vm || !vm->GetScriptObjectType("OBodyNative", type) || !type ||
            type->linkedValid != RE::BSScript::ObjectTypeInfo::LinkValidState::kLinkedValid) return false;
        const auto* functions = type->GetGlobalFuncIter();
        for (std::uint32_t i = 0; functions && i < type->GetNumGlobalFuncs(); ++i) {
            const auto& function = functions[i].func;
            if (!function || function->GetName() != "GetPresetAssignedToActor") continue;
            if (!function->GetIsNative() || !function->GetIsStatic() ||
                !function->GetReturnType().IsString() || function->GetParamCount() != 1) return false;
            RE::BSFixedString name;
            RE::BSScript::TypeInfo parameter;
            function->GetParam(0, name, parameter);
            if (!parameter.IsObject() || !parameter.GetTypeInfo() ||
                std::string_view(parameter.GetTypeInfo()->GetName()) != "Actor") return false;
            return static_cast<RE::BSScript::NF_util::NativeFunctionBase*>(function.get())->HasStub();
        }
        return false;
    }

    void SendOBodyPreset(std::uint64_t token, const std::string& id, RE::FormID refId,
                        std::uint64_t generation, const char* status, const std::string& preset = {})
    {
        // Called only from the game-thread task queue. No actor pointer is
        // retained by the asynchronous VM callback or across save boundaries.
        if (token != g_obodyPresetRequest.load() || !PageShowing() || g_closePending ||
            !g_viewApi || !g_viewApi->IsValid(g_view)) return;
        const auto* actor = RE::TESForm::LookupByID<RE::Actor>(refId);
        if (std::string_view(status) == "ready" && (!actor || FormKey(actor) != id)) return;
        const std::string script = std::format(
            "window.dovahhubOBodyPreset && window.dovahhubOBodyPreset({{\"id\":{},\"refId\":{},\"generation\":{},\"status\":{},\"preset\":{}}});",
            EscapeJavaScriptString(id), refId, generation, EscapeJavaScriptString(status), EscapeJavaScriptString(preset));
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    class OBodyPresetReply final : public RE::BSScript::IStackCallbackFunctor
    {
    public:
        OBodyPresetReply(std::uint64_t a_token, std::string a_id, RE::FormID a_refId, std::uint64_t a_generation) :
            token(a_token), id(std::move(a_id)), refId(a_refId), generation(a_generation) {}
        void operator()(RE::BSScript::Variable value) override
        {
            const bool valid = value.IsString();
            const std::string preset = valid ? std::string(value.GetString()) : std::string();
            SKSE::GetTaskInterface()->AddTask([token = token, id = id, refId = refId, generation = generation, valid, preset]() {
                SendOBodyPreset(token, id, refId, generation, valid ? "ready" : "failed", preset);
            });
        }
        void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}
    private:
        std::uint64_t token;
        std::string id;
        RE::FormID refId;
        std::uint64_t generation;
    };

    void OnWebGetOBodyPreset(const char* payload)
    {
        const auto id = ExtractJsonStringField(payload, "id");
        const auto ref = ExtractJsonNumberField(payload, "refId").value_or(0.0);
        const auto generation = ExtractJsonNumberField(payload, "generation").value_or(0.0);
        if (id.empty() || id.size() > 512 || !std::isfinite(ref) || ref < 1 || ref > 4294967295.0 || ref != std::floor(ref) ||
            !std::isfinite(generation) || generation < 1 || generation > 9007199254740991.0 || generation != std::floor(generation)) return;
        const auto token = ++g_obodyPresetRequest;
        SKSE::GetTaskInterface()->AddTask([token, id, refId = static_cast<RE::FormID>(ref), generation = static_cast<std::uint64_t>(generation)]() {
            if (token != g_obodyPresetRequest.load() || !PageShowing() || g_closePending) return;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(refId);
            if (!player || !player->Is3DLoaded()) return;
            if (!actor || FormKey(actor) != id) {
                SendOBodyPreset(token, id, refId, generation, "failed");
                return;
            }
            if (!OBodyPresetAvailable()) {
                SendOBodyPreset(token, id, refId, generation, "unavailable");
                return;
            }
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            std::unique_ptr<RE::BSScript::IFunctionArguments> args{ RE::MakeFunctionArguments(std::move(actor)) };
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> reply{ new OBodyPresetReply(token, id, refId, generation) };
            logger::info("DovahHub: OBody preset read for {:08X}", refId);
            if (!vm->DispatchStaticCall("OBodyNative", "GetPresetAssignedToActor", args.get(), reply)) {
                logger::warn("DovahHub: OBody preset read could not be started");
                SendOBodyPreset(token, id, refId, generation, "failed");
            }
        });
    }

    struct PersonRow
    {
        std::string id;
        std::uint32_t refId;
        std::string baseId;
        std::string name;
        std::string className;
        std::string race;
        bool female;
        std::uint16_t level;
        bool essential;
        bool isProtected;
        std::string voiceType;
        bool dead;
        bool loaded;
        bool following;
        bool hostile;
        bool vendor;
        bool recruitable;
        bool summon = false;  // the base NPC is flagged Summonable
        bool creature = false;  // race has no FaceGen head; preview its base skin model
        std::uint32_t encounters = 0;  // OStim scenes with the player
        bool seen = false;  // listed for having been seen nearby, never talked to
        std::string relationship;
        std::string relationshipAuto;  // the game's rank, when a custom one is set
        bool excluded = false;  // left off People / Relationships
        std::string location;
        std::string locationParent;
        std::string locationCategory;
        std::string hold;
        std::vector<PersonFaction> factions;
        std::vector<PersonRelated> related;
        std::string portrait;
        bool portraitAuto = false;
        std::string note;
    };

    // Walking every form for People is just as slow, so do it once per load and keep the unique
    // actor references' FormIDs (looked up each refresh, never held as pointers). Unique actors
    // scripts create later are added the first time they're loaded near the player.
    std::mutex g_peopleActorMutex;
    std::optional<std::unordered_set<RE::FormID>> g_peopleActorIds;

    void ClearPeopleActorCache()
    {
        const std::lock_guard lock{ g_peopleActorMutex };
        g_peopleActorIds.reset();
    }

    // --- OStim Standalone encounters. One per OStim scene with the player, for each other unique
    // actor in it, counted at scene start. Keyed by plugin|localFormId (the People row id) and
    // kept in the co-save. ---
    constexpr std::size_t kMaxEncounterPeople = 4096;
    std::mutex g_encounterMutex;
    std::unordered_map<std::string, std::uint32_t> g_encounters;
    // A copy of the Count OStim encounters setting the listener reads.
    std::atomic_bool g_ostimEncounters{ true };
    // Set once at kPostPostLoad, when OStim answered.
    std::atomic_bool g_ostimFound{ false };

    // 0 when counting is off or OStim wasn't found, so nothing is shown.
    std::uint32_t EncounterCount(const std::string& id)
    {
        if (!g_ostimFound.load() || !g_ostimEncounters.load()) {
            return 0;
        }
        const std::lock_guard lock{ g_encounterMutex };
        const auto it = g_encounters.find(id);
        return it == g_encounters.end() ? 0 : it->second;
    }

    // --- People seen nearby. A few times a second, every loaded unique NPC close to the player,
    // in front of them and in their line of sight is noted by People row id, so People can list
    // the people you've passed as well as the ones you've talked to. Kept in the co-save. ---
    constexpr std::size_t kMaxSeenPeople = 20000;
    constexpr float kSeenDistance = 1200.0f;  // about 17 m
    constexpr float kSeenCosine = 0.3f;  // within about 70 degrees of where the player faces
    std::mutex g_seenMutex;
    std::unordered_set<std::string> g_seenPeople;
    std::uint32_t g_seenNew = 0;  // noted since the page last got the list

    bool SeenPerson(const std::string& id)
    {
        const std::lock_guard lock{ g_seenMutex };
        return g_seenPeople.contains(id);
    }

    // Game thread.
    void SeenPeopleTick()
    {
        static std::chrono::steady_clock::time_point last{};
        const auto now = std::chrono::steady_clock::now();
        if (now - last < std::chrono::milliseconds(1500)) {
            return;
        }
        last = now;
        auto* ui = RE::UI::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* processLists = RE::ProcessLists::GetSingleton();
        if (!g_saveReady.load() || !ui || ui->GameIsPaused() || !player || !player->Is3DLoaded() || !processLists) {
            return;
        }
        const auto eye = player->GetPosition();
        const float heading = player->GetAngleZ();
        const float forwardX = std::sin(heading), forwardY = std::cos(heading);
        std::vector<std::string> noted;
        processLists->ForAllActors([&](RE::Actor* actor) {
            auto* base = actor ? actor->GetActorBase() : nullptr;
            if (!actor || actor == player || !base || !base->IsUnique() || actor->IsDynamicForm() || !actor->Is3DLoaded()) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            const char* name = PersonName(actor);
            if (!name || !name[0]) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            const auto at = actor->GetPosition();
            const float dx = at.x - eye.x, dy = at.y - eye.y, dz = at.z - eye.z;
            const float flat = std::sqrt(dx * dx + dy * dy);
            if (flat > kSeenDistance || std::abs(dz) > kSeenDistance / 2 || flat < 1.0f ||
                (dx * forwardX + dy * forwardY) / flat < kSeenCosine) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            auto id = FormKey(actor);
            if (SeenPerson(id)) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            bool unused = false;
            if (player->HasLineOfSight(actor, unused)) {
                noted.push_back(std::move(id));
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
        if (noted.empty()) {
            return;
        }
        const std::lock_guard lock{ g_seenMutex };
        for (auto& id : noted) {
            if (g_seenPeople.size() >= kMaxSeenPeople) {
                break;
            }
            if (g_seenPeople.insert(std::move(id)).second) {
                ++g_seenNew;
            }
        }
    }

    // Game thread (queued by the listener below).
    void CountOStimEncounter(const std::vector<RE::FormID>& actorIds)
    {
        if (!g_ostimEncounters.load()) {
            return;
        }
        for (const auto id : actorIds) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            auto* base = actor ? actor->GetActorBase() : nullptr;
            if (!actor || !base || !base->IsUnique()) {
                logger::info("DovahHub: OStim encounter not counted for {:08X} (not a unique actor)", id);
                continue;
            }
            const std::string key = FormKey(actor);
            std::uint32_t total = 0;
            {
                const std::lock_guard lock{ g_encounterMutex };
                auto it = g_encounters.find(key);
                if (it == g_encounters.end()) {
                    if (g_encounters.size() >= kMaxEncounterPeople) {
                        logger::warn("DovahHub: OStim encounter not counted for {} (limit of {} people reached)", key, kMaxEncounterPeople);
                        continue;
                    }
                    it = g_encounters.emplace(key, 0).first;
                }
                total = ++it->second;
            }
            const char* name = PersonName(actor);
            logger::info("DovahHub: OStim encounter counted for {} ({}), now {}", name ? name : "", key, total);
        }
    }

    // OStim calls this on whatever thread started the scene, while it holds
    // its own thread lock: only copy the FormIDs and count on the game thread.
    class OStimStartListener : public OStim::ThreadEventListener
    {
    public:
        void listen(OStim::Thread* thread) override
        {
            if (!thread || !g_ostimEncounters.load() || !thread->isPlayerThread()) {
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::vector<RE::FormID> actorIds;
            const auto count = thread->getActorCount();
            for (std::uint32_t i = 0; i < count; ++i) {
                auto* threadActor = thread->getActor(i);
                auto* actor = threadActor ? static_cast<RE::Actor*>(threadActor->getGameActor()) : nullptr;
                if (actor && actor != player) {
                    actorIds.push_back(actor->GetFormID());
                }
            }
            if (actorIds.empty()) {
                return;
            }
            SKSE::GetTaskInterface()->AddTask([actorIds]() { CountOStimEncounter(actorIds); });
        }
    };

    // At kPostPostLoad, once every plugin has loaded. OStim fills the map in
    // during Dispatch; without OStim it stays null.
    void ConnectOStim()
    {
        const auto* messaging = SKSE::GetMessagingInterface();
        OStim::InterfaceExchangeMessage message{};
        if (messaging) {
            messaging->Dispatch(OStim::InterfaceExchangeMessage::MESSAGE_TYPE, &message, sizeof(message), "OStim");
        }
        if (!message.interfaceMap) {
            logger::info("DovahHub: OStim not found; encounters are not counted");
            return;
        }
        auto* threads = static_cast<OStim::ThreadInterface*>(message.interfaceMap->queryInterface(OStim::ThreadInterface::NAME));
        if (!threads) {
            logger::warn("DovahHub: OStim found but its Threads interface is missing; encounters are not counted");
            return;
        }
        static OStimStartListener listener;
        threads->registerThreadStartListener(&listener);
        g_ostimFound.store(true);
        const auto version = threads->getVersion();
        logger::info("DovahHub: OStim found (version {}.{}.{}), scene-start listener registered",
                     (version >> 24) & 0xFF, (version >> 16) & 0xFF, (version >> 4) & 0xFFF);
    }

    // Is this actor a summon? The base's Summonable flag, the flag on the record it was built from
    // (templated or leveled summons get a new temporary base each time), or the live "summoned
    // creature" state. Plain reads.
    bool IsSummonActor(const RE::Actor* actor, const RE::TESNPC* base)
    {
        if (base->IsSummonable()) {
            return true;
        }
        if (const auto* root = base->GetRootFaceNPC(); root && root->IsSummonable()) {
            return true;
        }
        if (const auto* templ = base->baseTemplateForm ? base->baseTemplateForm->As<RE::TESNPC>() : nullptr; templ && templ->IsSummonable()) {
            return true;
        }
        return actor->IsSummoned();
    }

    void RefreshPeople(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: people refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: people send failed because the Meridian view is invalid");
            return;
        }

        std::vector<PersonRow> rows;
        std::size_t closeCount = 0;
        // Someone let in only by rank can have several unique references; keep the best placed one,
        // and none if another copy was talked to.
        std::unordered_map<RE::FormID, PersonRow> closeOnlyByBase;
        std::unordered_set<RE::FormID> talkedBases;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* playerBase = player ? player->GetActorBase() : nullptr;

        if (!player || !playerBase) {
            logger::warn("DovahHub: people unavailable because the player reference is unavailable");
        } else {
            // Collect under the form-map read lock and evaluate after releasing it, since the condition
            // and location calls may take it again. The full walk runs once per load (g_peopleActorIds);
            // refreshes look the kept IDs up again and add unique actors loaded nearby since.
            std::vector<RE::FormID> candidateIds;
            {
                const std::lock_guard cacheLock{ g_peopleActorMutex };
                if (!g_peopleActorIds) {
                    const auto started = std::chrono::steady_clock::now();
                    std::unordered_set<RE::FormID> found;
                    const auto& [map, lock] = RE::TESForm::GetAllForms();
                    const RE::BSReadLockGuard guard{ lock };
                    if (map) {
                        for (const auto& entry : *map) {
                            auto* form = entry.second;
                            if (form && form->GetFormType() == RE::FormType::ActorCharacter) {
                                auto* actor = form->As<RE::Actor>();
                                auto* base = actor ? actor->GetActorBase() : nullptr;
                                if (actor && actor != player && base && base->IsUnique()) {
                                    found.insert(actor->GetFormID());
                                }
                            }
                        }
                    }
                    logger::info("DovahHub: people scan found {} unique actor references in {} ms (kept until the next load)",
                        found.size(), std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
                    g_peopleActorIds = std::move(found);
                }
                if (auto* processLists = RE::ProcessLists::GetSingleton()) {
                    processLists->ForAllActors([&](RE::Actor* actor) {
                        auto* base = actor ? actor->GetActorBase() : nullptr;
                        if (actor && actor != player && base && base->IsUnique()) {
                            g_peopleActorIds->insert(actor->GetFormID());
                        }
                        return RE::BSContainer::ForEachResult::kContinue;
                    });
                }
                candidateIds.assign(g_peopleActorIds->begin(), g_peopleActorIds->end());
            }
            std::vector<RE::Actor*> actors;
            actors.reserve(candidateIds.size());
            std::size_t retiredLiving = 0;
            for (const auto id : candidateIds) {
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && actor != player) {
                    if (IsRetiredLivingPerson(actor)) {
                        ++retiredLiving;
                        if (HasTalkedToPlayer(actor, player) || EncounterCount(FormKey(actor)) > 0) {
                            const char* retiredName = PersonName(actor);
                            logger::info("DovahHub: people: {} ({:08X}) left out: disabled living reference",
                                         retiredName ? retiredName : "<unnamed>", actor->GetFormID());
                        }
                        continue;
                    }
                    actors.push_back(actor);
                }
            }
            logger::info("DovahHub: people candidates {} unique actor references ({} disabled living references left out)", actors.size(), retiredLiving);

            // A reference the game makes on the fly (a summon, made again each cast) is listed once per
            // person, preferring the living nearby copy. Nothing built from the player's own record.
            {
                std::unordered_map<RE::FormID, RE::Actor*> bestCopy;
                const auto score = [](RE::Actor* a) { return (a->IsDead() ? 0 : 2) + (a->Is3DLoaded() ? 1 : 0); };
                for (auto* actor : actors) {
                    auto* base = actor->GetActorBase();
                    if (!actor->IsDynamicForm() || !base) {
                        continue;
                    }
                    auto& best = bestCopy[base->GetFormID()];
                    if (!best || score(actor) > score(best)) {
                        best = actor;
                    }
                }
                const std::size_t before = actors.size();
                std::size_t copies = 0, playerLike = 0;
                std::erase_if(actors, [&](RE::Actor* actor) {
                    auto* base = actor->GetActorBase();
                    if (base && (base == playerBase || base->GetRootFaceNPC() == playerBase ||
                                 (base->faceNPC && base->faceNPC == playerBase))) {
                        ++playerLike;
                        return true;
                    }
                    if (actor->IsDynamicForm() && base && bestCopy[base->GetFormID()] != actor) {
                        ++copies;
                        return true;
                    }
                    return false;
                });
                if (copies > 0 || playerLike > 0) {
                    logger::info("DovahHub: people: {} extra copies of made-on-the-fly people and {} built from the player left out ({} -> {})",
                                 copies, playerLike, before, actors.size());
                }
            }

            RE::TESFaction* potentialFollowerFaction = nullptr;
            if (auto* defaultObjects = RE::BGSDefaultObjectManager::GetSingleton()) {
                potentialFollowerFaction =
                    defaultObjects->GetObject<RE::TESFaction>(RE::DEFAULT_OBJECT::kPotentialFollowerFaction);
            }

            for (auto* actor : actors) {
                auto* base = actor->GetActorBase();
                if (!base || !base->IsUnique()) {
                    continue;
                }
                const char* name = PersonName(actor);
                if (!name || name[0] == '\0') {
                    continue;
                }
                // The game's relationship rank with the player, shown on People and Relationships (it no
                // longer decides who is listed; see below).
                auto* relationship = RE::BGSRelationship::GetRelationship(base, playerBase);
                if (!relationship) {
                    relationship = RE::BGSRelationship::GetRelationship(playerBase, base);
                }
                // Summoned characters are never let in by rank alone, nor are references created on the fly:
                // every summon cast makes one and the dead copies piled up as Deceased. Spouses, followers and
                // friends are plugin references; anyone talked to still gets in.
                const bool summon = IsSummonActor(actor, base);
                const bool talked = HasTalkedToPlayer(actor, player);
                // Anyone with an OStim encounter is let in too, for Relationships, whatever their rank.
                std::string personId = FormKey(actor);
                const std::uint32_t encounters = EncounterCount(personId);
                // Rank alone doesn't let anyone in: mods give many NPCs Lover or Friend ranks by default, and
                // a plugin's rank looks the same as one earned in play. It stays as a label; being listed
                // needs evidence: you've talked, they follow you, or an OStim encounter.
                const bool following = !summon && !actor->IsDynamicForm() && actor->IsPlayerTeammate();
                // Seen nearby counts too (see SeenPeopleTick), shown as such until you talk to them.
                const bool seen = !summon && !actor->IsDynamicForm() && SeenPerson(personId);
                if (!talked && !following && encounters == 0 && !seen) {
                    continue;
                }

                PersonRow row{};
                row.name = name;
                row.id = std::move(personId);
                row.encounters = encounters;
                row.seen = seen && !talked && !following;
                row.refId = actor->GetFormID();
                row.baseId = HexFormId(base->GetFormID());
                row.female = base->IsFemale();
                if (base->npcClass) {
                    if (const char* className = base->npcClass->GetName(); className && className[0] != '\0') {
                        row.className = className;
                    }
                }
                if (auto* race = actor->GetRace()) {
                    if (const char* raceName = race->GetName(); raceName && raceName[0] != '\0') {
                        row.race = raceName;
                    }
                    row.creature = !race->data.flags.any(RE::RACE_DATA::Flag::kFaceGenHead);
                }
                row.level = actor->GetLevel();
                row.essential = actor->IsEssential();
                row.isProtected = actor->IsProtected();
                if (base->voiceType) {
                    if (const char* voice = base->voiceType->GetFormEditorID(); voice && voice[0] != '\0') {
                        row.voiceType = voice;
                    }
                }
                row.dead = actor->IsDead();
                row.loaded = actor->Is3DLoaded();
                row.following = actor->IsPlayerTeammate();
                row.hostile = actor->IsAngryWithPlayer() || (row.loaded && !row.dead && actor->IsHostileToActor(player));
                row.recruitable = potentialFollowerFaction && actor->IsInFaction(potentialFollowerFaction);
                row.summon = summon;

                row.relationship = relationship ? RelationshipName(relationship->level.get()) : "";

                if (auto* location = actor->GetCurrentLocation()) {
                    if (const char* locationName = location->GetName(); locationName && locationName[0] != '\0') {
                        row.location = locationName;
                    }
                    if (location->parentLoc) {
                        if (const char* parentName = location->parentLoc->GetName(); parentName && parentName[0] != '\0') {
                            row.locationParent = parentName;
                        }
                    }
                    row.locationCategory = LocationCategory(location);
                    row.hold = HoldOf(location);
                }

                // Base factions first, then ExtraFactionChanges, which can re-rank or remove (rank < 0) a base
                // faction, so the last rank seen wins.
                std::vector<std::pair<RE::TESFaction*, std::int32_t>> factions;
                std::unordered_map<RE::TESFaction*, std::size_t> factionIndex;
                actor->VisitFactions([&](RE::TESFaction* faction, std::int8_t rank) {
                    if (!faction) {
                        return false;
                    }
                    if (const auto it = factionIndex.find(faction); it != factionIndex.end()) {
                        factions[it->second].second = rank;
                    } else {
                        factionIndex[faction] = factions.size();
                        factions.emplace_back(faction, rank);
                    }
                    return false;
                });
                for (const auto& [faction, rank] : factions) {
                    if (rank < 0) {
                        continue;
                    }
                    if (faction->IsVendor()) {
                        row.vendor = true;
                    }
                    const char* factionName = faction->GetName();
                    if (!factionName || factionName[0] == '\0') {
                        continue;
                    }
                    row.factions.push_back({ factionName, FactionRankTitle(faction, rank, row.female), faction->IsPlayerEnemy() });
                }

                if (base->relationships) {
                    for (auto* related : *base->relationships) {
                        if (!related) {
                            continue;
                        }
                        RE::TESNPC* other = related->npc1 == base ? related->npc2 : related->npc1;
                        if (!other || other == playerBase) {
                            continue;
                        }
                        const char* otherName = other->GetName();
                        if (!otherName || otherName[0] == '\0') {
                            continue;
                        }
                        // Which side is the association's "parent" is not
                        // documented in the headers -- verify in-game.
                        std::string label;
                        if (related->assocType) {
                            const auto role = other == related->npc1 ? RE::BGSAssociationType::Members::kParent : RE::BGSAssociationType::Members::kChild;
                            const auto sex = other->IsFemale() ? RE::BGSAssociationType::Sexes::kFemale : RE::BGSAssociationType::Sexes::kMale;
                            const auto& text = related->assocType->associationLabels[role][sex];
                            if (!text.empty()) {
                                label = text.c_str();
                            }
                        }
                        if (label.empty()) {
                            label = RelationshipName(related->level.get());
                        }
                        row.related.push_back({ otherName, label, HexFormId(other->GetFormID()) });
                    }
                }

                if (const auto it = g_portraitMap.find(row.id); it != g_portraitMap.end()) {
                    row.portrait = "portraits/" + it->second;
                } else if (auto saved = AutoPortraitFor(actor); !saved.empty()) {
                    row.portrait = std::move(saved);
                    row.portraitAuto = true;
                }
                if (const auto it = g_noteMap.find(row.id); it != g_noteMap.end()) {
                    row.note = it->second;
                }
                if (const auto it = g_personPrefs.find(row.id); it != g_personPrefs.end()) {
                    if (!it->second.rank.empty()) {
                        row.relationshipAuto = row.relationship.empty() ? "Acquaintance" : row.relationship;
                        row.relationship = it->second.rank;
                    }
                    row.excluded = it->second.excluded;
                }

                if (talked) {
                    talkedBases.insert(base->GetFormID());
                    rows.push_back(std::move(row));
                } else {
                    // Prefer the copy with encounters, then one loaded near the player, then a living one.
                    const auto score = [](const PersonRow& r) { return (r.encounters > 0 ? 4 : 0) + (r.loaded ? 2 : 0) + (r.dead ? 0 : 1); };
                    auto [it, added] = closeOnlyByBase.try_emplace(base->GetFormID(), row);
                    if (!added && score(row) > score(it->second)) {
                        it->second = std::move(row);
                    }
                }
            }
        }
        for (auto& [baseId, row] : closeOnlyByBase) {
            if (!talkedBases.contains(baseId)) {
                rows.push_back(std::move(row));
            }
        }
        closeCount = static_cast<std::size_t>(std::ranges::count_if(rows, [](const PersonRow& r) {
            return r.relationship == "Lover" || r.relationship == "Ally" || r.relationship == "Confidant" || r.relationship == "Friend";
        }));

        std::sort(rows.begin(), rows.end(), [](const PersonRow& a, const PersonRow& b) {
            return std::lexicographical_compare(a.name.begin(), a.name.end(), b.name.begin(), b.name.end(),
                [](unsigned char lhs, unsigned char rhs) { return std::tolower(lhs) < std::tolower(rhs); });
        });

        const bool obodyAvailable = OBodyPresetAvailable();
        logger::info("DovahHub: OBody preset getter {}", obodyAvailable ? "available" : "unavailable");
        ListPortraitKnown();
        std::string script = std::string("window.dovahhubSetPeople({\"obodyAvailable\":") +
            (obodyAvailable ? "true" : "false") + ",\"portraitKnownStarted\":" + (g_portraitKnownStarted ? "true" : "false") +
            (g_autoPortraitsOn.load() ? "" : ",\"autoPortraits\":false") + ",\"people\":[";
        const auto field = [&script](const char* key, const std::string& value) {
            script += ",\"";
            script += key;
            script += "\":";
            script += EscapeJavaScriptString(value);
        };
        const auto flag = [&script](const char* key, bool value) {
            script += ",\"";
            script += key;
            script += "\":";
            script += value ? "true" : "false";
        };
        bool firstPerson = true;
        for (const auto& row : rows) {
            if (!firstPerson) {
                script.push_back(',');
            }
            firstPerson = false;
            script += "{\"id\":";
            script += EscapeJavaScriptString(row.id);
            script += ",\"refId\":";
            script += std::to_string(row.refId);
            field("baseId", row.baseId);
            field("name", row.name);
            field("className", row.className);
            field("race", row.race);
            flag("female", row.female);
            script += ",\"level\":";
            script += std::to_string(row.level);
            flag("essential", row.essential);
            flag("protected", row.isProtected);
            field("voiceType", row.voiceType);
            flag("dead", row.dead);
            flag("loaded", row.loaded);
            flag("following", row.following);
            flag("hostile", row.hostile);
            flag("vendor", row.vendor);
            flag("recruitable", row.recruitable);
            flag("summon", row.summon);
            flag("creature", row.creature);
            flag("seen", row.seen);
            // null hides the count: counting is off or OStim wasn't found.
            script += ",\"encounters\":";
            script += g_ostimFound.load() && g_ostimEncounters.load() ? std::to_string(row.encounters) : "null";
            field("relationship", row.relationship);
            field("location", row.location);
            field("locationParent", row.locationParent);
            field("locationCategory", row.locationCategory);
            field("hold", row.hold);
            script += ",\"factions\":[";
            for (std::size_t i = 0; i < row.factions.size(); ++i) {
                if (i) {
                    script.push_back(',');
                }
                script += "{\"name\":";
                script += EscapeJavaScriptString(row.factions[i].name);
                script += ",\"title\":";
                script += EscapeJavaScriptString(row.factions[i].title);
                script += ",\"enemy\":";
                script += row.factions[i].enemy ? "true" : "false";
                script += '}';
            }
            script += "],\"related\":[";
            for (std::size_t i = 0; i < row.related.size(); ++i) {
                if (i) {
                    script.push_back(',');
                }
                script += "{\"name\":";
                script += EscapeJavaScriptString(row.related[i].name);
                script += ",\"label\":";
                script += EscapeJavaScriptString(row.related[i].label);
                script += ",\"baseId\":";
                script += EscapeJavaScriptString(row.related[i].baseId);
                script += '}';
            }
            script += ']';
            script += ",\"portrait\":";
            script += row.portrait.empty() ? "null" : EscapeJavaScriptString(row.portrait);
            script += row.portraitAuto ? ",\"portraitAuto\":true" : "";
            script += PortraitNew(row.refId) ? ",\"portraitNew\":true" : "";
            field("note", row.note);
            if (!row.relationshipAuto.empty()) {
                field("relationshipAuto", row.relationshipAuto);
            }
            script += row.excluded ? ",\"excluded\":true" : "";
            script += '}';
        }
        script += "],\"customRanks\":[";
        for (std::size_t i = 0; i < g_customRanks.size(); ++i) {
            if (i) {
                script.push_back(',');
            }
            script += EscapeJavaScriptString(g_customRanks[i]);
        }
        script += "],\"rankOrder\":[";
        for (std::size_t i = 0; i < g_rankOrder.size(); ++i) {
            if (i) {
                script.push_back(',');
            }
            script += EscapeJavaScriptString(g_rankOrder[i]);
        }
        script += "]});";

        const auto encounterCount = std::ranges::count_if(rows, [](const PersonRow& r) { return r.encounters > 0; });
        logger::info("DovahHub: people snapshot resolved with count {} ({} Friend or closer, {} with OStim encounters)",
                     rows.size(), closeCount, encounterCount);
        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: people snapshot sent");
        } else {
            logger::error("DovahHub: people send failed because Meridian rejected the dispatch");
        }
    }

    enum class PortraitHeadwear { Other, Hood, Helmet };

    // Both attachment paths must use the same policy: a helmet is not a
    // wig just because its addon claims Hair/Circlet/Ears instead of Head.
    PortraitHeadwear ClassifyPortraitHeadwear(RE::TESObjectARMO* a_armor, std::string_view a_model)
    {
        const auto lower = [](std::string_view text) {
            std::string result(text);
            std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return result;
        };
        const std::string name = lower(a_armor && a_armor->GetName() ? a_armor->GetName() : "");
        const std::string model = lower(a_model);
        if (name.find("hood") != std::string::npos || name.find("cowl") != std::string::npos ||
            model.find("hood") != std::string::npos || model.find("cowl") != std::string::npos) return PortraitHeadwear::Hood;
        if ((a_armor && a_armor->HasKeywordByEditorID("ArmorHelmet")) ||
            name.find("helm") != std::string::npos || model.find("helm") != std::string::npos) return PortraitHeadwear::Helmet;
        return PortraitHeadwear::Other;
    }

    // Hair a FaceGen head file can't hold. A wig, long hair, circlet or ears worn as an item or
    // built into a custom skin lives in an armor addon on biped slot 31, 41, 42 or 43 but not 30
    // (helmets and hoods stay out). For someone away the head comes from the file, so these models
    // are added: the skin's addons, then what they wear, else their default outfit.
    std::vector<std::string> HairModelsFor(RE::Actor* a_actor)
    {
        std::vector<std::string> models;
        auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
        auto* race = a_actor ? a_actor->GetRace() : nullptr;
        if (!npc || !race) {
            return models;
        }
        const bool female = npc->GetSex() == RE::SEXES::kFemale;
        using Slot = RE::BIPED_MODEL::BipedObjectSlot;
        const auto consider = [&](RE::TESObjectARMO* a_armor) {
            if (!a_armor) {
                return;
            }
            for (auto* addon : a_armor->armorAddons) {
                if (!addon || !addon->IsValidRace(race)) {
                    continue;
                }
                const auto& slots = addon->bipedModelData.bipedObjectSlots;
                if (slots.any(Slot::kHead) || slots.none(Slot::kHair, Slot::kLongHair, Slot::kCirclet, Slot::kEars)) {
                    continue;
                }
                // A piece that is also a body, hands or feet (some bodies claim a hair slot) isn't hair.
                if (slots.any(Slot::kBody, Slot::kHands, Slot::kForearms, Slot::kFeet, Slot::kCalves)) {
                    continue;
                }
                const char* model = addon->bipedModels[female ? RE::SEXES::kFemale : RE::SEXES::kMale].GetModel();
                if (!model || !*model) {
                    model = addon->bipedModels[female ? RE::SEXES::kMale : RE::SEXES::kFemale].GetModel();
                }
                if (!model || !*model) {
                    continue;
                }
                std::string path = model;
                if (ClassifyPortraitHeadwear(a_armor, path) != PortraitHeadwear::Other) {
                    continue;  // hoods use HeadgearModelsFor; helmets never enter headshots
                }
                std::string lower = path;
                std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (lower.rfind("meshes\\", 0) != 0 && lower.rfind("meshes/", 0) != 0) {
                    path = "meshes\\" + path;
                }
                // Physics collision bodies worn as "hair" have nothing to draw.
                if (lower.find("collision") != std::string::npos) {
                    continue;
                }
                if (std::find(models.begin(), models.end(), path) == models.end() && GameFileExists(path)) {
                    models.push_back(std::move(path));
                }
            }
        };
        consider(npc->skin ? npc->skin : race->skin);
        const auto before = models.size();
        for (const auto& [object, entry] : a_actor->GetInventory()) {
            if (object && entry.first > 0 && entry.second && entry.second->IsWorn()) {
                consider(object->As<RE::TESObjectARMO>());
            }
        }
        if (models.size() == before && npc->defaultOutfit) {
            for (auto* item : npc->defaultOutfit->outfitItems) {
                consider(item ? item->As<RE::TESObjectARMO>() : nullptr);
            }
        }
        return models;
    }

    // Whether a worn piece is on the actor as the game shows them. A script can keep a piece
    // equipped but undrawn; unloaded actors can't be checked and count as showing it.
    bool DrawnOnActor(RE::Actor* a_actor, const RE::TESObjectARMO* a_armor)
    {
        const auto& biped = a_actor && a_actor->Is3DLoaded() ? a_actor->GetBiped(false) : RE::BSTSmartPointer<RE::BipedAnim>{};
        if (!biped) {
            return true;
        }
        for (const auto& part : biped->objects) {
            if (part.item == a_armor && part.partClone && !part.partClone->GetAppCulled()) {
                return true;
            }
        }
        return false;
    }

    // Portrait policy: hoods yes, helmets no. Only actual head/hair-slot
    // hood/cowl addons cover the natural hairstyle; shoulder cowls do not.
    // The live Full body preview still shows the actor's real equipment.
    std::vector<std::string> HeadgearModelsFor(RE::Actor* a_actor)
    {
        std::vector<std::string> models;
        auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
        auto* race = a_actor ? a_actor->GetRace() : nullptr;
        if (!npc || !race) {
            return models;
        }
        const bool female = npc->GetSex() == RE::SEXES::kFemale;
        // Serana's hood is scripted off indoors while it stays equipped.
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* serana = data ? data->LookupForm<RE::TESNPC>(0x2B6C, "Dawnguard.esm") : nullptr;
        auto* cell = a_actor->GetParentCell();
        const bool seranaIndoors = serana && npc == serana && cell && cell->IsInteriorCell();
        using Slot = RE::BIPED_MODEL::BipedObjectSlot;
        const auto lower = [](std::string_view a_text) {
            std::string result(a_text);
            std::transform(result.begin(), result.end(), result.begin(), [](unsigned char a_character) {
                return static_cast<char>(std::tolower(a_character));
            });
            return result;
        };
        const auto consider = [&](RE::TESObjectARMO* a_armor) {
            if (!a_armor) {
                return;
            }
            for (auto* addon : a_armor->armorAddons) {
                if (!addon || !addon->IsValidRace(race)) {
                    continue;
                }
                const char* model = addon->bipedModels[female ? RE::SEXES::kFemale : RE::SEXES::kMale].GetModel();
                if (!model || !*model) {
                    model = addon->bipedModels[female ? RE::SEXES::kMale : RE::SEXES::kFemale].GetModel();
                }
                if (!model || !*model) {
                    continue;
                }
                std::string path = model;
                const std::string modelName = lower(path);
                const auto& slots = addon->bipedModelData.bipedObjectSlots;
                // Most hoods use the Head slot. Some custom outfits reserve only a hair slot to hide the
                // hairstyle; their names still say hood or cowl, which is the only safe extra case.
                const auto headwear = ClassifyPortraitHeadwear(a_armor, path);
                const bool hoodLike = headwear == PortraitHeadwear::Hood;
                // An outfit name can contain "hood" while this addon is its
                // body/cape. Slot 46 shoulder cowls do not cover the hair.
                const bool helmetLike = headwear == PortraitHeadwear::Helmet;
                if (slots.any(Slot::kBody, Slot::kHands, Slot::kForearms, Slot::kFeet, Slot::kCalves) || helmetLike ||
                    (!slots.any(Slot::kHead) && !(slots.any(Slot::kHair, Slot::kLongHair) && hoodLike))) {
                    continue;
                }
                if (seranaIndoors && modelName.find("dlc01\\clothes\\vampire\\hood") != std::string::npos) {
                    logger::info("DovahHub: {:08X}: hood {} left off indoors", a_actor->GetFormID(), path);
                    continue;
                }
                if (modelName.rfind("meshes\\", 0) != 0 && modelName.rfind("meshes/", 0) != 0) {
                    path = "meshes\\" + path;
                }
                if (std::find(models.begin(), models.end(), path) == models.end() && GameFileExists(path)) {
                    models.push_back(std::move(path));
                }
            }
        };
        bool hasWornArmor = false;
        for (const auto& [object, entry] : a_actor->GetInventory()) {
            if (object && entry.first > 0 && entry.second && entry.second->IsWorn()) {
                if (auto* armor = object->As<RE::TESObjectARMO>()) {
                    hasWornArmor = true;
                    if (!DrawnOnActor(a_actor, armor)) {
                        logger::info("DovahHub: {:08X}: {} is worn but not drawn, so not on the portrait", a_actor->GetFormID(),
                                     armor->GetName() ? armor->GetName() : "");
                        continue;
                    }
                    consider(armor);
                }
            }
        }
        if (!hasWornArmor && !a_actor->Is3DLoaded() && npc->defaultOutfit) {
            for (auto* item : npc->defaultOutfit->outfitItems) {
                consider(item ? item->As<RE::TESObjectARMO>() : nullptr);
            }
        }
        return models;
    }

    // --- Every 3D view drawn by the game. PrismaUI draws its page over the finished frame, so
    // whatever the game draws shows through the page's see-through box. Items come from the game's
    // item renderer; people go into the same scene: a head from its FaceGen file, a body as a copy
    // of the live actor. Rules: the game reads pose fields only when a model attaches, so fit and
    // zoom go on the model's own transform; a body copy is never freed; a FaceGeom head has a neck
    // bone to move into its rest pose. ---

    // Items: measured once after loading, then held at the box's centre at
    // the right size, turning about their middle.
    struct ItemFit
    {
        RE::NiPointer<RE::NiAVObject> model;  // held, so it's never touched after the game drops it
        float baseScale = 1.0f;
        float fit = 1.0f;
        RE::NiPoint3 centreOffset{};
        bool pending = false;
        bool valid = false;
        int frames = 0;
    };
    ItemFit g_itemFit;  // game thread

    void ResetItemFit()
    {
        g_itemFit = ItemFit{};
        g_itemFit.pending = true;
    }

    float TargetRadiusUnits(bool a_fullBody)
    {
        if (!g_item3DTarget.valid || !(g_item3DTarget.pxPerUnit > 0.0f)) {
            return 0.0f;
        }
        // A standing body is about three times as tall as it is wide, so it
        // fills the box's height when the box is narrow enough.
        const double diameter = a_fullBody ? 0.95 * (std::min)(g_item3DBox.h, g_item3DBox.w * 2.4)
                                           : 0.9 * (std::min)(g_item3DBox.w, g_item3DBox.h);
        return static_cast<float>(diameter / 2.0 / g_item3DTarget.pxPerUnit);
    }

    void MeasureItemFit(RE::Inventory3DManager& a_manager)
    {
        if (!g_itemFit.pending || PersonShown()) {
            return;
        }
        auto& runtime = a_manager.GetRuntimeData();
        if (runtime.loadTask) {
            g_itemFit.frames = 0;  // still loading in the background
            return;
        }
        if (++g_itemFit.frames < 3) {
            return;
        }
        if (!(TargetRadiusUnits(false) > 0.0f)) {
            return;  // no box from the page yet; measured once it comes
        }
        g_itemFit.pending = false;
        if (runtime.loadedModels.empty() || !runtime.loadedModels.back().spModel) {
            return;
        }
        auto* model = runtime.loadedModels.back().spModel.get();
        const float radius = model->worldBound.radius;
        const float wanted = TargetRadiusUnits(false);
        if (!(radius > 0.01f) || !std::isfinite(radius) || !(wanted > 0.0f) || !(model->local.scale > 0.0001f)) {
            return;
        }
        g_itemFit.model = RE::NiPointer<RE::NiAVObject>(model);
        g_itemFit.baseScale = model->local.scale;
        g_itemFit.fit = std::clamp(wanted / radius, 0.1f, 10.0f);
        g_itemFit.centreOffset = model->local.rotate.Transpose() * (model->worldBound.center - model->local.translate) *
                                 (1.0f / model->local.scale);
        g_itemFit.valid = true;
        logger::info("DovahHub: item 3D fit: bound radius {:.2f}, wanted {:.2f} -> {:.2f}x, centre ({:.1f}, {:.1f}, {:.1f})", radius, wanted,
                     g_itemFit.fit, g_item3DTarget.centre.x, g_item3DTarget.centre.y, g_item3DTarget.centre.z);
    }

    void ApplyItemFit(RE::Inventory3DManager& a_manager)
    {
        if (!g_itemFit.valid || PersonShown() || !g_item3DTarget.valid) {
            return;
        }
        auto& models = a_manager.GetRuntimeData().loadedModels;
        if (models.empty() || models.back().spModel.get() != g_itemFit.model.get()) {
            g_itemFit.valid = false;
            g_itemFit.model.reset();
            return;
        }
        auto& model = *g_itemFit.model;
        const float scale = g_itemFit.baseScale * g_itemFit.fit;
        model.local.scale = scale;
        model.local.translate = g_item3DTarget.centre - model.local.rotate * (g_itemFit.centreOffset * scale);
    }

    // People: a head (FaceGen file + worn wigs) or a body (live copy).
    enum class PersonStatus : int { Empty, Loading, Ready, Failed };
    std::atomic<int> g_personStatus{ static_cast<int>(PersonStatus::Empty) };
    struct PersonState
    {
        RE::NiPointer<RE::NiNode> node;
        std::vector<RE::NiPointer<RE::NiNode>> wigs;
        bool headgear = false;  // wigs are hoods: the head's own hair goes once one is on the head
        // The game's carrier model (Inventory3DManager's loaded coin) and its parent, held so neither is
        // used after the game unloads them; checked against the manager every frame before use.
        RE::NiPointer<RE::NiNode> parent;
        RE::NiPointer<RE::NiAVObject> carrier;
        RE::NiMatrix3 baseRotate{};
        RE::NiPoint3 centreOffset{};
        float fit = 1.0f;
        bool wanted = false;
        bool body = false;
        bool creature = false;  // a whole base skin from files, not a live body copy
        bool liveHead = false;  // retained skeleton, only its real face geometry visible
        bool attached = false;
        bool measured = false;
        int frames = 0;
        int placedFrames = 0;
        std::uint32_t formId = 0;
        std::vector<RE::BSFadeNode*> fades;  // a body's fade nodes (owned by node)
        bool fadesFound = false;
    };
    PersonState g_person;  // game thread
    Item3DBox g_personBox;  // game thread
    std::atomic<float> g_personYaw{ 90.0f };
    std::atomic<float> g_personPitch{ 0.0f };
    std::atomic<float> g_personZoom{ 1.0f };
    constexpr std::uint32_t kPersonCarrierForm = 0x0000000F;  // Gold001, hidden: it opens the scene

    // Body copies are never freed (freeing one crashed in the game's allocator). A copy is
    // reused for the same look (PreviewAppearance.h) only when it shares nothing with the live
    // actor it was made from; one that does is made again and the old one is kept aside.
    struct BodyCopy
    {
        RE::NiPointer<RE::NiNode> node;
        bool reusable = false;
    };
    std::map<DovahHub::PreviewAppearance, BodyCopy>* g_bodyCopies =
        new std::map<DovahHub::PreviewAppearance, BodyCopy>();
    std::vector<RE::NiPointer<RE::NiNode>>* g_setAsideCopies = new std::vector<RE::NiPointer<RE::NiNode>>();
    DovahHub::PreviewCopyBudget g_previewCopies;  // game thread
    // Keep file-built skeleton copies for the session too.
    std::map<std::uint32_t, RE::NiPointer<RE::NiNode>>* g_creatureCopies =
        new std::map<std::uint32_t, RE::NiPointer<RE::NiNode>>();
    struct LiveHeadCopy
    {
        RE::NiPointer<RE::NiNode> node;
        bool usable = false;
    };
    // Like body copies, retained for the session, including rejected copies.
    std::map<DovahHub::PreviewAppearance, LiveHeadCopy>* g_liveHeadCopies =
        new std::map<DovahHub::PreviewAppearance, LiveHeadCopy>();

    bool PersonShown()
    {
        return g_person.wanted;
    }

    // The carrier the person hangs from is still the model the game shows.
    bool PersonCarrierCurrent()
    {
        auto* manager = RE::Inventory3DManager::GetSingleton();
        if (!manager || !g_person.carrier) {
            return false;
        }
        const auto& models = manager->GetRuntimeData().loadedModels;
        return !models.empty() && models.back().spModel.get() == g_person.carrier.get();
    }

    void RemovePerson(bool a_reloadItem)
    {
        if (g_person.attached && g_person.parent && g_person.node) {
            g_person.parent->DetachChild(g_person.node.get());
        }
        const bool wasShown = g_person.wanted;
        // Shown again only if the game still shows it; a carrier it swapped out is just let go.
        if (g_person.carrier && PersonCarrierCurrent()) {
            g_person.carrier->SetAppCulled(false);
        }
        g_person = PersonState{};
        g_personStatus.store(static_cast<int>(PersonStatus::Empty));
        if (!wasShown) {
            return;
        }
        // The coin goes; the page's item comes back if it asked for one.
        if (auto* manager = RE::Inventory3DManager::GetSingleton(); manager && g_item3DLoadedForm == kPersonCarrierForm) {
            manager->UnloadInventoryItem();
            g_item3DLoadedForm = 0;
        }
        if (a_reloadItem && g_lastItemRequest != 0) {
            LoadNativeItem3D(g_lastItemRequest);
        }
    }

    bool EnsurePersonCarrier(RE::Inventory3DManager& a_manager)
    {
        if (g_item3DLoadedForm == kPersonCarrierForm && !a_manager.GetRuntimeData().loadedModels.empty()) {
            return true;
        }
        auto* coin = RE::TESForm::LookupByID<RE::TESBoundObject>(kPersonCarrierForm);
        if (!coin) {
            return false;
        }
        a_manager.UnloadInventoryItem();
        a_manager.LoadInventoryItem(coin, nullptr);
        g_item3DLoadedForm = kPersonCarrierForm;
        g_itemFit = ItemFit{};
        PlaceNativeItem3D();
        return true;
    }

    // A FaceGeom head is in its rest pose, where each bone's world times its skin-to-bone transform
    // matches. In some heads a neck or spine bone disagrees and drags neck vertices up through the
    // skull, so those bones are moved to agree with the head bone.
    bool TransformsDiffer(const RE::NiTransform& a_a, const RE::NiTransform& a_b)
    {
        const auto d = a_a.translate - a_b.translate;
        if (d.x * d.x + d.y * d.y + d.z * d.z > 0.25f || std::abs(a_a.scale - a_b.scale) > 0.01f) {
            return true;
        }
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                if (std::abs(a_a.rotate.entry[r][c] - a_b.rotate.entry[r][c]) > 0.01f) {
                    return true;
                }
            }
        }
        return false;
    }

    int FixRestPose(RE::NiNode* a_root)
    {
        int moved = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
            if (a_geometry->GetAppCulled()) return RE::BSVisit::BSVisitControl::kContinue;
            auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
            auto* data = skin ? skin->skinData.get() : nullptr;
            if (!skin || !data || !skin->bones || !data->boneData) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const std::uint32_t count = data->GetBoneCount();
            if (count < 2) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            std::uint32_t reference = 0;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto* bone = skin->bones[i];
                const char* name = bone ? bone->name.c_str() : nullptr;
                if (name && std::strstr(name, "[Head]")) {
                    reference = i;
                    break;
                }
            }
            auto* referenceBone = skin->bones[reference];
            if (!referenceBone) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const RE::NiTransform rest = referenceBone->world * data->boneData[reference].skinToBone;
            for (std::uint32_t i = 0; i < count; ++i) {
                auto* bone = skin->bones[i];
                if (i == reference || !bone || bone == a_root || !bone->parent ||
                    !TransformsDiffer(bone->world * data->boneData[i].skinToBone, rest)) {
                    continue;
                }
                const RE::NiTransform wanted = rest * data->boneData[i].skinToBone.Invert();
                bone->local = bone->parent->world.Invert() * wanted;
                bone->world = wanted;
                ++moved;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return moved;
    }

    bool HeadAttachmentBoneHasWeight(RE::NiSkinInstance* a_skin, std::uint32_t a_index)
    {
        auto* data = a_skin->skinData.get();
        if (data->boneData) {
            const auto& bone = data->boneData[a_index];
            for (std::uint16_t v = 0; bone.boneVertData && v < bone.verts; ++v) {
                if (std::isfinite(bone.boneVertData[v].weight) && bone.boneVertData[v].weight > 0.0f) return true;
            }
        }
        // Some files keep weights only in their hardware partitions. A
        // palette entry alone is not evidence that a bone moves vertices.
        auto* partition = a_skin->skinPartition ? a_skin->skinPartition.get() : data->skinPartition.get();
        if (partition) for (std::size_t i = 0; i < partition->partitions.size(); ++i) {
            const auto& part = partition->partitions[i];
            if (!part.bones || !part.weights || !part.bonePalette) continue;
            for (std::size_t v = 0; v < static_cast<std::size_t>(part.vertices) * part.bonesPerVertex; ++v) {
                const auto local = part.bonePalette[v];
                if (local < part.numBones && part.bones[local] == a_index &&
                    std::isfinite(part.weights[v]) && part.weights[v] > 0.0f) return true;
            }
        }
        return false;
    }

    // Cull body/collision shapes inside a compound wig, not the entire wig.
    // Cloth hoods may genuinely reach the pelvis, but still cover the head.
    int CullHeadAttachmentBodies(RE::NiAVObject* a_root)
    {
        int culled = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
            auto* shader = a_geometry->lightingShaderProp_cast();
            if (!shader || !shader->material || shader->material->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
            auto* data = skin ? skin->skinData.get() : nullptr;
            if (!skin || !data || !skin->bones) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            bool lower = false, head = false;
            for (std::uint32_t i = 0; i < data->GetBoneCount(); ++i) {
                const char* name = skin->bones[i] ? skin->bones[i]->name.c_str() : nullptr;
                if (!name) continue;
                const bool lowerName = std::strstr(name, "Pelvis") || std::strstr(name, "Thigh") || std::strstr(name, "Calf");
                const bool headName = std::strstr(name, "Head") != nullptr;
                if ((lowerName || headName) && HeadAttachmentBoneHasWeight(skin, i)) {
                    lower = lower || lowerName; head = head || headName;
                }
            }
            if (lower && (!head || shader->material->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint)) {
                a_geometry->SetAppCulled(true); ++culled;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return culled;
    }

    bool HasHeadAttachmentGeometry(RE::NiAVObject* a_root)
    {
        bool found = false;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* geometry) {
            auto* shader = geometry->lightingShaderProp_cast();
            const auto* material = shader && shader->material ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            if (!geometry->GetAppCulled() && material && material->materialAlpha > 0.0f && shader->alpha > 0.0f) {
                found = true; return RE::BSVisit::BSVisitControl::kStop;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return found;
    }

    RE::NiAVObject* FindHeadBone(RE::NiAVObject* a_root)
    {
        RE::NiAVObject* found = nullptr;
        RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_object) {
            const char* name = a_object->name.c_str();
            if (name && std::strcmp(name, "NPC Head [Head]") == 0) {
                found = a_object;
                return RE::BSVisit::BSVisitControl::kStop;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return found;
    }

    // Full bodies must use their race's head node, not the humanoid-only
    // FaceGen name (a riekling's is "NPC Head", without " [Head]").
    std::optional<RE::NiPoint3> FindBodyHeadPosition(RE::NiAVObject* a_root, std::uint32_t a_formId)
    {
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_formId);
        auto* race = actor ? actor->GetRace() : nullptr;
        auto* parts = race ? race->bodyPartData : nullptr;
        auto* head = parts ? parts->parts[RE::BGSBodyPartDefs::LIMB_ENUM::kHead] : nullptr;
        const std::array<RE::BSFixedString, 3> names{
            head ? head->nodeName : RE::BSFixedString{},
            head ? head->targetName : RE::BSFixedString{},
            RE::BSFixedString("NPC Head [Head]")
        };
        for (const auto& name : names) {
            if (!name.empty()) {
                if (auto* bone = a_root->GetObjectByName(name)) {
                    return bone->world.translate;
                }
            }
        }
        // Flattened skeletons can retain a bone's transform without a
        // populated NiAVObject. Read the matching entry in the copy only.
        std::optional<RE::NiPoint3> position;
        RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_object) {
            if (auto* tree = netimmerse_cast<RE::BSFlattenedBoneTree*>(a_object)) {
                const auto& data = tree->GetRuntimeData();
                for (std::uint32_t i = 0; data.boneEntries && i < data.numBones; ++i) {
                    const auto& bone = data.boneEntries[i];
                    if (!bone.nodeName.empty() && std::find(names.begin(), names.end(), bone.nodeName) != names.end()) {
                        position = bone.world.translate;
                        return RE::BSVisit::BSVisitControl::kStop;
                    }
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return position;
    }

    // A model file from the game's model database, copied so the database's
    // own stays untouched. a_path may start with meshes\.
    RE::NiPointer<RE::NiNode> LoadModelCopy(const std::string& a_path)
    {
        std::string path = a_path;
        if (_strnicmp(path.c_str(), "meshes\\", 7) == 0 || _strnicmp(path.c_str(), "meshes/", 7) == 0) {
            path = path.substr(7);
        }
        RE::NiPointer<RE::NiNode> loaded;
        RE::BSModelDB::DBTraits::ArgsType args{};
        RE::BSModelDB::Demand(path.c_str(), loaded, args);
        if (!loaded) {
            return {};
        }
        auto* copy = loaded->Clone();
        auto* node = copy ? copy->AsNode() : nullptr;
        return node ? RE::NiPointer<RE::NiNode>(node) : RE::NiPointer<RE::NiNode>{};
    }

    // Hair-tint shaders also occur on custom hairstyles with names such as
    // "Soc_Hepburn". Do not require "hair" in the shape name. Named brows,
    // lashes and facial hair remain visible; other material types stay put.
    // a_keep: the headgear's own shapes, attached under the head by then.
    int HideFaceGenHairUnderHeadgear(RE::NiNode* a_head, const std::vector<RE::BSGeometry*>& a_keep = {})
    {
        int hidden = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_head, [&](RE::BSGeometry* a_geometry) {
            if (std::find(a_keep.begin(), a_keep.end(), a_geometry) != a_keep.end()) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const char* name = a_geometry ? a_geometry->name.c_str() : nullptr;
            auto* shader = a_geometry ? a_geometry->lightingShaderProp_cast() : nullptr;
            if (!name || !shader || !shader->material || shader->material->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            std::string lower(name);
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char a_character) {
                return static_cast<char>(std::tolower(a_character));
            });
            if (lower.find("brow") != std::string::npos || lower.find("lash") != std::string::npos ||
                lower.find("beard") != std::string::npos || lower.find("mustache") != std::string::npos ||
                lower.find("moustache") != std::string::npos) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            a_geometry->SetAppCulled(true);
            ++hidden;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return hidden;
    }

    // FaceGen uses texture slot 6 for its tint whatever the path. Some heads keep a creator's
    // missing CharGen export or drop the plugin extension in the FaceTint folder. Replace only a
    // missing, non-empty tint slot with this NPC's packaged FaceTint, on the private head copy.
    int RepairMissingFaceTint(RE::NiNode* a_head, const FaceGenKey& a_key)
    {
        const auto replacementPath = FaceTintPath(a_key);
        if (!a_head || !GameFileExists(replacementPath)) {
            return 0;
        }

        int repaired = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_head, [&](RE::BSGeometry* a_geometry) {
            auto* shader = a_geometry ? a_geometry->lightingShaderProp_cast() : nullptr;
            auto* material = shader && shader->material ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            if (!material) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            if (material->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const auto textureSet = material->GetTextureSet();
            if (!textureSet) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }

            constexpr auto tintSlot = RE::BSTextureSet::Texture::kMultilayer;
            const auto* tintPath = textureSet->GetTexturePath(tintSlot);
            if (!tintPath || !*tintPath || GameFileExists(tintPath)) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const auto* oldFace = static_cast<RE::BSLightingShaderMaterialFacegen*>(material);
            const std::string oldTintName = oldFace->tintTexture ? oldFace->tintTexture->name.c_str() : "<none>";

            // Load only the tint. Reloading the whole material can drop the engine's default
            // detail/subsurface textures when their NIF slots are empty, and FaceGen's renderer
            // dereferences those without null checks.
            RE::NiPointer<RE::NiTexture> loadedTint;
            RE::BSShaderManager::GetTexture(replacementPath.c_str(), true, loadedTint, false);
            auto* replacementTint = loadedTint ? netimmerse_cast<RE::NiSourceTexture*>(loadedTint.get()) : nullptr;
            const auto textureName = [](const char* value) {
                std::string name = value ? value : "";
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
                    return c == '/' ? '\\' : static_cast<char>(std::tolower(c));
                });
                if (name.starts_with("textures\\")) name.erase(0, 9);
                return name;
            };
            if (!replacementTint || !replacementTint->rendererTexture || !replacementTint->rendererTexture->resourceView ||
                textureName(replacementTint->name.c_str()) != textureName(replacementPath.c_str())) {
                logger::warn("DovahHub: head {} {:08X}: replacement FaceTint unavailable; keeping original material",
                             a_key.plugin, a_key.id);
                return RE::BSVisit::BSVisitControl::kContinue;
            }

            auto* replacementMaterial = static_cast<RE::BSLightingShaderMaterialBase*>(material->Create());
            auto* replacementTextureSet = RE::BSShaderTextureSet::Create();
            if (!replacementMaterial || !replacementTextureSet) {
                delete replacementMaterial;
                delete replacementTextureSet;
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            replacementMaterial->CopyMembers(material);
            RE::NiPointer<RE::BSTextureSet> replacementTextureSetPointer(replacementTextureSet);
            for (std::uint32_t slot = 0; slot < RE::BSTextureSet::Texture::kTotal; ++slot) {
                const auto texture = static_cast<RE::BSTextureSet::Texture>(slot);
                const auto* path = textureSet->GetTexturePath(texture);
                if (path) {
                    replacementTextureSet->SetTexturePath(texture, texture == tintSlot ? replacementPath.c_str() : path);
                }
            }
            // Preserve every copied resource except the tint, including the
            // defaults supplied by the engine rather than named in the NIF.
            replacementMaterial->SetTextureSet(replacementTextureSetPointer);
            static_cast<RE::BSLightingShaderMaterialFacegen*>(replacementMaterial)->tintTexture.reset(replacementTint);
            replacementMaterial->hashKey = (std::numeric_limits<std::uint32_t>::max)();
            shader->SetMaterial(replacementMaterial, false);
            if (shader->material != replacementMaterial) {
                // SetMaterial may reuse an equivalent cached material.
                delete replacementMaterial;
            }
            const auto* bound = shader->material && shader->material->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen ?
                static_cast<RE::BSLightingShaderMaterialFacegen*>(shader->material) : nullptr;
            const auto* tint = bound ? bound->tintTexture.get() : nullptr;
            const bool ready = tint && tint->rendererTexture && tint->rendererTexture->resourceView &&
                textureName(tint->name.c_str()) == textureName(replacementPath.c_str());
            logger::info("DovahHub: head {} {:08X}: tint reload {} -> {}; bound {} -> {}, GPU resource {}",
                a_key.plugin, a_key.id, tintPath, replacementPath, oldTintName, tint ? tint->name.c_str() : "<none>", ready);
            if (ready) ++repaired;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return repaired;
    }

    void RefreshFamily(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) return;
        auto data=DovahHub::Family::Snapshot();
        if (data.value("available",false)) data["player"]["name"]=ResolvePlayerName();
        const auto addPortrait=[&](nlohmann::json& row, std::uint32_t id, const char* imageField, const char* keyField) {
            row[imageField]=nullptr;
            row[keyField]=nullptr;
            auto* actor=id ? RE::TESForm::LookupByID<RE::Actor>(id) : nullptr;
            if (!actor) return;
            const auto key=FormKey(actor);
            row[keyField]=key;
            if (const auto it=g_portraitMap.find(key);it!=g_portraitMap.end()) row[imageField]="portraits/"+it->second;
            else if (const auto portrait=AutoPortraitFor(actor);!portrait.empty()) row[imageField]=portrait;
        };
        for (auto& member:data["members"]) {
            addPortrait(member,member.value("actor",0u),"portrait","portraitKey");
            addPortrait(member,member.value("otherParent",0u),"otherParentPortrait","otherParentPortraitKey");
        }
        const std::string script="window.dovahhubSetFamily("+data.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
        if (!g_viewApi->ExecuteJavaScript(view,script.c_str())) logger::error("DovahHub: family snapshot dispatch failed");
    }

    void OnWebFamilyGet(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([](){ RefreshFamily(g_view); });
    }
    void OnWebFamilySearch(const char* payload)
    {
        const auto query=ExtractJsonStringField(payload,"query");
        SKSE::GetTaskInterface()->AddTask([query](){
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) return;
            const auto result=DovahHub::Family::Search(query);
            const std::string script="window.dovahhubFamilyCandidates("+result.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
            g_viewApi->ExecuteJavaScript(g_view,script.c_str());
        });
    }
    void OnWebFamilyChange(const char* payload)
    {
        const std::string request=payload ? payload : "";
        SKSE::GetTaskInterface()->AddTask([request](){
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) return;
            const auto error=DovahHub::Family::Change(request);
            const auto submitted=nlohmann::json::parse(request,nullptr,false);
            nlohmann::json result={{"ok",error.empty()},{"message",error.empty() ? "Family tree saved for this character. Save your game to keep it." : error}};
            if (submitted.is_object() && submitted.contains("epoch")) result["epoch"]=submitted["epoch"];
            const std::string script="window.dovahhubFamilyResult("+result.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
            g_viewApi->ExecuteJavaScript(g_view,script.c_str());
            if (error.empty()) RefreshFamily(g_view);
        });
    }

    void BeginPerson(RE::NiPointer<RE::NiNode> a_node, bool a_body, std::uint32_t a_formId)
    {
        auto* manager = RE::Inventory3DManager::GetSingleton();
        if (!manager || !EnsurePersonCarrier(*manager)) {
            g_personStatus.store(static_cast<int>(PersonStatus::Failed));
            return;
        }
        g_person.node = std::move(a_node);
        g_person.body = a_body;
        g_person.formId = a_formId;
        g_person.wanted = true;
        g_person.baseRotate = a_body ? RE::NiMatrix3() : g_person.node->local.rotate;
        if (g_personBoxVisible.load() && g_personBox.valid) {
            g_item3DBox = g_personBox;
            PlaceNativeItem3D();
        }
    }

    // The worn items, as a number, so a body copy is made again only when
    // the outfit changes (Wardrobe try-on).
    std::uint64_t OutfitSignature(RE::Actor* a_actor)
    {
        std::uint64_t signature = 1469598103934665603ull;
        for (const auto& [object, entry] : a_actor->GetInventory()) {
            if (object && entry.first > 0 && entry.second && entry.second->IsWorn()) {
                signature = (signature ^ object->GetFormID()) * 1099511628211ull;
            }
        }
        if (a_actor->IsPlayerRef()) signature = (signature ^ DovahHub::PlayerOutfits::Revision()) * 1099511628211ull;
        return signature;
    }

    DovahHub::PreviewAppearance PreviewAppearanceFor(RE::Actor* actor, RE::NiAVObject* live)
    {
        DovahHub::PreviewAppearance key;
        key.actor = actor->GetFormID();
        key.outfit = OutfitSignature(actor);
        key.race = actor->GetRace() ? actor->GetRace()->GetFormID() : 0;
        if (auto* npc = actor->GetActorBase()) {
            key.female = npc->IsFemale();
            key.weight = static_cast<std::int32_t>(npc->weight * 100.0f);
            key.height = static_cast<std::int32_t>(npc->height * 1000.0f);
            key.skinTone = (npc->bodyTintColor.red << 16) | (npc->bodyTintColor.green << 8) | npc->bodyTintColor.blue;
            for (std::uint8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i)
                key.headParts.push_back(npc->headParts[i] ? npc->headParts[i]->GetFormID() : 0);
            if (npc->headRelatedData && npc->headRelatedData->hairColor) {
                const auto& colour = npc->headRelatedData->hairColor->color;
                key.hairColour = (colour.red << 16) | (colour.green << 8) | colour.blue;
            }
            if (npc->faceData) {
                for (const float morph : npc->faceData->morphs) key.face.push_back(static_cast<std::int32_t>(morph * 1000.0f));
                for (const std::int32_t part : npc->faceData->parts) key.face.push_back(part);
            }
        }
        key.models = DovahHub::kAppearanceHashSeed;
        RE::BSVisit::TraverseScenegraphGeometries(live, [&](RE::BSGeometry* geometry) {
            const char* name = geometry->name.c_str();
            key.models = DovahHub::HashAppearanceText(key.models, name ? name : "");
            auto* shader = geometry->lightingShaderProp_cast();
            auto* material = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            const char* diffuse = material && material->textureSet ? material->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse) : nullptr;
            key.models = DovahHub::HashAppearanceText(key.models, diffuse ? diffuse : "");
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return key;
    }


    // Each material (BSShaderProperty) points at the fade node that fades it. A copy's materials
    // can still point at the live actor's, which the world sets to 0 while paused, so those parts
    // drew fully faded. Materials the copy doesn't share are pointed at the copy's own root fade
    // node (held at 1 by UpdatePerson); shared ones are only counted, never changed.
    // Returns how many materials the copy shares with the live actor while faded by a node outside the
    // copy: such a copy still follows the live actor, so it isn't reused.
    int RepointBodyFades(RE::NiAVObject* a_live, RE::NiNode* a_copy, std::uint32_t a_formId)
    {
        std::unordered_set<const RE::BSShaderProperty*> liveShaders;
        RE::BSVisit::TraverseScenegraphGeometries(a_live, [&](RE::BSGeometry* a_geometry) {
            if (const auto* shader = a_geometry->GetGeometryRuntimeData().shaderProperty.get()) {
                liveShaders.insert(shader);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        std::unordered_set<const RE::BSFadeNode*> copyFades;
        RE::BSFadeNode* rootFade = nullptr;
        int cachedCull = 0, cachedInvisible = 0;
        RE::BSVisit::TraverseScenegraphObjects(a_copy, [&](RE::NiAVObject* a_object) {
            if (a_object->GetFlags().all(RE::NiAVObject::Flag::kPreProcessedNode)) {
                ++cachedCull;
                cachedInvisible += a_object->GetFlags().all(RE::NiAVObject::Flag::kNotVisible) ? 1 : 0;
            }
            if (auto* fade = a_object->AsFadeNode()) {
                copyFades.insert(fade);
                if (!rootFade) {
                    rootFade = fade;
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        int total = 0, shared = 0, outside = 0, repointed = 0, clear = 0, sharedOutside = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_copy, [&](RE::BSGeometry* a_geometry) {
            auto* shader = a_geometry->GetGeometryRuntimeData().shaderProperty.get();
            if (!shader) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            ++total;
            const bool isShared = liveShaders.contains(shader);
            shared += isShared ? 1 : 0;
            clear += shader->alpha < 0.01f ? 1 : 0;
            if (shader->fadeNode && !copyFades.contains(shader->fadeNode)) {
                ++outside;
                sharedOutside += isShared ? 1 : 0;
                if (!isShared && rootFade) {
                    shader->fadeNode = rootFade;
                    ++repointed;
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        logger::info("DovahHub: person {:08X} body copy: {} material(s), {} shared with the live actor, {} faded by a node outside "
                     "the copy ({} pointed at the copy's own, {} shared and left), {} at alpha 0",
                     a_formId, total, shared, outside, repointed, sharedOutside, clear);
        logger::info("DovahHub: person {:08X} body copy: {} preprocessed world-cull cache(s), {} cached not visible; preview will cull afresh",
                     a_formId, cachedCull, cachedInvisible);
        return sharedOutside;
    }

    // Which hair the full body carries: the actor's hair head parts, then every hair-like shape in the
    // live 3D and in the copy, hidden or not. The player's full body showed other hair than the head
    // view does, and both come from the same live 3D.
    // What could make a copied hair draw differently from the live one, per hair shape: alpha,
    // shader flags, textures, tint, and where its skin bones are. A bone outside the shape's own
    // tree (a physics bone the copy never cloned) keeps the copy's vertices on the live actor.
    struct HairDetail
    {
        std::string alpha, flags, diffuse, normal, tint, skin;
        bool sharedRenderer = false;
    };
    std::map<std::string, HairDetail> HairDetails(RE::NiAVObject* a_root, const std::map<std::string, const RE::BSGraphics::TriShape*>* a_other,
                                                  std::map<std::string, const RE::BSGraphics::TriShape*>* a_renderers)
    {
        std::unordered_set<const RE::NiAVObject*> tree;
        RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_object) {
            tree.insert(a_object);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        const auto at = [](const RE::NiAVObject* a_object) {
            return a_object ? std::format("({:.0f}, {:.0f}, {:.0f})", a_object->world.translate.x, a_object->world.translate.y, a_object->world.translate.z) : std::string("?");
        };
        std::map<std::string, HairDetail> out;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
            auto* lighting = a_geometry->lightingShaderProp_cast();
            auto* material = lighting ? static_cast<RE::BSLightingShaderMaterialBase*>(lighting->material) : nullptr;
            if (!material || material->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const std::string name = a_geometry->name.c_str() ? a_geometry->name.c_str() : "?";
            auto& data = a_geometry->GetGeometryRuntimeData();
            HairDetail detail;
            const auto* alpha = data.alphaProperty.get();
            detail.alpha = alpha ? std::format("flags {:04X} threshold {}", alpha->alphaFlags, alpha->alphaThreshold) : std::string("none");
            detail.flags = std::format("{:016X}", lighting->flags.underlying());
            const auto path = [&](RE::BSTextureSet::Texture a_slot) {
                const char* text = material->textureSet ? material->textureSet->GetTexturePath(a_slot) : nullptr;
                return std::string(text && *text ? text : "-");
            };
            detail.diffuse = path(RE::BSTextureSet::Texture::kDiffuse);
            detail.normal = path(RE::BSTextureSet::Texture::kNormal);
            const auto& colour = static_cast<RE::BSLightingShaderMaterialHairTint*>(material)->tintColor;
            detail.tint = std::format("{:.2f},{:.2f},{:.2f}", colour.red, colour.green, colour.blue);
            const auto* skin = data.skinInstance.get();
            if (!skin || !skin->skinData || !skin->bones) {
                detail.skin = "not skinned";
            } else {
                const auto count = skin->skinData->GetBoneCount();
                std::uint32_t inside = 0;
                const RE::NiAVObject* firstOutside = nullptr;
                for (std::uint32_t i = 0; i < count; ++i) {
                    if (tree.contains(skin->bones[i])) ++inside;
                    else if (!firstOutside) firstOutside = skin->bones[i];
                }
                detail.skin = std::format("{} bone(s), {} in this tree, {} outside", count, inside, count - inside);
                if (firstOutside) {
                    detail.skin += std::format(" (first outside {} at {}; root at {})", firstOutside->name.c_str() ? firstOutside->name.c_str() : "?", at(firstOutside), at(a_root));
                }
            }
            if (a_renderers) (*a_renderers)[name] = data.rendererData;
            if (a_other) {
                const auto it = a_other->find(name);
                detail.sharedRenderer = it != a_other->end() && it->second == data.rendererData;
            }
            out[name] = std::move(detail);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return out;
    }

    void LogHairDetails(std::uint32_t a_formId, RE::NiAVObject* a_live, RE::NiAVObject* a_copy)
    {
        std::map<std::string, const RE::BSGraphics::TriShape*> renderers;
        const auto live = HairDetails(a_live, nullptr, &renderers);
        const auto copy = HairDetails(a_copy, &renderers, nullptr);
        for (const auto& [name, mine] : live) {
            logger::info("DovahHub: person {:08X} hair detail live {}: alpha {}; shader flags {}; diffuse {}; normal {}; tint {}; skin {}", a_formId, name, mine.alpha,
                         mine.flags, mine.diffuse, mine.normal, mine.tint, mine.skin);
            const auto it = copy.find(name);
            if (it == copy.end()) {
                logger::info("DovahHub: person {:08X} hair differences {}: missing from the copy", a_formId, name);
                continue;
            }
            const auto& other = it->second;
            logger::info("DovahHub: person {:08X} hair detail copy {}: alpha {}; shader flags {}; diffuse {}; normal {}; tint {}; skin {}; renderer data {}", a_formId, name,
                         other.alpha, other.flags, other.diffuse, other.normal, other.tint, other.skin, other.sharedRenderer ? "shared with the live shape" : "its own");
            std::string differences;
            const auto differ = [&](const char* a_field, const std::string& a, const std::string& b) {
                if (a != b) differences += std::format("{}{}", differences.empty() ? "" : ", ", a_field);
            };
            differ("alpha", mine.alpha, other.alpha);
            differ("shader flags", mine.flags, other.flags);
            differ("diffuse", mine.diffuse, other.diffuse);
            differ("normal", mine.normal, other.normal);
            differ("tint", mine.tint, other.tint);
            differ("skin", mine.skin.substr(0, mine.skin.find(" (")), other.skin.substr(0, other.skin.find(" (")));
            logger::info("DovahHub: person {:08X} hair differences {}: {}", a_formId, name, differences.empty() ? std::string("none") : differences);
        }
    }

    void LogBodyHair(RE::Actor* a_actor, RE::NiAVObject* a_live, RE::NiAVObject* a_copy)
    {
        std::string parts;
        if (auto* npc = a_actor ? a_actor->GetActorBase() : nullptr) {
            for (std::uint8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) {
                const auto* part = npc->headParts[i];
                if (part && part->type == RE::BGSHeadPart::HeadPartType::kHair) {
                    parts += std::format("{}{} [{}] model {}", parts.empty() ? "" : ", ", part->GetFormEditorID() ? part->GetFormEditorID() : "?", FormKey(part),
                                         part->GetModel() ? part->GetModel() : "?");
                }
            }
        }
        const auto hairShapes = [](RE::NiAVObject* a_root) {
            std::string out;
            RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
                std::string path;
                for (RE::NiAVObject* at = a_geometry; at && path.size() < 200; at = at->parent) {
                    path += std::string(at->name.c_str() ? at->name.c_str() : "") + "/";
                }
                auto lower = path;
                std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                const auto* lighting = a_geometry->lightingShaderProp_cast();
                const bool hairMaterial = lighting && lighting->material && lighting->material->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint;
                if (!hairMaterial && lower.find("hair") == std::string::npos && lower.find("wig") == std::string::npos) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto* shader = a_geometry->GetGeometryRuntimeData().shaderProperty.get();
                out += std::format("{}{} (hair material {}, hidden {}, alpha {:.2f})", out.empty() ? "" : "; ", a_geometry->name.c_str() ? a_geometry->name.c_str() : "?",
                                   hairMaterial, a_geometry->GetAppCulled(), shader ? shader->alpha : -1.0f);
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return out.empty() ? std::string("none") : out;
        };
        logger::info("DovahHub: person {:08X} hair head part(s): {}", a_actor ? a_actor->GetFormID() : 0, parts.empty() ? std::string("none") : parts);
        logger::info("DovahHub: person {:08X} hair shapes live: {}", a_actor ? a_actor->GetFormID() : 0, hairShapes(a_live));
        logger::info("DovahHub: person {:08X} hair shapes copy: {}", a_actor ? a_actor->GetFormID() : 0, hairShapes(a_copy));
        LogHairDetails(a_actor ? a_actor->GetFormID() : 0, a_live, a_copy);
    }

    // False when this person's copies are used up: the caller shows the head instead.
    bool LoadPersonBody(std::uint32_t a_formId)
    {
        RemovePerson(false);
        g_personStatus.store(static_cast<int>(PersonStatus::Loading));
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_formId);
        auto* live = actor && actor->Is3DLoaded() ? actor->Get3D(false) : nullptr;
        logger::info("DovahHub: person {:08X} body request: actor {}, Is3DLoaded {}, third-person 3D {}, preview source {}",
                     a_formId, actor != nullptr, actor && actor->Is3DLoaded(), actor && actor->Get3D(false), live != nullptr);
        if (!live) {
            logger::info("DovahHub: person {:08X} isn't loaded nearby; no full body", a_formId);
            g_personStatus.store(static_cast<int>(PersonStatus::Failed));
            return true;
        }
        const auto key = PreviewAppearanceFor(actor, live);
        // Reuse retained skeleton copies. Evicting one here can free flattened-bone
        // storage still shared by engine clones while switching preview surfaces.
        RE::NiPointer<RE::NiNode> body;
        const auto it = g_bodyCopies->find(key);
        if (it != g_bodyCopies->end() && it->second.reusable) {
            body = it->second.node;
            logger::info("DovahHub: person {:08X}: reusing the full-body copy for the same look ({} of {} copies made for this person)",
                         a_formId, g_previewCopies.Made(a_formId), DovahHub::kPreviewCopiesPerPerson);
        } else if (g_previewCopies.Full(a_formId)) {
            logger::warn("DovahHub: person {:08X}: {} preview copies already made this session (the most kept per person); showing the head",
                         a_formId, DovahHub::kPreviewCopiesPerPerson);
            return false;
        } else {
            // Logged first, so a crash in the copy names the person.
            logger::info("DovahHub: person {:08X}: copying the live 3D for the full body", a_formId);
            auto* copy = live->Clone();
            auto* node = copy ? copy->AsNode() : nullptr;
            if (!node) {
                logger::warn("DovahHub: person {:08X} body failed: cloned 3D has no root node", a_formId);
                g_personStatus.store(static_cast<int>(PersonStatus::Failed));
                return true;
            }
            body = RE::NiPointer<RE::NiNode>(node);
            g_previewCopies.Add(a_formId);
            const int skinShared = DovahHub::RebindBodySkin(live, node, a_formId);
            const int fadeShared = RepointBodyFades(live, node, a_formId);
            const bool reusable = skinShared == 0 && fadeShared == 0;
            LogBodyHair(actor, live, node);
            if (it != g_bodyCopies->end()) {
                g_setAsideCopies->push_back(std::move(it->second.node));  // kept, never freed
                it->second = { body, reusable };
            } else {
                g_bodyCopies->emplace(key, BodyCopy{ body, reusable });
            }
            logger::info("DovahHub: person {:08X}: new full-body copy {} of {} for this person; {}", a_formId, g_previewCopies.Made(a_formId),
                         DovahHub::kPreviewCopiesPerPerson, reusable ? "reused for the same look" : "shares the live actor's skin, so made again next time");
        }
        BeginPerson(std::move(body), true, a_formId);
        return true;
    }

    // Keep the copied skeleton so FaceGen's skin links stay valid, but show only the face
    // subtree. Reject shared scene objects/properties before touching any cull flags.
    RE::NiNode* PrivateFaceInCopy(RE::NiNode* a_live, RE::NiNode* a_copy, RE::NiNode* a_face)
    {
        std::unordered_set<const RE::NiAVObject*> sourceObjects;
        std::unordered_set<const RE::BSShaderProperty*> sourceShaders;
        RE::BSVisit::TraverseScenegraphObjects(a_live, [&](RE::NiAVObject* object) {
            sourceObjects.insert(object);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        RE::BSVisit::TraverseScenegraphGeometries(a_live, [&](RE::BSGeometry* geometry) {
            if (auto* shader = geometry->GetGeometryRuntimeData().shaderProperty.get()) sourceShaders.insert(shader);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        bool shared = false;
        RE::BSVisit::TraverseScenegraphObjects(a_copy, [&](RE::NiAVObject* object) {
            shared |= sourceObjects.contains(object);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        RE::BSVisit::TraverseScenegraphGeometries(a_copy, [&](RE::BSGeometry* geometry) {
            shared |= sourceShaders.contains(geometry->GetGeometryRuntimeData().shaderProperty.get());
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (shared) return nullptr;
        RE::NiNode* face = nullptr;
        std::vector<std::pair<RE::NiNode*, RE::NiNode*>> pending{ { a_live, a_copy } };
        while (!pending.empty()) {
            const auto [from, to] = pending.back();
            pending.pop_back();
            if (!from || !to || from->name != to->name || from->GetRTTI() != to->GetRTTI()) continue;
            if (from == a_face) face = to;
            if (from->GetChildren().size() != to->GetChildren().size()) continue;
            for (decltype(from->GetChildren().size()) i = 0; i < from->GetChildren().size(); ++i) {
                auto* child = from->GetChildren()[i].get();
                auto* copy = to->GetChildren()[i].get();
                if (child && copy) pending.emplace_back(child->AsNode(), copy->AsNode());
            }
        }
        return face;
    }

    bool KeepOnlyFaceGeometry(RE::NiNode* a_copy, RE::NiNode* a_face)
    {
        std::unordered_set<RE::BSGeometry*> faceShapes;
        RE::BSVisit::TraverseScenegraphGeometries(a_face, [&](RE::BSGeometry* geometry) {
            faceShapes.insert(geometry);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (faceShapes.empty()) return false;
        RE::BSVisit::TraverseScenegraphObjects(a_copy, [](RE::NiAVObject* object) {
            object->SetAppCulled(false);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        RE::BSVisit::TraverseScenegraphGeometries(a_copy, [&](RE::BSGeometry* geometry) {
            geometry->SetAppCulled(!faceShapes.contains(geometry));
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return true;
    }

    bool FaceSkinIsPrivate(RE::NiNode* a_live, RE::NiNode* a_copy, RE::NiNode* a_face)
    {
        std::unordered_set<const RE::NiSkinInstance*> liveSkins;
        std::unordered_set<const void*> liveArrays;
        std::unordered_set<const RE::NiTransform*> liveTransforms;
        RE::BSVisit::TraverseScenegraphObjects(a_live, [&](RE::NiAVObject* object) {
            liveTransforms.insert(&object->world);
            if (auto* tree = netimmerse_cast<RE::BSFlattenedBoneTree*>(object)) {
                const auto& data = tree->GetRuntimeData();
                if (data.boneEntries) liveArrays.insert(data.boneEntries);
                for (std::uint32_t i = 0; data.boneEntries && i < data.numBones; ++i) liveTransforms.insert(&data.boneEntries[i].world);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        RE::BSVisit::TraverseScenegraphGeometries(a_live, [&](RE::BSGeometry* geometry) {
            if (auto* skin = geometry->GetGeometryRuntimeData().skinInstance.get()) {
                liveSkins.insert(skin);
                if (skin->bones) liveArrays.insert(skin->bones);
                if (skin->boneWorldTransforms) liveArrays.insert(skin->boneWorldTransforms);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        std::unordered_set<const RE::NiAVObject*> nodes;
        std::unordered_set<const RE::NiTransform*> transforms;
        bool safe = true;
        RE::BSVisit::TraverseScenegraphObjects(a_copy, [&](RE::NiAVObject* object) {
            nodes.insert(object);
            transforms.insert(&object->world);
            if (auto* tree = netimmerse_cast<RE::BSFlattenedBoneTree*>(object)) {
                const auto& data = tree->GetRuntimeData();
                if (liveArrays.contains(data.boneEntries)) safe = false;
                for (std::uint32_t i = 0; data.boneEntries && i < data.numBones; ++i) transforms.insert(&data.boneEntries[i].world);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        RE::BSVisit::TraverseScenegraphGeometries(a_face, [&](RE::BSGeometry* geometry) {
            if (auto* shader = geometry->GetGeometryRuntimeData().shaderProperty.get(); shader && shader->fadeNode) {
                safe &= nodes.contains(shader->fadeNode);
            }
            auto* skin = geometry->GetGeometryRuntimeData().skinInstance.get();
            if (!skin) return RE::BSVisit::BSVisitControl::kContinue;
            if (liveSkins.contains(skin) || liveArrays.contains(skin->bones) || liveArrays.contains(skin->boneWorldTransforms) ||
                (skin->rootParent && !nodes.contains(skin->rootParent))) {
                safe = false;
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            for (std::uint32_t i = 0; skin->skinData && i < skin->skinData->GetBoneCount(); ++i) {
                if (skin->bones && skin->bones[i] && !nodes.contains(skin->bones[i])) safe = false;
                if (skin->boneWorldTransforms && skin->boneWorldTransforms[i] &&
                    (!transforms.contains(skin->boneWorldTransforms[i]) || liveTransforms.contains(skin->boneWorldTransforms[i]))) safe = false;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return safe;
    }

    RE::NiPointer<RE::NiNode> LoadLivePersonHead(RE::Actor* a_actor)
    {
        if (!g_liveBodyPreviews.load()) {
            logger::info("DovahHub: person {:08X}: no loaded-head copy (LiveBodyPreviews=0)", a_actor ? a_actor->GetFormID() : 0u);
            return {};
        }
        // The player's RaceMenu face has no exported FaceGeom. The same
        // private-copy checks apply to its real third-person face subtree.
        if (!a_actor) return {};
        auto* liveObject = a_actor->Is3DLoaded() ? a_actor->Get3D(false) : nullptr;
        auto* live = liveObject ? liveObject->AsNode() : nullptr;
        auto* face = live ? a_actor->GetFaceNodeSkinned() : nullptr;
        if (!live || !face) return {};
        const auto key = PreviewAppearanceFor(a_actor, live);
        if (const auto it = g_liveHeadCopies->find(key); it != g_liveHeadCopies->end()) {
            logger::info("DovahHub: person {:08X}: reusing the loaded-head copy for the same look ({})", a_actor->GetFormID(),
                         it->second.usable ? "ready" : "rejected before");
            return it->second.usable ? it->second.node : RE::NiPointer<RE::NiNode>{};
        }
        if (g_previewCopies.Full(a_actor->GetFormID())) {
            logger::warn("DovahHub: person {:08X}: {} preview copies already made this session (the most kept per person); no new head",
                         a_actor->GetFormID(), DovahHub::kPreviewCopiesPerPerson);
            return {};
        }
        g_previewCopies.Add(a_actor->GetFormID());
        logger::info("DovahHub: person {:08X}: copying the real loaded head (missing FaceGeom)", a_actor->GetFormID());
        auto* clone = live->Clone();
        auto* node = clone ? clone->AsNode() : nullptr;
        if (!node) return {};
        auto& retained = (*g_liveHeadCopies)[key];
        retained.node = RE::NiPointer<RE::NiNode>(node);
        auto* copiedFace = PrivateFaceInCopy(live, node, face);
        if (!copiedFace) {
            logger::warn("DovahHub: person {:08X}: missing-head copy is shared or has no matching face; skipped", a_actor->GetFormID());
            return {};
        }
        const int skinShared = DovahHub::RebindBodySkin(live, node, a_actor->GetFormID());
        const int fadeShared = RepointBodyFades(live, node, a_actor->GetFormID());
        const bool sharesSkin = skinShared != 0 || fadeShared != 0;
        retained.usable = !sharesSkin && FaceSkinIsPrivate(live, node, copiedFace) && KeepOnlyFaceGeometry(node, copiedFace);
        logger::info("DovahHub: person {:08X}: private loaded head {}", a_actor->GetFormID(), retained.usable ? "ready" : "rejected (skin links or empty face)");
        return retained.usable ? retained.node : RE::NiPointer<RE::NiNode>{};
    }

    bool PlayerOutfitInventoryBusy(); // existing player extra-data lock guard
    void SendPlayerOutfitState();
    void PlayerAutoOutfitTick(bool sleepMenu);  // below

    RE::NiMatrix3 PlayerHeadPortraitRotation(RE::NiNode* copy)
    {
        // Cancel the loaded head's world heading and animated turn using its mesh bind transform.
        // Rotate only the private preview root, never the live actor or skin/bone transforms.
        RE::NiMatrix3 rotation{};
        auto* head = FindHeadBone(copy);
        if (!head) return rotation;
        RE::BSVisit::TraverseScenegraphGeometries(copy, [&](RE::BSGeometry* geometry) {
            if (geometry->GetAppCulled()) return RE::BSVisit::BSVisitControl::kContinue;
            auto* skin = geometry->GetGeometryRuntimeData().skinInstance.get();
            auto* data = skin ? skin->skinData.get() : nullptr;
            if (!skin || !data || !skin->bones || !data->boneData) return RE::BSVisit::BSVisitControl::kContinue;
            for (std::uint32_t i = 0; i < data->GetBoneCount(); ++i) {
                if (skin->bones[i] != head) continue;
                const auto posed = head->world * data->boneData[i].skinToBone;
                const auto candidate = posed.rotate.Transpose() * copy->world.rotate;
                for (int row = 0; row < 3; ++row) for (int col = 0; col < 3; ++col) {
                    if (!std::isfinite(candidate.entry[row][col])) return RE::BSVisit::BSVisitControl::kContinue;
                }
                rotation = candidate;
                return RE::BSVisit::BSVisitControl::kStop;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return rotation;
    }

    bool RetintHairGeometry(RE::BSGeometry* a_geometry, const RE::NiColor& a_colour);
    bool WardrobeHairTint(RE::Actor* a_actor, RE::NiColor& a_out);

    void LoadPersonHead(std::uint32_t a_formId)
    {
        RemovePerson(false);
        g_personStatus.store(static_cast<int>(PersonStatus::Loading));
        g_peopleNoHead = false;
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_formId);
        if (actor && actor->IsPlayerRef() && PlayerOutfitInventoryBusy()) {
            logger::warn("DovahHub: player head skipped while inventory extra-data is busy");
            g_personStatus.store(static_cast<int>(PersonStatus::Failed));
            return;
        }
        if (auto* race = actor ? actor->GetRace() : nullptr; race && !race->data.flags.any(RE::RACE_DATA::Flag::kFaceGenHead)) {
            RE::NiPointer<RE::NiNode> creature;
            if (const auto it = g_creatureCopies->find(a_formId); it != g_creatureCopies->end()) {
                creature = it->second;
            } else {
                creature = DovahHub::LoadCreaturePreview(actor);
                if (creature) {
                    g_creatureCopies->emplace(a_formId, creature);
                }
            }
            if (creature) {
                BeginPerson(std::move(creature), true, a_formId);
                g_person.creature = true;
                return;
            }
            logger::info("DovahHub: person {:08X}: creature unavailable; trying original FaceGeom", a_formId);
        }
        const auto key = FaceGenKeyFor(actor);
        const std::string path = key ? FaceGeomPath(*key) : std::string{};
        RE::NiPointer<RE::NiNode> head;
        bool liveHead = false;
        if (path.empty() || !GameFileExists(path)) {
            head = LoadLivePersonHead(actor);
            liveHead = static_cast<bool>(head);
            logger::info("DovahHub: person {:08X} has no exported FaceGen head{}{}; loaded-head fallback {}", a_formId,
                         path.empty() ? "" : " at ", path, liveHead ? "available" : "unavailable (visit NPC or assign a picture)");
        } else {
            logger::info("DovahHub: person {:08X} head: loading {}", a_formId, path);
            head = LoadModelCopy(path);
            if (!head) {
                head = LoadLivePersonHead(actor);
                liveHead = static_cast<bool>(head);
            }
        }
        if (!head) {
            g_peopleNoHead = true;
            g_personStatus.store(static_cast<int>(PersonStatus::Empty));
            return;
        }
        if (const auto repaired = !liveHead && key ? RepairMissingFaceTint(head.get(), *key) : 0; repaired > 0) {
            logger::info("DovahHub: person {:08X} head: repaired {} missing FaceTint path(s) with {}", a_formId, repaired, FaceTintPath(*key));
        }
        const auto headgear = HeadgearModelsFor(actor);
        std::vector<RE::NiPointer<RE::NiNode>> attachments;
        const auto loadAttachments = [&](const std::vector<std::string>& models) {
            for (const auto& attachment : models) {
                auto model = LoadModelCopy(attachment);
                if (!model) continue;
                const auto culled = CullHeadAttachmentBodies(model.get());
                const bool drawable = HasHeadAttachmentGeometry(model.get());
                logger::info("DovahHub: person {:08X}: head attachment {}: {} body shape(s) culled, drawable {}",
                    a_formId, attachment, culled, drawable);
                if (drawable) attachments.push_back(std::move(model));
            }
        };
        loadAttachments(headgear);
        const bool underHeadgear = !attachments.empty();
        if (!underHeadgear) {
            // Failed/rejected headgear must not leave a bald FaceGen head.
            loadAttachments(HairModelsFor(actor));
        }
        // A wig loaded from its file has the model's own hair colour; the game tints it with the
        // wearer's when they put it on, so do the same here (and on a head from its file).
        if (RE::NiColor tint; actor && WardrobeHairTint(actor, tint)) {
            int tinted = 0;
            const auto retint = [&](RE::NiNode* a_root) {
                RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
                    tinted += RetintHairGeometry(a_geometry, tint) ? 1 : 0;
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            };
            for (auto& attachment : attachments) retint(attachment.get());
            if (!liveHead) retint(head.get());
            if (tinted > 0) logger::info("DovahHub: person {:08X} head: {} hair material(s) tinted", a_formId, tinted);
        }
        BeginPerson(std::move(head), false, a_formId);
        g_person.liveHead = liveHead;
        if (liveHead && actor && actor->IsPlayerRef() && g_person.node) {
            g_person.baseRotate = PlayerHeadPortraitRotation(g_person.node.get());
        }
        // Private attachment copies have had body shapes culled already. UpdatePerson attaches them
        // after placing the head, then aligns their head bones, so a collision body no longer drops
        // the whole wig.
        g_person.wigs = std::move(attachments);
        g_person.headgear = underHeadgear;
    }

    void ClearPreviewCullCache(RE::NiAVObject& object)
    {
        // BSCullingProcess::Process1 trusts kNotVisible without a frustum test when kPreProcessedNode
        // is set, and the live actor's cached result is wrong for its moved/scaled copy. Opt the copy
        // out of the cache only, so the menu culler runs a fresh test.
        object.GetFlags().reset(RE::NiAVObject::Flag::kPreProcessedNode);
    }

    void HoldPreviewFades(const std::vector<RE::BSFadeNode*>& fades)
    {
        for (auto* fade : fades) {
            if (!fade) continue;
            // BSFadeNode::OnVisible can apply distance fading after our scene update; the engine skips it
            // when IgnoreFade is set and both fade values are 1. Only on retained preview copies, never
            // the live actor.
            fade->GetFlags().set(RE::NiAVObject::Flag::kIgnoreFade);
            fade->fadeAmount = 1.0f;
            fade->GetRuntimeData().currentFade = 1.0f;
        }
    }

    void UpdatePerson(RE::Inventory3DManager& a_manager)
    {
        if (!g_person.wanted || !g_person.node) {
            return;
        }
        auto& runtime = a_manager.GetRuntimeData();
        // The game swapped or unloaded the carrier under the preview: leave the parent held from before,
        // and join the new carrier next frame.
        if (g_person.attached && !PersonCarrierCurrent()) {
            if (g_person.parent) {
                g_person.parent->DetachChild(g_person.node.get());
            }
            logger::info("DovahHub: person {:08X}: the game changed the preview's carrier model; attaching to the new one", g_person.formId);
            g_person.attached = false;
            g_person.carrier.reset();
            g_person.parent.reset();
            return;
        }
        if (!g_person.attached) {
            if (runtime.loadTask || runtime.loadedModels.empty() || !runtime.loadedModels.back().spModel) {
                return;
            }
            auto* carrier = runtime.loadedModels.back().spModel.get();
            if (!carrier->parent) {
                return;
            }
            g_person.carrier = RE::NiPointer<RE::NiAVObject>(carrier);
            g_person.parent = RE::NiPointer<RE::NiNode>(carrier->parent);
            g_person.node->local.translate = g_item3DTarget.centre;
            g_person.node->local.scale = 1.0f;
            g_person.node->local.rotate = g_person.baseRotate;
            g_person.parent->AttachChild(g_person.node.get(), true);
            g_person.attached = true;
        }
        if (g_person.carrier) {
            g_person.carrier->SetAppCulled(true);
        }
        auto& node = *g_person.node;
        // A body copy carries the live actor's fade nodes, normally set by the world's culler each
        // frame. That doesn't run for the copy (and the game is paused), so a copy made at fade 0 drew
        // invisible. Held at 1.
        if (g_person.body || g_person.liveHead) {
            if (!g_person.fadesFound) {
                g_person.fadesFound = true;
                RE::BSVisit::TraverseScenegraphObjects(g_person.node.get(), [](RE::NiAVObject* a_object) {
                    if (auto* fade = a_object->AsFadeNode()) {
                        g_person.fades.push_back(fade);
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
                logger::info("DovahHub: person {:08X} body: {} fade node(s), first at fade {:.2f}", g_person.formId, g_person.fades.size(),
                             g_person.fades.empty() ? -1.0f : g_person.fades.front()->GetRuntimeData().currentFade);
            }
            HoldPreviewFades(g_person.fades);
        }
        // Drawn only while the page shows its box.
        node.SetAppCulled(!(g_personBoxVisible.load() && g_item3DBox.valid));
        if (!g_person.measured) {
            ++g_person.frames;
            if (g_person.frames == 2 && !g_person.body) {
                const int moved = g_person.liveHead ? 0 : FixRestPose(g_person.node.get());
                RE::NiUpdateData headData{};
                g_person.parent->Update(headData);
                auto* headBone = FindHeadBone(g_person.node.get());
                std::vector<RE::NiPointer<RE::NiNode>> kept;
                for (auto& wig : g_person.wigs) {
                    node.AttachChild(wig.get(), true);
                    RE::NiUpdateData wigData{};
                    g_person.parent->Update(wigData);
                    FixRestPose(wig.get());
                    // The wig's head bone onto the head's.
                    auto* wigBone = FindHeadBone(wig.get());
                    if (headBone && wigBone && wigBone != headBone && node.local.scale > 0.0001f) {
                        const auto delta = headBone->world.translate - wigBone->world.translate;
                        wig->local.translate += node.local.rotate.Transpose() * delta * (1.0f / node.local.scale);
                    }
                    g_person.parent->Update(wigData);
                    // A hood that didn't land on the head, or has nothing to draw, would leave the head
                    // bald once its hair is hidden: it is dropped, and the head keeps its own hair.
                    if (g_person.headgear && headBone) {
                        const float reach = 35.0f * node.local.scale;
                        float nearest = -1.0f;
                        RE::BSVisit::TraverseScenegraphGeometries(wig.get(), [&](RE::BSGeometry* a_geometry) {
                            const auto& bound = a_geometry->worldBound;
                            auto* shape = a_geometry->AsTriShape();
                            if (a_geometry->GetAppCulled() || !(bound.radius > 0.0f) || bound.radius > reach ||
                                (shape && shape->GetTrishapeRuntimeData().triangleCount == 0)) {
                                return RE::BSVisit::BSVisitControl::kContinue;
                            }
                            const RE::NiPoint3 d = bound.center - headBone->world.translate;
                            const float distance = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                            if (nearest < 0.0f || distance < nearest) nearest = distance;
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                        if (nearest < 0.0f || nearest > reach) {
                            logger::info("DovahHub: person {:08X} head: headgear left off, it isn't on the head (nearest piece {:.1f}, reach {:.1f})",
                                         g_person.formId, nearest, reach);
                            node.DetachChild(wig.get());
                            continue;
                        }
                    }
                    kept.push_back(wig);
                }
                g_person.wigs = std::move(kept);
                if (g_person.headgear && !g_person.wigs.empty()) {
                    std::vector<RE::BSGeometry*> hood;
                    for (auto& wig : g_person.wigs) {
                        RE::BSVisit::TraverseScenegraphGeometries(wig.get(), [&](RE::BSGeometry* a_geometry) {
                            hood.push_back(a_geometry);
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                    }
                    logger::info("DovahHub: person {:08X} head: {} FaceGen hair shape(s) hidden beneath {} headgear model(s)", g_person.formId,
                                 HideFaceGenHairUnderHeadgear(g_person.node.get(), hood), g_person.wigs.size());
                }
                logger::info("DovahHub: person {:08X} head: rest pose moved {} bone(s), {} worn hair piece(s) kept", g_person.formId,
                             moved, g_person.wigs.size());
            }
            if (g_person.frames >= 3 && !(TargetRadiusUnits(g_person.body) > 0.0f)) {
                g_person.frames = 3;  // no box from the page yet
            } else if (g_person.frames >= 3) {
                float radius = node.worldBound.radius;
                RE::NiPoint3 centre = node.worldBound.center;
                const float wanted = TargetRadiusUnits(g_person.body);
                // A body's bound can take in far-off pieces and centre it off the box, so measure from the
                // feet (skeleton root) to the head bone plus a little for the hair. A head's bound can also
                // take in a stray piece far from the face; only parts near the head bone count.
                if (!g_person.body) {
                    if (auto* headBone = FindHeadBone(g_person.node.get())) {
                        const RE::NiPoint3 bone = headBone->world.translate;
                        const float reach = 35.0f * node.local.scale;
                        bool any = false;
                        RE::NiPoint3 low{}, high{};
                        int kept = 0, dropped = 0;
                        RE::BSVisit::TraverseScenegraphGeometries(g_person.node.get(), [&](RE::BSGeometry* a_geometry) {
                            if (a_geometry->GetAppCulled()) return RE::BSVisit::BSVisitControl::kContinue;
                            const auto& bound = a_geometry->worldBound;
                            const RE::NiPoint3 d = bound.center - bone;
                            if (!(bound.radius > 0.0f) || std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) > reach || bound.radius > reach) {
                                ++dropped;
                                return RE::BSVisit::BSVisitControl::kContinue;
                            }
                            const RE::NiPoint3 r{ bound.radius, bound.radius, bound.radius };
                            const RE::NiPoint3 a = bound.center - r, b = bound.center + r;
                            if (!any) {
                                low = a, high = b, any = true;
                            } else {
                                low = { (std::min)(low.x, a.x), (std::min)(low.y, a.y), (std::min)(low.z, a.z) };
                                high = { (std::max)(high.x, b.x), (std::max)(high.y, b.y), (std::max)(high.z, b.z) };
                            }
                            ++kept;
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                        if (any && dropped > 0) {
                            const RE::NiPoint3 size = high - low;
                            const float nearRadius = 0.5f * (std::max)({ size.x, size.y, size.z });
                            logger::info("DovahHub: person {:08X} head: {} piece(s) far from the head left out of the fit (bound {:.1f} -> {:.1f})",
                                         g_person.formId, dropped, radius, nearRadius);
                            centre = (low + high) * 0.5f;
                            radius = nearRadius;
                        }
                        // Frame heads on the head mesh itself (the FaceGen piece named "...Head...", else the largest
                        // head-sized piece by the head bone), not the hair, so every face comes out the same size.
                        const float s0 = node.local.scale;
                        RE::NiPoint3 faceCentre{};
                        float faceRadius = 0.0f;
                        bool named = false;
                        std::string faceName;
                        RE::BSVisit::TraverseScenegraphGeometries(g_person.node.get(), [&](RE::BSGeometry* a_geometry) {
                            if (a_geometry->GetAppCulled()) return RE::BSVisit::BSVisitControl::kContinue;
                            const auto& bound = a_geometry->worldBound;
                            const RE::NiPoint3 d = bound.center - bone;
                            const float distance = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                            if (bound.radius < 7.0f * s0 || bound.radius > 18.0f * s0 || distance > 16.0f * s0) {
                                return RE::BSVisit::BSVisitControl::kContinue;
                            }
                            std::string name = a_geometry->name.c_str() ? a_geometry->name.c_str() : "";
                            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                            const bool isHead = name.find("head") != std::string::npos && name.find("hair") == std::string::npos;
                            if ((isHead && !named) || (isHead == named && bound.radius > faceRadius)) {
                                named = isHead;
                                faceCentre = bound.center;
                                faceRadius = bound.radius;
                                faceName = a_geometry->name.c_str() ? a_geometry->name.c_str() : "";
                            }
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                        if (faceRadius > 0.0f) {
                            logger::info("DovahHub: person {:08X} head: framed on '{}' (radius {:.1f}{}; whole head {:.1f})", g_person.formId,
                                         faceName, faceRadius, named ? "" : ", by size", radius);
                            centre = faceCentre;
                            radius = faceRadius * 1.3f;
                        }
                    }
                }
                if (g_person.body && !g_person.creature) {
                    if (const auto headPosition = FindBodyHeadPosition(g_person.node.get(), g_person.formId)) {
                        const RE::NiPoint3 feet = node.world.translate;
                        const RE::NiPoint3 up = *headPosition - feet;
                        const float height = std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
                        if (height > 1.0f && std::isfinite(height)) {
                            const RE::NiPoint3 top = feet + up * ((height + 14.0f * node.local.scale) / height);
                            logger::info("DovahHub: person {:08X} body: bound radius {:.1f} at ({:.1f}, {:.1f}, {:.1f}); feet ({:.1f}, {:.1f}, {:.1f}), head ({:.1f}, {:.1f}, {:.1f})",
                                         g_person.formId, radius, centre.x, centre.y, centre.z, feet.x, feet.y, feet.z,
                                         headPosition->x, headPosition->y, headPosition->z);
                            centre = (feet + top) * 0.5f;
                            radius = (height + 14.0f * node.local.scale) * 0.5f;
                        }
                    } else {
                        logger::info("DovahHub: person {:08X} body: no head bone; fitted by its bound", g_person.formId);
                    }
                }
                if (radius > 0.01f && std::isfinite(radius) && wanted > 0.0f && node.local.scale > 0.0001f) {
                    g_person.fit = std::clamp(wanted / radius * node.local.scale, 0.01f, 100.0f);
                    g_person.centreOffset = node.local.rotate.Transpose() * (centre - node.local.translate) *
                                            (1.0f / node.local.scale);
                    g_person.measured = true;
                    g_personStatus.store(static_cast<int>(PersonStatus::Ready));
                    logger::info("DovahHub: person {:08X} {}: bound radius {:.1f}, wanted {:.1f} -> fit {:.2f}; box ({:.0f}, {:.0f}, {:.0f} x {:.0f}) {}",
                                 g_person.formId, g_person.body ? "body" : "head", radius, wanted, g_person.fit, g_item3DBox.x,
                                 g_item3DBox.y, g_item3DBox.w, g_item3DBox.h, g_personBoxVisible.load() ? "shown" : "hidden");
                } else if (g_person.frames > 120) {
                    g_personStatus.store(static_cast<int>(PersonStatus::Failed));
                    g_person.measured = true;
                }
            }
        }
        if (g_person.measured && g_person.body && ++g_person.placedFrames == 6) {
            const auto headPosition = FindBodyHeadPosition(g_person.node.get(), g_person.formId);
            logger::info("DovahHub: person {:08X} body placed: root ({:.1f}, {:.1f}, {:.1f}) scale {:.3f}, head bone {}, target ({:.1f}, {:.1f}, {:.1f}), culled {}",
                         g_person.formId, node.world.translate.x, node.world.translate.y, node.world.translate.z, node.world.scale,
                         headPosition ? std::format("({:.1f}, {:.1f}, {:.1f})", headPosition->x, headPosition->y,
                                                    headPosition->z) :
                                    std::string("none"),
                         g_item3DTarget.centre.x, g_item3DTarget.centre.y, g_item3DTarget.centre.z, node.GetAppCulled());
        }
        const bool coverBounds = g_person.measured;
        if (g_person.measured) {
            // The page's camera: yaw 90 faces them (Meridian's convention).
            constexpr float toRadians = 3.14159265f / 180.0f;
            const RE::NiMatrix3 turn(-g_personPitch.load() * toRadians, 0.0f, (g_personYaw.load() - 90.0f) * toRadians);
            const float scale = g_person.fit * std::clamp(g_personZoom.load(), 0.3f, 3.0f);
            node.local.rotate = turn * g_person.baseRotate;
            node.local.scale = scale;
            node.local.translate = g_item3DTarget.centre - node.local.rotate * (g_person.centreOffset * scale);
        }
        RE::NiUpdateData data{};
        if (g_person.body || g_person.liveHead) {
            // Moving the preview must update the entire copied skeleton,
            // including branches marked for selective updates in the world.
            data.flags.set(RE::NiUpdateData::Flag::kDirty, RE::NiUpdateData::Flag::kDisableCollision);
        }
        g_person.parent->Update(data);
        if (g_person.body || g_person.liveHead) {
            // Reassert after copied controllers, including the OnVisible
            // opt-out: the renderer's culling pass follows this update.
            HoldPreviewFades(g_person.fades);
        }
        // A skinned piece's bound stays where the mesh was authored, not where its bones put it. Once
        // the person is scaled up to fill the box, that bound can fall outside the camera and the
        // piece is skipped, so every bound in the copy is set to the box's sphere after the update.
        if (coverBounds) {
            const float cover = (std::max)(TargetRadiusUnits(g_person.body) * 2.0f, 1.0f);
            const bool copied = (g_person.body && !g_person.creature) || g_person.liveHead;
            RE::BSVisit::TraverseScenegraphObjects(g_person.node.get(), [cover, copied](RE::NiAVObject* a_object) {
                if (copied) ClearPreviewCullCache(*a_object);
                a_object->worldBound.center = g_item3DTarget.centre;
                a_object->worldBound.radius = cover;
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }
    }

    // Portraits: the box copied out of the frame right after the game draws
    // it (before PrismaUI's page), saved as a PNG by miniz on a worker.
    struct PortraitRequest
    {
        bool pending = false;
        std::uint32_t formId = 0;
        std::string name;
        int frames = 0;
        bool card = false;  // the Character card's picture, not a portrait
        std::uint64_t generation = 0;
    };
    PortraitRequest g_portraitRequest;  // game thread

    bool PortraitCapturePending() { return g_portraitRequest.pending; }

    void SendPortraitSaved(std::uint32_t a_formId, std::string_view a_name, std::string_view a_reason);

    // A card picture goes back to the card, never into a portrait.
    void SendCardPicture(std::string_view a_name, std::string_view a_reason)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        const std::string picture = a_name.empty() ? std::string("null") : EscapeJavaScriptString("portraits/" + std::string(a_name));
        const std::string script = std::format("window.dovahhubCardPictureSaved && window.dovahhubCardPictureSaved({{\"picture\":{},\"reason\":{}}});",
            picture, EscapeJavaScriptString(std::string(a_reason)));
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    void ReplyPortrait(const PortraitRequest& a_request, std::string_view a_name, std::string_view a_reason)
    {
        if (a_request.card) {
            SendCardPicture(a_name, a_reason);
        } else {
            SendPortraitSaved(a_request.formId, a_name, a_reason);
        }
    }

    void CapturePortraitIfAsked()
    {
        if (!g_portraitRequest.pending) {
            return;
        }
        if (g_portraitRequest.generation != g_characterGeneration.load()) {
            g_portraitRequest = PortraitRequest{};
            return;
        }
        const bool ready = g_person.measured && g_personStatus.load() == static_cast<int>(PersonStatus::Ready) &&
                           g_personBoxVisible.load() && g_item3DBox.valid && g_item3DBox.w >= 64 && g_item3DBox.h >= 64;
        if (!ready || ++g_portraitRequest.frames < 4) {
            if (!ready && ++g_portraitRequest.frames > 600) {
                const auto failed = g_portraitRequest;
                g_portraitRequest = PortraitRequest{};
                ReplyPortrait(failed, {}, "failed");
            }
            return;
        }
        const auto request = g_portraitRequest;
        g_portraitRequest = PortraitRequest{};
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        auto* context = renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context) : nullptr;
        ID3D11RenderTargetView* target = nullptr;
        if (context) {
            context->OMGetRenderTargets(1, &target, nullptr);
        }
        ID3D11Resource* resource = nullptr;
        if (target) {
            target->GetResource(&resource);
            target->Release();
        }
        ID3D11Texture2D* texture = nullptr;
        if (!resource || FAILED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) || !texture) {
            if (resource) resource->Release();
            ReplyPortrait(request, {}, "failed");
            return;
        }
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        const int format = static_cast<int>(desc.Format);
        const bool rgba8 = format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        const bool bgra8 = format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        const bool rgb10 = format == DXGI_FORMAT_R10G10B10A2_UNORM;
        const double sx = desc.Width / g_item3DBox.viewW, sy = desc.Height / g_item3DBox.viewH;
        const UINT left = static_cast<UINT>(std::clamp(std::floor(g_item3DBox.x * sx), 0.0, desc.Width - 1.0));
        const UINT top = static_cast<UINT>(std::clamp(std::floor(g_item3DBox.y * sy), 0.0, desc.Height - 1.0));
        const UINT right = static_cast<UINT>(std::clamp(std::ceil((g_item3DBox.x + g_item3DBox.w) * sx), left + 1.0, static_cast<double>(desc.Width)));
        const UINT bottom = static_cast<UINT>(std::clamp(std::ceil((g_item3DBox.y + g_item3DBox.h) * sy), top + 1.0, static_cast<double>(desc.Height)));
        const UINT width = right - left, height = bottom - top;
        ID3D11Device* device = nullptr;
        ID3D11Texture2D* staging = nullptr;
        if (desc.SampleDesc.Count == 1 && (rgba8 || bgra8 || rgb10)) {
            context->GetDevice(&device);
            D3D11_TEXTURE2D_DESC copyDesc{};
            copyDesc.Width = width;
            copyDesc.Height = height;
            copyDesc.MipLevels = 1;
            copyDesc.ArraySize = 1;
            copyDesc.Format = desc.Format;
            copyDesc.SampleDesc.Count = 1;
            copyDesc.Usage = D3D11_USAGE_STAGING;
            copyDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (device) {
                device->CreateTexture2D(&copyDesc, nullptr, &staging);
            }
        }
        std::vector<std::uint8_t> rgba;
        if (staging) {
            const D3D11_BOX region{ left, top, 0, right, bottom, 1 };
            context->CopySubresourceRegion(staging, 0, 0, 0, 0, resource, 0, &region);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
                rgba.resize(static_cast<std::size_t>(width) * height * 4);
                for (UINT y = 0; y < height; ++y) {
                    const auto* row = static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch;
                    auto* out = rgba.data() + static_cast<std::size_t>(y) * width * 4;
                    for (UINT x = 0; x < width; ++x) {
                        const auto* p = row + x * 4;
                        if (rgb10) {
                            const std::uint32_t v = p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
                            out[x * 4 + 0] = static_cast<std::uint8_t>((v & 0x3FF) >> 2);
                            out[x * 4 + 1] = static_cast<std::uint8_t>(((v >> 10) & 0x3FF) >> 2);
                            out[x * 4 + 2] = static_cast<std::uint8_t>(((v >> 20) & 0x3FF) >> 2);
                        } else if (rgba8) {
                            out[x * 4 + 0] = p[0], out[x * 4 + 1] = p[1], out[x * 4 + 2] = p[2];
                        } else {
                            out[x * 4 + 0] = p[2], out[x * 4 + 1] = p[1], out[x * 4 + 2] = p[0];
                        }
                        out[x * 4 + 3] = 255;
                    }
                }
                context->Unmap(staging, 0);
            }
            staging->Release();
        }
        if (device) device->Release();
        texture->Release();
        resource->Release();
        if (rgba.empty()) {
            logger::warn("DovahHub: portrait of {:08X} not saved: frame format {} couldn't be read", request.formId, format);
            ReplyPortrait(request, {}, "failed");
            return;
        }
        const auto path = GetPortraitDirectory() / request.name;
        logger::info("DovahHub: portrait of {:08X}: {} x {} from the frame, writing {}", request.formId, width, height, request.name);
        std::thread([path, pixels = std::move(rgba), width, height, formId = request.formId, name = request.name, request]() {
            std::size_t length = 0;
            void* png = tdefl_write_image_to_png_file_in_memory_ex(pixels.data(), static_cast<int>(width), static_cast<int>(height), 4,
                                                                   &length, MZ_DEFAULT_LEVEL, MZ_FALSE);
            bool ok = false;
            if (png) {
                std::error_code error;
                std::filesystem::create_directories(path.parent_path(), error);
                std::ofstream file(path, std::ios::binary | std::ios::trunc);
                file.write(static_cast<const char*>(png), static_cast<std::streamsize>(length));
                ok = file.good();
                mz_free(png);
            }
            SKSE::GetTaskInterface()->AddTask([ok, formId, name, request]() {
                if (request.generation != g_characterGeneration.load()) return;
                if (!ok) {
                    logger::warn("DovahHub: portrait of {:08X} not written", formId);
                    ReplyPortrait(request, {}, "failed");
                    return;
                }
                if (request.card) {
                    logger::info("DovahHub: character card picture saved as {}", name);
                    SendCardPicture(name, "saved");
                    return;
                }
                g_autoPortraits.insert(name);
                StampHeadRules(name);
                BackUpPortraitFile(name);
                logger::info("DovahHub: portrait of {:08X} saved as {}", formId, name);
                SendPortraitSaved(formId, name, "saved");
            });
        }).detach();
    }

    void Game3DBeforeRender(RE::Inventory3DManager& a_manager)
    {
        ApplyItemFit(a_manager);
        UpdatePerson(a_manager);
    }

    void Game3DAfterRender(RE::Inventory3DManager& a_manager)
    {
        MeasureItemFit(a_manager);
        CapturePortraitIfAsked();
    }

    // People, Companions and Wardrobe draw with the game (see the game-3D section above); the
    // page's calls stay the same.
    void OnWebLoadPersonPortrait(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        if (!(refId >= 1.0 && refId <= 4294967295.0) || refId != std::floor(refId)) {
            SKSE::GetTaskInterface()->AddTask([]() { RemovePerson(true); });
            return;
        }
        // "head" (the default): their FaceGen head file, for anyone. "body":
        // a copy of their live 3D, so only for people loaded nearby.
        const bool fullBody = ExtractJsonStringField(a_payload, "mode") == "body";
        const auto formId = static_cast<std::uint32_t>(refId);
        g_peopleNoHead = false;
        g_personStatus.store(static_cast<int>(PersonStatus::Loading));  // at once, for the page's polls
        const auto generation = g_characterGeneration.load();
        SKSE::GetTaskInterface()->AddTask([formId, fullBody, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            logger::info("DovahHub: person {:08X} {} request: game 3D active {}", formId,
                         fullBody ? "body" : "head", g_item3DActive.load());
            if (!g_item3DActive.load()) {
                g_personStatus.store(static_cast<int>(PersonStatus::Failed));
                return;
            }
            // LiveBodyPreviews=0: no live 3D is copied this session; the head shows instead, as it does for a
            // person whose copies are used up.
            if (fullBody && !g_liveBodyPreviews.load()) {
                logger::info("DovahHub: person {:08X}: live body previews are off (LiveBodyPreviews=0); showing the head", formId);
            }
            if (!(fullBody && g_liveBodyPreviews.load() && LoadPersonBody(formId))) {
                LoadPersonHead(formId);
            }
        });
    }

    // Every save request gets an answer, so the page's portrait studio can
    // move on: the saved file, or null with why ("nohead", "failed").
    void SendPortraitSaved(std::uint32_t a_formId, std::string_view a_name, std::string_view a_reason)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        const std::string portrait = a_name.empty() ? std::string("null") : EscapeJavaScriptString("portraits/" + std::string(a_name));
        const std::string script = std::format(
            "window.dovahhubPortraitSaved && window.dovahhubPortraitSaved({{\"refId\":{},\"portrait\":{},\"reason\":{}}});",
            a_formId, portrait, EscapeJavaScriptString(std::string(a_reason)));
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // Character card picture: what the person box shows now (the Character tab's live player),
    // saved as portraits/card-player.png.
    void OnWebCardPicture(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            if (!PersonShown()) {
                SendCardPicture({}, "nomodel");
                return;
            }
            if (g_portraitRequest.pending) {
                ReplyPortrait(g_portraitRequest, {}, "failed");
            }
            g_portraitRequest = PortraitRequest{ true, 0x14, "card-player.png", 0, true, g_characterGeneration.load() };
        });
    }

    std::vector<std::uint8_t> DecodeBase64(std::string_view a_text)
    {
        static const auto table = []() {
            std::array<int, 256> t{};
            t.fill(-1);
            const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            for (int i = 0; i < 64; ++i) t[static_cast<unsigned char>(alphabet[i])] = i;
            return t;
        }();
        std::vector<std::uint8_t> out;
        out.reserve(a_text.size() * 3 / 4);
        std::uint32_t buffer = 0;
        int bits = 0;
        for (const char c : a_text) {
            if (c == '=') break;
            const int value = table[static_cast<unsigned char>(c)];
            if (value < 0) return {};  // not base64
            buffer = (buffer << 6) | static_cast<std::uint32_t>(value);
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                out.push_back(static_cast<std::uint8_t>((buffer >> bits) & 0xFF));
            }
        }
        return out;
    }

    // The finished card in base64 pieces (a PNG from the canvas, or raw RGBA when the canvas can't
    // make one). Saved as <SKSE log folder>/DovahHub/Cards/<name>-<date>.png.
    struct CardUpload { std::string id, name, format, data; int width = 0, height = 0, next = 0; std::uint64_t generation = 0; };
    CardUpload g_cardUpload;  // game thread

    void SendCardSaved(bool a_ok, std::string_view a_text)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) return;
        const auto script = std::format("window.dovahhubCardSaved && window.dovahhubCardSaved({{\"ok\":{},\"text\":{}}});",
            a_ok ? "true" : "false", EscapeJavaScriptString(std::string(a_text)));
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    void OnWebSaveCard(const char* a_payload)
    {
        const std::string payload = a_payload ? a_payload : "";
        if (payload.size() > 600 * 1024) return;
        const auto generation = g_characterGeneration.load();
        SKSE::GetTaskInterface()->AddTask([payload, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            const auto data = nlohmann::json::parse(payload, nullptr, false);
            if (!data.is_object()) return;
            const auto id = data.value("id", std::string{});
            const int index = data.value("index", -1), total = data.value("total", 0);
            if (id.empty() || index < 0 || total < 1 || total > 64 || index >= total) return;
            if (index == 0) {
                g_cardUpload = CardUpload{ id, data.value("name", std::string("Dragonborn")), data.value("format", std::string{}), {},
                    data.value("width", 0), data.value("height", 0), 0, generation };
            }
            if (g_cardUpload.id != id || g_cardUpload.next != index || g_cardUpload.generation != generation) return;  // out of order: ignore
            g_cardUpload.data += data.value("data", std::string{});
            ++g_cardUpload.next;
            if (g_cardUpload.next < total) return;
            auto upload = std::move(g_cardUpload);
            g_cardUpload = {};
            const auto cards = GetCharacterCardDirectory();
            if (cards.empty()) { SendCardSaved(false, "The SKSE log folder is unavailable."); return; }
            // A plain file name from the character's name.
            std::string stem;
            for (const char c : upload.name) {
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) stem += c;
                else if ((c == ' ' || c == '-' || c == '_') && !stem.empty() && stem.back() != '-') stem += '-';
            }
            if (stem.empty()) stem = "Dragonborn";
            if (stem.size() > 40) stem.resize(40);
            const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
            std::tm local{};
            localtime_s(&local, &now);
            char stamp[32];
            std::strftime(stamp, sizeof(stamp), "%Y-%m-%d-%H%M%S", &local);
            const auto path = cards / (stem + "-" + stamp + ".png");
            std::thread([upload = std::move(upload), path, generation]() {
                auto bytes = DecodeBase64(upload.data);
                std::vector<std::uint8_t> png;
                if (upload.format == "png" && bytes.size() > 8 && bytes[0] == 0x89 && bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G') {
                    png = std::move(bytes);
                } else if (upload.format == "rgba" && upload.width > 0 && upload.height > 0 && upload.width <= 4096 && upload.height <= 4096 &&
                           bytes.size() == static_cast<std::size_t>(upload.width) * upload.height * 4) {
                    std::size_t length = 0;
                    if (void* encoded = tdefl_write_image_to_png_file_in_memory_ex(bytes.data(), upload.width, upload.height, 4, &length, MZ_DEFAULT_LEVEL, MZ_FALSE)) {
                        png.assign(static_cast<std::uint8_t*>(encoded), static_cast<std::uint8_t*>(encoded) + length);
                        mz_free(encoded);
                    }
                }
                bool ok = false;
                auto target = path;
                if (!png.empty()) {
                    std::error_code error;
                    std::filesystem::create_directories(path.parent_path(), error);
                    // Never overwrite: a second save in the same second gets -2, -3, ...
                    FILE* file = nullptr;
                    for (int n = 1; n < 100 && !file; ++n) {
                        target = n == 1 ? path : path.parent_path() / (path.stem().wstring() + L"-" + std::to_wstring(n) + path.extension().wstring());
                        if (_wfopen_s(&file, target.c_str(), L"wbx") != 0) file = nullptr;
                    }
                    if (file) {
                        ok = std::fwrite(png.data(), 1, png.size(), file) == png.size();
                        ok = std::fclose(file) == 0 && ok;
                    }
                }
                const auto shown = target.u8string();
                SKSE::GetTaskInterface()->AddTask([ok, text = std::string(shown.begin(), shown.end()), generation]() {
                    if (generation != g_characterGeneration.load()) return;
                    logger::info("DovahHub: character card {} {}", ok ? "saved to" : "not saved:", text);
                    SendCardSaved(ok, ok ? text : std::string("The card could not be saved."));
                });
            }).detach();
        });
    }

    // Page: {refId} once a person's head is showing and they have no
    // portrait: save what the people box shows as their portrait.
    void OnWebSavePersonPortrait(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        if (!(refId >= 1.0 && refId <= 4294967295.0) || refId != std::floor(refId)) {
            return;
        }
        const auto formId = static_cast<std::uint32_t>(refId);
        const auto generation = g_characterGeneration.load();
        SKSE::GetTaskInterface()->AddTask([formId, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            const auto key = FaceGenKeyFor(RE::TESForm::LookupByID<RE::Actor>(formId));
            if (!key) {
                SendPortraitSaved(formId, {}, "nohead");
                return;
            }
            ListAutoPortraits();
            const auto name = AutoPortraitName(*key);
            if (g_autoPortraits.contains(name)) {
                SendPortraitSaved(formId, name, "saved");
                return;
            }
            if (g_portraitRequest.pending) {
                SendPortraitSaved(g_portraitRequest.formId, {}, "failed");
            }
            g_portraitRequest = PortraitRequest{ true, formId, name, 0, false, generation };
        });
    }

    // The page's 3D hole on hosts that cut it themselves: {x, y, w, h, scale}, CSS px.
    void OnWebSetCutout(const char* a_payload)
    {
        const double scale = (std::max)(1.0, ExtractJsonNumberField(a_payload, "scale").value_or(1.0));
        const auto at = [&](const char* a_field) {
            return static_cast<int>(std::lround(ExtractJsonNumberField(a_payload, a_field).value_or(0.0) * scale));
        };
        const int x = at("x"), y = at("y"), w = at("w"), h = at("h");
        if (g_viewApi && !g_viewApi->SetCutout(g_view, x, y, w, h)) {
            logger::warn("DovahHub: the UI host didn't take the 3D cutout {},{} {}x{}", x, y, w, h);
        }
    }

    void OnWebSetPeopleRect(const char* a_payload)
    {
        Item3DBox box;
        box.x = ExtractJsonNumberField(a_payload, "x").value_or(0.0);
        box.y = ExtractJsonNumberField(a_payload, "y").value_or(0.0);
        box.w = ExtractJsonNumberField(a_payload, "width").value_or(0.0);
        box.h = ExtractJsonNumberField(a_payload, "height").value_or(0.0);
        box.viewW = ExtractJsonNumberField(a_payload, "viewW").value_or(0.0);
        box.viewH = ExtractJsonNumberField(a_payload, "viewH").value_or(0.0);
        const bool visible = ExtractJsonBoolField(a_payload, "visible", false);
        box.valid = box.w > 4 && box.h > 4 && box.viewW > 0 && box.viewH > 0 && IsSaneScreenValue(box.x) && IsSaneScreenValue(box.y);
        // The page asks for no backdrop so the person stands over the (blurred) world like the item
        // does; older pages still get one. The colour is for saving a portrait.
        box.paintBackdrop = ExtractJsonBoolField(a_payload, "backdrop", true);
        if (const auto shade = ExtractJsonNumberField(a_payload, "shade"); shade && std::isfinite(*shade)) {
            box.shade = static_cast<float>(std::clamp(*shade, 0.0, 0.95));
        }
        ReadBackdropColour(a_payload, box);
        if (visible && box.valid) {
            g_peopleSurfaceSize.store((std::min)(box.w, box.h));
        }
        SKSE::GetTaskInterface()->AddTask([box, visible]() {
            g_personBox = box;
            g_personBoxVisible.store(visible && box.valid);
            if (PersonShown() && visible && box.valid) {
                g_item3DBox = box;
                PlaceNativeItem3D();
            }
        });
    }

    void OnWebSetPeopleCamera(const char* a_payload)
    {
        const auto yaw = ExtractJsonNumberField(a_payload, "yawDegrees");
        const auto pitch = ExtractJsonNumberField(a_payload, "pitchDegrees");
        const auto distance = ExtractJsonNumberField(a_payload, "distanceScale");
        if (yaw && std::isfinite(*yaw)) {
            g_personYaw.store(static_cast<float>(*yaw));
        }
        if (pitch && std::isfinite(*pitch)) {
            g_personPitch.store(static_cast<float>(std::clamp(*pitch, -80.0, 80.0)));
        }
        if (distance && std::isfinite(*distance) && *distance > 0.0) {
            g_personZoom.store(static_cast<float>(1.0 / std::clamp(*distance, 0.5, 2.0)));
        }
    }

    void OnWebGetPeopleStatus(const char* a_payload)
    {
        const char* statusName = "Loading";
        if (g_peopleNoHead.load()) {
            statusName = "NoHead";
        } else {
            switch (static_cast<PersonStatus>(g_personStatus.load())) {
            case PersonStatus::Ready: statusName = "Ready"; break;
            case PersonStatus::Failed: statusName = "Failed"; break;
            case PersonStatus::Empty: statusName = "Empty"; break;
            default: statusName = "Loading"; break;
            }
        }
        SendSurfaceStatus("dovahhubPeopleStatus", a_payload, statusName);
    }

    // --- Freeze probe. In-game freezes looked like the game waiting forever to write-lock the
    // player's extra-data lock while a reader was never released. This reads that lock's two
    // words raw (writer thread id; reader count + kLockWrite) so the log names the step that left
    // a reader behind. CommonLib keeps ExtraDataList::GetLock private, so the offset mirrors it
    // (+0x18 on AE 1.6.629+, +0x10 before). A single non-zero reading proves nothing; a leak is a
    // count that stays up across later steps. ---
    struct ExtraLockState
    {
        std::uint32_t writerThread;
        std::uint32_t readers;
        bool writeLocked;
    };

    std::optional<ExtraLockState> ReadPlayerExtraLock()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return std::nullopt;
        }
        const std::uintptr_t offset =
            REL::Module::get().version().compare(SKSE::RUNTIME_SSE_1_6_629) == std::strong_ordering::less ? 0x10 : 0x18;
        const auto* words = reinterpret_cast<const volatile std::uint32_t*>(
            reinterpret_cast<std::uintptr_t>(&player->extraList) + offset);
        const std::uint32_t lock = words[1];
        return ExtraLockState{ words[0], lock & RE::BSReadWriteLock::kLockCountMask,
            (lock & RE::BSReadWriteLock::kLockWrite) != 0 };
    }

    // --- Lock tracer (debug). The freezes all leave one reader on the player's extra-data lock
    // that's never released, until Actor::EndInterruptPackage waits on it forever. A snapshot
    // can't name the reader, so every read-lock of that lock is recorded as it happens (thread,
    // time, prior lock word, short call stack) in a ring buffer. When the lock watch sees it held
    // for 2 s, the acquire that found it free and everything after is logged as module+offset;
    // the first is the leaker.
    // Hook: BSReadWriteLock::LockForRead (66976 / 68233) starts `push rdi; sub rsp, 20h;
    // mov rdi, rcx` (9 bytes, checked before patching). Those bytes move to a gateway that jumps
    // back past them; a 5-byte jmp at the start goes through a stub to HookedLockForRead.
    // UnlockForRead is an inlined `lock dec`, so releases can't be traced. Off unless [Debug] LockTracer=true
    // in DovahHub.ini turns it off.
    std::filesystem::path GetSettingsPath();  // below

    struct LockTraceEntry
    {
        std::uint64_t tick = 0;
        std::uint32_t thread = 0;
        std::uint32_t before = 0;
        std::uint16_t frames = 0;
        void* stack[14]{};
    };
    constexpr std::size_t kLockTraceSize = 8192;
    LockTraceEntry* g_lockTrace = nullptr;
    std::atomic<std::uint64_t> g_lockTraceNext{ 0 };
    std::atomic<std::uintptr_t> g_tracedLock{ 0 };
    using LockForReadFn = void (*)(RE::BSReadWriteLock*);
    LockForReadFn g_lockForReadGateway = nullptr;

    void HookedLockForRead(RE::BSReadWriteLock* a_lock)
    {
        if (g_lockTrace && reinterpret_cast<std::uintptr_t>(a_lock) == g_tracedLock.load(std::memory_order_relaxed)) {
            const auto slot = g_lockTraceNext.fetch_add(1, std::memory_order_relaxed);
            auto& entry = g_lockTrace[slot % kLockTraceSize];
            entry.tick = GetTickCount64();
            entry.thread = GetCurrentThreadId();
            entry.before = reinterpret_cast<const volatile std::uint32_t*>(a_lock)[1];
            entry.frames = RtlCaptureStackBackTrace(1, 14, entry.stack, nullptr);
        }
        g_lockForReadGateway(a_lock);
    }

    bool LockTracerWanted()
    {
        std::ifstream file(GetSettingsPath());
        std::string line;
        while (std::getline(file, line)) {
            line.erase(std::remove_if(line.begin(), line.end(), [](unsigned char c) { return std::isspace(c); }), line.end());
            std::transform(line.begin(), line.end(), line.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (line == "locktracer=true" || line == "locktracer=1") {
                return true;
            }
        }
        return false;
    }

    void InstallLockTracer()
    {
        if (!LockTracerWanted()) {
            logger::info("DovahHub: lock tracer off (LockTracer=true in DovahHub.ini turns it on)");
            return;
        }
        static constexpr std::uint8_t kPrologue[] = { 0x40, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xF9 };
        REL::Relocation<std::uintptr_t> target{ RELOCATION_ID(66976, 68233) };
        const auto address = target.address();
        if (std::memcmp(reinterpret_cast<const void*>(address), kPrologue, sizeof(kPrologue)) != 0) {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(address);
            logger::warn("DovahHub: lock tracer not installed: LockForRead starts {:02X} {:02X} {:02X} {:02X} {:02X}, not as expected (another mod's hook?)",
                         bytes[0], bytes[1], bytes[2], bytes[3], bytes[4]);
            return;
        }
        g_lockTrace = new (std::nothrow) LockTraceEntry[kLockTraceSize];
        if (!g_lockTrace) {
            return;
        }
        SKSE::AllocTrampoline(64);
        auto& trampoline = SKSE::GetTrampoline();
        // gateway: the 9 moved bytes, then jmp [rip] to address + 9
        auto* gateway = static_cast<std::uint8_t*>(trampoline.allocate(sizeof(kPrologue) + 14));
        std::memcpy(gateway, kPrologue, sizeof(kPrologue));
        gateway[9] = 0xFF;
        gateway[10] = 0x25;
        std::memset(gateway + 11, 0, 4);
        const std::uint64_t resume = address + sizeof(kPrologue);
        std::memcpy(gateway + 15, &resume, 8);
        // stub: jmp [rip] to the hook (DovahHub.dll may be far away)
        auto* stub = static_cast<std::uint8_t*>(trampoline.allocate(14));
        stub[0] = 0xFF;
        stub[1] = 0x25;
        std::memset(stub + 2, 0, 4);
        const auto hook = reinterpret_cast<std::uint64_t>(&HookedLockForRead);
        std::memcpy(stub + 6, &hook, 8);
        const auto disp = reinterpret_cast<std::intptr_t>(stub) - static_cast<std::intptr_t>(address + 5);
        if (disp < INT32_MIN || disp > INT32_MAX) {
            logger::warn("DovahHub: lock tracer not installed: trampoline out of range");
            return;
        }
        g_lockForReadGateway = reinterpret_cast<LockForReadFn>(gateway);
        // jmp rel32 to the stub, then int3 over the rest of the moved bytes
        std::uint8_t patch[9] = { 0xE9, 0, 0, 0, 0, 0xCC, 0xCC, 0xCC, 0xCC };
        const auto rel = static_cast<std::int32_t>(disp);
        std::memcpy(patch + 1, &rel, 4);
        REL::safe_write(address, patch, sizeof(patch));
        logger::info("DovahHub: lock tracer installed on LockForRead at SkyrimSE+{:X} (LockTracer=true in DovahHub.ini)",
                     address - REL::Module::get().base());
    }

    std::string ModuleAndOffset(const void* a_address)
    {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                static_cast<LPCWSTR>(a_address), &module) || !module) {
            return std::format("{}", a_address);
        }
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(module, path, MAX_PATH);
        const auto name = std::filesystem::path(path).filename().string();
        return std::format("{}+{:X}", name, reinterpret_cast<std::uintptr_t>(a_address) - reinterpret_cast<std::uintptr_t>(module));
    }

    // From the lock watch thread, once per stuck hold.
    void DumpLockTrace()
    {
        if (!g_lockTrace || !g_lockForReadGateway) {
            return;
        }
        const auto end = g_lockTraceNext.load();
        const auto floor = end > kLockTraceSize ? end - kLockTraceSize : 0;
        std::optional<std::uint64_t> start;
        for (auto i = end; i > floor; --i) {
            const auto& entry = g_lockTrace[(i - 1) % kLockTraceSize];
            if ((entry.before & RE::BSReadWriteLock::kLockCountMask) == 0 && (entry.before & RE::BSReadWriteLock::kLockWrite) == 0) {
                start = i - 1;
                break;
            }
        }
        if (!start) {
            logger::warn("DovahHub: lock tracer: no recorded read-lock found the lock free ({} recorded)", end);
            return;
        }
        const auto nowTick = GetTickCount64();
        SYSTEMTIME now{};
        GetLocalTime(&now);
        logger::warn("DovahHub: lock tracer: {} read-lock(s) since the player lock was last seen free; the first is the likely leaker",
                     end - *start);
        for (auto i = *start; i < end && i < *start + 24; ++i) {
            const auto& entry = g_lockTrace[i % kLockTraceSize];
            const auto ago = nowTick - entry.tick;
            std::string frames;
            for (std::uint16_t f = 0; f < entry.frames && f < 14; ++f) {
                frames += (f ? " <- " : "") + ModuleAndOffset(entry.stack[f]);
            }
            logger::warn("DovahHub: lock tracer: #{} {} ms before {:02}:{:02}:{:02}, thread {}, lock word before {:X}: {}",
                         i - *start, ago, now.wHour, now.wMinute, now.wSecond, entry.thread, entry.before, frames);
        }
    }

    // --- Lock watch. Some freezes came minutes after a clean close with the lock free at close
    // (a leaked reader). A background thread samples the same two words every 250 ms (plain
    // reads, no engine calls or locks) and logs only holds that last: when first seen (local time,
    // to match other logs), reminders while it lasts, and the release. Brief holds are normal. ---
    void StartPlayerLockWatch()
    {
        static std::atomic_bool started{ false };
        if (started.exchange(true)) {
            return;
        }
        std::thread([]() {
            using namespace std::chrono;
            constexpr auto kSample = milliseconds(250);
            constexpr auto kReportAfter = seconds(2);
            constexpr auto kHeartbeat = minutes(5);

            std::optional<steady_clock::time_point> heldSince;
            SYSTEMTIME heldSinceLocal{};
            bool reported = false;
            seconds nextReminder{ 10 };
            auto lastHeartbeat = steady_clock::now();
            logger::info("DovahHub: lock watch started (player extra lock, sampled every 250 ms)");

            for (;;) {
                std::this_thread::sleep_for(kSample);
                const auto now = steady_clock::now();
                const auto state = ReadPlayerExtraLock();
                const bool held = state && (state->readers != 0 || state->writeLocked);
                if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    const std::uintptr_t offset =
                        REL::Module::get().version().compare(SKSE::RUNTIME_SSE_1_6_629) == std::strong_ordering::less ? 0x10 : 0x18;
                    g_tracedLock.store(reinterpret_cast<std::uintptr_t>(&player->extraList) + offset, std::memory_order_relaxed);
                }

                if (held) {
                    if (!heldSince) {
                        heldSince = now;
                        GetLocalTime(&heldSinceLocal);
                        reported = false;
                        nextReminder = seconds(10);
                    }
                    const auto heldFor = duration_cast<milliseconds>(now - *heldSince);
                    if (!reported && heldFor >= kReportAfter) {
                        reported = true;
                        logger::warn("DovahHub: lock watch: player extra lock HELD since {:02}:{:02}:{:02}.{:03} ({} ms so far; readers {}, write {}, writer thread {})",
                            heldSinceLocal.wHour, heldSinceLocal.wMinute, heldSinceLocal.wSecond, heldSinceLocal.wMilliseconds,
                            heldFor.count(), state->readers, state->writeLocked, state->writerThread);
                        DumpLockTrace();
                    } else if (reported && heldFor >= nextReminder) {
                        logger::warn("DovahHub: lock watch: player extra lock still HELD after {} s (since {:02}:{:02}:{:02}; readers {}, write {}, writer thread {})",
                            duration_cast<seconds>(heldFor).count(), heldSinceLocal.wHour, heldSinceLocal.wMinute, heldSinceLocal.wSecond,
                            state->readers, state->writeLocked, state->writerThread);
                        nextReminder = nextReminder < seconds(60) ? (nextReminder == seconds(10) ? seconds(30) : seconds(60)) : nextReminder + seconds(60);
                    }
                } else if (heldSince) {
                    if (reported) {
                        logger::info("DovahHub: lock watch: player extra lock released after {} ms",
                            duration_cast<milliseconds>(now - *heldSince).count());
                    }
                    heldSince.reset();
                }

                if (now - lastHeartbeat >= kHeartbeat) {
                    lastHeartbeat = now;
                    logger::info("DovahHub: lock watch alive (player extra lock {})", held ? "held" : "free");
                }
            }
        }).detach();
    }

    // Logs every call (the open task); with a_onlyIfHeld, only a held lock
    // (the loot sink, which runs on every item the player receives).
    void LogPlayerExtraLock(const char* a_step, bool a_onlyIfHeld = false)
    {
        const auto state = ReadPlayerExtraLock();
        if (!state) {
            return;
        }
        const bool held = state->readers != 0 || state->writeLocked;
        if (a_onlyIfHeld && !held) {
            return;
        }
        if (held) {
            logger::warn("DovahHub: freeze probe after {}: player extra lock HELD (readers {}, write {}, writer thread {}, this thread {})",
                a_step, state->readers, state->writeLocked, state->writerThread, GetCurrentThreadId());
        } else {
            logger::info("DovahHub: freeze probe after {}: player extra lock free", a_step);
        }
    }

    // --- Loot. A session-only history of what entered the player's inventory, from
    // TESContainerChangedEvent (newContainer == player). The source is only what the event
    // reports: the container/actor it came from, or a world reference picked up. Anything else
    // (rewards, crafting, script AddItem) is "source not reported". Cleared on every load. ---
    struct LootEvent
    {
        std::uint64_t sequence;
        RE::FormID baseId;
        std::string name;
        std::int32_t count;
        int categoryRank;
        const char* sourceKind; // picked | harvested | container | looted | actor | unknown
        std::string sourceName;
        std::string location;
        std::string day;        // in-game date, e.g. "Morndas, 17th of Last Seed"
        std::string time;       // in-game clock, e.g. "10:42 PM"
        std::int32_t dayIndex;  // whole in-game days passed, for grouping
        std::chrono::steady_clock::time_point recordedAt;
    };

    constexpr std::size_t kMaxLootEvents = 1000;
    std::mutex g_lootMutex;
    std::deque<LootEvent> g_lootEvents;
    std::uint64_t g_lootSequence = 0;
    std::uint64_t g_lootDropped = 0;

    // World pickups: the container-changed event carries no source (oldContainer 0, no reference),
    // but the activation event names the player and object, so the two are paired by base object
    // within a few seconds, in either order. Guarded by g_lootMutex.
    struct RecentActivation
    {
        RE::FormID baseId;
        std::chrono::steady_clock::time_point at;
    };
    constexpr auto kPickupMatchWindow = std::chrono::seconds(3);
    std::deque<RecentActivation> g_recentActivations;

    // Harvesting a plant also gives an item with no source, and the activated object isn't the
    // item. Keep the plant's name for the same window; one harvest can give several items.
    struct RecentHarvest
    {
        std::string name;
        std::chrono::steady_clock::time_point at;
    };
    std::deque<RecentHarvest> g_recentHarvests;

    std::optional<std::string> RecentHarvestName()
    {
        const auto now = std::chrono::steady_clock::now();
        const std::lock_guard lock{ g_lootMutex };
        while (!g_recentHarvests.empty() && now - g_recentHarvests.front().at > kPickupMatchWindow) {
            g_recentHarvests.pop_front();
        }
        if (g_recentHarvests.empty()) {
            return std::nullopt;
        }
        return g_recentHarvests.back().name;
    }

    // Consumes a matching recent activation, if any.
    bool TakeRecentActivation(RE::FormID baseId)
    {
        const auto now = std::chrono::steady_clock::now();
        const std::lock_guard lock{ g_lootMutex };
        while (!g_recentActivations.empty() && now - g_recentActivations.front().at > kPickupMatchWindow) {
            g_recentActivations.pop_front();
        }
        for (auto it = g_recentActivations.begin(); it != g_recentActivations.end(); ++it) {
            if (it->baseId == baseId) {
                g_recentActivations.erase(it);
                return true;
            }
        }
        return false;
    }

    void ResetLootHistory(const char* reason)
    {
        const std::lock_guard lock{ g_lootMutex };
        g_lootEvents.clear();
        g_recentActivations.clear();
        g_recentHarvests.clear();
        g_lootSequence = 0;
        g_lootDropped = 0;
        logger::info("DovahHub: loot history cleared ({})", reason);
    }

    void RecordLoot(const RE::TESContainerChangedEvent& a_event, RE::PlayerCharacter* player)
    {
        auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(a_event.baseObj);
        if (!object) {
            return;
        }
        // Unnamed objects are script tokens/markers the game never shows as
        // items, not loot.
        const char* name = object->GetName();
        if (!name || name[0] == '\0') {
            return;
        }
        // Nor is a body's own armour a body mod puts in the inventory (a genital cover, a skin).
        if (const auto* armor = object->As<RE::TESObjectARMO>(); armor && IsBodyArmor(armor)) {
            return;
        }

        LootEvent entry{};
        entry.baseId = object->GetFormID();
        entry.name = name;
        entry.count = a_event.itemCount;
        entry.categoryRank = InventoryCategoryRank(object);
        entry.sourceKind = "unknown";

        if (a_event.oldContainer != 0) {
            if (auto* source = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_event.oldContainer)) {
                if (const char* sourceName = source->GetDisplayFullName(); sourceName && sourceName[0] != '\0') {
                    entry.sourceName = sourceName;
                }
                if (auto* actor = source->As<RE::Actor>()) {
                    entry.sourceKind = actor->IsDead() ? "looted" : "actor";
                } else {
                    entry.sourceKind = "container";
                }
            }
        } else if (a_event.reference || TakeRecentActivation(entry.baseId)) {
            entry.sourceKind = "picked";
        } else if (auto harvested = RecentHarvestName()) {
            entry.sourceKind = "harvested";
            entry.sourceName = std::move(*harvested);
        }

        if (auto* location = player->GetCurrentLocation()) {
            if (const char* locationName = location->GetName(); locationName && locationName[0] != '\0') {
                entry.location = locationName;
            }
        }

        if (auto* calendar = RE::Calendar::GetSingleton()) {
            entry.day = FormatGameDate(*calendar);
            entry.time = FormatGameClock(calendar->GetHour());
            entry.dayIndex = static_cast<std::int32_t>(calendar->GetDaysPassed());
        }

        entry.recordedAt = std::chrono::steady_clock::now();
        const std::lock_guard lock{ g_lootMutex };
        entry.sequence = ++g_lootSequence;
        g_lootEvents.push_back(std::move(entry));
        if (g_lootEvents.size() > kMaxLootEvents) {
            g_lootEvents.pop_front();
            ++g_lootDropped;
        }
    }

    class LootSink final : public RE::BSTEventSink<RE::TESContainerChangedEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESContainerChangedEvent* a_event,
            RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
        {
            if (!a_event || a_event->itemCount <= 0) {
                return RE::BSEventNotifyControl::kContinue;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || a_event->newContainer != player->GetFormID() ||
                a_event->oldContainer == a_event->newContainer) {
                return RE::BSEventNotifyControl::kContinue;
            }
            RecordLoot(*a_event, player);
            LogPlayerExtraLock("loot record", true);
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    class ActivateSink final : public RE::BSTEventSink<RE::TESActivateEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESActivateEvent* a_event,
            RE::BSTEventSource<RE::TESActivateEvent>*) override
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!a_event || !player || !a_event->objectActivated || a_event->actionRef.get() != player) {
                return RE::BSEventNotifyControl::kContinue;
            }
            auto* base = a_event->objectActivated->GetBaseObject();
            if (base && (base->Is(RE::FormType::Flora) || base->Is(RE::FormType::Tree))) {
                const char* plant = a_event->objectActivated->GetDisplayFullName();
                std::string plantName = plant && *plant ? plant : (base->GetName() ? base->GetName() : "");
                const auto now = std::chrono::steady_clock::now();
                const std::lock_guard lock{ g_lootMutex };
                // The harvest may already be recorded (either order).
                for (auto it = g_lootEvents.rbegin(); it != g_lootEvents.rend() && now - it->recordedAt <= kPickupMatchWindow; ++it) {
                    if (std::string_view(it->sourceKind) == "unknown") {
                        it->sourceKind = "harvested";
                        it->sourceName = plantName;
                    }
                }
                g_recentHarvests.push_back({ std::move(plantName), now });
                while (g_recentHarvests.size() > 16) {
                    g_recentHarvests.pop_front();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
            // Loose items only -- chests, bodies and people already name
            // themselves as the container-changed event's oldContainer.
            if (!base || !base->IsInventoryObject()) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const auto baseId = base->GetFormID();
            const auto now = std::chrono::steady_clock::now();
            const std::lock_guard lock{ g_lootMutex };
            // The pickup may already have been recorded (event order isn't
            // guaranteed): upgrade it rather than wait for another one.
            if (!g_lootEvents.empty()) {
                auto& last = g_lootEvents.back();
                if (last.baseId == baseId && std::string_view(last.sourceKind) == "unknown" && now - last.recordedAt <= kPickupMatchWindow) {
                    last.sourceKind = "picked";
                    return RE::BSEventNotifyControl::kContinue;
                }
            }
            g_recentActivations.push_back({ baseId, now });
            while (g_recentActivations.size() > 16) {
                g_recentActivations.pop_front();
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // "Best currently held": the damage and armour rating the game shows for each carried item
    // (PlayerCharacter::GetDamage / GetArmorValue, with smithing, perks and skill), compared within
    // one class/slot. Base record values ranked badly (a modded dagger beat Dawnbreaker).
    struct BestHeld
    {
        std::string name;
        std::string kind;
        float value = -1.0f;
        std::int32_t count = 0;
        bool equipped = false;
    };

    void ConsiderBest(BestHeld& best, const std::string& name, const char* kind, float value, std::int32_t count, bool equipped)
    {
        bool better = best.name.empty() || value > best.value;
        if (!better && value == best.value) {
            // Ties: the one being worn, then alphabetical, so the pick is stable.
            better = (equipped && !best.equipped) || (equipped == best.equipped && name < best.name);
        }
        if (better) {
            best = BestHeld{ name, kind, value, count, equipped };
        }
    }

    const char* WeaponKindName(const RE::TESObjectWEAP* weapon)
    {
        switch (weapon->GetWeaponType()) {
        case RE::WEAPON_TYPE::kOneHandSword:
            return "Sword";
        case RE::WEAPON_TYPE::kOneHandDagger:
            return "Dagger";
        case RE::WEAPON_TYPE::kOneHandAxe:
            return "War Axe";
        case RE::WEAPON_TYPE::kOneHandMace:
            return "Mace";
        case RE::WEAPON_TYPE::kTwoHandSword:
            return "Greatsword";
        case RE::WEAPON_TYPE::kTwoHandAxe:
            // Battleaxes and warhammers share one animation type; the
            // vanilla weapon-type keyword tells them apart.
            return weapon->HasKeywordString("WeapTypeWarhammer") ? "Warhammer" : "Battleaxe";
        case RE::WEAPON_TYPE::kBow:
            return "Bow";
        case RE::WEAPON_TYPE::kCrossbow:
            return "Crossbow";
        default:
            return "";
        }
    }

    void RefreshLoot(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: loot send failed because the Meridian view is invalid");
            return;
        }

        const auto museum = BuildMuseumStates();
        std::vector<LootEvent> events;
        std::uint64_t dropped = 0;
        {
            const std::lock_guard lock{ g_lootMutex };
            events.assign(g_lootEvents.begin(), g_lootEvents.end());
            dropped = g_lootDropped;
        }

        // Fixed slot order, matching the page: one-handed, two-handed,
        // ranged, shield, head, body, hands, feet.
        BestHeld best[8];
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            std::optional<InventoryMap> ownInventory;
            for (const auto& [object, entry] : InventoryOf(player, sharedInventory, ownInventory)) {
                if (!object || entry.first <= 0 || !entry.second) {
                    continue;
                }
                const char* displayName = entry.second->GetDisplayName();
                if (!displayName || displayName[0] == '\0') {
                    continue;
                }
                const std::string name = displayName;
                const bool equipped = entry.second->IsWorn();

                if (const auto* weapon = object->As<RE::TESObjectWEAP>()) {
                    if (weapon->weaponData.flags.any(RE::TESObjectWEAP::Data::Flag::kNonPlayable) || weapon->IsBound()) {
                        continue;
                    }
                    int slot = -1;
                    switch (weapon->GetWeaponType()) {
                    case RE::WEAPON_TYPE::kOneHandSword:
                    case RE::WEAPON_TYPE::kOneHandDagger:
                    case RE::WEAPON_TYPE::kOneHandAxe:
                    case RE::WEAPON_TYPE::kOneHandMace:
                        slot = 0;
                        break;
                    case RE::WEAPON_TYPE::kTwoHandSword:
                    case RE::WEAPON_TYPE::kTwoHandAxe:
                        slot = 1;
                        break;
                    case RE::WEAPON_TYPE::kBow:
                    case RE::WEAPON_TYPE::kCrossbow:
                        slot = 2;
                        break;
                    default:
                        break; // unarmed, staffs: no base-damage class here
                    }
                    if (slot >= 0) {
                        ConsiderBest(best[slot], name, WeaponKindName(weapon), player->GetDamage(entry.second.get()), entry.first, equipped);
                    }
                    continue;
                }

                if (auto* armor = object->As<RE::TESObjectARMO>()) {
                    if (IsBodyArmor(armor)) {
                        continue;
                    }
                    // Clothing and jewellery have no armour rating, so they never count as "best".
                    if (!(armor->GetArmorRating() > 0.0f)) {
                        continue;
                    }
                    const float rating = player->GetArmorValue(entry.second.get());
                    if (armor->IsShield()) {
                        ConsiderBest(best[3], name, "Shield", rating, entry.first, equipped);
                        continue;
                    }
                    using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
                    if (armor->HasPartOf(Slot::kHead) || armor->HasPartOf(Slot::kHair)) {
                        ConsiderBest(best[4], name, "Head", rating, entry.first, equipped);
                    }
                    if (armor->HasPartOf(Slot::kBody)) {
                        ConsiderBest(best[5], name, "Body", rating, entry.first, equipped);
                    }
                    if (armor->HasPartOf(Slot::kHands)) {
                        ConsiderBest(best[6], name, "Hands", rating, entry.first, equipped);
                    }
                    if (armor->HasPartOf(Slot::kFeet)) {
                        ConsiderBest(best[7], name, "Feet", rating, entry.first, equipped);
                    }
                }
            }
        } else {
            logger::warn("DovahHub: best-held unavailable because the player reference is unavailable");
        }

        std::string script = "window.dovahhubSetLoot({\"events\":[";
        for (std::size_t i = 0; i < events.size(); ++i) {
            const auto& event = events[i];
            if (i) {
                script.push_back(',');
            }
            script += "{\"seq\":";
            script += std::to_string(event.sequence);
            script += ",\"formId\":";
            script += EscapeJavaScriptString(HexFormId(event.baseId));
            script += ",\"museum\":";
            script += MuseumStateJson(museum, event.baseId);
            script += ",\"name\":";
            script += EscapeJavaScriptString(event.name);
            script += ",\"count\":";
            script += std::to_string(event.count);
            script += ",\"category\":";
            script += EscapeJavaScriptString(InventoryCategoryLabel(event.categoryRank));
            script += ",\"source\":";
            script += EscapeJavaScriptString(event.sourceKind);
            script += ",\"sourceName\":";
            script += EscapeJavaScriptString(event.sourceName);
            script += ",\"location\":";
            script += EscapeJavaScriptString(event.location);
            script += ",\"day\":";
            script += EscapeJavaScriptString(event.day);
            script += ",\"time\":";
            script += EscapeJavaScriptString(event.time);
            script += ",\"dayIndex\":";
            script += std::to_string(event.dayIndex);
            script += '}';
        }
        script += "],\"dropped\":";
        script += std::to_string(dropped);
        script += ",\"best\":[";
        for (std::size_t i = 0; i < std::size(best); ++i) {
            if (i) {
                script.push_back(',');
            }
            if (best[i].name.empty()) {
                script += "null";
                continue;
            }
            script += "{\"name\":";
            script += EscapeJavaScriptString(best[i].name);
            script += ",\"kind\":";
            script += EscapeJavaScriptString(best[i].kind);
            script += ",\"value\":";
            script += FormatRecordValue(best[i].value);
            script += ",\"count\":";
            script += std::to_string(best[i].count);
            script += ",\"equipped\":";
            script += best[i].equipped ? "true" : "false";
            script += '}';
        }
        script += "]});";

        logger::info("DovahHub: loot snapshot resolved with {} events ({} dropped)", events.size(), dropped);
        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: loot snapshot sent");
        } else {
            logger::error("DovahHub: loot send failed because Meridian rejected the dispatch");
        }
    }

    // --- Character sheet. Read-only player numbers from engine calls or checked reads: actor
    // values, the inventory menu's per-item damage/armour functions, the player's spells, two
    // vanilla globals and each crime faction's bounty. ---

    // The thirteen vanilla standing stones, matched by name since no keyword or flag marks a
    // stone's blessing. English names only; anything else shows as "None".
    constexpr const char* kStandingStones[] = {
        "Apprentice", "Atronach", "Lady", "Lord", "Lover", "Mage", "Ritual",
        "Serpent", "Shadow", "Steed", "Thief", "Tower", "Warrior"
    };

    std::string LowerNoSpaces(std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        for (const char c : text) {
            if (!std::isspace(static_cast<unsigned char>(c))) {
                out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }
        }
        return out;
    }

    std::string StandingStoneOf(std::string_view spellName)
    {
        const auto folded = LowerNoSpaces(spellName);
        for (const char* stone : kStandingStones) {
            if (folded.find(LowerNoSpaces(stone) + "stone") != std::string::npos) {
                return Ui("The {0} Stone", stone);
            }
        }
        return {};
    }

    std::string AllMakerPowerOf(std::string_view spellName, std::string_view editorId = {})
    {
        const auto folded = LowerNoSpaces(spellName);
        const auto editor = LowerNoSpaces(editorId);
        // Use Dragonborn's DLC2 editor IDs when there are any, so a mod's own "Wind Stone" spell
        // isn't taken for an All-Maker power. Without one, go by the name.
        if (!editor.empty() && (editor.find("dlc2") == std::string::npos || editor.find("stone") == std::string::npos)) return {};
        constexpr const char* powers[] = { "Beast", "Earth", "Sun", "Tree", "Water", "Wind" };
        for (const char* power : powers) {
            const auto key=LowerNoSpaces(power) + "stone";
            if (folded.find(key) != std::string::npos || editor.find(key) != std::string::npos) return Ui("{0} Stone", power);
        }
        return {};
    }

    // Shrine blessings and the rested bonuses, again by English name: the
    // game gives them no shared keyword either.
    bool IsBlessingName(std::string_view spellName)
    {
        const auto folded = LowerNoSpaces(spellName);
        return folded.find("blessing") != std::string::npos ||
               folded.find("rested") != std::string::npos ||
               folded.find("lover'scomfort") != std::string::npos;
    }

    class CharacterSpellVisitor final : public RE::Actor::ForEachSpellVisitor
    {
    public:
        std::string stone;
        std::vector<std::string> allMakerPowers;
        std::vector<std::string> allMakerActive;
        std::vector<std::string> diseases;

        RE::BSContainer::ForEachResult Visit(RE::SpellItem* spell) override
        {
            if (!spell) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            const char* name = spell->GetName();
            if (!name || name[0] == '\0') {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            switch (spell->GetSpellType()) {
            case RE::MagicSystem::SpellType::kDisease:
                if (std::find(diseases.begin(), diseases.end(), name) == diseases.end()) {
                    diseases.emplace_back(name);
                }
                break;
            case RE::MagicSystem::SpellType::kAbility:
            case RE::MagicSystem::SpellType::kPower:
            case RE::MagicSystem::SpellType::kLesserPower:
                if (const auto power=AllMakerPowerOf(name, spell->GetFormEditorID() ? spell->GetFormEditorID() : ""); !power.empty() &&
                    std::find(allMakerPowers.begin(),allMakerPowers.end(),power)==allMakerPowers.end()) allMakerPowers.push_back(power);
                if (stone.empty()) {
                    stone = StandingStoneOf(name);
                }
                break;
            default:
                break;
            }
            return RE::BSContainer::ForEachResult::kContinue;
        }
    };

    // A vanilla global's value by editor ID (globals keep their editor IDs
    // at runtime), or nullopt when the global isn't there.
    std::optional<float> GlobalValue(const char* editorId)
    {
        if (auto* global = RE::TESForm::LookupByEditorID<RE::TESGlobal>(editorId)) {
            return global->value;
        }
        return std::nullopt;
    }

    std::string JsonNumber(float value)
    {
        return std::isfinite(value) ? FormatRecordValue(std::round(value * 10.0f) / 10.0f) : std::string("null");
    }

    void AppendStringArray(std::string& script, const std::vector<std::string>& values)
    {
        script.push_back('[');
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i) {
                script.push_back(',');
            }
            script += EscapeJavaScriptString(values[i]);
        }
        script.push_back(']');
    }

    void RefreshCharacter(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: character send failed because the Meridian view is invalid");
            return;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) {
            logger::info("DovahHub: character sheet skipped because no game is loaded");
            if (!g_viewApi->ExecuteJavaScript(view, "window.dovahhubSetCharacter({\"available\":false});")) {
                logger::error("DovahHub: character send failed because Meridian rejected the dispatch");
            }
            return;
        }

        std::string script = "window.dovahhubSetCharacter({\"available\":true";
        script += ",\"refId\":" + std::to_string(player->GetFormID());

        // Core.
        script += ",\"name\":";
        script += EscapeJavaScriptString(ResolvePlayerName());
        script += ",\"level\":";
        script += std::to_string(player->GetLevel());
        const auto* race = player->GetRace();
        script += ",\"race\":";
        script += EscapeJavaScriptString(race && race->GetName() ? race->GetName() : "");
        std::string levelXp = "null";
        std::string levelThreshold = "null";
        if (auto* skills = player->GetPlayerRuntimeData().skills; skills && skills->data) {
            levelXp = JsonNumber(skills->data->xp);
            levelThreshold = JsonNumber(skills->data->levelThreshold);
        }
        script += ",\"levelXp\":" + levelXp + ",\"levelThreshold\":" + levelThreshold;

        const auto appendValue = [&](const char* key, RE::ActorValue value, bool withMax) {
            script += ",\"";
            script += key;
            script += "\":{\"current\":";
            script += JsonNumber(player->GetActorValue(value));
            if (withMax) {
                script += ",\"max\":";
                script += JsonNumber(player->GetActorValueMax(value));
            }
            script += '}';
        };
        appendValue("health", RE::ActorValue::kHealth, true);
        appendValue("magicka", RE::ActorValue::kMagicka, true);
        appendValue("stamina", RE::ActorValue::kStamina, true);
        script += ",\"carry\":{\"current\":";
        script += JsonNumber(player->GetActorValue(RE::ActorValue::kInventoryWeight));
        script += ",\"max\":";
        script += JsonNumber(player->GetActorValue(RE::ActorValue::kCarryWeight));
        script += '}';

        // Gold as in the bottom bar (not GetGoldAmount), and combat numbers from the inventory menu's
        // per-item functions on the player's GetInventory() entries (real extra-data lists).
        std::int64_t gold = 0;
        float armorTotal = 0.0f;
        std::size_t armorPieces = 0;
        struct WeaponLine
        {
            std::string hand;
            std::string name;
            float damage;
        };
        std::vector<WeaponLine> weapons;
        std::optional<InventoryMap> ownInventory;
        for (const auto& [object, entry] : InventoryOf(player, sharedInventory, ownInventory)) {
            if (!object || entry.first <= 0 || !entry.second) {
                continue;
            }
            if (object->IsGold()) {
                gold += entry.first;
                continue;
            }
            const bool right = entry.second->IsWorn(false);
            const bool left = entry.second->IsWorn(true);
            if (!right && !left) {
                continue;
            }
            const char* displayName = entry.second->GetDisplayName();
            const std::string name = displayName ? displayName : "";
            if (object->IsArmor()) {
                armorTotal += player->GetArmorValue(entry.second.get());
                ++armorPieces;
            } else if (object->IsWeapon()) {
                const float damage = player->GetDamage(entry.second.get());
                if (right) {
                    weapons.push_back({ "Right hand", name, damage });
                }
                if (left) {
                    weapons.push_back({ "Left hand", name, damage });
                }
            }
        }
        script += ",\"gold\":";
        script += std::to_string(gold);
        // The armour rating the menus show is the DamageResist actor value; summing worn pieces misses
        // set bonuses (Well Fitted) and armour spells.
        logger::info("DovahHub: character armour: DamageResist {}, worn pieces {}", player->GetActorValue(RE::ActorValue::kDamageResist), armorTotal);
        armorTotal = player->GetActorValue(RE::ActorValue::kDamageResist);
        script += ",\"armor\":";
        script += JsonNumber(armorTotal);
        script += ",\"armorPieces\":";
        script += std::to_string(armorPieces);
        script += ",\"weapons\":[";
        for (std::size_t i = 0; i < weapons.size(); ++i) {
            if (i) {
                script.push_back(',');
            }
            script += "{\"hand\":";
            script += EscapeJavaScriptString(weapons[i].hand);
            script += ",\"name\":";
            script += EscapeJavaScriptString(weapons[i].name);
            script += ",\"damage\":";
            script += JsonNumber(weapons[i].damage);
            script += '}';
        }
        script += ']';

        script += ",\"resist\":{";
        const std::pair<const char*, RE::ActorValue> resists[] = {
            { "fire", RE::ActorValue::kResistFire }, { "frost", RE::ActorValue::kResistFrost },
            { "shock", RE::ActorValue::kResistShock }, { "poison", RE::ActorValue::kPoisonResist },
            { "magic", RE::ActorValue::kResistMagic }, { "disease", RE::ActorValue::kResistDisease }
        };
        for (std::size_t i = 0; i < std::size(resists); ++i) {
            if (i) {
                script.push_back(',');
            }
            script += '"';
            script += resists[i].first;
            script += "\":";
            script += JsonNumber(player->GetActorValue(resists[i].second));
        }
        script += '}';

        // Status: stone and diseases from the player's spells; blessings (and diseases the walk missed)
        // from active effects, filtered like the Magic tab's Active Effects.
        CharacterSpellVisitor visitor;
        player->VisitSpells(visitor);
        std::vector<std::string> blessings;
        if (auto* magicTarget = player->AsMagicTarget()) {
            if (auto* activeEffects = magicTarget->GetActiveEffectList()) {
                for (auto* activeEffect : *activeEffects) {
                    if (!activeEffect || !activeEffect->spell ||
                        activeEffect->flags.any(RE::ActiveEffect::Flag::kInactive, RE::ActiveEffect::Flag::kDispelled)) {
                        continue;
                    }
                    const char* spellName = activeEffect->spell->GetName();
                    if (!spellName || spellName[0] == '\0') {
                        continue;
                    }
                    const std::string name = spellName;
                    if (activeEffect->spell->GetSpellType() == RE::MagicSystem::SpellType::kDisease) {
                        if (std::find(visitor.diseases.begin(), visitor.diseases.end(), name) == visitor.diseases.end()) {
                            visitor.diseases.push_back(name);
                        }
                    } else if (IsBlessingName(name) &&
                               std::find(blessings.begin(), blessings.end(), name) == blessings.end()) {
                        blessings.push_back(name);
                    }
                    if (visitor.stone.empty()) {
                        visitor.stone = StandingStoneOf(name);
                    }
                    if (const auto power=AllMakerPowerOf(name, activeEffect->spell->GetFormEditorID() ? activeEffect->spell->GetFormEditorID() : ""); !power.empty()) {
                        if (std::find(visitor.allMakerPowers.begin(),visitor.allMakerPowers.end(),power)==visitor.allMakerPowers.end()) visitor.allMakerPowers.push_back(power);
                        if (std::find(visitor.allMakerActive.begin(),visitor.allMakerActive.end(),power)==visitor.allMakerActive.end()) visitor.allMakerActive.push_back(power);
                    }
                }
            }
        }
        script += ",\"stone\":";
        script += EscapeJavaScriptString(visitor.stone);
        script += ",\"allMakerPowers\":";
        AppendStringArray(script, visitor.allMakerPowers);
        script += ",\"allMakerActive\":";
        AppendStringArray(script, visitor.allMakerActive);
        script += ",\"blessings\":";
        AppendStringArray(script, blessings);
        script += ",\"diseases\":";
        AppendStringArray(script, visitor.diseases);

        const auto vampire = GlobalValue("PlayerIsVampire");
        const auto werewolf = GlobalValue("PlayerIsWerewolf");
        script += ",\"vampire\":";
        script += vampire ? (*vampire > 0.0f ? "true" : "false") : "null";
        script += ",\"werewolf\":";
        script += werewolf ? (*werewolf > 0.0f ? "true" : "false") : "null";

        // Bounties: every named faction that tracks crime, with the current bounty from the engine's
        // crime-gold call. The page decides which to show (holds always, others only with a bounty).
        script += ",\"bounties\":[";
        bool firstBounty = true;
        std::size_t bountyCount = 0;
        if (auto* dataHandler = RE::TESDataHandler::GetSingleton()) {
            for (auto* faction : dataHandler->GetFormArray<RE::TESFaction>()) {
                if (!faction || !faction->TracksCrimes()) {
                    continue;
                }
                const char* factionName = faction->GetName();
                if (!factionName || factionName[0] == '\0') {
                    continue;
                }
                if (!firstBounty) {
                    script.push_back(',');
                }
                firstBounty = false;
                ++bountyCount;
                script += "{\"name\":";
                script += EscapeJavaScriptString(factionName);
                script += ",\"gold\":";
                script += std::to_string(player->GetCrimeGoldValue(faction));
                script += '}';
            }
        }
        script += "]});";

        logger::info("DovahHub: character sheet resolved (armor pieces {}, weapons {}, crime factions {}, stone '{}', diseases {}, blessings {})",
            armorPieces, weapons.size(), bountyCount, visitor.stone, visitor.diseases.size(), blessings.size());
        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: character sheet sent");
        } else {
            logger::error("DovahHub: character send failed because Meridian rejected the dispatch");
        }
    }

    // --- Bestiary. Every actor the player kills, grouped by display name and race, with counts
    // and when/where the first and latest kills happened. Kept in the co-save, so loading an older
    // save rolls it back too. ---
    struct BestiaryEntry
    {
        std::string name;
        std::string race;
        std::string category;
        std::uint32_t kills = 0;
        std::uint32_t maxLevel = 0;
        float firstDays = 0.0f;
        std::string firstDate;
        std::string firstLocation;
        float lastDays = 0.0f;
        std::string lastDate;
        std::string lastLocation;
    };

    constexpr std::size_t kMaxBestiaryEntries = 2000;
    constexpr std::size_t kMaxRecordedDeaths = 4096;
    std::mutex g_bestiaryMutex;
    std::vector<BestiaryEntry> g_bestiary;
    // The death event can arrive more than once per actor (dying, then
    // dead); each death is counted once per session.
    std::unordered_set<RE::FormID> g_recordedDeaths;
    std::uint32_t g_bestiaryDropped = 0;

    // The game's own actor-type keywords on the race, in priority order.
    const char* CreatureCategory(const RE::TESRace* race)
    {
        if (!race) {
            return "Other";
        }
        if (race->HasKeywordString("ActorTypeDragon")) {
            return "Dragons";
        }
        if (race->HasKeywordString("ActorTypeDaedra")) {
            return "Daedra";
        }
        if (race->HasKeywordString("ActorTypeUndead")) {
            return "Undead";
        }
        if (race->HasKeywordString("ActorTypeDwarven")) {
            return "Automatons";
        }
        if (race->HasKeywordString("ActorTypeAnimal")) {
            return "Animals";
        }
        if (race->HasKeywordString("ActorTypeCreature")) {
            return "Creatures";
        }
        if (race->HasKeywordString("ActorTypeNPC")) {
            return "People";
        }
        return "Other";
    }

    std::string PlayerLocationName()
    {
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            if (auto* location = player->GetCurrentLocation()) {
                if (const char* name = location->GetName(); name && name[0] != '\0') {
                    return name;
                }
            }
        }
        return {};
    }

    void AddJourneyEntry(const char* kind, std::string title, std::string detail, std::string key);

    void RecordKill(RE::Actor* victim)
    {
        const char* displayName = victim->GetDisplayFullName();
        if (!displayName || displayName[0] == '\0') {
            return;
        }
        const auto* race = victim->GetRace();
        const std::string raceName = race && race->GetName() ? race->GetName() : "";

        std::string date;
        float days = 0.0f;
        if (auto* calendar = RE::Calendar::GetSingleton()) {
            date = FormatGameDate(*calendar) + ", " + FormatGameClock(calendar->GetHour());
            days = calendar->GetDaysPassed();
        }
        const std::string location = PlayerLocationName();
        const std::uint32_t level = victim->GetLevel();

        const std::lock_guard lock{ g_bestiaryMutex };
        auto it = std::find_if(g_bestiary.begin(), g_bestiary.end(), [&](const BestiaryEntry& entry) {
            return entry.name == displayName && entry.race == raceName;
        });
        if (it == g_bestiary.end()) {
            if (g_bestiary.size() >= kMaxBestiaryEntries) {
                ++g_bestiaryDropped;
                return;
            }
            BestiaryEntry entry;
            entry.name = displayName;
            entry.race = raceName;
            entry.category = CreatureCategory(race);
            entry.firstDays = days;
            entry.firstDate = date;
            entry.firstLocation = location;
            g_bestiary.push_back(std::move(entry));
            it = std::prev(g_bestiary.end());
        }
        ++it->kills;
        if (it->category == "Dragons") {
            // Every dragon slain goes in the journey log.
            AddJourneyEntry("dragon", it->name, "", "");
        }
        it->maxLevel = (std::max)(it->maxLevel, level);
        it->lastDays = days;
        it->lastDate = date;
        it->lastLocation = location;
    }

    class DeathSink final : public RE::BSTEventSink<RE::TESDeathEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESDeathEvent* a_event,
            RE::BSTEventSource<RE::TESDeathEvent>*) override
        {
            if (!a_event || !a_event->actorDying || !a_event->actorKiller) {
                return RE::BSEventNotifyControl::kContinue;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || a_event->actorKiller.get() != player) {
                return RE::BSEventNotifyControl::kContinue;
            }
            auto* victim = a_event->actorDying->As<RE::Actor>();
            if (!victim || victim == player) {
                return RE::BSEventNotifyControl::kContinue;
            }
            {
                const std::lock_guard lock{ g_bestiaryMutex };
                if (g_recordedDeaths.size() >= kMaxRecordedDeaths) {
                    g_recordedDeaths.clear();
                }
                if (!g_recordedDeaths.insert(victim->GetFormID()).second) {
                    return RE::BSEventNotifyControl::kContinue;
                }
            }
            RecordKill(victim);
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void RefreshStats(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) return;
        const auto snapshot = DovahHub::VanillaStats::Read();
        nlohmann::json entries = nlohmann::json::array();
        for (const auto& entry : snapshot.entries) {
            entries.push_back({ { "name", entry.name }, { "label", entry.label },
                { "category", entry.category }, { "value", entry.value } });
        }
        // The Milestones table travels with the counters (single source: MilestoneTable.h).
        nlohmann::json milestones = nlohmann::json::array();
        for (const auto& m : DovahHub::Milestones::kTable) {
            nlohmann::json tiers = nlohmann::json::array();
            for (std::size_t i = 0; i < m.Count(); ++i) tiers.push_back(m.tiers[i]);
            milestones.push_back({ { "group", m.group }, { "title", m.title }, { "counter", m.counter }, { "tiers", std::move(tiers) }, { "text", m.text } });
        }
        const nlohmann::json payload{ { "available", snapshot.available },
            { "reason", snapshot.reason }, { "entries", std::move(entries) }, { "milestones", std::move(milestones) } };
        const std::string script = "window.dovahhubSetStats && window.dovahhubSetStats(" +
            payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
        const bool sent = g_viewApi->ExecuteJavaScript(view, script.c_str());
        logger::info("DovahHub: vanilla stats snapshot (sent={}, available={}, counters={}, reason={})",
            sent, snapshot.available, snapshot.entries.size(), snapshot.reason);
    }

    void OnWebGetStats(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([]() { RefreshStats(g_view); });
    }

    void StoryRequest(const char* raw,bool action)
    {
        const std::string payload=raw?raw:"";
        // An export carries the Markdown the page wrote.
        if(payload.size()>(action ? DovahHub::Biography::kMaxBytes+65536 : 4096)) return;
        const auto request=++g_storyUiRequest;
        const auto boundary=DovahHub::Biography::Epoch();
        SKSE::GetTaskInterface()->AddTask([payload,request,boundary,action]() {
            if(request!=g_storyUiRequest.load() || boundary!=DovahHub::Biography::Epoch() || !PageShowing() || g_closePending || !ModuleOn(Module::Story)) return;
            try {
                const auto data=nlohmann::json::parse(payload);
                if(!data.is_object() || !data.contains("generation") || !data["generation"].is_number_unsigned() || data["generation"].get<std::uint64_t>()>9007199254740991ULL) return;
                for(const auto* key:{"page","chapter","category"}) if(data.contains(key) && (!data[key].is_number_unsigned() || data[key].get<std::uint64_t>()>4096)) return;
                if(data.contains("search") && (!data["search"].is_string() || data["search"].get_ref<const std::string&>().size()>320)) return;
                if(data.contains("entity") && (!data["entity"].is_string() || data["entity"].get_ref<const std::string&>().size()>768)) return;
                std::string message;
                if(action) {
                    const auto op=data.value("op",std::string{});
                    if(op=="options") message=DovahHub::Biography::Change(data);
                    else if(op=="export") message=DovahHub::Biography::Export(data);
                    else if(op=="book") {
                        // The page writes the Markdown in its language, then sends it back with "export".
                        const auto book=DovahHub::Biography::ExportBook(data);
                        if(book.contains("error")) message=book["error"].get<std::string>();
                        else {
                            const auto script="window.dovahhubStoryBook && window.dovahhubStoryBook("+book.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
                            g_viewApi->ExecuteJavaScript(g_view,script.c_str());
                        }
                    }
                    else if(op=="photos") { DovahHub::Scrapbook::SetEnabled(data.value("on",true)); message=DovahHub::Scrapbook::Enabled() ? "Pictures of big moments are on." : "Pictures of big moments are off."; }
                    else if(op=="remove-photo") message=data.contains("id") && data["id"].is_number_unsigned() && DovahHub::Scrapbook::Remove(data["id"].get<std::uint64_t>()) ? "Picture removed." : "That picture is already gone.";
                    else message="Unsupported story action.";
                }
                auto result=DovahHub::Biography::Snapshot(data);
                DovahHub::Scrapbook::Decorate(result);
                // A line someone in the quest said to the player (What they told you).
                for(const char* list:{"rows","latest","related"}) {
                    if(!result.contains(list) || !result[list].is_array()) continue;
                    for(auto& row:result[list]) {
                        const auto kind=row.value("kind",std::string{});
                        if((kind!="quest-start" && kind!="quest-complete") || !row.contains("subjectId") || !row["subjectId"].is_string()) continue;
                        if(auto quote=DovahHub::Talk::Quote(row["subjectId"].get<std::string>(),row.value("days",0.0)); !quote.is_null()) row["quote"]=std::move(quote);
                    }
                }
                if(result.contains("coverPhoto") && result["coverPhoto"].is_object())
                    result["coverPhoto"]["entry"]=DovahHub::Biography::Entry(result["coverPhoto"].value("id",std::uint64_t{0}));
                result["photos"]=DovahHub::Scrapbook::Enabled();
                result["generation"]=data["generation"]; result["message"]=message;
                const auto script="window.dovahhubSetStory && window.dovahhubSetStory("+result.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
                g_viewApi->ExecuteJavaScript(g_view,script.c_str());
            } catch(const std::exception& e) { logger::warn("DovahHub: invalid story request: {}",e.what()); }
        });
    }

    void RefreshBestiary(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: bestiary send failed because the Meridian view is invalid");
            return;
        }

        std::vector<BestiaryEntry> entries;
        std::uint32_t dropped = 0;
        {
            const std::lock_guard lock{ g_bestiaryMutex };
            entries = g_bestiary;
            dropped = g_bestiaryDropped;
        }

        std::string script = "window.dovahhubSetBestiary({\"entries\":[";
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const auto& entry = entries[i];
            if (i) {
                script.push_back(',');
            }
            script += "{\"name\":" + EscapeJavaScriptString(entry.name);
            script += ",\"race\":" + EscapeJavaScriptString(entry.race);
            script += ",\"category\":" + EscapeJavaScriptString(entry.category);
            script += ",\"kills\":" + std::to_string(entry.kills);
            script += ",\"maxLevel\":" + std::to_string(entry.maxLevel);
            script += ",\"firstDays\":" + FormatRecordValue(entry.firstDays);
            script += ",\"firstDate\":" + EscapeJavaScriptString(entry.firstDate);
            script += ",\"firstLocation\":" + EscapeJavaScriptString(entry.firstLocation);
            script += ",\"lastDays\":" + FormatRecordValue(entry.lastDays);
            script += ",\"lastDate\":" + EscapeJavaScriptString(entry.lastDate);
            script += ",\"lastLocation\":" + EscapeJavaScriptString(entry.lastLocation);
            script += '}';
        }
        script += "],\"dropped\":" + std::to_string(dropped) + "});";

        logger::info("DovahHub: bestiary resolved with {} entries", entries.size());
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: bestiary send failed because Meridian rejected the dispatch");
        }
    }

    // --- Journey log. A per-character timeline from the game's own events: level-ups, places
    // discovered, quests completed, dragon souls, dragons slain (from the bestiary) and skills
    // reaching 25/50/75/100. Stored in the co-save beside the bestiary. An entry keeps what it is
    // about, and the page words it in the player's language (JourneyText.h). ---
    struct JourneyEntry
    {
        std::string kind; // level | location | quest | soul | dragon | skill
        std::string title;  // what it is about: the place, quest, dragon or skill, or the level reached
        std::string detail;
        std::string key;  // dedupe key for events that must only log once
        float days = 0.0f;
        std::string date;
        std::string location;
    };

    constexpr std::size_t kMaxJourneyEntries = 3000;
    std::mutex g_journeyMutex;
    std::deque<JourneyEntry> g_journey;
    std::uint32_t g_journeyDropped = 0;

    void AddJourneyEntry(const char* kind, std::string title, std::string detail, std::string key)
    {
        JourneyEntry entry;
        entry.kind = kind;
        entry.title = std::move(title);
        entry.detail = std::move(detail);
        entry.key = std::move(key);
        if (auto* calendar = RE::Calendar::GetSingleton()) {
            entry.days = calendar->GetDaysPassed();
            entry.date = FormatGameDate(*calendar) + ", " + FormatGameClock(calendar->GetHour());
        }
        entry.location = PlayerLocationName();

        const std::lock_guard lock{ g_journeyMutex };
        if (!entry.key.empty()) {
            for (const auto& existing : g_journey) {
                if (existing.key == entry.key) {
                    return;
                }
            }
        }
        logger::info("DovahHub: journey entry ({}) {}", entry.kind, entry.title);
        g_journey.push_back(std::move(entry));
        if (g_journey.size() > kMaxJourneyEntries) {
            g_journey.pop_front();
            ++g_journeyDropped;
        }
    }

    const char* SkillName(RE::ActorValue skill)
    {
        switch (skill) {
        case RE::ActorValue::kOneHanded: return "One-Handed";
        case RE::ActorValue::kTwoHanded: return "Two-Handed";
        case RE::ActorValue::kArchery: return "Archery";
        case RE::ActorValue::kBlock: return "Block";
        case RE::ActorValue::kSmithing: return "Smithing";
        case RE::ActorValue::kHeavyArmor: return "Heavy Armor";
        case RE::ActorValue::kLightArmor: return "Light Armor";
        case RE::ActorValue::kPickpocket: return "Pickpocket";
        case RE::ActorValue::kLockpicking: return "Lockpicking";
        case RE::ActorValue::kSneak: return "Sneak";
        case RE::ActorValue::kAlchemy: return "Alchemy";
        case RE::ActorValue::kSpeech: return "Speech";
        case RE::ActorValue::kAlteration: return "Alteration";
        case RE::ActorValue::kConjuration: return "Conjuration";
        case RE::ActorValue::kDestruction: return "Destruction";
        case RE::ActorValue::kIllusion: return "Illusion";
        case RE::ActorValue::kRestoration: return "Restoration";
        case RE::ActorValue::kEnchanting: return "Enchanting";
        default: return nullptr;
        }
    }

    class JourneySink final :
        public RE::BSTEventSink<RE::LevelIncrease::Event>,
        public RE::BSTEventSink<RE::LocationDiscovery::Event>,
        public RE::BSTEventSink<RE::DragonSoulsGained::Event>,
        public RE::BSTEventSink<RE::SkillIncrease::Event>,
        public RE::BSTEventSink<RE::TESQuestStageEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::LevelIncrease::Event* a_event, RE::BSTEventSource<RE::LevelIncrease::Event>*) override
        {
            if (a_event && a_event->newLevel > 0) {
                const auto level = std::to_string(a_event->newLevel);
                AddJourneyEntry("level", level, "", "level:" + level);
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::LocationDiscovery::Event* a_event, RE::BSTEventSource<RE::LocationDiscovery::Event>*) override
        {
            if (a_event && a_event->mapMarkerData) {
                if (const char* name = a_event->mapMarkerData->locationName.GetFullName(); name && name[0] != '\0') {
                    AddJourneyEntry("location", name, "", std::string("location:") + name);
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::DragonSoulsGained::Event* a_event, RE::BSTEventSource<RE::DragonSoulsGained::Event>*) override
        {
            if (a_event && a_event->souls > 0.0f) {
                AddJourneyEntry("soul", "", "", "");
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::SkillIncrease::Event* a_event, RE::BSTEventSource<RE::SkillIncrease::Event>*) override
        {
            if (!a_event) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const char* skill = SkillName(a_event->actorValue);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!skill || !player) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const auto value = static_cast<int>(player->AsActorValueOwner()->GetBaseActorValue(a_event->actorValue));
            if (value == 25 || value == 50 || value == 75 || value == 100) {
                const auto level = std::to_string(value);
                AddJourneyEntry("skill", skill, "", std::string("skill:") + skill + ":" + level);
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        // A stage change can complete a quest; the completed flag is read on
        // the next task, once the stage has been applied.
        RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* a_event, RE::BSTEventSource<RE::TESQuestStageEvent>*) override
        {
            if (!a_event) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const auto formId = a_event->formID;
            SKSE::GetTaskInterface()->AddTask([formId]() {
                auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(formId);
                // Only quests the journal shows, as Your Story counts them: not scripted scenes.
                if (!quest || !quest->IsCompleted() || quest->GetType() == RE::QUEST_DATA::Type::kNone ||
                    !DovahHub::Biography::JournalVisible(quest)) {
                    return;
                }
                const char* name = quest->GetFullName();
                if (!name || name[0] == '\0') {
                    return;
                }
                AddJourneyEntry("quest", ResolveQuestText(quest, name),
                    QuestCategory(quest->GetType()), "quest:" + FormKey(quest));
            });
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void RefreshJourney(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: journey send failed because the Meridian view is invalid");
            return;
        }
        std::vector<JourneyEntry> entries;
        std::uint32_t dropped = 0;
        {
            const std::lock_guard lock{ g_journeyMutex };
            entries.assign(g_journey.begin(), g_journey.end());
            dropped = g_journeyDropped;
        }
        std::string script = "window.dovahhubSetJourney({\"entries\":[";
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const auto& entry = entries[i];
            if (i) {
                script.push_back(',');
            }
            script += "{\"seq\":" + std::to_string(i);
            const auto subject = DovahHub::Journey::SubjectOf(entry.kind, entry.title, entry.key);
            script += ",\"kind\":" + EscapeJavaScriptString(entry.kind);
            script += ",\"name\":" + EscapeJavaScriptString(subject.name);
            script += ",\"value\":" + EscapeJavaScriptString(subject.value);
            script += ",\"detail\":" + EscapeJavaScriptString(entry.detail);
            script += ",\"days\":" + FormatRecordValue(entry.days);
            script += ",\"date\":" + EscapeJavaScriptString(entry.date);
            script += ",\"location\":" + EscapeJavaScriptString(entry.location);
            script += '}';
        }
        script += "],\"dropped\":" + std::to_string(dropped) + "});";
        logger::info("DovahHub: journey resolved with {} entries", entries.size());
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: journey send failed because Meridian rejected the dispatch");
        }
    }

    // --- Alchemy. Every ingredient with its four effects, which ones the player has discovered
    // (IngredientItem::gamedata.knownEffectFlags, bit i = effect i) and how many are carried. The
    // page works out what can be brewed. Read-only. ---
    void RefreshAlchemy(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: alchemy send failed because the Meridian view is invalid");
            return;
        }

        std::unordered_map<const RE::TESBoundObject*, std::int32_t> carried;
        if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Is3DLoaded()) {
            std::optional<InventoryMap> ownInventory;
            for (const auto& [object, entry] : InventoryOf(player, sharedInventory, ownInventory)) {
                if (object && entry.first > 0 && object->GetFormType() == RE::FormType::Ingredient) {
                    carried[object] = entry.first;
                }
            }
        }

        std::string script = "window.dovahhubSetAlchemy({\"ingredients\":[";
        std::size_t ingredientCount = 0;
        if (auto* dataHandler = RE::TESDataHandler::GetSingleton()) {
            for (auto* ingredient : dataHandler->GetFormArray<RE::IngredientItem>()) {
                if (!ingredient || ingredient->effects.empty()) {
                    continue;
                }
                const char* name = ingredient->GetName();
                if (!name || name[0] == '\0') {
                    continue;
                }
                const auto known = ingredient->gamedata.knownEffectFlags;
                std::string effects;
                std::uint32_t index = 0;
                for (auto* effect : ingredient->effects) {
                    const auto bit = index++;
                    auto* base = effect ? effect->baseEffect : nullptr;
                    const char* effectName = base ? base->GetName() : nullptr;
                    if (!effectName || effectName[0] == '\0') {
                        continue;
                    }
                    if (!effects.empty()) {
                        effects.push_back(',');
                    }
                    effects += "{\"id\":" + EscapeJavaScriptString(HexFormId(base->GetFormID()));
                    effects += ",\"name\":" + EscapeJavaScriptString(effectName);
                    effects += ",\"known\":";
                    effects += bit < 16 && (known & (1u << bit)) != 0 ? "true" : "false";
                    effects += ",\"hostile\":";
                    effects += base->IsHostile() || base->IsDetrimental() ? "true" : "false";
                    effects += '}';
                }
                if (effects.empty()) {
                    continue;
                }
                if (ingredientCount++) {
                    script.push_back(',');
                }
                const auto it = carried.find(ingredient);
                script += "{\"id\":" + EscapeJavaScriptString(HexFormId(ingredient->GetFormID()));
                script += ",\"name\":" + EscapeJavaScriptString(name);
                script += ",\"count\":" + std::to_string(it != carried.end() ? it->second : 0);
                script += ",\"effects\":[" + effects + "]}";
            }
        }
        script += "]});";

        logger::info("DovahHub: alchemy resolved with {} ingredients ({} kinds carried)", ingredientCount, carried.size());
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: alchemy send failed because Meridian rejected the dispatch");
        }
    }

    // --- The crafting station we took over: set when the vanilla CraftingMenu opens at a
    // kCreateObject station with the setting on, cleared on every close. Game thread only. ---
    struct CraftStation
    {
        RE::TESFurniture* furniture = nullptr;
        RE::ObjectRefHandle ref;
        std::string name;
        RE::ActorValue skill = RE::ActorValue::kNone;
    };

    std::optional<CraftStation> g_craftStation;
    // The vanilla menu has been told to quit; DovahHub opens once it has.
    bool g_craftTakeoverPending = false;

    bool IsCraftSkill(RE::ActorValue skill)
    {
        const auto value = static_cast<std::int32_t>(skill);
        return value >= static_cast<std::int32_t>(RE::ActorValue::kOneHanded) &&
               value <= static_cast<std::int32_t>(RE::ActorValue::kEnchanting);
    }

    // How many of a material the player has, counted the same way
    // BGSConstructibleObject::CreateItem checks it (quest items excluded).
    std::int32_t CraftMaterialCount(RE::PlayerCharacter* player, const RE::TESBoundObject* object)
    {
        auto* changes = player ? player->GetInventoryChanges() : nullptr;
        if (!changes || !object) {
            return 0;
        }
        return changes->GetCount(object, [](const RE::InventoryEntryData* entry) { return !entry->IsQuestObject(); });
    }

    RE::TESBoundObject* CraftedItemOf(const RE::BGSConstructibleObject* recipe)
    {
        auto* created = recipe ? recipe->createdItem : nullptr;
        return created && created->IsBoundObject() ? static_cast<RE::TESBoundObject*>(created) : nullptr;
    }

    // The made item's group in the Crafting sidebar.
    const char* CraftKind(RE::TESBoundObject* item)
    {
        if (item->IsWeapon()) return "weapon";
        if (item->IsAmmo()) return "ammo";
        if (auto* armor = item->As<RE::TESObjectARMO>()) {
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            const bool jewellerySlot = armor->HasPartOf(Slot::kRing) || armor->HasPartOf(Slot::kAmulet) || armor->HasPartOf(Slot::kCirclet);
            return jewellerySlot && !(armor->GetArmorRating() > 0.0f) ? "jewellery" : "armour";
        }
        if (auto* alchemy = item->As<RE::AlchemyItem>()) return alchemy->IsFood() ? "food" : "potion";
        if (item->GetFormType() == RE::FormType::Scroll) return "scroll";
        return "other";
    }

    // Station kind from the furniture's crafting keywords (mod stations carrying one count too).
    // Only "smelter" changes the page so far.
    const char* CraftStationType(RE::TESFurniture* furniture)
    {
        if (!furniture) return "other";
        if (furniture->HasKeywordString("CraftingSmelter")) return "smelter";
        if (furniture->HasKeywordString("CraftingTanningRack")) return "tanning";
        if (furniture->HasKeywordString("CraftingCookpot")) return "cooking";
        if (furniture->HasKeywordString("CraftingSmithingForge") || furniture->HasKeywordString("CraftingSmithingSkyforge")) return "forge";
        return "other";
    }

    // A made item filed as ore or ingot (vanilla's VendorItemOreIngot keyword).
    bool IsOreOrIngot(RE::TESBoundObject* item)
    {
        const auto* keywords = item ? item->As<RE::BGSKeywordForm>() : nullptr;
        return keywords && keywords->HasKeywordString("VendorItemOreIngot");
    }

    // The station's recipes: every constructible object the game's CanBeCreatedOnWorkbench accepts
    // (station keyword, then conditions such as perks and "has some of this material"). Mod
    // recipes are included by the same rule. station is null when the menu was opened elsewhere,
    // which hides the Crafting tab.
    void RefreshCrafting(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: crafting send failed because the Meridian view is invalid");
            return;
        }

        if (!g_craftStation) {
            if (!g_viewApi->ExecuteJavaScript(view, "window.dovahhubSetCrafting({\"station\":null,\"recipes\":[]});")) {
                logger::error("DovahHub: crafting send failed because Meridian rejected the dispatch");
            }
            return;
        }

        const auto& station = *g_craftStation;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const char* skillName = IsCraftSkill(station.skill) ? SkillName(station.skill) : nullptr;
        const char* stationType = CraftStationType(station.furniture);

        std::string script = "window.dovahhubSetCrafting({\"station\":{\"name\":";
        script += EscapeJavaScriptString(station.name);
        script += ",\"skill\":";
        script += skillName ? EscapeJavaScriptString(skillName) : "null";
        script += ",\"type\":";
        script += EscapeJavaScriptString(stationType);
        script += "},\"recipes\":[";

        const auto museum = BuildMuseumStates();
        std::size_t recipeCount = 0;
        if (auto* dataHandler = RE::TESDataHandler::GetSingleton(); dataHandler && player) {
            for (auto* recipe : dataHandler->GetFormArray<RE::BGSConstructibleObject>()) {
                if (!recipe || !recipe->CanBeCreatedOnWorkbench(station.furniture, true)) {
                    continue;
                }
                auto* item = CraftedItemOf(recipe);
                const char* name = item ? item->GetName() : nullptr;
                if (!name || name[0] == '\0') {
                    continue;
                }

                std::string materials;
                bool canMake = true;
                bool melt = false;  // melts a weapon or armour down
                for (std::uint32_t i = 0; i < recipe->requiredItems.numContainerObjects; ++i) {
                    const auto* entry = recipe->requiredItems.containerObjects[i];
                    if (!entry || !entry->obj) {
                        continue;
                    }
                    if (entry->obj->IsWeapon() || entry->obj->IsArmor()) {
                        melt = true;
                    }
                    const std::int32_t needed = std::abs(entry->count);
                    const std::int32_t have = CraftMaterialCount(player, entry->obj);
                    if (have < needed) {
                        canMake = false;
                    }
                    const char* materialName = entry->obj->GetName();
                    if (!materials.empty()) {
                        materials.push_back(',');
                    }
                    materials += "{\"name\":" + EscapeJavaScriptString(materialName && materialName[0] ? materialName : "Unknown item");
                    materials += ",\"needed\":" + std::to_string(needed);
                    materials += ",\"have\":" + std::to_string(have) + '}';
                }

                if (recipeCount++) {
                    script.push_back(',');
                }
                script += "{\"id\":" + EscapeJavaScriptString(HexFormId(recipe->GetFormID()));
                script += ",\"name\":" + EscapeJavaScriptString(name);
                // The made item's form, for the station preview.
                script += ",\"itemFormId\":" + EscapeJavaScriptString(std::to_string(item->GetFormID()));
                script += ",\"count\":" + std::to_string(std::max<std::uint16_t>(recipe->data.numConstructed, 1));
                script += ",\"kind\":" + EscapeJavaScriptString(CraftKind(item));
                script += ",\"museum\":" + MuseumStateJson(museum, item->GetFormID());
                script += ",\"subtype\":" + EscapeJavaScriptString(ItemSubtype(item));
                script += ",\"value\":" + std::to_string(RE::TESValueForm::GetFormValue(item));
                // Weight and armour class feed the list and its Armor / Clothing split. TESForm::GetWeight is
                // -1 for forms with no weight field (arrows, bolts); leave it out then.
                if (const float weight = item->GetWeight(); weight >= 0.0f) {
                    script += ",\"weight\":" + FormatRecordValue(weight);
                }
                if (const auto* armor = item->As<RE::TESObjectARMO>()) {
                    script += ",\"armorClass\":";
                    script += armor->IsHeavyArmor() ? "\"heavy\"" : armor->IsLightArmor() ? "\"light\"" : "\"clothing\"";
                }
                if (auto* weapon = item->As<RE::TESObjectWEAP>()) {
                    script += ",\"damage\":" + std::to_string(weapon->GetAttackDamage());
                } else if (auto* armor = item->As<RE::TESObjectARMO>(); armor && armor->GetArmorRating() > 0.0f) {
                    script += ",\"armor\":" + FormatRecordValue(armor->GetArmorRating());
                }
                script += ",\"ingot\":";
                script += IsOreOrIngot(item) ? "true" : "false";
                script += ",\"melt\":";
                script += melt ? "true" : "false";
                script += ",\"materials\":[" + materials + "]";
                script += ",\"canMake\":";
                script += canMake ? "true" : "false";
                script += '}';
            }
        }
        script += "]});";

        logger::info("DovahHub: crafting resolved with {} recipes at {} ({})", recipeCount, station.name, stationType);
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: crafting send failed because Meridian rejected the dispatch");
        }
    }

    struct CraftOutcome
    {
        bool ok;
        std::string message;
    };

    // Make one recipe at the station. Everything is re-checked: the recipe is looked up again,
    // must still pass the station and condition check, and every material must be carried. The
    // item is made by BGSConstructibleObject::CreateItem, experience uses the game's CalcSkillUse,
    // and ItemCrafted plus the story manager's craft event are sent, as the vanilla menu does.
    CraftOutcome CraftRecipe(RE::FormID formId)
    {
        if (!g_craftStation) {
            return { false, "DovahHub isn't at a crafting station." };
        }
        const auto& station = *g_craftStation;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* recipe = RE::TESForm::LookupByID<RE::BGSConstructibleObject>(formId);
        auto* item = CraftedItemOf(recipe);
        if (!player || !item) {
            return { false, "That recipe no longer exists." };
        }
        const char* rawName = item->GetName();
        const std::string name = rawName && rawName[0] ? rawName : "item";
        if (!recipe->CanBeCreatedOnWorkbench(station.furniture, true)) {
            return { false, Ui("{0} can't be made here.", name) };
        }
        for (std::uint32_t i = 0; i < recipe->requiredItems.numContainerObjects; ++i) {
            const auto* entry = recipe->requiredItems.containerObjects[i];
            if (entry && entry->obj && CraftMaterialCount(player, entry->obj) < std::abs(entry->count)) {
                const char* materialName = entry->obj->GetName();
                return { false, Ui("Not enough {0}.", materialName && materialName[0] ? std::string(materialName) : std::string("materials")) };
            }
        }
        if (!recipe->CreateItem()) {
            return { false, Ui("Couldn't make {0}.", name) };
        }

        float experience = 0.0f;
        if (IsCraftSkill(station.skill)) {
            experience = recipe->CalcSkillUse();
            player->AddSkillExperience(station.skill, experience);
        }

        // ItemCrafted's flags are only partly understood (CommonLib notes
        // unk08 for weapon smithing and alchemy, unk0A for weapon smithing).
        if (auto* source = RE::ItemCrafted::GetEventSource()) {
            RE::ItemCrafted::Event event{};
            event.item = item;
            event.unk08 = station.skill == RE::ActorValue::kSmithing;
            event.unk0A = station.skill == RE::ActorValue::kSmithing && item->IsWeapon();
            source->SendEvent(&event);
        }
        if (const auto ref = station.ref.get()) {
            if (auto* manager = RE::BGSStoryEventManager::GetSingleton()) {
                const RE::BGSCraftItemEvent event(ref.get(), ref->GetCurrentLocation(), item);
                manager->AddEvent(event);
            }
        }

        const auto count = std::max<std::uint16_t>(recipe->data.numConstructed, 1);
        logger::info("DovahHub: crafted {:08X} -> {} x{} ({} {} experience)", formId, name, count, experience,
                     IsCraftSkill(station.skill) ? SkillName(station.skill) : "no");
        return { true, count > 1 ? Ui("Made {0} ({1}).", name, count) : Ui("Made {0}.", name) };
    }

    // --- Mods tab (SkyUI's MCM). No script is shipped. We call SkyUI's own functions on the
    // scripts already there (SKI_ConfigManager's menu list and each mod's SKI_ConfigBase) and
    // read their variables in the script engine's reply. The results go to the game thread,
    // which owns the state below. With the Journal Menu closed, SkyUI's UI.Invoke calls do
    // nothing, but the option buffers stay readable. ---
    using ScriptObjectPtr = RE::BSTSmartPointer<RE::BSScript::Object>;

    // SKI_ConfigManager's _modConfigs size, and SKI_ConfigBase's buffer size.
    constexpr std::int32_t kMcmSlots = 128;
    // MCM super SEEDED keeps up to ten pages of 128; a mod's id is its place across all pages, so
    // it can exceed 128.
    constexpr std::int32_t kMcmMaxMenus = 10 * kMcmSlots;
    constexpr std::int32_t kMcmFlagHidden = 0x02;

    struct McmOption
    {
        std::int32_t index = 0;
        std::int32_t type = 0;
        std::int32_t flags = 0;
        std::string text;
        std::string value;
        float number = 0.0f;
    };

    struct McmPage
    {
        std::vector<std::string> pages;  // raw names, as the mod's OnPageReset compares them
        std::int32_t page = -1;          // -1 is the mod's start page
        std::vector<McmOption> options;
    };

    RE::FormID g_mcmManagerQuest = 0;           // found on first use
    std::vector<ScriptObjectPtr> g_mcmConfigs;  // by slot, from the last list read
    std::vector<std::string> g_mcmNames;        // by slot, raw
    ScriptObjectPtr g_mcmOpen;                  // the mod menu DovahHub opened
    std::int32_t g_mcmOpenSlot = -1;
    std::vector<std::string> g_mcmPages;        // the open mod's raw page names
    std::uint64_t g_mcmGeneration = 0;          // bumped by every open; older replies are dropped
    std::int32_t g_mcmCurrentPage = -1;  // the page last read

    class McmCallback final : public RE::BSScript::IStackCallbackFunctor
    {
    public:
        explicit McmCallback(std::function<void()> a_done) :
            done(std::move(a_done))
        {}

        void operator()(RE::BSScript::Variable) override
        {
            if (done) {
                done();
            }
        }

        void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

    private:
        std::function<void()> done;
    };

    // Starts one function on a script. a_done runs in the script engine's
    // reply when the function has returned (also after a script error).
    template <class... Args>
    bool CallMcm(ScriptObjectPtr object, const char* function, std::function<void()> a_done, Args... a_args)
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm || !object) {
            return false;
        }
        std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ RE::MakeFunctionArguments(std::move(a_args)...) };
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new McmCallback(std::move(a_done)) };
        const bool started = vm->DispatchMethodCall(object, function, arguments.get(), callback);
        if (!started) {
            logger::warn("DovahHub: MCM call {} could not be started", function);
        }
        return started;
    }

    // Script variables, read only inside a reply.
    const RE::BSScript::Variable* McmVariable(const ScriptObjectPtr& object, const char* name)
    {
        return object ? object->GetVariable(RE::BSFixedString(name)) : nullptr;
    }

    RE::BSTSmartPointer<RE::BSScript::Array> McmArray(const RE::BSScript::Variable* variable)
    {
        return variable && variable->IsArray() ? variable->GetArray() : nullptr;
    }

    std::string McmString(const RE::BSScript::Variable& variable)
    {
        return variable.IsString() ? std::string(variable.GetString()) : std::string();
    }

    std::int32_t McmInt(const RE::BSScript::Variable& variable)
    {
        return variable.IsInt() ? variable.GetSInt() : 0;
    }

    float McmFloat(const RE::BSScript::Variable& variable)
    {
        return variable.IsFloat() ? variable.GetFloat() : static_cast<float>(McmInt(variable));
    }

    // Shortest exact form: colours (up to 0xFFFFFF) and fine slider steps
    // must survive the trip to the page.
    std::string McmNumber(float value)
    {
        if (!std::isfinite(value)) {
            return "null";
        }
        char buffer[32]{};
        const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value);
        return error == std::errc{} ? std::string(buffer, end) : std::string("0");
    }

    McmPage ReadMcmPage(const ScriptObjectPtr& object)
    {
        McmPage page;
        // Pages is an auto property; its value lives in the compiler's backing variable, which
        // GetVariable finds through the script's parents.
        if (const auto pages = McmArray(McmVariable(object, "::Pages_var"))) {
            for (std::uint32_t i = 0; i < pages->size(); ++i) {
                page.pages.push_back(McmString((*pages)[i]));
            }
        }
        if (const auto* number = McmVariable(object, "_currentPageNum")) {
            page.page = McmInt(*number) - 1;
        }

        const auto flags = McmArray(McmVariable(object, "_optionFlagsBuf"));
        const auto text = McmArray(McmVariable(object, "_textBuf"));
        const auto strValue = McmArray(McmVariable(object, "_strValueBuf"));
        const auto numValue = McmArray(McmVariable(object, "_numValueBuf"));
        if (!flags || !text || !strValue || !numValue) {
            return page;
        }
        const auto size = (std::min)({ flags->size(), text->size(), strValue->size(), numValue->size() });

        // Cut off trailing empty slots, as SkyUI's WriteOptionBuffers does.
        std::uint32_t count = 0;
        for (std::uint32_t i = 0; i < size; ++i) {
            if (McmInt((*flags)[i]) != 0) {
                count = i + 1;
            }
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto packed = McmInt((*flags)[i]);
            McmOption option;
            option.index = static_cast<std::int32_t>(i);
            option.type = packed % 0x100;
            option.flags = packed / 0x100;
            if (option.flags & kMcmFlagHidden) {
                continue;
            }
            option.text = McmString((*text)[i]);
            option.value = McmString((*strValue)[i]);
            option.number = McmFloat((*numValue)[i]);
            page.options.push_back(std::move(option));
        }
        return page;
    }

    void SendMcmScript(const std::string& script)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        if (!g_viewApi->ExecuteJavaScript(g_view, script.c_str())) {
            logger::error("DovahHub: MCM send failed because Meridian rejected the dispatch");
        }
    }

    void SendMcmResult(bool ok, const std::string& message)
    {
        std::string script = "window.dovahhubModResult({\"ok\":";
        script += ok ? "true" : "false";
        script += ",\"message\":";
        script += EscapeJavaScriptString(message);
        script += "});";
        SendMcmScript(script);
    }

    void SendMcmPage(std::int32_t slot, const McmPage& page)
    {
        std::string script = "window.dovahhubSetModPage({\"id\":";
        script += std::to_string(slot);
        script += ",\"name\":";
        script += EscapeJavaScriptString(TranslateUiText(slot < static_cast<std::int32_t>(g_mcmNames.size()) ? g_mcmNames[slot] : std::string()));
        script += ",\"pages\":";
        std::vector<std::string> pageNames;
        for (const auto& name : page.pages) {
            pageNames.push_back(TranslateUiText(name));
        }
        AppendStringArray(script, pageNames);
        script += ",\"page\":";
        script += std::to_string(page.page);
        script += ",\"options\":[";
        for (std::size_t i = 0; i < page.options.size(); ++i) {
            const auto& option = page.options[i];
            if (i) {
                script.push_back(',');
            }
            script += "{\"index\":";
            script += std::to_string(option.index);
            script += ",\"type\":";
            script += std::to_string(option.type);
            script += ",\"flags\":";
            script += std::to_string(option.flags);
            script += ",\"text\":";
            script += EscapeJavaScriptString(TranslateUiText(option.text));
            script += ",\"value\":";
            script += EscapeJavaScriptString(TranslateUiText(option.value));
            script += ",\"number\":";
            script += McmNumber(option.number);
            script.push_back('}');
        }
        script += "]});";
        SendMcmScript(script);
    }

    // SKI_ConfigManager sits on a quest in SkyUI's plugin. Its FormID isn't hard-coded: the first
    // use scans quests for the script and remembers the quest. The script object is looked up each
    // time, since a loaded save brings new ones.
    ScriptObjectPtr FindMcmManager()
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        if (!policy) {
            return {};
        }
        const auto boundTo = [&](RE::TESQuest* quest) {
            ScriptObjectPtr object;
            if (quest) {
                const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
                if (handle != policy->EmptyHandle()) {
                    vm->FindBoundObject(handle, "SKI_ConfigManager", object);
                }
            }
            return object;
        };

        if (g_mcmManagerQuest != 0) {
            if (auto object = boundTo(RE::TESForm::LookupByID<RE::TESQuest>(g_mcmManagerQuest))) {
                return object;
            }
        }
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) {
            return {};
        }
        for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
            if (auto object = boundTo(quest)) {
                g_mcmManagerQuest = quest->GetFormID();
                logger::info("DovahHub: SkyUI's MCM manager found on quest {:08X}", g_mcmManagerQuest);
                return object;
            }
        }
        return {};
    }

    // Game thread. Asks the manager for its version (a harmless call) and
    // reads the registered menus in the reply.
    void RequestMcmMods()
    {
        auto manager = FindMcmManager();
        if (!manager) {
            logger::info("DovahHub: Mods tab: SkyUI's MCM manager not found");
            SendMcmScript("window.dovahhubSetMods({\"available\":false,\"mods\":[]});");
            return;
        }

        const bool started = CallMcm(manager, "GetVersion", [manager]() {
            std::vector<ScriptObjectPtr> configs;
            std::vector<std::string> names;
            const auto readList = [&](const std::string& configName, const std::string& nameName, bool skipFirst) {
                const auto configArray = McmArray(McmVariable(manager, configName.c_str()));
                const auto nameArray = McmArray(McmVariable(manager, nameName.c_str()));
                if (!configArray || !nameArray) {
                    return false;
                }
                const auto size = (std::min)({ configArray->size(), nameArray->size(), static_cast<std::uint32_t>(kMcmSlots) });
                for (std::uint32_t i = 0; i < size; ++i) {
                    const auto& config = (*configArray)[i];
                    // Each MCM super SEEDED page starts with " [Main Menu]", its back button, not a mod. Kept as
                    // an empty slot so ids stay put.
                    const bool backButton = skipFirst && i == 0;
                    configs.push_back(config.IsObject() && !backButton ? config.GetObject() : nullptr);
                    names.push_back(backButton ? std::string() : McmString((*nameArray)[i]));
                }
                return true;
            };
            // MCM super SEEDED replaces SkyUI's manager: menus live in ten alphabetical pages
            // (_modConfigsP1..P10, _modNamesP1..P10) and SkyUI's _modConfigs holds leftovers. Read the
            // pages when present, SkyUI's list otherwise.
            bool paged = false;
            for (int page = 1; page <= 10; ++page) {
                paged = readList("_modConfigsP" + std::to_string(page), "_modNamesP" + std::to_string(page), true) || paged;
            }
            if (!paged) {
                readList("_modConfigs", "_modNames", false);
            }
            logger::info("DovahHub: Mods tab: reading {}", paged ? "MCM super SEEDED's ten pages" : "SkyUI's list");

            SKSE::GetTaskInterface()->AddTask([configs = std::move(configs), names = std::move(names)]() mutable {
                g_mcmConfigs = std::move(configs);
                g_mcmNames = std::move(names);

                std::vector<std::pair<std::string, std::int32_t>> mods;
                for (std::int32_t slot = 0; slot < static_cast<std::int32_t>(g_mcmConfigs.size()); ++slot) {
                    if (g_mcmConfigs[slot]) {
                        mods.emplace_back(TranslateUiText(g_mcmNames[slot]), slot);
                    }
                }
                std::sort(mods.begin(), mods.end(), [](const auto& a, const auto& b) {
                    return std::lexicographical_compare(a.first.begin(), a.first.end(), b.first.begin(), b.first.end(),
                        [](unsigned char x, unsigned char y) { return std::tolower(x) < std::tolower(y); });
                });
                logger::info("DovahHub: Mods tab: {} mod menus registered", mods.size());

                std::string script = "window.dovahhubSetMods({\"available\":true,\"mods\":[";
                for (std::size_t i = 0; i < mods.size(); ++i) {
                    if (i) {
                        script.push_back(',');
                    }
                    script += "{\"id\":";
                    script += std::to_string(mods[i].second);
                    script += ",\"name\":";
                    script += EscapeJavaScriptString(mods[i].first);
                    script.push_back('}');
                }
                script += "]});";
                SendMcmScript(script);
            });
        });
        if (!started) {
            SendMcmScript("window.dovahhubSetMods({\"available\":false,\"mods\":[]});");
        }
    }

    // Game thread. Reads the page in the reply to a call on the open mod,
    // then sends it, unless another open has started since.
    void ReadMcmPageAfter(const char* function, std::int32_t slot, std::function<bool(ScriptObjectPtr, std::function<void()>)> start)
    {
        const auto generation = ++g_mcmGeneration;
        auto object = g_mcmOpen;
        const bool started = start(object, [object, slot, generation]() {
            auto page = ReadMcmPage(object);
            SKSE::GetTaskInterface()->AddTask([page = std::move(page), slot, generation]() {
                if (generation != g_mcmGeneration || slot != g_mcmOpenSlot) {
                    return;
                }
                g_mcmPages = page.pages;
                g_mcmCurrentPage = page.page;
                logger::info("DovahHub: MCM {} page {} read ({} options)", g_mcmNames[slot],
                             page.page < 0 ? std::string("(start)") : (page.page < static_cast<std::int32_t>(page.pages.size()) ? page.pages[page.page] : std::to_string(page.page)),
                             page.options.size());
                SendMcmPage(slot, page);
            });
        });
        if (!started) {
            SendMcmResult(false, Ui("This mod's menu didn't respond ({0}).", function));
        }
    }

    // Game thread. SkyUI's CloseConfig also releases a question the mod is
    // still waiting on (it clears _waitForMessage).
    void CloseMcmMod(const char* reason)
    {
        if (!g_mcmOpen) {
            return;
        }
        logger::info("DovahHub: MCM {} closed ({})", g_mcmNames[g_mcmOpenSlot], reason);
        CallMcm(g_mcmOpen, "CloseConfig", nullptr);
        g_mcmOpen.reset();
        g_mcmOpenSlot = -1;
        g_mcmPages.clear();
        ++g_mcmGeneration;
    }

    // Game thread. As SkyUI's own mod select: close the previous menu, then
    // open the chosen one (OpenConfig builds its start page).
    void OpenMcmMod(std::int32_t slot)
    {
        if (slot < 0 || slot >= static_cast<std::int32_t>(g_mcmConfigs.size()) || !g_mcmConfigs[slot]) {
            logger::warn("DovahHub: MCM open rejected because slot {} isn't a registered menu", slot);
            SendMcmResult(false, "That mod's menu is no longer registered.");
            return;
        }

        auto previous = g_mcmOpen;
        const auto previousSlot = g_mcmOpenSlot;
        g_mcmOpen = g_mcmConfigs[slot];
        g_mcmOpenSlot = slot;
        g_mcmPages.clear();
        logger::info("DovahHub: MCM {} opened", g_mcmNames[slot]);

        ReadMcmPageAfter("OpenConfig", slot, [previous, previousSlot](ScriptObjectPtr object, std::function<void()> read) {
            if (!previous || previous == object) {
                return CallMcm(object, "OpenConfig", std::move(read));
            }
            logger::info("DovahHub: MCM {} closed (another mod chosen)", g_mcmNames[previousSlot]);
            // Wait for the previous menu to close before opening the next,
            // as SkyUI's OnModSelect does in one script function.
            return CallMcm(previous, "CloseConfig", [object, read = std::move(read)]() {
                SKSE::GetTaskInterface()->AddTask([object, read]() {
                    if (object == g_mcmOpen && !CallMcm(object, "OpenConfig", read)) {
                        SendMcmResult(false, "This mod's menu didn't respond (OpenConfig).");
                    }
                });
            });
        });
    }

    // Game thread. Page -1 with an empty name is the start page, as in SkyUI.
    void OpenMcmPage(std::int32_t slot, std::int32_t page)
    {
        if (!g_mcmOpen || slot != g_mcmOpenSlot || page < -1 || page >= static_cast<std::int32_t>(g_mcmPages.size())) {
            logger::warn("DovahHub: MCM page request rejected (mod {}, page {})", slot, page);
            return;
        }
        RE::BSFixedString name = page < 0 ? "" : g_mcmPages[page].c_str();
        ReadMcmPageAfter("SetPage", slot, [name, page](ScriptObjectPtr object, std::function<void()> read) {
            return CallMcm(object, "SetPage", std::move(read), RE::BSFixedString(name), static_cast<std::int32_t>(page));
        });
    }

    // Game thread. The mod's OnOptionHighlight sets _infoText.
    void HighlightMcmOption(std::int32_t slot, std::int32_t index)
    {
        if (!g_mcmOpen || slot != g_mcmOpenSlot || index < 0 || index >= kMcmSlots) {
            return;
        }
        auto object = g_mcmOpen;
        const auto generation = g_mcmGeneration;
        CallMcm(object, "HighlightOption", [object, slot, index, generation]() {
            const auto* info = McmVariable(object, "_infoText");
            std::string text = info ? McmString(*info) : std::string();
            SKSE::GetTaskInterface()->AddTask([text = std::move(text), slot, index, generation]() {
                if (generation != g_mcmGeneration || slot != g_mcmOpenSlot) {
                    return;
                }
                std::string script = "window.dovahhubSetModInfo({\"id\":";
                script += std::to_string(slot);
                script += ",\"index\":";
                script += std::to_string(index);
                script += ",\"text\":";
                script += EscapeJavaScriptString(TranslateUiText(text));
                script += "});";
                SendMcmScript(script);
            });
        }, index);
    }

    // A loaded save brings new script objects; nothing from before is used.
    void ResetMcm()
    {
        g_mcmConfigs.clear();
        g_mcmNames.clear();
        g_mcmOpen.reset();
        g_mcmOpenSlot = -1;
        g_mcmPages.clear();
        ++g_mcmGeneration;
    }

    std::optional<std::int32_t> ExtractMcmInt(const char* payload, std::string_view field)
    {
        const auto value = ExtractJsonNumberField(payload, field);
        if (!value || !std::isfinite(*value) || *value != std::floor(*value) || *value < -1.0 || *value >= kMcmMaxMenus) {
            return std::nullopt;
        }
        return static_cast<std::int32_t>(*value);
    }

    // Page listeners (CEF callback thread): copy the payload, act on the
    // game thread.
    void OnWebGetMods(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([]() { RequestMcmMods(); });
    }

    void OnWebOpenMod(const char* a_payload)
    {
        const auto id = ExtractMcmInt(a_payload, "id");
        if (!id) {
            logger::warn("DovahHub: MCM open rejected because the payload was malformed");
            return;
        }
        SKSE::GetTaskInterface()->AddTask([slot = *id]() { OpenMcmMod(slot); });
    }

    void OnWebOpenModPage(const char* a_payload)
    {
        const auto id = ExtractMcmInt(a_payload, "id");
        const auto page = ExtractMcmInt(a_payload, "page");
        if (!id || !page) {
            logger::warn("DovahHub: MCM page request rejected because the payload was malformed");
            return;
        }
        SKSE::GetTaskInterface()->AddTask([slot = *id, page = *page]() { OpenMcmPage(slot, page); });
    }

    void OnWebHighlightModOption(const char* a_payload)
    {
        const auto id = ExtractMcmInt(a_payload, "id");
        const auto index = ExtractMcmInt(a_payload, "index");
        if (!id || !index) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([slot = *id, index = *index]() { HighlightMcmOption(slot, index); });
    }

    void OnWebCloseMod(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([]() { CloseMcmMod("left the Mods tab"); });
    }

    // --- Changing MCM options. SkyUI's menu calls these on the mod's SKI_ConfigBase:
    //   SelectOption(index)                  toggles and text options
    //   ResetOption(index)                   back to default
    //   RequestSliderDialogData(i)           -> _sliderParams; then SetSliderValue(value)
    //   RequestMenuDialogData(i)             -> _menuParams; then SetMenuIndex(i)
    //   RequestColorDialogData(i)            -> _colorParams; then SetColorValue(rgb)
    //   RequestInputDialogData(i)            -> _inputStartText; then SetInputText(text)
    //   RemapKey(i, key, "", "")             key options
    // The page is then re-read through SetPage (the mod's OnPageReset), so options it enables or
    // hides follow. A mod that asks a question (ShowMessage) waits on SkyUI's dialog, which isn't
    // shown, so after 1.5 s we answer "cancel" (OnMessageDialogClose, 0) and say so. ---
    void RefreshMcmPage(std::int32_t slot)
    {
        OpenMcmPage(slot, g_mcmCurrentPage);
    }

    // After an action that may ask a question: if the mod is still waiting
    // for SkyUI's dialog, answer it "cancel".
    void WatchMcmQuestion(ScriptObjectPtr a_object, std::shared_ptr<std::atomic<bool>> a_done)
    {
        std::thread([a_object, a_done]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            SKSE::GetTaskInterface()->AddTask([a_object, a_done]() {
                if (a_done->load()) {
                    return;
                }
                const auto* waiting = McmVariable(a_object, "_waitForMessage");
                if (waiting && waiting->IsBool() && waiting->GetBool()) {
                    logger::info("DovahHub: MCM option asked a question; answered cancel");
                    CallMcm(a_object, "OnMessageDialogClose", nullptr, RE::BSFixedString(""), RE::BSFixedString(""), 0.0f,
                            static_cast<RE::TESForm*>(nullptr));
                    SendMcmResult(false, "This option asks a question that only the game's menu can show; it was cancelled.");
                }
            });
        }).detach();
    }

    void SendMcmDialog(std::int32_t slot, std::int32_t index, const nlohmann::json& a_dialog)
    {
        nlohmann::json payload = a_dialog;
        payload["id"] = slot;
        payload["index"] = index;
        SendMcmScript("window.dovahhubModDialog && window.dovahhubModDialog(" + payload.dump() + ");");
    }

    // Page: {id, index, action, value?, text?}. action is select, default,
    // open (with kind slider|menu|color|input), slider, menu, color, input, key.
    void OnWebModAction(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        const auto slot = request.value("id", -1);
        const auto index = request.value("index", -1);
        const std::string action = request.value("action", std::string());
        const std::string kind = request.value("kind", std::string());
        const double value = request.value("value", 0.0);
        std::string text = request.value("text", std::string());
        if (text.size() > 1024) {
            text.resize(1024);
        }
        SKSE::GetTaskInterface()->AddTask([slot, index, action, kind, value, text]() {
            if (!g_mcmOpen || slot != g_mcmOpenSlot || index < 0 || index >= kMcmSlots) {
                SendMcmResult(false, "That menu isn't open any more.");
                return;
            }
            auto object = g_mcmOpen;
            const auto generation = g_mcmGeneration;
            const auto done = std::make_shared<std::atomic<bool>>(false);
            const auto thenRefresh = [slot, generation, done]() {
                done->store(true);
                SKSE::GetTaskInterface()->AddTask([slot, generation]() {
                    if (generation == g_mcmGeneration && slot == g_mcmOpenSlot) {
                        RefreshMcmPage(slot);
                    }
                });
            };
            logger::info("DovahHub: MCM {} option {}: {}{}", g_mcmNames[slot], index, action, kind.empty() ? "" : " " + kind);
            bool started = false;
            if (action == "select") {
                started = CallMcm(object, "SelectOption", thenRefresh, static_cast<std::int32_t>(index));
            } else if (action == "default") {
                started = CallMcm(object, "ResetOption", thenRefresh, static_cast<std::int32_t>(index));
            } else if (action == "slider") {
                started = CallMcm(object, "SetSliderValue", thenRefresh, static_cast<float>(value));
            } else if (action == "menu") {
                started = CallMcm(object, "SetMenuIndex", thenRefresh, static_cast<std::int32_t>(value));
            } else if (action == "color") {
                started = CallMcm(object, "SetColorValue", thenRefresh, static_cast<std::int32_t>(value));
            } else if (action == "input") {
                started = CallMcm(object, "SetInputText", thenRefresh, RE::BSFixedString(text));
            } else if (action == "key") {
                started = CallMcm(object, "RemapKey", thenRefresh, static_cast<std::int32_t>(index), static_cast<std::int32_t>(value),
                                  RE::BSFixedString(""), RE::BSFixedString(""));
            } else if (action == "open") {
                const char* function = kind == "slider" ? "RequestSliderDialogData" : kind == "menu" ? "RequestMenuDialogData" :
                                       kind == "color"  ? "RequestColorDialogData" : kind == "input" ? "RequestInputDialogData" : nullptr;
                if (!function) {
                    return;
                }
                started = CallMcm(object, function, [object, slot, index, kind, generation, done]() {
                    done->store(true);
                    nlohmann::json dialog{ { "kind", kind } };
                    if (kind == "slider") {
                        if (const auto params = McmArray(McmVariable(object, "_sliderParams")); params && params->size() >= 5) {
                            dialog["value"] = McmFloat((*params)[0]);
                            dialog["default"] = McmFloat((*params)[1]);
                            dialog["min"] = McmFloat((*params)[2]);
                            dialog["max"] = McmFloat((*params)[3]);
                            dialog["step"] = McmFloat((*params)[4]);
                        }
                    } else if (kind == "menu") {
                        if (const auto params = McmArray(McmVariable(object, "_menuParams")); params && params->size() >= 2) {
                            dialog["start"] = McmInt((*params)[0]);
                            dialog["default"] = McmInt((*params)[1]);
                        }
                        std::vector<std::string> choices;
                        if (const auto options = McmArray(McmVariable(object, "::MostRecentlyConfiguredMenuDialogOptions_var"))) {
                            for (std::uint32_t i = 0; i < options->size() && i < 256; ++i) {
                                choices.push_back(McmString((*options)[i]));
                            }
                        }
                        dialog["choicesRaw"] = choices;
                    } else if (kind == "color") {
                        if (const auto params = McmArray(McmVariable(object, "_colorParams")); params && params->size() >= 2) {
                            dialog["value"] = McmInt((*params)[0]);
                            dialog["default"] = McmInt((*params)[1]);
                        }
                    } else if (kind == "input") {
                        const auto* start = McmVariable(object, "_inputStartText");
                        dialog["textRaw"] = start ? McmString(*start) : std::string();
                    }
                    SKSE::GetTaskInterface()->AddTask([dialog, slot, index, generation]() mutable {
                        if (generation != g_mcmGeneration || slot != g_mcmOpenSlot) {
                            return;
                        }
                        // Translations on the game thread.
                        if (dialog.contains("choicesRaw")) {
                            std::vector<std::string> choices;
                            for (const auto& choice : dialog["choicesRaw"]) {
                                choices.push_back(TranslateUiText(choice.get<std::string>()));
                            }
                            dialog.erase("choicesRaw");
                            dialog["choices"] = choices;
                        }
                        if (dialog.contains("textRaw")) {
                            dialog["text"] = TranslateUiText(dialog["textRaw"].get<std::string>());
                            dialog.erase("textRaw");
                        }
                        SendMcmDialog(slot, index, dialog);
                    });
                }, static_cast<std::int32_t>(index));
            } else {
                return;
            }
            if (!started) {
                SendMcmResult(false, "This mod's menu didn't respond.");
                return;
            }
            WatchMcmQuestion(object, done);
        });
    }


    // --- Co-save. Per-character history lives in SKSE's co-save beside each save, one record per
    // feature, so it always matches the loaded save. Strings are a 32-bit length then the bytes. ---
    constexpr std::uint32_t kCosaveId = 'WYFR';
    constexpr std::uint32_t kBestiaryRecord = 'BSTY';
    constexpr std::uint32_t kBestiaryVersion = 1;
    constexpr std::uint32_t kJourneyRecord = 'JRNY';
    constexpr std::uint32_t kJourneyVersion = 1;
    constexpr std::uint32_t kEncounterRecord = 'OSEN';
    constexpr std::uint32_t kEncounterVersion = 1;
    constexpr std::uint32_t kSeenRecord = 'SEEN';
    constexpr std::uint32_t kSeenVersion = 1;
    constexpr std::uint32_t kMaxCosaveString = 1024;

    bool WriteCosaveString(SKSE::SerializationInterface* a_intfc, const std::string& value)
    {
        const auto length = static_cast<std::uint32_t>(std::min<std::size_t>(value.size(), kMaxCosaveString));
        return a_intfc->WriteRecordData(length) && (length == 0 || a_intfc->WriteRecordData(value.data(), length));
    }

    bool ReadCosaveString(SKSE::SerializationInterface* a_intfc, std::string& value)
    {
        std::uint32_t length = 0;
        if (a_intfc->ReadRecordData(length) != sizeof(length) || length > kMaxCosaveString) {
            return false;
        }
        value.resize(length);
        return length == 0 || a_intfc->ReadRecordData(value.data(), length) == length;
    }

    void SaveBestiary(SKSE::SerializationInterface* a_intfc)
    {
        const std::lock_guard lock{ g_bestiaryMutex };
        if (!a_intfc->OpenRecord(kBestiaryRecord, kBestiaryVersion)) {
            logger::error("DovahHub: bestiary co-save record could not be opened");
            return;
        }
        const auto count = static_cast<std::uint32_t>(g_bestiary.size());
        bool ok = a_intfc->WriteRecordData(count);
        for (const auto& entry : g_bestiary) {
            ok = ok && WriteCosaveString(a_intfc, entry.name) && WriteCosaveString(a_intfc, entry.race) &&
                 WriteCosaveString(a_intfc, entry.category) && a_intfc->WriteRecordData(entry.kills) &&
                 a_intfc->WriteRecordData(entry.maxLevel) && a_intfc->WriteRecordData(entry.firstDays) &&
                 WriteCosaveString(a_intfc, entry.firstDate) && WriteCosaveString(a_intfc, entry.firstLocation) &&
                 a_intfc->WriteRecordData(entry.lastDays) && WriteCosaveString(a_intfc, entry.lastDate) &&
                 WriteCosaveString(a_intfc, entry.lastLocation);
        }
        logger::info("DovahHub: bestiary saved ({} entries{})", count, ok ? "" : ", write failed");
    }

    void LoadBestiary(SKSE::SerializationInterface* a_intfc, std::uint32_t version)
    {
        if (version != kBestiaryVersion) {
            logger::warn("DovahHub: bestiary record version {} not understood; starting empty", version);
            return;
        }
        std::uint32_t count = 0;
        if (a_intfc->ReadRecordData(count) != sizeof(count)) {
            return;
        }
        std::vector<BestiaryEntry> loaded;
        loaded.reserve(std::min<std::uint32_t>(count, kMaxBestiaryEntries));
        for (std::uint32_t i = 0; i < count && loaded.size() < kMaxBestiaryEntries; ++i) {
            BestiaryEntry entry;
            const bool ok = ReadCosaveString(a_intfc, entry.name) && ReadCosaveString(a_intfc, entry.race) &&
                            ReadCosaveString(a_intfc, entry.category) &&
                            a_intfc->ReadRecordData(entry.kills) == sizeof(entry.kills) &&
                            a_intfc->ReadRecordData(entry.maxLevel) == sizeof(entry.maxLevel) &&
                            a_intfc->ReadRecordData(entry.firstDays) == sizeof(entry.firstDays) &&
                            ReadCosaveString(a_intfc, entry.firstDate) && ReadCosaveString(a_intfc, entry.firstLocation) &&
                            a_intfc->ReadRecordData(entry.lastDays) == sizeof(entry.lastDays) &&
                            ReadCosaveString(a_intfc, entry.lastDate) && ReadCosaveString(a_intfc, entry.lastLocation);
            if (!ok) {
                logger::warn("DovahHub: bestiary record ended early after {} entries", loaded.size());
                break;
            }
            loaded.push_back(std::move(entry));
        }
        const std::lock_guard lock{ g_bestiaryMutex };
        g_bestiary = std::move(loaded);
        logger::info("DovahHub: bestiary loaded ({} entries)", g_bestiary.size());
    }

    void SaveJourney(SKSE::SerializationInterface* a_intfc)
    {
        const std::lock_guard lock{ g_journeyMutex };
        if (!a_intfc->OpenRecord(kJourneyRecord, kJourneyVersion)) {
            logger::error("DovahHub: journey co-save record could not be opened");
            return;
        }
        const auto count = static_cast<std::uint32_t>(g_journey.size());
        bool ok = a_intfc->WriteRecordData(count) && a_intfc->WriteRecordData(g_journeyDropped);
        for (const auto& entry : g_journey) {
            ok = ok && WriteCosaveString(a_intfc, entry.kind) && WriteCosaveString(a_intfc, entry.title) &&
                 WriteCosaveString(a_intfc, entry.detail) && WriteCosaveString(a_intfc, entry.key) &&
                 a_intfc->WriteRecordData(entry.days) && WriteCosaveString(a_intfc, entry.date) &&
                 WriteCosaveString(a_intfc, entry.location);
        }
        logger::info("DovahHub: journey saved ({} entries{})", count, ok ? "" : ", write failed");
    }

    void LoadJourney(SKSE::SerializationInterface* a_intfc, std::uint32_t version)
    {
        if (version != kJourneyVersion) {
            logger::warn("DovahHub: journey record version {} not understood; starting empty", version);
            return;
        }
        std::uint32_t count = 0;
        std::uint32_t dropped = 0;
        if (a_intfc->ReadRecordData(count) != sizeof(count) || a_intfc->ReadRecordData(dropped) != sizeof(dropped)) {
            return;
        }
        std::deque<JourneyEntry> loaded;
        for (std::uint32_t i = 0; i < count && loaded.size() < kMaxJourneyEntries; ++i) {
            JourneyEntry entry;
            const bool ok = ReadCosaveString(a_intfc, entry.kind) && ReadCosaveString(a_intfc, entry.title) &&
                            ReadCosaveString(a_intfc, entry.detail) && ReadCosaveString(a_intfc, entry.key) &&
                            a_intfc->ReadRecordData(entry.days) == sizeof(entry.days) &&
                            ReadCosaveString(a_intfc, entry.date) && ReadCosaveString(a_intfc, entry.location);
            if (!ok) {
                logger::warn("DovahHub: journey record ended early after {} entries", loaded.size());
                break;
            }
            // Entries saved before kept an English sentence; from now on only what they are about.
            entry.title = DovahHub::Journey::SubjectOf(entry.kind, entry.title, entry.key).name;
            loaded.push_back(std::move(entry));
        }
        const std::lock_guard lock{ g_journeyMutex };
        g_journey = std::move(loaded);
        g_journeyDropped = dropped;
        logger::info("DovahHub: journey loaded ({} entries)", g_journey.size());
    }

    // Quests recorded before only journal quests counted (scripted scenes such as Riften's) go, as in
    // Together. A quest no loaded file has now (a removed mod) stays. Game thread, after a load.
    RE::TESForm* FormFromKey(std::string_view a_key);
    void DropBackgroundJourneyQuests()
    {
        std::vector<std::string> keys;
        {
            const std::lock_guard lock{ g_journeyMutex };
            for (const auto& entry : g_journey) {
                if (const auto key = DovahHub::Journey::QuestKey(entry.kind, entry.key); !key.empty()) keys.emplace_back(key);
            }
        }
        std::set<std::string> background;
        for (const auto& key : keys) {
            auto* quest = FormFromKey(key);
            if (auto* asQuest = quest ? quest->As<RE::TESQuest>() : nullptr; asQuest && !DovahHub::Biography::JournalVisible(asQuest)) {
                background.insert(key);
            }
        }
        std::size_t dropped = 0;
        if (!background.empty()) {
            const std::lock_guard lock{ g_journeyMutex };
            dropped = std::erase_if(g_journey, [&](const JourneyEntry& entry) {
                const auto key = DovahHub::Journey::QuestKey(entry.kind, entry.key);
                return !key.empty() && background.contains(std::string(key));
            });
        }
        logger::info("DovahHub: journey checked {} finished quests: {} never in the journal, {} entries dropped",
            keys.size(), background.size(), dropped);
    }

    // OStim encounter counts, kept even while counting is off.
    void SaveEncounters(SKSE::SerializationInterface* a_intfc)
    {
        const std::lock_guard lock{ g_encounterMutex };
        if (!a_intfc->OpenRecord(kEncounterRecord, kEncounterVersion)) {
            logger::error("DovahHub: OStim encounter co-save record could not be opened");
            return;
        }
        const auto count = static_cast<std::uint32_t>(g_encounters.size());
        bool ok = a_intfc->WriteRecordData(count);
        for (const auto& [id, encounters] : g_encounters) {
            ok = ok && WriteCosaveString(a_intfc, id) && a_intfc->WriteRecordData(encounters);
        }
        logger::info("DovahHub: OStim encounters saved ({} people{})", count, ok ? "" : ", write failed");
    }

    void LoadEncounters(SKSE::SerializationInterface* a_intfc, std::uint32_t version)
    {
        if (version != kEncounterVersion) {
            logger::warn("DovahHub: OStim encounter record version {} not understood; starting empty", version);
            return;
        }
        std::uint32_t count = 0;
        if (a_intfc->ReadRecordData(count) != sizeof(count)) {
            return;
        }
        std::unordered_map<std::string, std::uint32_t> loaded;
        for (std::uint32_t i = 0; i < count && loaded.size() < kMaxEncounterPeople; ++i) {
            std::string id;
            std::uint32_t encounters = 0;
            if (!ReadCosaveString(a_intfc, id) || a_intfc->ReadRecordData(encounters) != sizeof(encounters)) {
                logger::warn("DovahHub: OStim encounter record ended early after {} people", loaded.size());
                break;
            }
            if (!id.empty() && encounters > 0) {
                loaded[id] = encounters;
            }
        }
        const std::lock_guard lock{ g_encounterMutex };
        g_encounters = std::move(loaded);
        logger::info("DovahHub: OStim encounters loaded ({} people)", g_encounters.size());
    }

    void SaveSeenPeople(SKSE::SerializationInterface* a_intfc)
    {
        const std::lock_guard lock{ g_seenMutex };
        if (!a_intfc->OpenRecord(kSeenRecord, kSeenVersion)) {
            logger::error("DovahHub: seen people co-save record could not be opened");
            return;
        }
        const auto count = static_cast<std::uint32_t>(g_seenPeople.size());
        bool ok = a_intfc->WriteRecordData(count);
        for (const auto& id : g_seenPeople) {
            ok = ok && WriteCosaveString(a_intfc, id);
        }
        logger::info("DovahHub: seen people saved ({}{})", count, ok ? "" : ", write failed");
    }

    void LoadSeenPeople(SKSE::SerializationInterface* a_intfc, std::uint32_t version)
    {
        if (version != kSeenVersion) {
            logger::warn("DovahHub: seen people record version {} not understood; starting empty", version);
            return;
        }
        std::uint32_t count = 0;
        if (a_intfc->ReadRecordData(count) != sizeof(count)) {
            return;
        }
        std::unordered_set<std::string> loaded;
        for (std::uint32_t i = 0; i < count && loaded.size() < kMaxSeenPeople; ++i) {
            std::string id;
            if (!ReadCosaveString(a_intfc, id)) {
                logger::warn("DovahHub: seen people record ended early after {}", loaded.size());
                break;
            }
            if (!id.empty()) {
                loaded.insert(std::move(id));
            }
        }
        const std::lock_guard lock{ g_seenMutex };
        g_seenPeople = std::move(loaded);
        logger::info("DovahHub: seen people loaded ({})", g_seenPeople.size());
    }

    void OnCosaveSave(SKSE::SerializationInterface* a_intfc)
    {
        const auto choices = [] {
            const std::lock_guard lock{ g_saveChoicesMutex };
            return DovahHub::CharacterChoices::RecordToWrite({ g_saveWardrobe, g_saveRanks }, g_lastGoodChoices);
        }();
        logger::info("DovahHub: character choices saved under the choices lock ({} bytes, on the game thread: {})",
                     choices ? choices->bytes.size() : 0, DovahHub::ModuleHost::OnGameThread() ? "yes" : "no");
        if (!choices) {
            logger::error("DovahHub: character choices could not be encoded and this save has no earlier choices; none written");
        } else {
            if (!choices->fresh)
                logger::error("DovahHub: character choices could not be encoded; the last good choices were written again");
            if (!a_intfc->OpenRecord(kChoicesRecord, 1))
                logger::error("DovahHub: character choices record could not be opened in the co-save");
            else if (!a_intfc->WriteRecordData(choices->bytes.data(), static_cast<std::uint32_t>(choices->bytes.size())))
                logger::error("DovahHub: character choices could not be written to the co-save");
        }
        SaveBestiary(a_intfc);
        SaveJourney(a_intfc);
        SaveEncounters(a_intfc);
        SaveSeenPeople(a_intfc);
        DovahHub::Family::Save(a_intfc);
        DovahHub::PlayerOutfits::Save(a_intfc);
        DovahHub::Biography::Save(a_intfc);
        DovahHub::Together::Save(a_intfc);
        DovahHub::Scrapbook::Save(a_intfc);
        DovahHub::Talk::Save(a_intfc);
        DovahHub::Homes::Save(a_intfc);
    }

    void OnCosaveLoad(SKSE::SerializationInterface* a_intfc)
    {
        std::uint32_t type = 0;
        std::uint32_t version = 0;
        std::uint32_t length = 0;
        while (a_intfc->GetNextRecordInfo(type, version, length)) {
            if (type == kChoicesRecord) {
                if (version != 1 || length > kMaxChoicesBytes) continue;
                std::string text(length, '\0');
                if (a_intfc->ReadRecordData(text.data(), length) != length) continue;
                DovahHub::CharacterChoices::State choices;
                if (DovahHub::CharacterChoices::Decode(text, version, choices)) {
                    const std::lock_guard lock{ g_saveChoicesMutex };
                    g_saveWardrobe = std::move(choices.wardrobe);
                    g_saveRanks = std::move(choices.ranks);
                    g_lastGoodChoices = std::move(text);
                } else logger::warn("DovahHub: invalid character choices record ignored");
            } else if (type == kBestiaryRecord) {
                LoadBestiary(a_intfc, version);
            } else if (type == kJourneyRecord) {
                LoadJourney(a_intfc, version);
            } else if (type == kEncounterRecord) {
                LoadEncounters(a_intfc, version);
            } else if (type == kSeenRecord) {
                LoadSeenPeople(a_intfc, version);
            } else if (type == DovahHub::Family::kRecord) {
                DovahHub::Family::Load(a_intfc, version, length);
            } else if (type == DovahHub::PlayerOutfits::kRecord) {
                DovahHub::PlayerOutfits::Load(a_intfc, version, length);
            } else if (type == DovahHub::Biography::kRecord) {
                DovahHub::Biography::Load(a_intfc, version, length);
            } else if (type == DovahHub::Together::kRecord) {
                DovahHub::Together::Load(a_intfc, version, length);
            } else if (type == DovahHub::Scrapbook::kRecord) {
                DovahHub::Scrapbook::Load(a_intfc, version, length);
            } else if (type == DovahHub::Talk::kRecord) {
                DovahHub::Talk::Load(a_intfc, version, length);
            } else if (type == DovahHub::Homes::kRecord) {
                DovahHub::Homes::Load(a_intfc, version, length);
            }
        }
    }

    // Called before every load and on a new game: a save without DovahHub
    // records starts with an empty history.
    void OnCosaveRevert(SKSE::SerializationInterface*)
    {
        ++g_characterGeneration;
        {
            const std::lock_guard lock{ g_saveChoicesMutex };
            g_saveWardrobe = "{}";
            g_saveRanks.clear();
            g_lastGoodChoices.clear();
        }
        ++g_obodyPresetRequest;
        g_saveReady = false;
        ++g_storyUiRequest;
        DovahHub::Biography::Revert();
        DovahHub::Together::Revert();
        DovahHub::Scrapbook::Revert();
        DovahHub::Talk::Revert();
        DovahHub::Homes::Revert();
        g_libraryBookReturn.Cancel();
        DovahHub::Family::Revert();
        DovahHub::PlayerOutfits::Revert();
        {
            const std::lock_guard lock{ g_bestiaryMutex };
            g_bestiary.clear();
            g_recordedDeaths.clear();
            g_bestiaryDropped = 0;
        }
        {
            const std::lock_guard lock{ g_journeyMutex };
            g_journey.clear();
            g_journeyDropped = 0;
        }
        {
            const std::lock_guard lock{ g_seenMutex };
            g_seenPeople.clear();
            g_seenNew = 0;
        }
        const std::lock_guard lock{ g_encounterMutex };
        g_encounters.clear();
        ClearCharacterFileState();
    }

    void RefreshSettings(Host::View::ViewHandle view, const char* outcome);
    bool SaveSettings();

    // --- Session state: the open tab and each tab's selection, as the page's own keys. Written
    // to DovahHub.ini ([Session]) on close and handed back at DOM-ready, so a new session reopens
    // where you were. Main-thread only. ---
    struct ViewStateKey
    {
        const char* field; // the page's JSON field
        const char* ini;   // the DovahHub.ini key
    };

    constexpr ViewStateKey kViewStateKeys[] = {
        { "route", "LastTab" }, { "integration", "LastIntegration" }, { "inventory", "LastInventory" }, { "magic", "LastMagic" },
        { "map", "LastMap" }, { "quests", "LastQuest" }, { "people", "LastPerson" },
        { "companions", "LastCompanion" }, { "alchemy", "LastAlchemy" }, { "alchemyMode", "LastAlchemyMode" },
        { "bestiary", "LastBestiary" }, { "library", "LastLibrary" }
    };
    constexpr std::size_t kMaxViewStateValue = 256;

    std::unordered_map<std::string, std::string> g_viewState;
    bool g_viewStateDirty = false;

    // One line in the ini: no line breaks, bounded length.
    std::string CleanViewStateValue(std::string value)
    {
        value.erase(std::remove_if(value.begin(), value.end(), [](char c) { return c == '\r' || c == '\n'; }), value.end());
        if (value.size() > kMaxViewStateValue) {
            value.clear();
        }
        return value;
    }

    void OnWebSaveViewState(const char* a_payload)
    {
        std::vector<std::pair<std::string, std::string>> values;
        for (const auto& key : kViewStateKeys) {
            values.emplace_back(key.field, CleanViewStateValue(ExtractJsonStringField(a_payload, key.field)));
        }
        SKSE::GetTaskInterface()->AddTask([values]() {
            for (const auto& [field, value] : values) {
                auto& slot = g_viewState[field];
                if (slot != value) {
                    slot = value;
                    g_viewStateDirty = true;
                }
                if (field == "route") {
                    DovahHub::ModuleHost::OnActiveRoute(value);
                }
            }
        });
    }

    // The alchemy test hides the game's alchemy screen while we're shown over it. Every close
    // shows it again; if that menu has already closed there's nothing to do.
    bool g_alchemyProbeHidden = false;

    void RestoreAlchemyProbeMenu()
    {
        if (!g_alchemyProbeHidden) {
            return;
        }
        g_alchemyProbeHidden = false;
        SKSE::GetTaskInterface()->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            if (!menu || !menu->uiMovie) {
                logger::info("DovahHub: station probe: game menu already closed; nothing to show again");
                return;
            }
            menu->uiMovie->SetVisible(true);
            logger::info("DovahHub: station probe: game menu screen shown again");
        });
    }

    // Hide the HUD while open, as the game's menus do; HUD-based minimaps otherwise show through
    // the item preview's see-through box. Only a HUD that was visible is hidden and restored.
    bool g_hudHiddenByDovahHub = false;

    void SetHudHiddenForDovahHub(bool a_hide)
    {
        SKSE::GetTaskInterface()->AddUITask([a_hide]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu(RE::HUDMenu::MENU_NAME) : RE::GPtr<RE::IMenu>{};
            if (!menu || !menu->uiMovie) {
                g_hudHiddenByDovahHub = false;
                return;
            }
            if (a_hide) {
                if (!g_hudHiddenByDovahHub && menu->uiMovie->GetVisible()) {
                    menu->uiMovie->SetVisible(false);
                    g_hudHiddenByDovahHub = true;
                }
            } else if (g_hudHiddenByDovahHub) {
                menu->uiMovie->SetVisible(true);
                g_hudHiddenByDovahHub = false;
            }
        });
    }

    void RestoreContainerMenu();  // below
    void RestoreBarterMenu();  // below
    void RestoreImproveMenu();  // below
    void RestoreGiftMenu();  // below

    void CloseView()
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view) || !g_isOpen || g_closePending) {
            return;
        }

        g_closePending = true;
        ++g_obodyPresetRequest;
        ++g_storyUiRequest;
        g_isOpen = false;
        g_surfacesAllowed = false;
        DovahHub::ModuleHost::SetOpen(false);

        // The station test hands the game's menu back open.
        const bool gameMenuStays = g_alchemyProbeHidden;
        RestoreAlchemyProbeMenu();
        RestoreContainerMenu();
        RestoreBarterMenu();
        RestoreImproveMenu();
        RestoreGiftMenu();
        SetHudHiddenForDovahHub(false);
        SKSE::GetTaskInterface()->AddTask([gameMenuStays]() { StopNativeItem3D(!gameMenuStays); });

        // The open mod menu closes with us.
        CloseMcmMod("DovahHub closed");

        // The taken-over station is never used after a close.
        if (g_craftStation) {
            logger::info("DovahHub: crafting station {} released", g_craftStation->name);
            g_craftStation.reset();
        }

        if (g_viewStateDirty) {
            g_viewStateDirty = false;
            SaveSettings();
            logger::info("DovahHub: last tab and selections saved ({})", g_viewState["route"]);
        }

        // The item-preview surface is a separate compositor layer, independent of the view's own
        // show/hide; it would keep rendering after Escape unless hidden here.
        if (g_renderLayerApi && g_previewSurface != Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            g_renderLayerApi->SetVisible(g_previewSurface, false);
        }
        if (g_renderLayerApi && g_peopleSurface != Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            g_renderLayerApi->SetVisible(g_peopleSurface, false);
        }

        // The page's gamepad poll stops until the next open.
        g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubClosed && window.dovahhubClosed();");
        logger::info("DovahHub: Unfocus requested");
        g_viewApi->Unfocus(g_view);
        logger::info("DovahHub: deferred hide queued");

        SKSE::GetTaskInterface()->AddUITask([]() {
            if (!g_closePending) {
                return;
            }

            g_closePending = false;
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
                logger::warn("DovahHub: deferred hide skipped because the Meridian view is invalid");
                return;
            }

            const bool hidden = g_viewApi->Hide(g_view);
            logger::info("DovahHub: hide completed ({})", hidden ? "true" : "false");
            logger::info("DovahHub: close complete");
            LogPlayerExtraLock("close");
        });
    }

    // --- One inventory action, on the game thread. Everything from the page is re-checked: the
    // item is looked up again in the current inventory, its kind decides what's allowed, quest
    // items and worn instances are never dropped. The calls are the ones the vanilla Inventory
    // menu makes, applied immediately (queueEquip false, applyNow true) so the result shows while
    // paused. ---
    struct InventoryActionOutcome
    {
        bool ok = false;
        std::string message;
        bool readBook = false; // close DovahHub, then let the game open the book
        std::string followUp;  // a second action to run on the next task (hand moves)
    };

    InventoryActionOutcome PerformInventoryAction(RE::FormID formId, const std::string& action, std::int32_t requested)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* equipManager = RE::ActorEquipManager::GetSingleton();
        if (!player || !equipManager) {
            return { false, "The game isn't ready for that right now." };
        }

        // Freeze guard: these actions write the player's inventory, which write-locks the extra-data
        // lock. If a reader is stuck holding it, writing would hang the game, so refuse instead.
        if (const auto lock = ReadPlayerExtraLock(); lock && (lock->readers != 0 || lock->writeLocked)) {
            LogPlayerExtraLock("inventory action refused");
            return { false, "The game is busy — try again in a moment." };
        }

        auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(formId);
        if (!object) {
            return { false, "That item no longer exists." };
        }
        auto inventory = player->GetInventory();
        const auto it = inventory.find(object);
        if (it == inventory.end() || it->second.first <= 0 || !it->second.second) {
            return { false, "That item is no longer in your inventory." };
        }
        auto& entry = *it->second.second;
        const char* rawName = entry.GetDisplayName();
        const std::string name = rawName && rawName[0] != '\0' ? rawName : "item";
        const auto kind = ClassifyItem(object);
        const auto inst = InspectInstances(entry, it->second.first);
        const std::int32_t unwornCount = inst.total - inst.wornCount;

        // The instance to act on: plain (no extra data) first, else the
        // first unworn stack -- enchanted or tempered copies carry extra data.
        const auto unwornInstance = [&]() -> std::optional<RE::ExtraDataList*> {
            if (inst.plainCount > 0) {
                return static_cast<RE::ExtraDataList*>(nullptr);
            }
            if (!inst.unworn.empty()) {
                return inst.unworn.front().first;
            }
            return std::nullopt;
        };

        if (action == "equip" || action == "equipLeft") {
            const bool left = action == "equipLeft";
            if (!IsEquippable(kind) || (left && (kind != ItemKind::OneHandedWeapon || !g_leftHandSlot))) {
                return { false, Ui("{0} can't be equipped that way.", name) };
            }
            const auto instance = unwornInstance();
            if (!instance) {
                return { false, Ui("{0} is already equipped.", name) };
            }
            const std::uint32_t count = kind == ItemKind::Ammo ? static_cast<std::uint32_t>(unwornCount) : 1u;
            equipManager->EquipObject(player, object, *instance, count, left ? g_leftHandSlot : nullptr, false, false, true, true);
            return { true, left ? Ui("Equipped {0} in your left hand.", name) : Ui("Equipped {0}.", name) };
        }

        if (action == "unequip") {
            if (inst.wornCount <= 0) {
                return { false, Ui("{0} isn't equipped.", name) };
            }
            auto* worn = inst.wornRight ? inst.wornRight : inst.wornLeft;
            const RE::BGSEquipSlot* slot = worn == inst.wornLeft && !inst.wornRight ? g_leftHandSlot : nullptr;
            const std::uint32_t count = kind == ItemKind::Ammo ? static_cast<std::uint32_t>(inst.wornCount) : 1u;
            equipManager->UnequipObject(player, object, worn, count, slot, false, false, true, true);
            return { true, Ui("Unequipped {0}.", name) };
        }

        if (action == "moveLeft" || action == "moveRight") {
            const bool toLeft = action == "moveLeft";
            auto* from = toLeft ? inst.wornRight : inst.wornLeft;
            auto* other = toLeft ? inst.wornLeft : inst.wornRight;
            if (kind != ItemKind::OneHandedWeapon || !g_leftHandSlot || !from || other || unwornCount != 0) {
                return { false, Ui("{0} can't be moved that way.", name) };
            }
            // Only the unequip happens here. The equip runs on the next task against a fresh inventory
            // read, so no ExtraDataList pointer is held across the change.
            equipManager->UnequipObject(player, object, from, 1, toLeft ? nullptr : g_leftHandSlot, false, false, true, true);
            InventoryActionOutcome outcome{ true, Ui("Unequipped {0}.", name) };
            outcome.followUp = toLeft ? "equipLeft" : "equip";
            return outcome;
        }

        if (action == "unequipLeft") {
            if (!inst.wornLeft || kind != ItemKind::OneHandedWeapon || !g_leftHandSlot) {
                return { false, Ui("{0} isn't in your left hand.", name) };
            }
            equipManager->UnequipObject(player, object, inst.wornLeft, 1, g_leftHandSlot, false, false, true, true);
            return { true, Ui("Unequipped {0} from your left hand.", name) };
        }

        if (action == "use") {
            if (kind != ItemKind::Consumable) {
                return { false, Ui("{0} can't be used from here.", name) };
            }
            const auto instance = unwornInstance();
            if (!instance) {
                return { false, Ui("{0} can't be used right now.", name) };
            }
            equipManager->EquipObject(player, object, *instance, 1, nullptr, false, false, true, true);
            return { true, Ui("Used {0}.", name) };
        }

        if (action == "read") {
            auto* book = object->As<RE::TESObjectBOOK>();
            if (kind != ItemKind::Book || !book) {
                return { false, Ui("{0} isn't something you can read.", name) };
            }
            // TESObjectBOOK::Read is the game's reading step: marks it read, gives a skill book's increase
            // once, teaches a tome's spell. Tomes have no book screen, so they're learned in place; other
            // books then open the game's BookMenu (see OnWebInventoryAction).
            if (book->TeachesSpell()) {
                auto* spell = book->GetSpell();
                const char* rawSpellName = spell ? spell->GetName() : nullptr;
                const std::string spellName = rawSpellName && rawSpellName[0] != '\0' ? rawSpellName : "that spell";
                if (spell && player->HasSpell(spell)) {
                    return { false, Ui("You already know {0}.", spellName) };
                }
                book->Read(player);
                if (spell && player->HasSpell(spell)) {
                    return { true, Ui("Learned {0}.", spellName) };
                }
                return { true, "Read " + name + "." };
            }
            book->Read(player);
            return { true, "", true };
        }

        if (action == "drop") {
            if (entry.IsQuestObject()) {
                return { false, "Quest items can't be dropped." };
            }
            if (unwornCount <= 0) {
                return { false, Ui("Unequip {0} before dropping it.", name) };
            }
            const std::int32_t count = std::clamp<std::int32_t>(requested, 1, unwornCount);
            std::int32_t remaining = count;
            if (inst.plainCount > 0) {
                const auto take = (std::min)(remaining, inst.plainCount);
                player->DropObject(object, nullptr, take);
                remaining -= take;
            }
            for (const auto& [xList, stackCount] : inst.unworn) {
                if (remaining <= 0) {
                    break;
                }
                const auto take = (std::min)(remaining, stackCount);
                player->DropObject(object, xList, take);
                remaining -= take;
            }
            const auto dropped = count - remaining;
            return { true, dropped == 1 ? Ui("Dropped {0}.", name) : Ui("Dropped {0} × {1}.", dropped, name) };
        }

        if (action == "favorite" || action == "unfavorite") {
            auto* changes = player->GetInventoryChanges();
            auto* realEntry = FindRealInventoryEntry(player, object);
            if (!changes || !realEntry) {
                return { false, Ui("{0} can't be favourited from here.", name) };
            }
            if (action == "favorite") {
                RE::ExtraDataList* xList = realEntry->extraLists && !realEntry->extraLists->empty() ? realEntry->extraLists->front() : nullptr;
                changes->SetFavorite(realEntry, xList);
                return { true, Ui("Added {0} to favourites.", name) };
            }
            RE::ExtraDataList* favoriteList = nullptr;
            if (realEntry->extraLists) {
                for (auto* xList : *realEntry->extraLists) {
                    if (xList && xList->HasType<RE::ExtraHotkey>()) {
                        favoriteList = xList;
                        break;
                    }
                }
            }
            if (!favoriteList) {
                return { false, Ui("{0} isn't a favourite.", name) };
            }
            changes->RemoveFavorite(realEntry, favoriteList);
            return { true, Ui("Removed {0} from favourites.", name) };
        }

        return { false, "Unknown action." };
    }

    void SendInventoryActionResult(bool ok, const std::string& message)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        std::string script = "window.dovahhubInventoryActionResult({\"ok\":";
        script += ok ? "true" : "false";
        script += ",\"message\":";
        script += EscapeJavaScriptString(message);
        script += "});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // Page-side diagnostics: decisions the page makes before anything reaches native (e.g. an
    // action it chose not to send), so they appear in DovahHub.log. Plain text, capped, control
    // characters replaced; nothing is acted on.
    void OnWebLog(const char* a_payload)
    {
        std::string text = a_payload ? a_payload : "";
        if (text.size() > 300) {
            text.resize(300);
        }
        for (auto& c : text) {
            if (static_cast<unsigned char>(c) < 0x20) {
                c = ' ';
            }
        }
        logger::info("DovahHub: page: {}", text);
    }

    // --- Charge an enchanted weapon with a soul gem through the game's own inventory menu. In the
    // inventory SWF, AttemptChargeItem calls GameDelegate "ShowSoulGemList"; the game fills the
    // item card's list (ItemCard.ItemList = CardList_mc.List_mc) with gems, and picking one calls
    // "ItemCardListCallback" with its index. The game does the charging (perks, Azura's Star, using
    // up the gem). We open InventoryMenu hidden, select the item as the list would (and check the
    // game reads the same entry back), and close it as soon as we're done so it never takes the
    // player's buttons: once to read the gem list, once to charge with the chosen gem (found again
    // by name). Our item 3D is paused while the game's menu has the renderer. ---
    struct ChargeRequest
    {
        RE::FormID formId = 0;
        int gemIndex = -1;        // -1: just list the gems
        std::string gemText;      // the gem picked, to find it again
    };
    std::atomic<bool> g_chargeBusy{ false };

    void SendChargeResult(const nlohmann::json& a_result)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        const std::string script = "window.dovahhubChargeResult && window.dovahhubChargeResult(" + a_result.dump() + ");";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // The menu's row for this item that is most in need of charge.
    int FindChargeRow(RE::ItemList* a_list, RE::FormID a_formId, double* a_charge)
    {
        int best = -1;
        double bestCharge = 101.0;
        for (int i = 0; i < static_cast<int>(a_list->items.size()); ++i) {
            auto* item = a_list->items[i];
            auto* data = item ? item->data.objDesc : nullptr;
            if (!data || !data->object || data->object->GetFormID() != a_formId) {
                continue;
            }
            const auto charge = data->GetEnchantmentCharge();
            if (charge && *charge < bestCharge) {
                best = i;
                bestCharge = *charge;
            }
        }
        if (a_charge) {
            *a_charge = bestCharge;
        }
        return best;
    }

    // The item card's list entries, as the game filled them.
    std::vector<std::string> ReadCardList(RE::InventoryMenu* a_menu)
    {
        std::vector<std::string> texts;
        RE::GFxValue card, list, entries;
        auto& root = a_menu->GetRuntimeData().root;
        if (!root.GetMember("itemCard", &card) || !card.IsObject()) {
            logger::warn("DovahHub: charge: the menu has no itemCard");
            return texts;
        }
        if (!card.GetMember("ItemList", &list) || !list.IsObject()) {
            RE::GFxValue holder;
            if (!card.GetMember("CardList_mc", &holder) || !holder.GetMember("List_mc", &list) || !list.IsObject()) {
                logger::warn("DovahHub: charge: the item card has no list");
                return texts;
            }
        }
        if (!list.GetMember("entryList", &entries) || !entries.IsArray()) {
            logger::warn("DovahHub: charge: the item card list has no entries array");
            return texts;
        }
        const auto size = entries.GetArraySize();
        for (std::uint32_t i = 0; i < size && i < 64; ++i) {
            RE::GFxValue entry, text;
            entries.GetElement(i, &entry);
            if (i == 0) {
                std::string members;
                entry.VisitMembers([&members](const char* a_name, const RE::GFxValue& a_value) {
                    members += std::format("{}{}={}", members.empty() ? "" : ", ", a_name ? a_name : "?",
                                           a_value.IsNumber() ? std::format("{}", a_value.GetNumber()) :
                                           a_value.IsString() ? std::string(a_value.GetString()) : "(other)");
                });
                logger::info("DovahHub: charge: first soul gem entry: {}", members);
            }
            texts.emplace_back(entry.GetMember("text", &text) && text.IsString() ? text.GetString() : "");
        }
        return texts;
    }

    void FinishChargeMenu()
    {
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }
        // DovahHub's item 3D back once the game's menu has gone.
        std::thread([]() {
            for (int i = 0; i < 60; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                auto* ui = RE::UI::GetSingleton();
                if (!ui || !ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME)) {
                    break;
                }
            }
            SKSE::GetTaskInterface()->AddTask([]() {
                if (g_isOpen) {
                    StartNativeItem3D();
                }
                g_chargeBusy = false;
                if (g_viewApi && g_viewApi->IsValid(g_view)) {
                    RefreshInventory(g_view);  // the charge and the soul gems used
                    g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubChargeMenuClosed && window.dovahhubChargeMenuClosed();");
                }
            });
        }).detach();
    }

    // With the menu open: select the item, open the gem list, and either
    // report it or charge with the gem asked for.
    void ChargeWithMenu(RE::InventoryMenu* a_menu, const ChargeRequest& a_request)
    {
        auto* list = a_menu->GetRuntimeData().itemList;
        nlohmann::json result{ { "formId", std::to_string(a_request.formId) } };
        double before = 101.0;
        const int row = list ? FindChargeRow(list, a_request.formId, &before) : -1;
        if (row < 0 || before >= 100.0) {
            result["ok"] = false;
            result["message"] = row < 0 ? "The game's menu doesn't list it." : "It's fully charged.";
            SendChargeResult(result);
            return;
        }
        auto* item = list->items[row];
        RE::GFxValue selected;
        selected.SetNumber(static_cast<double>(row));
        list->root.SetMember("selectedIndex", selected);
        if (list->GetSelectedItem() != item) {
            list->root.SetMember("_selectedIndex", selected);
        }
        if (list->GetSelectedItem() != item) {
            logger::warn("DovahHub: charge: couldn't select row {} in the game's menu", row);
            result["ok"] = false;
            result["message"] = "Couldn't select it in the game's menu.";
            SendChargeResult(result);
            return;
        }
        RE::GFxValue none;
        a_menu->fxDelegate->Callback(a_menu->uiMovie.get(), "ShowSoulGemList", &none, 0);
        const auto gems = ReadCardList(a_menu);
        logger::info("DovahHub: charge: {:08X} row {} at {:.1f}%: {} soul gem entr(ies)", a_request.formId, row, before, gems.size());
        if (a_request.gemIndex < 0) {
            result["ok"] = !gems.empty();
            result["gems"] = gems;
            result["charge"] = before;
            if (gems.empty()) {
                result["message"] = "You have no soul gems with a soul in them.";
            }
            SendChargeResult(result);
            return;
        }
        int index = a_request.gemIndex;
        if (index >= static_cast<int>(gems.size()) || gems[index] != a_request.gemText) {
            index = -1;
            for (int i = 0; i < static_cast<int>(gems.size()); ++i) {
                if (gems[i] == a_request.gemText) {
                    index = i;
                    break;
                }
            }
        }
        if (index < 0) {
            result["ok"] = false;
            result["message"] = "That soul gem isn't there any more.";
            SendChargeResult(result);
            return;
        }
        RE::GFxValue args[1];
        args[0].SetNumber(static_cast<double>(index));
        a_menu->fxDelegate->Callback(a_menu->uiMovie.get(), "ItemCardListCallback", args, 1);
        double after = 101.0;
        FindChargeRow(list, a_request.formId, &after);
        // The charged row may now be full (and so not "in need"): read the
        // item's charge from the player's inventory to be sure.
        if (after >= 100.0 || after <= before) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(a_request.formId);
            if (player && object) {
                for (const auto& [carried, held] : player->GetInventory([object](RE::TESBoundObject& a_object) { return &a_object == object; })) {
                    if (held.second) {
                        if (const auto charge = held.second->GetEnchantmentCharge()) {
                            after = *charge;
                        }
                    }
                }
            }
        }
        logger::info("DovahHub: charge: ItemCardListCallback {} ('{}'): {:.1f}% -> {:.1f}%", index, a_request.gemText, before, after);
        const bool charged = after > before + 0.01;
        result["ok"] = charged;
        result["charged"] = true;
        result["charge"] = after;
        result["message"] = charged ? Ui("Charged to {0}%.", std::format("{:.0f}", (std::min)(after, 100.0))) : "The game didn't charge it.";
        SendChargeResult(result);
    }

    void RunChargeRequest(ChargeRequest a_request, int a_tries)
    {
        std::thread([a_request, a_tries]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            SKSE::GetTaskInterface()->AddUITask([a_request, a_tries]() {
                auto* ui = RE::UI::GetSingleton();
                const auto menu = ui ? ui->GetMenu<RE::InventoryMenu>() : RE::GPtr<RE::InventoryMenu>{};
                const bool ready = menu && menu->uiMovie && menu->fxDelegate && menu->GetRuntimeData().itemList &&
                                   !menu->GetRuntimeData().itemList->items.empty();
                if (menu && menu->uiMovie) {
                    menu->uiMovie->SetVisible(false);  // never shown over DovahHub
                }
                if (!ready) {
                    if (a_tries > 0) {
                        RunChargeRequest(a_request, a_tries - 1);
                        return;
                    }
                    logger::warn("DovahHub: charge: the game's inventory menu didn't open");
                    SendChargeResult({ { "formId", std::to_string(a_request.formId) }, { "ok", false }, { "message", "The game's inventory didn't open." } });
                    FinishChargeMenu();
                    return;
                }
                ChargeWithMenu(menu.get(), a_request);
                FinishChargeMenu();
            });
        }).detach();
    }

    // Page: {formId, gem (index, -1 = list the gems), gemText}.
    void OnWebCharge(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        ChargeRequest charge;
        const std::string text = request.value("formId", std::string());
        std::from_chars(text.data(), text.data() + text.size(), charge.formId);
        charge.gemIndex = request.value("gem", -1);
        charge.gemText = request.value("gemText", std::string());
        if (!charge.formId) {
            return;
        }
        if (g_chargeBusy.exchange(true)) {
            SendChargeResult({ { "formId", text }, { "ok", false }, { "message", "Still busy with the last one." } });
            return;
        }
        SKSE::GetTaskInterface()->AddTask([charge]() {
            auto* ui = RE::UI::GetSingleton();
            auto* queue = RE::UIMessageQueue::GetSingleton();
            if (!ui || !queue || ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME)) {
                g_chargeBusy = false;
                SendChargeResult({ { "formId", std::to_string(charge.formId) }, { "ok", false }, { "message", "The game's inventory is busy." } });
                return;
            }
            StopNativeItem3D();
            queue->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
            logger::info("DovahHub: charge: opening the game's inventory hidden for {:08X} ({})", charge.formId,
                         charge.gemIndex < 0 ? std::string("list gems") : "gem " + charge.gemText);
            RunChargeRequest(charge, 60);
        });
    }

    // The item card. When an item is selected ({formId}) the reply carries what the game's card
    // shows: damage or armour (GetDamage / GetArmorValue, perks included), a weapon's stagger,
    // speed and reach, the enchantment's or potion's text from the game's description builder
    // (MagicSystem 11299/11427), charge left, and a soul gem's soul. Ingredients list only
    // discovered effects.
    void OnWebItemDetail(const char* a_payload)
    {
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        // Whose copy: "player" (default), "container" (the open container or person) or "vendor".
        const std::string owner = ExtractJsonStringField(a_payload, "owner");
        RE::FormID formId = 0;
        const auto [end, error] = std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        if (error != std::errc{} || formId == 0) {
            return;
        }
        // UI task: the game's item card is built on the HUD movie.
        SKSE::GetTaskInterface()->AddUITask([formId, formIdText, owner]() {
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(formId);
            if (!player || !object) {
                return;
            }
            std::optional<InventoryMap> own;
            const auto& inventory = InventoryOf(player, nullptr, own);
            RE::InventoryEntryData* entry = nullptr;
            InventoryMap ownerInventory;
            std::unique_ptr<RE::InventoryEntryData> baseEntry;
            if (owner.empty() || owner == "player") {
                if (const auto it = inventory.find(object); it != inventory.end() && it->second.second) {
                    entry = it->second.second.get();
                }
            } else if (owner != "record") {  // "record": the item as its record makes it (a forge recipe's result)
                RE::TESObjectREFRPtr target;
                RE::LookupReferenceByHandle(owner == "vendor" ? RE::BarterMenu::GetTargetRefHandle() : RE::ContainerMenu::GetTargetRefHandle(), target);
                if (target) {
                    ownerInventory = target->GetInventory([object](RE::TESBoundObject& a_object) { return &a_object == object; });
                    if (const auto it = ownerInventory.find(object); it != ownerInventory.end() && it->second.second) {
                        entry = it->second.second.get();
                    }
                }
            }
            // Not in that inventory (a merchant's chest stock, say): the
            // item as its record makes it, through a fresh entry.
            if (!entry) {
                if (owner.empty() || owner == "player") {
                    return;
                }
                baseEntry = std::make_unique<RE::InventoryEntryData>(object, 1);
                entry = baseEntry.get();
            }
            nlohmann::json detail{ { "formId", formIdText }, { "owner", owner.empty() ? std::string("player") : owner } };
            const auto round1 = [](float a_value) { return std::round(a_value * 10.0f) / 10.0f; };
            if (auto* weapon = object->As<RE::TESObjectWEAP>()) {
                const float damage = player->GetDamage(entry);
                if (std::isfinite(damage)) {
                    detail["damage"] = round1(damage);
                }
                const auto& data = weapon->weaponData;
                if (!weapon->IsStaff() && !weapon->IsBow() && !weapon->IsCrossbow()) {
                    detail["reach"] = round1(data.reach);
                }
                detail["speed"] = round1(data.speed);
                detail["stagger"] = round1(data.staggerValue);
            } else if (object->IsArmor()) {
                const float armor = player->GetArmorValue(entry);
                if (std::isfinite(armor) && armor > 0.0f) {
                    detail["armor"] = round1(armor);
                }
            } else if (auto* ammo = object->As<RE::TESAmmo>()) {
                const float damage = player->GetDamage(entry);
                detail["damage"] = round1(std::isfinite(damage) && damage > 0.0f ? damage : ammo->GetRuntimeData().data.damage);
            }

            std::string description;
            if (auto* enchantment = entry->GetEnchantment()) {
                RE::BSString built;
                RE::MagicSystem::GetMagicItemDescription(built, enchantment, "", "");
                description = built.data() ? built.data() : "";
                if (const auto charge = entry->GetEnchantmentCharge()) {
                    detail["charge"] = std::clamp(*charge, 0.0, 100.0);
                }
            } else if (auto* ingredient = object->As<RE::IngredientItem>()) {
                std::vector<std::string> known;
                for (std::uint32_t i = 0; i < ingredient->effects.size() && i < 16; ++i) {
                    auto* effect = ingredient->effects[i];
                    const char* name = effect && effect->baseEffect ? effect->baseEffect->GetFullName() : nullptr;
                    if ((ingredient->gamedata.knownEffectFlags & (1u << i)) != 0 && name && *name) {
                        known.emplace_back(name);
                    }
                }
                detail["knownEffects"] = known;
                detail["effectCount"] = ingredient->effects.size();
            } else if (auto* magic = object->As<RE::MagicItem>()) {
                // Potions, poisons, food and scrolls: the game's own text.
                RE::BSString built;
                RE::MagicSystem::GetMagicItemDescription(built, magic, "", "");
                description = built.data() ? built.data() : "";
            } else if (auto* gem = object->As<RE::TESSoulGem>()) {
                static constexpr const char* kSouls[] = { "Empty", "Petty", "Lesser", "Common", "Greater", "Grand" };
                const auto soul = static_cast<int>(entry->GetSoulLevel());
                const auto size = static_cast<int>(gem->GetMaximumCapacity());
                detail["soul"] = soul >= 0 && soul <= 5 ? kSouls[soul] : "Empty";
                detail["gemSize"] = size >= 0 && size <= 5 ? kSouls[size] : "";
            }
            if (description.empty()) {
                if (auto* described = object->As<RE::TESDescription>(); described && !object->As<RE::TESObjectBOOK>()) {
                    description = DescriptionOf(described, object);
                }
            }
            detail["description"] = StripNumberTags(description);

            // The vanilla bottom bar: armour rating or weapon damage, and how the selected item would
            // change it. ItemCard::SetItem (51019/51897) builds the same card object the inventory menu
            // shows, armorChange / damageChange included (set bonuses count), here on the always-loaded HUD
            // movie. The armour rating is the DamageResist actor value.
            detail["armorTotal"] = player->GetActorValue(RE::ActorValue::kDamageResist);
            {
                float damage = -1.0f;
                for (const auto& [carried, held] : inventory) {
                    if (carried && carried->IsWeapon() && held.second && held.second->IsWorn(false)) {
                        damage = player->GetDamage(held.second.get());
                        break;
                    }
                }
                if (damage < 0.0f) {
                    damage = player->GetActorValue(RE::ActorValue::kUnarmedDamage);
                }
                detail["damageTotal"] = round1(damage);
            }
            auto* ui = RE::UI::GetSingleton();
            const auto hud = ui ? ui->GetMenu(RE::HUDMenu::MENU_NAME) : RE::GPtr<RE::IMenu>{};
            if (hud && hud->uiMovie) {
                RE::ItemCard card(hud->uiMovie.get());
                card.SetItem(entry, false);
                static bool logged = false;
                if (!logged) {
                    logged = true;
                    std::string members;
                    card.obj.VisitMembers([&members](const char* a_name, const RE::GFxValue& a_value) {
                        members += std::format("{}{}={}", members.empty() ? "" : ", ", a_name ? a_name : "?",
                                               a_value.IsNumber() ? std::format("{}", a_value.GetNumber()) :
                                               a_value.IsString() ? std::string(a_value.GetString()) :
                                               a_value.IsBool() ? (a_value.GetBool() ? "true" : "false") : "(object)");
                    });
                    float pieces = 0.0f;
                    for (const auto& [carried, held] : inventory) {
                        if (carried && carried->IsArmor() && held.second && (held.second->IsWorn(false) || held.second->IsWorn(true))) {
                            pieces += player->GetArmorValue(held.second.get());
                        }
                    }
                    logger::info("DovahHub: item card for {:08X}: {}", formId, members);
                    logger::info("DovahHub: armour rating: DamageResist {}, CalcArmorRating {}, worn pieces {}",
                                 player->GetActorValue(RE::ActorValue::kDamageResist), player->CalcArmorRating(), pieces);
                }
                for (const char* key : { "armorChange", "damageChange" }) {
                    RE::GFxValue value;
                    if (card.obj.GetMember(key, &value) && value.IsNumber() && std::isfinite(value.GetNumber())) {
                        detail[key] = value.GetNumber();
                    }
                }
            }
            const std::string script = "window.dovahhubSetItemDetail && window.dovahhubSetItemDetail(" + detail.dump() + ");";
            g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        });
    }

    void OnWebInventoryAction(const char* a_payload)
    {
        // Logged on arrival, before any parsing, so a request that never
        // gets as far as the action log below is still visible.
        logger::info("DovahHub: inventory action request received ({})", a_payload ? a_payload : "<null>");
        // CEF callback thread: copy what we need, act on the game thread.
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        const std::string action = ExtractJsonStringField(a_payload, "action");
        const auto requested = ExtractJsonNumberField(a_payload, "count");
        RE::FormID formId = 0;
        const auto [end, error] = std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        if (error != std::errc{} || end != formIdText.data() + formIdText.size() || formId == 0 || action.empty()) {
            logger::warn("DovahHub: inventory action rejected because the payload was malformed");
            return;
        }
        const std::int32_t count = requested && std::isfinite(*requested) && *requested >= 1.0 && *requested <= 1'000'000.0
                                       ? static_cast<std::int32_t>(*requested)
                                       : 1;

        SKSE::GetTaskInterface()->AddTask([formId, action, count]() {
            const auto outcome = PerformInventoryAction(formId, action, count);
            logger::info("DovahHub: inventory action {} on {:08X} -> {} ({})", action, formId, outcome.ok ? "ok" : "refused", outcome.message);

            if (outcome.readBook) {
                // Equipping a book only applies its effects and never opens a book screen. Open the game's
                // BookMenu for the carried book instead (no "Take" button), from a UI task queued after
                // CloseView so we're gone first.
                CloseView();
                SKSE::GetTaskInterface()->AddUITask([formId]() {
                    auto* book = RE::TESForm::LookupByID<RE::TESObjectBOOK>(formId);
                    if (!book) {
                        logger::warn("DovahHub: read book {:08X} skipped because the book was not found", formId);
                        return;
                    }
                    RE::BookMenu::OpenMenuFromBaseForm(book);
                    logger::info("DovahHub: book menu opened for {:08X}", formId);
                });
                return;
            }

            // Refresh on the next task so the change has applied, then say
            // how it went (the refreshed inventory arrives first).
            const auto finish = [](bool ok, std::string message) {
                SKSE::GetTaskInterface()->AddTask([ok, message = std::move(message)]() {
                    LogPlayerExtraLock("inventory action");
                    std::optional<InventoryMap> inventory;
                    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                        inventory.emplace(player->GetInventory());
                    }
                    const InventoryMap* shared = inventory ? &*inventory : nullptr;
                    RefreshInventory(g_view, shared);
                    RefreshPlayerName(g_view, shared);
                    RefreshLoot(g_view, shared);
                    RefreshSpells(g_view);
                    RefreshCharacter(g_view, shared);
                    RefreshAlchemy(g_view, shared);
                    SendInventoryActionResult(ok, message);
                });
            };

            if (outcome.ok && !outcome.followUp.empty()) {
                // Hand move: the unequip is done; equip into the other hand
                // on the next task, re-validated from scratch.
                SKSE::GetTaskInterface()->AddTask([formId, followUp = outcome.followUp, finish]() {
                    const auto second = PerformInventoryAction(formId, followUp, 1);
                    logger::info("DovahHub: inventory action {} on {:08X} -> {} ({})", followUp, formId, second.ok ? "ok" : "refused", second.message);
                    finish(second.ok, second.message);
                });
                return;
            }
            finish(outcome.ok, outcome.message);
        });
    }

    // --- One magic action, on the game thread. The form is looked up again and must be something
    // the player knows: a spell from the same VisitSpells walk the Magic tab uses (covers racial
    // powers, which Actor::HasSpell may miss), or a known shout. No unequip: there's no safe call
    // for it, so equipping another spell replaces one. ---
    class SpellMembershipVisitor final : public RE::Actor::ForEachSpellVisitor
    {
    public:
        explicit SpellMembershipVisitor(const RE::SpellItem* target) :
            target_(target)
        {}

        RE::BSContainer::ForEachResult Visit(RE::SpellItem* spell) override
        {
            if (spell == target_) {
                found = true;
                return RE::BSContainer::ForEachResult::kStop;
            }
            return RE::BSContainer::ForEachResult::kContinue;
        }

        bool found = false;

    private:
        const RE::SpellItem* target_;
    };

    struct MagicActionOutcome
    {
        bool ok = false;
        std::string message;
    };

    MagicActionOutcome ToggleMagicFavorite(RE::TESForm* form, const std::string& name, bool add)
    {
        auto* favorites = RE::MagicFavorites::GetSingleton();
        if (!favorites) {
            return { false, "Favourites aren't available right now." };
        }
        if (add) {
            favorites->SetFavorite(form);
            return { true, Ui("Added {0} to favourites.", name) };
        }
        favorites->RemoveFavorite(form);
        return { true, Ui("Removed {0} from favourites.", name) };
    }

    MagicActionOutcome PerformMagicAction(RE::FormID formId, const std::string& action)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* equipManager = RE::ActorEquipManager::GetSingleton();
        if (!player || !equipManager) {
            return { false, "The game isn't ready for that right now." };
        }
        // Same freeze guard as inventory actions.
        if (const auto lock = ReadPlayerExtraLock(); lock && (lock->readers != 0 || lock->writeLocked)) {
            LogPlayerExtraLock("magic action refused");
            return { false, "The game is busy — try again in a moment." };
        }

        auto* form = RE::TESForm::LookupByID(formId);
        if (!form) {
            return { false, "That spell no longer exists." };
        }
        const char* rawName = form->GetName();
        const std::string name = rawName && rawName[0] != '\0' ? rawName : "that";

        if (auto* shout = form->As<RE::TESShout>()) {
            if (!shout->GetKnown()) {
                return { false, Ui("You don't know {0}.", name) };
            }
            if (action == "equipShout") {
                equipManager->EquipShout(player, shout);
                return { true, "Equipped " + name + "." };
            }
            if (action == "favorite" || action == "unfavorite") {
                return ToggleMagicFavorite(shout, name, action == "favorite");
            }
            return { false, Ui("{0} can't do that.", name) };
        }

        auto* spell = form->As<RE::SpellItem>();
        if (!spell) {
            return { false, Ui("{0} isn't a spell or shout.", name) };
        }
        SpellMembershipVisitor visitor{ spell };
        player->VisitSpells(visitor);
        if (!visitor.found) {
            return { false, Ui("You don't know {0}.", name) };
        }

        const auto type = spell->GetSpellType();
        const bool castable = type == RE::MagicSystem::SpellType::kSpell;
        const bool power = type == RE::MagicSystem::SpellType::kPower || type == RE::MagicSystem::SpellType::kLesserPower;

        if (action == "equipRight" || action == "equipLeft") {
            const bool left = action == "equipLeft";
            auto* slot = left ? g_leftHandSlot : g_rightHandSlot;
            if (!castable || spell->IsTwoHanded() || !slot) {
                return { false, Ui("{0} can't be equipped in one hand.", name) };
            }
            equipManager->EquipSpell(player, spell, slot);
            return { true, left ? Ui("Equipped {0} in your left hand.", name) : Ui("Equipped {0} in your right hand.", name) };
        }
        if (action == "equipBoth") {
            if (!castable || !spell->IsTwoHanded()) {
                return { false, Ui("{0} isn't a two-handed spell.", name) };
            }
            equipManager->EquipSpell(player, spell, spell->GetEquipSlot());
            return { true, Ui("Equipped {0} in both hands.", name) };
        }
        if (action == "equipPower") {
            if (!power) {
                return { false, Ui("{0} isn't a power.", name) };
            }
            equipManager->EquipSpell(player, spell, spell->GetEquipSlot());
            return { true, "Equipped " + name + "." };
        }
        if (action == "favorite" || action == "unfavorite") {
            if (!castable && !power) {
                return { false, Ui("{0} can't be favourited.", name) };
            }
            return ToggleMagicFavorite(spell, name, action == "favorite");
        }
        return { false, "Unknown action." };
    }

    void OnWebMagicAction(const char* a_payload)
    {
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        const std::string action = ExtractJsonStringField(a_payload, "action");
        RE::FormID formId = 0;
        const auto [end, error] = std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        if (error != std::errc{} || end != formIdText.data() + formIdText.size() || formId == 0 || action.empty()) {
            logger::warn("DovahHub: magic action rejected because the payload was malformed");
            return;
        }

        SKSE::GetTaskInterface()->AddTask([formId, action]() {
            const auto outcome = PerformMagicAction(formId, action);
            logger::info("DovahHub: magic action {} on {:08X} -> {} ({})", action, formId, outcome.ok ? "ok" : "refused", outcome.message);
            const bool ok = outcome.ok;
            const std::string message = outcome.message;
            SKSE::GetTaskInterface()->AddTask([ok, message]() {
                LogPlayerExtraLock("magic action");
                RefreshSpells(g_view);
                RefreshCharacter(g_view);
                if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
                    return;
                }
                std::string script = "window.dovahhubMagicActionResult({\"ok\":";
                script += ok ? "true" : "false";
                script += ",\"message\":";
                script += EscapeJavaScriptString(message);
                script += "});";
                g_viewApi->ExecuteJavaScript(g_view, script.c_str());
            });
        });
    }

    // "Open World Map": close and ask the game for its MapMenu through the UI message queue, as a
    // hotkey would.
    void OnWebOpenWorldMap(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            logger::info("DovahHub: open world map requested");
            CloseView();
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::MapMenu::MENU_NAME.data(), RE::UI_MESSAGE_TYPE::kShow, nullptr);
                logger::info("DovahHub: world map show queued");
            } else {
                logger::error("DovahHub: world map unavailable because the UI message queue is unavailable");
            }
        });
    }

    // Fallback: the game's Journal, where the player picks System, then Mod Configuration.
    void OnWebOpenGameMenu(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            logger::info("DovahHub: game menu requested from the Mods tab");
            CloseView();
            // Ask for the Journal only once our focus menu has really closed; asking in the same frame
            // raced the close and left the game paused with no menu.
            std::thread([]() {
                for (int i = 0; i < 60; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    auto* ui = RE::UI::GetSingleton();
                    if (ui && !ui->IsMenuOpen(g_viewApi ? g_viewApi->FocusMenuName() : Host::View::FOCUS_MENU_NAME) && !g_isOpen) {
                        break;
                    }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                SKSE::GetTaskInterface()->AddTask([]() {
                    if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                        queue->AddMessage(RE::JournalMenu::MENU_NAME.data(), RE::UI_MESSAGE_TYPE::kShow, nullptr);
                        logger::info("DovahHub: Journal menu show queued (after DovahHub's focus closed)");
                    } else {
                        logger::error("DovahHub: Journal menu unavailable because the UI message queue is unavailable");
                    }
                });
            }).detach();
        });
    }

    // --- Library. Every book, journal and note the player has read, from the game's own "has
    // been read" flag (kept in the save), so older reading counts and nothing needs to be
    // carried. Spell tomes are left out. Text is only read from disk when the page asks. ---
    struct LibraryBook
    {
        RE::FormID formId = 0;
        std::string name;
        std::string category; // Books, Skill Books, Recipes, Journals or Notes
        std::string skill;
        std::string source;
        const char* museum = nullptr;  // Legacy museum state, if marked
    };

    // Skyrim has no journal flag; its journals and diaries are books (or
    // notes) named that way, so the name decides.
    bool IsJournalName(std::string name)
    {
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name.find("journal") != std::string::npos || name.find("diary") != std::string::npos;
    }

    // Recipes are named that way too ("Baking Recipe: ...", "Recipe - ..."); no flag marks them.
    bool IsRecipeName(std::string name)
    {
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name.find("recipe") != std::string::npos;
    }

    // Skyrim marks no note as a note (every one in Skyrim.esm is typed book/tome, so IsNoteScroll()
    // never matches). Notes and journals are told apart by model instead (note01.nif,
    // notetornpaper.nif, journallowpoly01.nif under clutter/books).
    std::string LibraryModelName(RE::TESObjectBOOK* book)
    {
        const char* path = book ? book->GetModel() : nullptr;
        std::string name = path ? path : "";
        if (const auto slash = name.find_last_of("\\/"); slash != std::string::npos) {
            name.erase(0, slash + 1);
        }
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name;
    }

    // Some quest books name an alias ("<Alias=Husband>'s Journal"). There's no quest-instance
    // context here, but the alias key itself makes a readable title.
    std::string LibraryDisplayName(std::string_view a_name)
    {
        constexpr std::string_view prefix = "<Alias=";
        if (a_name.find(prefix) == std::string_view::npos) {
            return std::string(a_name);
        }

        std::string result;
        std::size_t cursor = 0;
        while (cursor < a_name.size()) {
            const auto aliasStart = a_name.find(prefix, cursor);
            if (aliasStart == std::string_view::npos) {
                result.append(a_name.substr(cursor));
                break;
            }
            const auto nameStart = aliasStart + prefix.size();
            const auto aliasEnd = a_name.find('>', nameStart);
            if (aliasEnd == std::string_view::npos || aliasEnd == nameStart) {
                result.append(a_name.substr(cursor));
                break;
            }
            result.append(a_name.substr(cursor, aliasStart - cursor));
            result.append(a_name.substr(nameStart, aliasEnd - nameStart));
            cursor = aliasEnd + 1;
        }
        return result;
    }

    RE::TESObjectBOOK* LibraryBookFor(RE::FormID formId)
    {
        auto* book = RE::TESForm::LookupByID<RE::TESObjectBOOK>(formId);
        if (!book || !book->IsRead() || book->TeachesSpell()) {
            return nullptr;
        }
        return book;
    }

    void RefreshLibrary(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: library send failed because the Meridian view is invalid");
            return;
        }
        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!dataHandler) {
            logger::error("DovahHub: library send failed because the data handler is unavailable");
            return;
        }

        // Some books exist twice under one name (skill copy and plain copy); list them once, skill copy
        // first. Notes are often all called "Note", so those are kept.
        std::vector<LibraryBook> books;
        std::unordered_map<std::string, std::size_t> byName;
        const auto museum = BuildMuseumStates();
        for (auto* book : dataHandler->GetFormArray<RE::TESObjectBOOK>()) {
            if (!book || book->IsDeleted() || !book->IsRead() || book->TeachesSpell()) {
                continue;
            }
            const char* fullName = book->GetName();
            if (!fullName || !*fullName) {
                continue;
            }
            LibraryBook entry;
            entry.formId = book->GetFormID();
            entry.name = LibraryDisplayName(fullName);
            const char* skill = book->TeachesSkill() ? SkillName(book->GetSkill()) : nullptr;
            if (skill) {
                entry.category = "Skill Books";
                entry.skill = skill;
            } else if (IsRecipeName(entry.name)) {
                entry.category = "Recipes";
            } else if (const auto model = LibraryModelName(book);
                       IsJournalName(entry.name) || model.find("journal") != std::string::npos) {
                entry.category = "Journals";
            } else if (book->IsNoteScroll() || model.rfind("note", 0) == 0 || model.find("letter") != std::string::npos) {
                entry.category = "Notes";
            } else {
                entry.category = "Books";
            }
            if (auto* file = book->GetFile(0)) {
                entry.source = std::string(file->GetFilename());
            }
            if (const auto state = museum.find(entry.formId); state != museum.end()) {
                entry.museum = state->second;
            }
            if (entry.category != "Notes") {
                if (const auto it = byName.find(entry.name); it != byName.end()) {
                    // One row per name: it keeps a museum mark either copy has.
                    const char* mark = books[it->second].museum ? books[it->second].museum : entry.museum;
                    if (skill && books[it->second].category != "Skill Books") {
                        books[it->second] = std::move(entry);
                    }
                    books[it->second].museum = mark;
                    continue;
                }
                byName.emplace(entry.name, books.size());
            }
            books.push_back(std::move(entry));
        }

        std::string script = "window.dovahhubSetLibrary({\"books\":[";
        for (std::size_t i = 0; i < books.size(); ++i) {
            const auto& book = books[i];
            if (i) {
                script.push_back(',');
            }
            script += "{\"formId\":" + EscapeJavaScriptString(std::to_string(book.formId));
            script += ",\"name\":" + EscapeJavaScriptString(book.name);
            script += ",\"category\":" + EscapeJavaScriptString(book.category);
            script += ",\"skill\":" + EscapeJavaScriptString(book.skill);
            script += ",\"source\":" + EscapeJavaScriptString(book.source);
            script += ",\"museum\":" + (book.museum ? EscapeJavaScriptString(book.museum) : std::string("null"));
            script += '}';
        }
        script += "]});";

        logger::info("DovahHub: library resolved with {} read books", books.size());
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: library send failed because Meridian rejected the dispatch");
        }
    }

    // {formId, action}: "text" returns the text for the preview; "read" closes the menu and opens
    // the game's book screen, like Inventory's Read. Only books already read are accepted.
    void OnWebLibraryAction(const char* a_payload)
    {
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        const std::string action = ExtractJsonStringField(a_payload, "action");
        RE::FormID formId = 0;
        const auto [end, error] = std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        if (error != std::errc{} || end != formIdText.data() + formIdText.size() || formId == 0 || (action != "text" && action != "read")) {
            logger::warn("DovahHub: library action rejected because the payload was malformed");
            return;
        }

        SKSE::GetTaskInterface()->AddTask([formId, action]() {
            auto* book = LibraryBookFor(formId);
            if (!book) {
                logger::warn("DovahHub: library {} on {:08X} refused because it is not a read book", action, formId);
                return;
            }
            if (action == "text") {
                const std::string text = DescriptionOf(book, book);
                const std::string script = "window.dovahhubSetLibraryText({\"formId\":" + EscapeJavaScriptString(std::to_string(formId)) +
                                           ",\"text\":" + EscapeJavaScriptString(text) + "});";
                if (!g_viewApi || !g_viewApi->IsValid(g_view) || !g_viewApi->ExecuteJavaScript(g_view, script.c_str())) {
                    logger::error("DovahHub: library text send failed for {:08X}", formId);
                }
                return;
            }

            auto* ui = RE::UI::GetSingleton();
            if (!g_isOpen || g_closePending || !ui || ui->IsMenuOpen(RE::BookMenu::MENU_NAME)) {
                logger::info("DovahHub: library read ignored outside the open view or while a book is open");
                return;
            }
            logger::info("DovahHub: library read requested for {:08X}", formId);
            CloseView();
            const auto token = g_libraryBookReturn.Begin(formId);
            SKSE::GetTaskInterface()->AddUITask([formId, token]() {
                if (!g_libraryBookReturn.Matches(token)) return;
                auto* book = LibraryBookFor(formId);
                auto* ui = RE::UI::GetSingleton();
                if (!book || !ui || ui->IsMenuOpen(RE::BookMenu::MENU_NAME)) {
                    logger::warn("DovahHub: library read {:08X} skipped because the book/menu was unavailable", formId);
                    SKSE::GetTaskInterface()->AddTask([token]() {
                        if (g_libraryBookReturn.Matches(token)) g_libraryBookReturn.Cancel();
                    });
                    return;
                }
                RE::BookMenu::OpenMenuFromBaseForm(book);
                logger::info("DovahHub: book menu opened from the library for {:08X}", formId);
            });
        });
    }

    // a_screen: "container", "barter" or "crafting" when we open in place of a game menu. The page
    // switches to that screen before it's shown, a_first sends its data first, and other tabs
    // aren't refreshed (they can't be reached from there, and resending everything made the main
    // page flash up). The next normal open refreshes everything.
    // Everything the menu shows, sent fresh: on opening, and when a browser connects. Game thread.
    void RefreshEverything(Host::View::ViewHandle view)
    {
        LogPlayerExtraLock("open (before refreshes)");
        // Notes (People, plus location and quest notes) and portraits are read from disk once here;
        // after that our own saves keep them current.
        LoadNotes();
        LoadPersonPrefs();
        LoadPortraitMetadata();
        std::optional<InventoryMap> inventory;
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            inventory.emplace(player->GetInventory());
        }
        const InventoryMap* shared = inventory ? &*inventory : nullptr;
        LogPlayerExtraLock("inventory read");
        RefreshPlayerName(view, shared);
        LogPlayerExtraLock("RefreshPlayerName");
        // Only installed modules.
        if (ModuleOn(Module::Inventory)) {
            RefreshInventory(view, shared);
            LogPlayerExtraLock("RefreshInventory");
        }
        if (ModuleOn(Module::Magic)) {
            RefreshSpells(view);
            LogPlayerExtraLock("RefreshSpells");
        }
        if (ModuleOn(Module::Map)) {
            RefreshMap(view);
            LogPlayerExtraLock("RefreshMap");
        }
        if (ModuleOn(Module::Quests)) {
            RefreshQuests(view);
            LogPlayerExtraLock("RefreshQuests");
        }
        RefreshCompanions(view);
        LogPlayerExtraLock("RefreshCompanions");
        RefreshPeople(view);
        LogPlayerExtraLock("RefreshPeople");
        RefreshFamily(view);
        RefreshLoot(view, shared);
        LogPlayerExtraLock("RefreshLoot");
        RefreshCharacter(view, shared);
        LogPlayerExtraLock("RefreshCharacter");
        RefreshBestiary(view);
        RefreshStats(view);
        RefreshLibrary(view);
        if (ModuleOn(Module::Crafting)) {
            RefreshAlchemy(view, shared);
        }
        RefreshJourney(view);
        if (ModuleOn(Module::Skills)) {
            RefreshSkills(view);
            LogPlayerExtraLock("RefreshSkills");
        }
        if (ModuleOn(Module::Crafting)) {
            RefreshCrafting(view);
        }
        RefreshSettings(view, "");
        LogPlayerExtraLock("RefreshSettings");
        // Read the player wardrobe on every open; reading it only on tab entry kept whatever the main
        // menu saw.
        SendPlayerOutfitState();
    }

    // A game is loaded and the player is in the world: not the main menu (where a host can open
    // pages before any game, and which comes back after quitting with no SKSE message), not a load.
    bool InGame()
    {
        auto* ui = RE::UI::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        return g_saveReady.load() && ui && player && player->GetParentCell() &&
               !ui->IsMenuOpen(RE::MainMenu::MENU_NAME) && !ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME);
    }

    // True when the host gave focus (or already had it).
    bool OpenView(std::string_view a_screen = {}, std::function<void(Host::View::ViewHandle)> a_first = {})
    {
        logger::info("DovahHub: N/open request{}{}", a_screen.empty() ? "" : " for ", a_screen);

        if (!InGame()) {
            logger::info("DovahHub: open refused: no game loaded yet (main menu or loading)");
            return false;
        }

        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            logger::warn("DovahHub: open ignored because the PrismaUI view is invalid");
            return false;
        }

        if (g_isOpen || g_closePending) {
            logger::info("DovahHub: open ignored because the view is already open");
            return false;
        }

        // A manual open supersedes any older Library handoff.
        g_libraryBookReturn.Cancel();
        g_surfacesAllowed = true;
        {
            const std::string script = std::format("window.dovahhubOpening && window.dovahhubOpening({});",
                                                   EscapeJavaScriptString(std::string(a_screen)));
            g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        }
        const bool shown = g_viewApi->Show(g_view);
        logger::info("DovahHub: Show result ({})", shown ? "true" : "false");

        const auto focusResult = g_viewApi->TryFocus(
            g_view, Host::View::FocusMode::PauseGame);
        logger::info("DovahHub: focus result ({})",
                     static_cast<std::uint32_t>(focusResult));

        if (focusResult == Host::View::FocusResult::Granted ||
            focusResult == Host::View::FocusResult::AlreadyFocused) {
            g_isOpen = true;
            DovahHub::ModuleHost::SetOpen(true);
            g_viewApi->ExecuteJavaScript(g_view,"window.dovahhubStoryResume && window.dovahhubStoryResume();");
            logger::info("DovahHub: TEST view open");
            SKSE::GetTaskInterface()->AddTask([]() { DovahHub::Together::Checkpoint(); });
            SetHudHiddenForDovahHub(true);
            SKSE::GetTaskInterface()->AddTask([]() { StartNativeItem3D(); });
            const auto view = g_view;
            const auto generation = g_characterGeneration.load();
            if (!a_screen.empty()) {
                SKSE::GetTaskInterface()->AddTask([view, first = std::move(a_first), screen = std::string(a_screen), generation]() {
                    if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                    if (first) {
                        first(view);
                    }
                    RefreshSettings(view, "");
                    RefreshPlayerName(view);
                    logger::info("DovahHub: opened for the {} screen; other tabs not refreshed", screen);
                });
                return true;
            }
            SKSE::GetTaskInterface()->AddTask([view, generation]() {
                if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                RefreshEverything(view);
            });
            return true;
        }
        g_surfacesAllowed = false;
        const bool hidden = g_viewApi->Hide(g_view);
        logger::warn("DovahHub: focus failed; view hidden ({})",
                     hidden ? "true" : "false");
        return false;
    }

    // --- Settings, in Data/SKSE/Plugins/DovahHub.ini: controller support, the controller open
    // combination (hold one control, press another) and the keyboard open key. Escape and the
    // controller's cancel always close. Only digital controls are offered for the combination. ---
    using InputControl = Host::Input::Control;

    struct DovahHubSettings
    {
        bool controllerEnabled = true;
        InputControl openModifier = InputControl::LeftShoulder;
        InputControl openButton = InputControl::South;
        std::uint32_t openScanCode = kDefaultOpenScanCode;
        std::string theme = "skyrim";
        std::string language = "en";
        std::string relationshipsLayout = "spotlight";
        // Take over the crafting menu at "make things" stations. Off by default.
        bool craftingTakeover = false;
        // Which kinds of "make things" station are taken over (CraftStationType names). All by default.
        std::string takeoverStations = "forge,smelter,tanning,cooking,other";
        // Alchemy takeover test. Set by hand in DovahHub.ini only.
        bool alchemyProbe = false;
        bool containerTest = false;  // experimental
        bool barterTest = false;  // experimental
        bool improveTest = false;  // experimental
        bool alchemyScreen = false;  // experimental
        bool enchantTest = false;  // experimental
        bool giftTest = false;  // experimental
        // Legacy of the Dragonborn museum markers. Off by default.
        bool museumMarkers = false;
        // Count OStim Standalone encounters. On by default; does nothing without OStim.
        bool ostimEncounters = true;
        // Keep counting, but don't show the numbers on Relationships (for screenshots). Off by default.
        bool hideEncounterCounts = false;
        // Make portraits of people met since last time when People opens. On by default.
        bool autoPortraits = true;
        bool nativeItem3D = false;  // experimental
        // Copy a person's live 3D for full-body and loaded-head previews. On by default; 0 shows FaceGen heads
        // and portraits only, so a session can run with no live copies at all.
        bool liveBodyPreviews = true;
        // DovahHub in a web browser while the game runs. Off by default; the home network too.
        bool webAccess = false;
        std::uint16_t webPort = 8710;
        bool webNetwork = false;
        std::string webCode;  // six digits, for phones and tablets
        // Museum tab. Off by default.
        bool museumTab = false;
    };

    // Theme: the Skyrim menu look in five highlight colours.
    bool IsKnownTheme(std::string_view theme)
    {
        return theme == "skyrim" || theme == "skyrim-red" || theme == "skyrim-pink" || theme == "skyrim-green" || theme == "skyrim-blue";
    }

    // The suite's language codes; modules are told DovahHub's (Core::LanguageCode, any thread).
    constexpr const char* kLanguageCodes[]{"en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko"};
    std::atomic<std::size_t> g_languageIndex{ 0 };

    bool IsKnownLanguage(std::string_view language)
    {
        return std::ranges::find(kLanguageCodes, language) != std::end(kLanguageCodes);
    }

    void NoteLanguage(std::string_view language)
    {
        const auto at = std::ranges::find(kLanguageCodes, language);
        g_languageIndex.store(at != std::end(kLanguageCodes) ? static_cast<std::size_t>(at - std::begin(kLanguageCodes)) : 0);
    }

    // Older theme names: plain colours keep their colour, everything else becomes the Skyrim look.
    std::string CurrentThemeName(std::string_view theme)
    {
        if (IsKnownTheme(theme)) return std::string(theme);
        if (theme == "plain-red") return "skyrim-red";
        if (theme == "plain-pink") return "skyrim-pink";
        if (theme == "plain-green") return "skyrim-green";
        if (theme == "plain-blue") return "skyrim-blue";
        return "skyrim";
    }

    // Relationships tab layout.
    bool IsKnownRelationshipsLayout(std::string_view layout)
    {
        return layout == "spotlight" || layout == "gallery" || layout == "circle";
    }

    DovahHubSettings g_settings;
    // Copy of craftingTakeover for the menu sink.
    std::atomic_bool g_craftingTakeover{ false };
    // Station kinds ticked, as bits (kTakeoverKinds order).
    constexpr std::array<std::string_view, 5> kTakeoverKinds{ "forge", "smelter", "tanning", "cooking", "other" };
    std::atomic<std::uint32_t> g_takeoverStationMask{ 0x1F };

    // "forge,smelter" -> bits; unknown names are dropped.
    std::uint32_t TakeoverStationMask(std::string_view a_list)
    {
        std::uint32_t mask = 0;
        std::size_t start = 0;
        while (start <= a_list.size()) {
            const auto stop = (std::min)(a_list.find(',', start), a_list.size());
            const auto name = a_list.substr(start, stop - start);
            for (std::size_t i = 0; i < kTakeoverKinds.size(); ++i) {
                if (name == kTakeoverKinds[i]) {
                    mask |= 1u << i;
                }
            }
            start = stop + 1;
        }
        return mask;
    }

    std::string TakeoverStationList(std::uint32_t a_mask)
    {
        std::string list;
        for (std::size_t i = 0; i < kTakeoverKinds.size(); ++i) {
            if (a_mask & (1u << i)) {
                list += (list.empty() ? "" : ",") + std::string(kTakeoverKinds[i]);
            }
        }
        return list;
    }
    // Copy of alchemyProbe for the menu sink.
    std::atomic_bool g_alchemyProbe{ false };
    // ok | conflict | disabled | invalid | unavailable -- the live state of
    // the controller open shortcut, shown on the Settings page.
    const char* g_shortcutStatus = "unavailable";

    struct ControlName
    {
        InputControl control;
        const char* name; // the page helper's positional control names
    };

    constexpr ControlName kDigitalControls[] = {
        { InputControl::DpadUp, "dpadUp" },
        { InputControl::DpadDown, "dpadDown" },
        { InputControl::DpadLeft, "dpadLeft" },
        { InputControl::DpadRight, "dpadRight" },
        { InputControl::Start, "start" },
        { InputControl::Back, "back" },
        { InputControl::LeftThumb, "leftThumb" },
        { InputControl::RightThumb, "rightThumb" },
        { InputControl::LeftShoulder, "leftShoulder" },
        { InputControl::RightShoulder, "rightShoulder" },
        { InputControl::South, "south" },
        { InputControl::East, "east" },
        { InputControl::West, "west" },
        { InputControl::North, "north" }
    };

    const char* ControlToName(InputControl control)
    {
        for (const auto& entry : kDigitalControls) {
            if (entry.control == control) {
                return entry.name;
            }
        }
        return "none";
    }

    std::optional<InputControl> ControlFromName(std::string_view name)
    {
        for (const auto& entry : kDigitalControls) {
            if (name == entry.name) {
                return entry.control;
            }
        }
        return std::nullopt;
    }

    bool IsValidOpenChord(InputControl modifier, InputControl button)
    {
        return ControlFromName(ControlToName(modifier)) && ControlFromName(ControlToName(button)) && modifier != button;
    }

    // Letters, the number row and F1-F12, as DirectInput scan codes -- the
    // same codes the input sink compares against. Escape is never allowed.
    bool IsAllowedOpenScanCode(std::uint32_t code)
    {
        return (code >= 0x02 && code <= 0x0B) || // 1 .. 0
               (code >= 0x10 && code <= 0x19) || // Q .. P
               (code >= 0x1E && code <= 0x26) || // A .. L
               (code >= 0x2C && code <= 0x32) || // Z .. M
               (code >= 0x3B && code <= 0x44) || // F1 .. F10
               code == 0x57 || code == 0x58;     // F11, F12
    }

    std::filesystem::path GetSettingsPath()
    {
        return GetDovahHubModuleDirectory() / "DovahHub.ini";
    }

    std::string_view TrimSetting(std::string_view value)
    {
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) {
            value.remove_prefix(1);
        }
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) {
            value.remove_suffix(1);
        }
        return value;
    }

    // Missing file -> defaults. Unknown keys and bad values are skipped with a warning; a bad open
    // combination or key falls back to its default so the menu can always be opened.
    void LoadSettings()
    {
        DovahHubSettings loaded{};
        std::ifstream file(GetSettingsPath());
        if (!file.is_open()) {
            logger::info("DovahHub: no DovahHub.ini found; using default controls");
        } else {
            std::optional<InputControl> modifier;
            std::optional<InputControl> button;
            std::string line;
            while (std::getline(file, line)) {
                const auto text = TrimSetting(line);
                if (text.empty() || text.front() == ';' || text.front() == '#' || text.front() == '[') {
                    continue;
                }
                const auto equals = text.find('=');
                if (equals == std::string_view::npos) {
                    continue;
                }
                const auto key = TrimSetting(text.substr(0, equals));
                const auto value = TrimSetting(text.substr(equals + 1));
                if (key == "ControllerEnabled") {
                    loaded.controllerEnabled = value == "true" || value == "1";
                } else if (key == "ControllerOpenModifier") {
                    modifier = ControlFromName(value);
                } else if (key == "ControllerOpenButton") {
                    button = ControlFromName(value);
                } else if (key.starts_with("Last")) {
                    for (const auto& stateKey : kViewStateKeys) {
                        if (key == stateKey.ini) {
                            g_viewState[stateKey.field] = CleanViewStateValue(std::string(value));
                        }
                    }
                } else if (key == "GiftTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.giftTest = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini GiftTest is not true or false; using false");
                    }
                } else if (key == "EnchantTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.enchantTest = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini EnchantTest is not true or false; using false");
                    }
                } else if (key == "AlchemyScreenTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.alchemyScreen = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini AlchemyScreenTest is not true or false; using false");
                    }
                } else if (key == "ImproveTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.improveTest = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini ImproveTest is not true or false; using false");
                    }
                } else if (key == "BarterTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.barterTest = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini BarterTest is not true or false; using false");
                    }
                } else if (key == "ContainerTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.containerTest = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini ContainerTest is not true or false; using false");
                    }
                } else if (key == "StationProbe" || key == "AlchemyProbe") {  // AlchemyProbe: older name
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.alchemyProbe = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini AlchemyProbe is not true or false; using false");
                    }
                } else if (key == "TakeOverStations") {
                    loaded.takeoverStations = TakeoverStationList(TakeoverStationMask(value));
                } else if (key == "TakeOver") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.craftingTakeover = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini TakeOver is not true or false; using false");
                    }
                } else if (key == "ShowMarkers") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.museumMarkers = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini ShowMarkers is not true or false; using false");
                    }
                } else if (key == "ShowTab") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.museumTab = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini ShowTab is not true or false; using false");
                    }
                } else if (key == "WebAccess" || key == "WebNetwork") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        (key == "WebAccess" ? loaded.webAccess : loaded.webNetwork) = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini {} is not true or false; using false", key);
                    }
                } else if (key == "WebPort") {
                    int port = 0;
                    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), port);
                    if (error == std::errc{} && port >= 1024 && port <= 65535) {
                        loaded.webPort = static_cast<std::uint16_t>(port);
                    } else {
                        logger::warn("DovahHub: DovahHub.ini WebPort is not 1024-65535; using 8710");
                    }
                } else if (key == "WebCode") {
                    if (value.size() == 6 && value.find_first_not_of("0123456789") == std::string::npos) {
                        loaded.webCode = value;
                    }
                } else if (key == "GameRenderer") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.nativeItem3D = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini GameRenderer is not true or false; using false");
                    }
                } else if (key == "LiveBodyPreviews") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.liveBodyPreviews = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini LiveBodyPreviews is not 1 or 0; using 1");
                    }
                } else if (key == "AutoPortraits") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.autoPortraits = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini AutoPortraits is not true or false; using true");
                    }
                } else if (key == "HideCounts") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.hideEncounterCounts = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini HideCounts is not true or false; using false");
                    }
                } else if (key == "CountEncounters") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.ostimEncounters = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini CountEncounters is not true or false; using true");
                    }
                } else if (key == "Language") {
                    if (IsKnownLanguage(value)) loaded.language = value;
                    else logger::warn("DovahHub: unknown interface language {}; using English", value);
                } else if (key == "Theme") {
                    loaded.theme = CurrentThemeName(value);
                    if (loaded.theme != value) {
                        logger::info("DovahHub: DovahHub.ini Theme {} is now {}", value, loaded.theme);
                    }
                } else if (key == "RelationshipsLayout") {
                    if (IsKnownRelationshipsLayout(value)) {
                        loaded.relationshipsLayout = std::string(value);
                    } else {
                        logger::warn("DovahHub: DovahHub.ini RelationshipsLayout is not spotlight, gallery or circle; using spotlight");
                    }
                } else if (key == "KeyboardOpenKey") {
                    std::uint32_t code = 0;
                    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), code);
                    if (error == std::errc{} && end == value.data() + value.size() && IsAllowedOpenScanCode(code)) {
                        loaded.openScanCode = code;
                    } else {
                        logger::warn("DovahHub: DovahHub.ini KeyboardOpenKey is not an allowed key; using N");
                    }
                }
            }
            if (modifier && button && IsValidOpenChord(*modifier, *button)) {
                loaded.openModifier = *modifier;
                loaded.openButton = *button;
            } else if (modifier || button) {
                logger::warn("DovahHub: DovahHub.ini controller open combination is invalid; using LB + A");
            }
        }

        g_settings = loaded;
        NoteLanguage(g_settings.language);
        g_openScanCode.store(g_settings.openScanCode);
        g_craftingTakeover.store(g_settings.craftingTakeover);
        g_takeoverStationMask.store(TakeoverStationMask(g_settings.takeoverStations));
        logger::info("DovahHub: crafting takeover {} ({})", g_settings.craftingTakeover ? "on" : "off",
                     g_settings.takeoverStations.empty() ? std::string("no stations") : g_settings.takeoverStations);
        g_alchemyProbe.store(g_settings.alchemyProbe);
        g_containerTest.store(g_settings.containerTest);
        g_barterTest.store(g_settings.barterTest);
        g_improveTest.store(g_settings.improveTest);
        g_alchemyScreen.store(g_settings.alchemyScreen);
        g_enchantTest.store(g_settings.enchantTest);
        g_giftTest.store(g_settings.giftTest);
        if (g_settings.alchemyProbe) {
            logger::info("DovahHub: station probe on (test build; changes nothing in the game)");
        }
        g_museumMarkers = g_settings.museumMarkers;
        logger::info("DovahHub: museum markers {}", g_settings.museumMarkers ? "on" : "off");
        g_ostimEncounters.store(g_settings.ostimEncounters);
        g_autoPortraitsOn.store(g_settings.autoPortraits);
        g_liveBodyPreviews.store(g_settings.liveBodyPreviews);
        logger::info("DovahHub: live body previews {} (DovahHub.ini [Preview] LiveBodyPreviews={})", g_settings.liveBodyPreviews ? "on" : "off",
                     g_settings.liveBodyPreviews ? 1 : 0);
        // Under PrismaUI the game draws every preview.
        g_settings.nativeItem3D = true;
        g_nativeItem3D.store(true);
        logger::info("DovahHub: OStim encounter counting {}", g_settings.ostimEncounters ? "on" : "off");
        logger::info("DovahHub: controls loaded (controller {}, open {} + {}, key 0x{:02X})",
                     g_settings.controllerEnabled ? "on" : "off", ControlToName(g_settings.openModifier),
                     ControlToName(g_settings.openButton), g_settings.openScanCode);
    }

    bool SaveSettings()
    {
        std::ofstream file(GetSettingsPath(), std::ios::trunc);
        if (!file.is_open()) {
            logger::error("DovahHub: DovahHub.ini could not be written");
            return false;
        }
        file << "; DovahHub settings -- edited from the Settings tab in game.\n"
             << "[Controls]\n"
             << "ControllerEnabled=" << (g_settings.controllerEnabled ? "true" : "false") << '\n'
             << "ControllerOpenModifier=" << ControlToName(g_settings.openModifier) << '\n'
             << "ControllerOpenButton=" << ControlToName(g_settings.openButton) << '\n'
             << "; DirectInput scan code (49 = N)\n"
             << "KeyboardOpenKey=" << g_settings.openScanCode << '\n'
             << "[Appearance]\n"
             << "; skyrim (the game's own menu look), or with a coloured highlight: skyrim-red, skyrim-pink, skyrim-green, skyrim-blue\n"
             << "Theme=" << g_settings.theme << '\n'
             << "; interface: en, fr, de, it, es, pl, tr, zh-CN, ja, ko\n"
             << "Language=" << g_settings.language << '\n'
             << "; the Relationships tab: spotlight, gallery or circle\n"
             << "RelationshipsLayout=" << g_settings.relationshipsLayout << '\n'
             << "[Crafting]\n"
             << "; use DovahHub at crafting stations that make new items\n"
             << "TakeOver=" << (g_settings.craftingTakeover ? "true" : "false") << '\n'
             << "; which of those stations: forge, smelter, tanning, cooking, other\n"
             << "TakeOverStations=" << g_settings.takeoverStations << '\n';
        file << "; station test: alchemy lab, grindstone, armour workbench, arcane enchanter\n"
             << "; also switched in Settings > Crafting\n"
             << "StationProbe=" << (g_settings.alchemyProbe ? "true" : "false") << '\n'
             << "; containers through the game's own menu (experimental)\n"
             << "ContainerTest=" << (g_settings.containerTest ? "true" : "false") << '\n'
             << "; trading through the game's own menu (experimental)\n"
             << "BarterTest=" << (g_settings.barterTest ? "true" : "false") << '\n'
             << "; improving at the grindstone and workbench through the game's own menu (experimental)\n"
             << "ImproveTest=" << (g_settings.improveTest ? "true" : "false") << '\n'
             << "; brewing at the alchemy lab through the game's own menu (experimental)\n"
             << "AlchemyScreenTest=" << (g_settings.alchemyScreen ? "true" : "false") << '\n'
             << "; enchanting at the arcane enchanter through the game's own menu (experimental)\n"
             << "EnchantTest=" << (g_settings.enchantTest ? "true" : "false") << '\n'
             << "; giving gifts through the game's own menu (experimental)\n"
             << "GiftTest=" << (g_settings.giftTest ? "true" : "false") << '\n';
        file
             << "[Museum]\n"
             << "; show Legacy of the Dragonborn museum markers on items\n"
             << "ShowMarkers=" << (g_settings.museumMarkers ? "true" : "false") << '\n'
             << "; a Museum tab: on display, carried, found and still needed\n"
             << "ShowTab=" << (g_settings.museumTab ? "true" : "false") << '\n'
             << "[People]\n"
             << "; make portraits of people met since last time when People opens\n"
             << "AutoPortraits=" << (g_settings.autoPortraits ? "true" : "false") << '\n'
             << "[OStim]\n"
             << "; count OStim Standalone scenes with each person, for Relationships\n"
             << "CountEncounters=" << (g_settings.ostimEncounters ? "true" : "false") << '\n'
             << "; keep counting, but don't show the numbers on Relationships\n"
             << "HideCounts=" << (g_settings.hideEncounterCounts ? "true" : "false") << '\n'
             << "[Preview]\n"
             << "; draw item previews with the game's own inventory renderer (experimental)\n"
             << "GameRenderer=" << (g_settings.nativeItem3D ? "true" : "false") << '\n'
             << "; 1: full-body and loaded-head previews copy the person's live 3D. 0: FaceGen heads and portraits only\n"
             << "LiveBodyPreviews=" << (g_settings.liveBodyPreviews ? "1" : "0") << '\n'
             << "[Web]\n"
             << "; open DovahHub in a web browser while the game runs, on this port\n"
             << "WebAccess=" << (g_settings.webAccess ? "true" : "false") << '\n'
             << "WebPort=" << g_settings.webPort << '\n'
             << "; let phones and tablets on your home network connect, with this code\n"
             << "WebNetwork=" << (g_settings.webNetwork ? "true" : "false") << '\n'
             << "WebCode=" << g_settings.webCode << '\n'
             << "[Session]\n"
             << "; where DovahHub was when it last closed\n";
        for (const auto& key : kViewStateKeys) {
            if (const auto it = g_viewState.find(key.field); it != g_viewState.end() && !it->second.empty()) {
                file << key.ini << '=' << it->second << '\n';
            }
        }
        file.flush();
        if (!file.good()) {
            logger::error("DovahHub: DovahHub.ini write failed");
            return false;
        }
        return true;
    }

    // Controller open combo, checked from the game's own gamepad events: the first control held,
    // the second pressed. The game still sees both presses.
    void ConfigureControllerInput() {}

    void ApplyControllerSettings()
    {
        g_openComboArmed = g_settings.controllerEnabled && IsValidOpenChord(g_settings.openModifier, g_settings.openButton);
        g_shortcutStatus = !g_settings.controllerEnabled ? "disabled" : (g_openComboArmed ? "ok" : "invalid");
        logger::info("DovahHub: controller open combo {} + {} ({})",
                     ControlToName(g_settings.openModifier), ControlToName(g_settings.openButton), g_shortcutStatus);
    }

    // The game's gamepad code for a control (RE::BSWin32GamepadDevice::Keys).
    std::uint32_t GamepadCodeFor(InputControl a_control)
    {
        using Keys = RE::BSWin32GamepadDevice::Keys;
        switch (a_control) {
        case InputControl::DpadUp: return Keys::kUp;
        case InputControl::DpadDown: return Keys::kDown;
        case InputControl::DpadLeft: return Keys::kLeft;
        case InputControl::DpadRight: return Keys::kRight;
        case InputControl::Start: return Keys::kStart;
        case InputControl::Back: return Keys::kBack;
        case InputControl::LeftThumb: return Keys::kLeftThumb;
        case InputControl::RightThumb: return Keys::kRightThumb;
        case InputControl::LeftShoulder: return Keys::kLeftShoulder;
        case InputControl::RightShoulder: return Keys::kRightShoulder;
        case InputControl::South: return Keys::kA;
        case InputControl::East: return Keys::kB;
        case InputControl::West: return Keys::kX;
        case InputControl::North: return Keys::kY;
        default: return 0;
        }
    }

    // outcome: "" on open, else the result of a save -- saved | conflict |
    // invalid | saveFailed -- so the page can say what happened.
    void RefreshSettings(Host::View::ViewHandle view, const char* outcome)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            return;
        }
        std::string script = "window.dovahhubSetSettings({\"controllerAvailable\":";
        script += "true";  // PrismaUI gives every page the controller
        script += ",\"controllerEnabled\":";
        script += g_settings.controllerEnabled ? "true" : "false";
        script += ",\"openModifier\":";
        script += EscapeJavaScriptString(ControlToName(g_settings.openModifier));
        script += ",\"openButton\":";
        script += EscapeJavaScriptString(ControlToName(g_settings.openButton));
        script += ",\"openKey\":";
        script += std::to_string(g_settings.openScanCode);
        script += ",\"shortcutStatus\":";
        script += EscapeJavaScriptString(g_shortcutStatus);
        script += ",\"theme\":";
        script += EscapeJavaScriptString(g_settings.theme);
        script += ",\"language\":";
        script += EscapeJavaScriptString(g_settings.language);
        script += ",\"relationshipsLayout\":";
        script += EscapeJavaScriptString(g_settings.relationshipsLayout);
        script += ",\"craftingTakeover\":";
        script += g_settings.craftingTakeover ? "true" : "false";
        script += ",\"takeoverStations\":";
        script += EscapeJavaScriptString(g_settings.takeoverStations);
        script += ",\"alchemyProbe\":";
        script += g_settings.alchemyProbe ? "true" : "false";
        script += ",\"containerTest\":";
        script += g_settings.containerTest ? "true" : "false";
        script += ",\"barterTest\":";
        script += g_settings.barterTest ? "true" : "false";
        script += ",\"improveTest\":";
        script += g_settings.improveTest ? "true" : "false";
        script += ",\"alchemyScreen\":";
        script += g_settings.alchemyScreen ? "true" : "false";
        script += ",\"enchantTest\":";
        script += g_settings.enchantTest ? "true" : "false";
        script += ",\"giftTest\":";
        script += g_settings.giftTest ? "true" : "false";
        script += ",\"museumMarkers\":";
        script += g_settings.museumMarkers ? "true" : "false";
        // null until the lists have been searched for this load.
        FindMuseumLists();  // the Museum tab shows when Legacy's lists are found
        script += ",\"museumTab\":";
        script += g_settings.museumTab ? "true" : "false";
        script += ",\"museumAvailable\":";
        script += g_museumLookup == MuseumLookup::kFound ? "true" : "false";
        script += ",\"museumListsFound\":";
        script += g_museumLookup == MuseumLookup::kNotSearched ? "null" : (g_museumLookup == MuseumLookup::kFound ? "true" : "false");
        script += ",\"ostimEncounters\":";
        script += g_settings.ostimEncounters ? "true" : "false";
        script += ",\"hideEncounterCounts\":";
        script += g_settings.hideEncounterCounts ? "true" : "false";
        script += ",\"version\":";
        script += EscapeJavaScriptString(std::string(Plugin::VERSION_TEXT));
        script += ",\"autoPortraits\":";
        script += g_settings.autoPortraits ? "true" : "false";
        script += ",\"host\":";
        script += EscapeJavaScriptString(g_viewApi ? g_viewApi->Name() : "none");
        {
            const nlohmann::json web{ { "enabled", g_settings.webAccess }, { "port", g_settings.webPort },
                { "network", g_settings.webNetwork }, { "code", g_settings.webNetwork ? g_settings.webCode : std::string{} },
                { "running", DovahHub::Web::Running() }, { "problem", DovahHub::Web::Problem() },
                { "addresses", DovahHub::Web::Addresses() }, { "browsers", DovahHub::Web::Clients() } };
            script += ",\"web\":";
            script += web.dump();
        }
        script += ",\"nativeItem3D\":";
        script += g_settings.nativeItem3D ? "true" : "false";
        script += ",\"modules\":";
        script += ModuleListJson();
        script += ",\"registeredModules\":";
        script += DovahHub::ModuleHost::PageJson();
        script += ",\"suite\":";
        script += DovahHub::ModuleHost::SuiteJson();
        script += ",\"ostimFound\":";
        script += g_ostimFound.load() ? "true" : "false";
        script += ",\"viewState\":{";
        bool firstState = true;
        for (const auto& key : kViewStateKeys) {
            const auto it = g_viewState.find(key.field);
            if (it == g_viewState.end() || it->second.empty()) {
                continue;
            }
            if (!firstState) {
                script.push_back(',');
            }
            firstState = false;
            script += EscapeJavaScriptString(key.field) + ":" + EscapeJavaScriptString(it->second);
        }
        script += '}';
        script += ",\"outcome\":";
        script += EscapeJavaScriptString(outcome ? outcome : "");
        script += "});";
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: settings send failed because Meridian rejected the dispatch");
        }
    }

    void OnWebSaveSettings(const char* a_payload)
    {
        // CEF callback thread: copy the payload, apply on the game thread.
        const bool controllerEnabled = ExtractJsonBoolField(a_payload, "controllerEnabled", true);
        const auto modifier = ControlFromName(ExtractJsonStringField(a_payload, "openModifier"));
        const auto button = ControlFromName(ExtractJsonStringField(a_payload, "openButton"));
        const auto key = ExtractJsonNumberField(a_payload, "openKey");

        SKSE::GetTaskInterface()->AddTask([controllerEnabled, modifier, button, key]() {
            const bool keyValid = key && std::isfinite(*key) && *key >= 0.0 && *key <= 255.0 &&
                                  *key == std::floor(*key) && IsAllowedOpenScanCode(static_cast<std::uint32_t>(*key));
            if (!modifier || !button || !IsValidOpenChord(*modifier, *button) || !keyValid) {
                logger::warn("DovahHub: settings save rejected because the controls were invalid");
                RefreshSettings(g_view, "invalid");
                return;
            }

            const auto previous = g_settings;
            g_settings.controllerEnabled = controllerEnabled;
            g_settings.openModifier = *modifier;
            g_settings.openButton = *button;
            g_settings.openScanCode = static_cast<std::uint32_t>(*key);
            ApplyControllerSettings();

            const char* outcome = "saved";
            if (std::string_view(g_shortcutStatus) == "conflict") {
                // Another mod already owns an overlapping combination: keep the previous one rather than leave
                // no controller opener.
                logger::warn("DovahHub: requested controller open combination conflicts; keeping the previous one");
                g_settings.openModifier = previous.openModifier;
                g_settings.openButton = previous.openButton;
                ApplyControllerSettings();
                outcome = "conflict";
            }

            g_openScanCode.store(g_settings.openScanCode);
            DovahHub::ModuleHost::SetMenuHotkey(DovahHub::Core::OpenKeyName());
            if (!SaveSettings()) {
                outcome = "saveFailed";
            }
            RefreshSettings(g_view, outcome);
        });
    }

    // The theme is saved on its own, so choosing one never runs (or is blocked by) the controls
    // validation above.
    void OnWebSetTheme(const char* a_payload)
    {
        const std::string theme = ExtractJsonStringField(a_payload, "theme");
        SKSE::GetTaskInterface()->AddTask([theme]() {
            if (!IsKnownTheme(theme)) {
                logger::warn("DovahHub: theme save rejected ({})", theme);
                RefreshSettings(g_view, "invalid");
                return;
            }
            g_settings.theme = theme;
            const bool saved = SaveSettings();
            logger::info("DovahHub: theme set to {}{}", theme, saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "themeSaved" : "saveFailed");
        });
    }

    void OnWebSetLanguage(const char* a_payload)
    {
        const auto language = ExtractJsonStringField(a_payload, "language");
        SKSE::GetTaskInterface()->AddTask([language]() {
            if (!IsKnownLanguage(language)) {
                RefreshSettings(g_view, "invalid");
                return;
            }
            g_settings.language = language;
            NoteLanguage(language);
            const bool saved = SaveSettings();
            logger::info("DovahHub: interface language {}{}", language, saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "languageSaved" : "saveFailed");
        });
    }

    // Relationships layout, saved on its own like the theme.
    void OnWebSetRelationshipsLayout(const char* a_payload)
    {
        const std::string layout = ExtractJsonStringField(a_payload, "layout");
        SKSE::GetTaskInterface()->AddTask([layout]() {
            if (!IsKnownRelationshipsLayout(layout)) {
                logger::warn("DovahHub: relationships layout save rejected ({})", layout);
                RefreshSettings(g_view, "invalid");
                return;
            }
            g_settings.relationshipsLayout = layout;
            const bool saved = SaveSettings();
            logger::info("DovahHub: relationships layout set to {}{}", layout, saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "relationshipsLayoutSaved" : "saveFailed");
        });
    }

    // Crafting takeover switch, saved on its own. {on, stations?}: "stations" is the kinds ticked
    // ("forge,smelter,..."); unchanged when not sent.
    void OnWebSetCraftingTakeover(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        const bool hasStations = std::string_view(a_payload ? a_payload : "").find("\"stations\"") != std::string_view::npos;
        const std::string stations = TakeoverStationList(TakeoverStationMask(ExtractJsonStringField(a_payload, "stations")));
        SKSE::GetTaskInterface()->AddTask([on, hasStations, stations]() {
            g_settings.craftingTakeover = on;
            g_craftingTakeover.store(on);
            if (hasStations) {
                g_settings.takeoverStations = stations;
                g_takeoverStationMask.store(TakeoverStationMask(stations));
            }
            const bool saved = SaveSettings();
            logger::info("DovahHub: crafting takeover set to {} ({}){}", on ? "on" : "off",
                         g_settings.takeoverStations.empty() ? std::string("no stations") : g_settings.takeoverStations,
                         saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "craftingTakeoverSaved" : "saveFailed");
        });
    }

    // Alchemy test switch, saved on its own. Only affects the next alchemy-lab visit; a probe
    // already running finishes.
    void OnWebSetAlchemyProbe(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.alchemyProbe = on;
            g_alchemyProbe.store(on);
            const bool saved = SaveSettings();
            logger::info("DovahHub: station probe set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "alchemyProbeSaved" : "saveFailed");
        });
    }

    // Museum markers switch, saved on its own. Turning it on resends the snapshots that carry
    // markers; turning it off is handled by the page.
    void OnWebSetMuseumMarkers(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.museumMarkers = on;
            g_museumMarkers = on;
            const bool saved = SaveSettings();
            logger::info("DovahHub: museum markers set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            if (on) {
                std::optional<InventoryMap> inventory;
                if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    inventory.emplace(player->GetInventory());
                }
                const InventoryMap* shared = inventory ? &*inventory : nullptr;
                RefreshInventory(g_view, shared);
                RefreshLoot(g_view, shared);
                RefreshCrafting(g_view);
            }
            RefreshSettings(g_view, saved ? "museumMarkersSaved" : "saveFailed");
        });
    }

    // Count OStim encounters switch, saved on its own. People is resent so Relationships shows or
    // hides the counts at once; saved counts are never cleared by it.
    void OnWebSetNativeItem3D(const char* a_payload)
    {
        // Always on under PrismaUI (the only renderer).
        const bool on = true;
        (void)a_payload;
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.nativeItem3D = on;
            g_nativeItem3D.store(on);
            if (on && g_isOpen) {
                StartNativeItem3D();
            } else if (!on) {
                StopNativeItem3D();
            }
            const bool saved = SaveSettings();
            logger::info("DovahHub: item preview game renderer set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "nativeItem3DSaved" : "saveFailed");
        });
    }

    // Museum tab switch, saved on its own.
    void OnWebSetMuseumTab(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.museumTab = on;
            const bool saved = SaveSettings();
            logger::info("DovahHub: Museum tab set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "museumTabSaved" : "saveFailed");
        });
    }

    void ApplyWebAccess()
    {
        DovahHub::Web::Apply({ g_settings.webAccess, g_settings.webPort, g_settings.webNetwork, g_settings.webCode });
    }

    // In game only (web access refuses it): turn web access on or off, change the port, let the
    // home network in, or make a new access code.
    void OnWebSetWebAccess(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([request]() {
            if (request.contains("enabled") && request["enabled"].is_boolean()) {
                g_settings.webAccess = request["enabled"].get<bool>();
            }
            if (request.contains("network") && request["network"].is_boolean()) {
                g_settings.webNetwork = request["network"].get<bool>();
            }
            if (request.contains("port") && request["port"].is_number_unsigned()) {
                const auto port = request["port"].get<std::uint64_t>();
                if (port >= 1024 && port <= 65535) {
                    g_settings.webPort = static_cast<std::uint16_t>(port);
                }
            }
            if ((g_settings.webNetwork && g_settings.webCode.size() != 6) || request.value("newCode", false)) {
                g_settings.webCode = DovahHub::Web::NewCode();
            }
            const bool saved = SaveSettings();
            ApplyWebAccess();
            logger::info("DovahHub: web access {} on port {}{}{}", g_settings.webAccess ? "on" : "off", g_settings.webPort,
                         g_settings.webNetwork ? ", home network allowed" : "", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "webSaved" : "saveFailed");
        });
    }

    void OnWebSetAutoPortraits(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", true);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.autoPortraits = on;
            g_autoPortraitsOn.store(on);
            const bool saved = SaveSettings();
            logger::info("DovahHub: automatic portraits set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "autoPortraitsSaved" : "saveFailed");
        });
    }

    // The page has offered these people a portrait (or found them there already, the first time).
    void OnWebMarkPortraitsKnown(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        const auto list = [&request](const char* a_key) {
            std::vector<std::uint32_t> ids;
            if (!request.contains(a_key) || !request[a_key].is_array() || request[a_key].size() > kMaxPortraitKnown) {
                return ids;
            }
            for (const auto& value : request[a_key]) {
                if (value.is_number_unsigned() && value.get<std::uint64_t>() <= UINT32_MAX) {
                    ids.push_back(static_cast<std::uint32_t>(value.get<std::uint64_t>()));
                }
            }
            return ids;
        };
        SKSE::GetTaskInterface()->AddTask([ids = list("refIds"), failed = list("failed")]() { MarkPortraitKnown(ids, failed); });
    }

    // Remake all: every saved head goes, here and in the backup, and the page's studio makes them again.
    void OnWebClearAutoPortraits(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            std::size_t removed = 0;
            for (const auto& folder : { GetPortraitDirectory(), GetPortraitStore() }) {
                std::error_code ec;
                if (folder.empty() || !std::filesystem::is_directory(folder, ec)) {
                    continue;
                }
                std::vector<std::filesystem::path> heads;
                for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
                    if (IsAutoHeadName(entry.path().filename().string())) {
                        heads.push_back(entry.path());
                    }
                }
                for (const auto& path : heads) {
                    std::error_code removeError;
                    removed += std::filesystem::remove(path, removeError) ? 1 : 0;
                }
            }
            g_autoPortraits.clear();
            logger::info("DovahHub: {} saved head(s) removed for a remake", removed);
            if (g_viewApi && g_viewApi->IsValid(g_view)) {
                RefreshPeople(g_view);
                RefreshCompanions(g_view);
                RefreshFamily(g_view);
                g_viewApi->ExecuteJavaScript(g_view, std::format("window.dovahhubAutoPortraitsCleared && window.dovahhubAutoPortraitsCleared({{\"removed\":{}}});", removed).c_str());
            }
        });
    }

    void OnWebSetHideEncounterCounts(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.hideEncounterCounts = on;
            const bool saved = SaveSettings();
            logger::info("DovahHub: OStim encounter counts {} on Relationships{}", on ? "hidden" : "shown", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "ostimEncountersSaved" : "saveFailed");
        });
    }

    void OnWebSetOStimEncounters(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", true);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.ostimEncounters = on;
            g_ostimEncounters.store(on);
            const bool saved = SaveSettings();
            logger::info("DovahHub: OStim encounter counting set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshPeople(g_view);
            RefreshSettings(g_view, saved ? "ostimEncountersSaved" : "saveFailed");
        });
    }

    // --- Crafting takeover. When the vanilla CraftingMenu opens at a kCreateObject station with
    // the setting on, the station is remembered and the menu closed with CraftingMenu::QuitMenu
    // (same as Tab, so the player gets up); then we open on the Crafting tab. Improving,
    // enchanting and alchemy stations are never touched. ---
    void BeginCraftingTakeover()
    {
        if (!g_craftingTakeover.load() || !ModuleOn(Module::Crafting) || g_isOpen || g_closePending) {
            return;
        }
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            logger::warn("DovahHub: crafting menu left vanilla because the Meridian view is invalid");
            return;
        }

        RE::TESFurniture* furniture = nullptr;
        if (auto* ui = RE::UI::GetSingleton()) {
            if (const auto menu = ui->GetMenu<RE::CraftingMenu>()) {
                if (auto* subMenu = menu->GetCraftingSubMenu()) {
                    furniture = subMenu->furniture;
                }
            }
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        const RE::ObjectRefHandle refHandle = player ? player->GetOccupiedFurniture() : RE::ObjectRefHandle{};
        const auto ref = refHandle.get();
        if (!furniture && ref) {
            if (auto* base = ref->GetBaseObject()) {
                furniture = base->As<RE::TESFurniture>();
            }
        }
        if (!furniture) {
            logger::warn("DovahHub: crafting menu left vanilla because its station was not found");
            return;
        }

        const auto benchType = furniture->workBenchData.benchType.get();
        if (benchType != RE::TESFurniture::WorkBenchData::BenchType::kCreateObject) {
            logger::info("DovahHub: crafting menu left vanilla (bench type {})", static_cast<std::uint32_t>(benchType));
            return;
        }
        // Only the station kinds ticked in Settings.
        {
            const std::string_view kind = CraftStationType(furniture);
            const auto at = std::ranges::find(kTakeoverKinds, kind);
            const auto bit = at == kTakeoverKinds.end() ? 1u << 4 : 1u << static_cast<std::uint32_t>(at - kTakeoverKinds.begin());
            if (!(g_takeoverStationMask.load() & bit)) {
                logger::info("DovahHub: crafting menu left vanilla ({} stations are unticked in Settings)", kind);
                return;
            }
        }

        CraftStation station;
        station.furniture = furniture;
        station.ref = refHandle;
        station.skill = furniture->workBenchData.usesSkill.get();
        const char* name = ref ? ref->GetDisplayFullName() : nullptr;
        if (!name || name[0] == '\0') {
            name = furniture->GetName();
        }
        station.name = name && name[0] ? name : "Crafting station";

        logger::info("DovahHub: crafting station {} taken over (bench type {}, skill {})", station.name,
                     static_cast<std::uint32_t>(benchType),
                     IsCraftSkill(station.skill) ? SkillName(station.skill) : "none");
        g_craftStation = std::move(station);
        g_craftTakeoverPending = true;

        SKSE::GetTaskInterface()->AddUITask([]() {
            RE::CraftingMenu::QuitMenu();
            logger::info("DovahHub: vanilla crafting menu quit requested");
        });
    }

    void FinishCraftingTakeover()
    {
        if (!g_craftTakeoverPending) {
            return;
        }
        g_craftTakeoverPending = false;
        logger::info("DovahHub: vanilla crafting menu closed; opening DovahHub");
        OpenView("crafting", [](Host::View::ViewHandle a_view) { RefreshCrafting(a_view); });
        if (!g_isOpen) {
            logger::warn("DovahHub: crafting takeover ended because DovahHub could not open");
            g_craftStation.reset();
        }
    }

    // --- Alchemy takeover test. With [Crafting] AlchemyProbe=true, at an alchemy station it
    // reports the station, the open sub-menu type, the menu's callback names (never called) and
    // its ingredient/selection/result state, then hides the game's alchemy screen and opens over
    // it without quitting; CloseView shows it again.
    // Pick test: it also presses the menu's own ChooseItem control (what SkyUI's crafting screen
    // calls on a click) on two ingredients sharing an effect, reads back the selection and potion
    // preview, then presses ChooseItem again to unselect. Nothing is brewed. ---
    using AlchemySubMenu = RE::CraftingSubMenus::CraftingSubMenus::AlchemyMenu;

    bool HasMenuControl(const RE::CraftingMenu* menu, std::string_view name)
    {
        if (!menu || !menu->fxDelegate) {
            return false;
        }
        for (const auto& callback : menu->fxDelegate->callbacks) {
            if (name == callback.first.c_str()) {
                return true;
            }
        }
        return false;
    }

    // Press a menu control the way its Flash screen does. GameDelegate.call sends (name,
    // responseID, ...args) to FxDelegate::Callback, so an unknown response ID (0) goes first and
    // any reply is dropped.
    void PressMenuControl(RE::CraftingMenu* menu, const char* name, double argument)
    {
        RE::GFxValue args[2];
        args[0].SetNumber(0.0);
        args[1].SetNumber(argument);
        menu->fxDelegate->Callback(menu->uiMovie.get(), name, args, 2);
    }

    std::string AlchemyIngredientName(AlchemySubMenu* alchemy, std::uint32_t index)
    {
        if (index >= alchemy->ingredientEntries.size()) {
            return "(out of range)";
        }
        auto* entry = alchemy->ingredientEntries[index].ingredient;
        const char* name = entry ? entry->GetDisplayName() : nullptr;
        return name && name[0] ? name : "(unnamed)";
    }

    std::string AlchemySelectionText(AlchemySubMenu* alchemy)
    {
        if (alchemy->selectedIndexes.empty()) {
            return "none";
        }
        std::string text;
        for (const auto index : alchemy->selectedIndexes) {
            if (!text.empty()) {
                text += ", ";
            }
            text += std::to_string(index) + " " + AlchemyIngredientName(alchemy, index);
        }
        return text;
    }

    // The potion the picked ingredients make, by the game's own name: what the player is told.
    std::string AlchemyPotionName(AlchemySubMenu* alchemy)
    {
        RE::AlchemyItem* potion = alchemy->resultPotion ? alchemy->resultPotion : alchemy->unknownPotion;
        if (!potion) {
            return "none";
        }
        const char* name = potion->GetName();
        const std::string potionName = name && name[0] ? name : "(unnamed)";
        return alchemy->resultPotion ? potionName : Ui("(unknown effects) {0}", potionName);
    }

    // For the log: the name with each effect's magnitude and duration.
    std::string AlchemyPreviewText(AlchemySubMenu* alchemy)
    {
        RE::AlchemyItem* potion = alchemy->resultPotion ? alchemy->resultPotion : alchemy->unknownPotion;
        if (!potion) {
            return "none";
        }
        const std::string text = AlchemyPotionName(alchemy);
        std::string effects;
        for (const auto* effect : potion->effects) {
            if (effect && effect->baseEffect) {
                const char* effectName = effect->baseEffect->GetName();
                if (!effects.empty()) {
                    effects += ", ";
                }
                effects += std::string(effectName && effectName[0] ? effectName : "?") + " " +
                           FormatRecordValue(effect->GetMagnitude()) + " for " + std::to_string(effect->GetDuration()) + "s";
            }
        }
        return text + (effects.empty() ? "" : " [" + effects + "]");
    }

    // Two ingredient entries whose ingredients share a magic effect.
    std::optional<std::pair<std::uint32_t, std::uint32_t>> FindSharedEffectPair(AlchemySubMenu* alchemy)
    {
        const auto count = (std::min)(alchemy->ingredientEntries.size(), 300u);
        const auto ingredientAt = [&](std::uint32_t i) -> RE::IngredientItem* {
            auto* entry = alchemy->ingredientEntries[i].ingredient;
            return entry && entry->object ? entry->object->As<RE::IngredientItem>() : nullptr;
        };
        for (std::uint32_t i = 0; i < count; ++i) {
            auto* first = ingredientAt(i);
            if (!first) {
                continue;
            }
            for (std::uint32_t j = i + 1; j < count; ++j) {
                auto* second = ingredientAt(j);
                if (!second) {
                    continue;
                }
                for (const auto* a : first->effects) {
                    for (const auto* b : second->effects) {
                        if (a && b && a->baseEffect && a->baseEffect == b->baseEffect) {
                            return std::make_pair(i, j);
                        }
                    }
                }
            }
        }
        return std::nullopt;
    }

    void RunAlchemyPickTest(RE::CraftingMenu* menu)
    {
        auto* subMenu = menu ? menu->GetCraftingSubMenu() : nullptr;
        auto* alchemy = subMenu ? skyrim_cast<AlchemySubMenu*>(subMenu) : nullptr;
        if (!alchemy || !menu->uiMovie || !HasMenuControl(menu, "ChooseItem")) {
            logger::info("DovahHub: alchemy pick test: not run (no game alchemy menu, screen or ChooseItem control)");
            return;
        }
        if (!alchemy->selectedIndexes.empty()) {
            logger::info("DovahHub: alchemy pick test: not run, the game menu already has a selection ({})", AlchemySelectionText(alchemy));
            return;
        }
        const auto pair = FindSharedEffectPair(alchemy);
        if (!pair) {
            logger::info("DovahHub: alchemy pick test: not run, no two carried ingredients share an effect");
            return;
        }
        const auto [first, second] = *pair;
        logger::info("DovahHub: alchemy pick test: choosing entry {} ({}) then {} ({})", first, AlchemyIngredientName(alchemy, first),
                     second, AlchemyIngredientName(alchemy, second));

        PressMenuControl(menu, "ChooseItem", first);
        const bool firstMatches = alchemy->selectedIndexes.size() == 1 && *alchemy->selectedIndexes.begin() == first;
        logger::info("DovahHub: alchemy pick test: after ChooseItem {} the game has selected: {} -- {}", first, AlchemySelectionText(alchemy),
                     firstMatches ? "the index is the game's own entry order" : "MISMATCH: the index is not the entry order");

        PressMenuControl(menu, "ChooseItem", second);
        logger::info("DovahHub: alchemy pick test: after ChooseItem {} the game has selected: {}", second, AlchemySelectionText(alchemy));
        logger::info("DovahHub: alchemy pick test: the game's potion preview: {}", AlchemyPreviewText(alchemy));

        // Unselect in reverse; pressing a chosen ingredient again toggles it off.
        PressMenuControl(menu, "ChooseItem", second);
        PressMenuControl(menu, "ChooseItem", first);
        logger::info("DovahHub: alchemy pick test: after choosing both again the game has selected: {} (nothing was brewed)",
                     AlchemySelectionText(alchemy));
    }

    void BeginAlchemyProbe()
    {
        if (!g_alchemyProbe.load() || !ModuleOn(Module::Crafting) || g_isOpen || g_closePending) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* subMenu = menu ? menu->GetCraftingSubMenu() : nullptr;
        RE::TESFurniture* furniture = subMenu ? subMenu->furniture : nullptr;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const RE::ObjectRefHandle refHandle = player ? player->GetOccupiedFurniture() : RE::ObjectRefHandle{};
        const auto ref = refHandle.get();
        if (!furniture && ref) {
            if (auto* base = ref->GetBaseObject()) {
                furniture = base->As<RE::TESFurniture>();
            }
        }
        if (!menu || !furniture) {
            logger::info("DovahHub: station probe: crafting menu or station not found; nothing done");
            return;
        }
        using BenchType = RE::TESFurniture::WorkBenchData::BenchType;
        const auto benchType = furniture->workBenchData.benchType.get();
        // The same read-only test at the grindstone, armour workbench and arcane enchanter as well as
        // the alchemy lab. Make-things stations belong to the takeover.
        const bool alchemyBench = benchType == BenchType::kAlchemy || benchType == BenchType::kAlchemyExperiment;
        const bool smithingBench = benchType == BenchType::kSmithingWeapon || benchType == BenchType::kSmithingArmor;
        const bool enchantingBench = benchType == BenchType::kEnchanting || benchType == BenchType::kEnchantingExperiment;
        if (!alchemyBench && !smithingBench && !enchantingBench) {
            return;
        }

        const char* name = ref ? ref->GetDisplayFullName() : nullptr;
        if (!name || name[0] == '\0') {
            name = furniture->GetName();
        }
        logger::info("DovahHub: station probe: station {} (bench type {})", name && name[0] ? name : "unnamed",
                     static_cast<std::uint32_t>(benchType));

        auto* alchemy = subMenu && alchemyBench ? skyrim_cast<RE::CraftingSubMenus::CraftingSubMenus::AlchemyMenu*>(subMenu) : nullptr;
        auto* smithing = subMenu && smithingBench ? skyrim_cast<RE::CraftingSubMenus::SmithingMenu*>(subMenu) : nullptr;
        auto* enchanting = subMenu && enchantingBench ? skyrim_cast<RE::CraftingSubMenus::EnchantConstructMenu*>(subMenu) : nullptr;
        const char* expected = alchemyBench ? "AlchemyMenu" : smithingBench ? "SmithingMenu" : "EnchantConstructMenu";
        logger::info("DovahHub: station probe: sub-menu is {}{}", (alchemy || smithing || enchanting) ? "the game's " : subMenu ? "NOT the game's " : "missing",
                     subMenu ? std::string(expected) + ((alchemy || smithing || enchanting) ? "" : " (a replacer?)") : std::string());

        if (menu->fxDelegate) {
            std::size_t count = 0;
            for (const auto& callback : menu->fxDelegate->callbacks) {
                logger::info("DovahHub: station probe: callback \"{}\"", callback.first.c_str());
                ++count;
            }
            logger::info("DovahHub: station probe: {} callbacks listed (none called)", count);
        } else {
            logger::info("DovahHub: station probe: the menu has no callback table");
        }

        // Read-only looks at each sub-menu's own lists.
        if (alchemy) {
            logger::info("DovahHub: station probe: {} ingredient entries, {} selected, result potion {}",
                         alchemy->ingredientEntries.size(), alchemy->selectedIndexes.size(),
                         alchemy->resultPotion ? "set" : "not set");
        }
        if (smithing) {
            logger::info("DovahHub: station probe: {} improvable entries, current index {}, smithing form type {}",
                         smithing->recipes.size(), smithing->currentIndex, static_cast<std::uint32_t>(smithing->smithingType));
        }
        if (enchanting) {
            logger::info("DovahHub: station probe: {} list entries, category {}, {} effects chosen, {} enchantments allowed, item {}, soul gem {}",
                         enchanting->listEntries.size(), enchanting->currentCategory.underlying(),
                         enchanting->selected.effects.size(), enchanting->selected.numEnchantmentsAllowed,
                         enchanting->selected.item ? "chosen" : "none", enchanting->selected.soulGem ? "chosen" : "none");
        }

        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            logger::warn("DovahHub: station probe: DovahHub's view is invalid; the game menu is left as it is");
            return;
        }

        g_alchemyProbeHidden = true;
        SKSE::GetTaskInterface()->AddUITask([alchemyBench]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            if (menu && menu->uiMovie) {
                menu->uiMovie->SetVisible(false);
                logger::info("DovahHub: station probe: game menu screen hidden");
                // Pick test, on the UI thread like the menu's own Flash calls.
                if (alchemyBench) {
                    RunAlchemyPickTest(menu.get());
                }
            }
        });

        logger::info("DovahHub: station probe: opening DovahHub over the open game menu");
        OpenView();
        if (!g_isOpen) {
            logger::warn("DovahHub: station probe: DovahHub did not open over the game menu");
            RestoreAlchemyProbeMenu();
        }
    }

    // --- Containers through the game's own ContainerMenu (experimental, Settings > Containers).
    // Opening a container hides the game's menu and we open over it with a Container screen built
    // from the menu's item list. Take / Store / Take all press the menu's own controls
    // (ItemTransfer [count, viewingContainer], TakeAllItems), so the game handles stealing, crime,
    // weight and mod rules. Closing shows the game's menu again. ---
    std::atomic_bool g_containerHidden{ false };

    const char* ContainerModeName(RE::ContainerMenu::ContainerMode a_mode)
    {
        switch (a_mode) {
        case RE::ContainerMenu::ContainerMode::kLoot:
            return "loot";
        case RE::ContainerMenu::ContainerMode::kSteal:
            return "steal";
        case RE::ContainerMenu::ContainerMode::kPickpocket:
            return "pickpocket";
        case RE::ContainerMenu::ContainerMode::kNPCMode:
            return "npc";
        default:
            return "unknown";
        }
    }

    // Which side each list entry is on: 1 container, 2 player, 0 unknown. The owner handle is the
    // player's on every entry, so it can't tell sides apart. An item held by only one side settles
    // it; items both hold (gold) follow the filter flag's vote among the settled entries.
    std::vector<int> ContainerSides(RE::ItemList* a_list, RE::TESObjectREFR* a_target, RE::PlayerCharacter* a_player, std::string* a_flagsLog)
    {
        std::vector<int> sides(a_list ? a_list->items.size() : 0, 0);
        if (!a_list) {
            return sides;
        }
        std::unordered_map<RE::TESBoundObject*, std::int32_t> inTarget, inPlayer;
        if (a_target) {
            for (const auto& [object, entry] : a_target->GetInventory()) {
                if (object && entry.first > 0) inTarget[object] = entry.first;
            }
        }
        if (a_player) {
            for (const auto& [object, entry] : a_player->GetInventory()) {
                if (object && entry.first > 0) inPlayer[object] = entry.first;
            }
        }
        std::map<std::uint32_t, std::pair<int, int>> flagVotes;  // flag -> (container, player)
        for (std::uint32_t index = 0; index < a_list->items.size(); ++index) {
            auto* item = a_list->items[index];
            auto* object = item && item->data.objDesc ? item->data.objDesc->object : nullptr;
            if (!object) {
                continue;
            }
            const bool t = inTarget.contains(object);
            const bool p = inPlayer.contains(object);
            if (t != p) {
                sides[index] = t ? 1 : 2;
                auto& vote = flagVotes[item->data.GetFilterFlag()];
                (t ? vote.first : vote.second)++;
            }
        }
        for (std::uint32_t index = 0; index < a_list->items.size(); ++index) {
            auto* item = a_list->items[index];
            // Entries can have no item behind them; the game's GetFilterFlag/GetName read through objDesc
            // unchecked, which crashed trading.
            if (!item || !item->data.objDesc || !item->data.objDesc->object || sides[index] != 0) {
                continue;
            }
            // Only items both sides hold need the vote; an item neither holds is a stale entry and isn't read.
            if (!inTarget.contains(item->data.objDesc->object) || !inPlayer.contains(item->data.objDesc->object)) {
                continue;
            }
            // An entry's count matching one side's count and not the other's settles it (the flag vote
            // alone could leave gold on neither side).
            const auto object = item->data.objDesc->object;
            const auto entryCount = static_cast<std::int32_t>(item->data.GetCount());
            const bool targetCount = inTarget[object] == entryCount;
            const bool playerCount = inPlayer[object] == entryCount;
            if (targetCount != playerCount) {
                sides[index] = targetCount ? 1 : 2;
                continue;
            }
            const auto vote = flagVotes.find(item->data.GetFilterFlag());
            if (vote != flagVotes.end() && vote->second.first != vote->second.second) {
                sides[index] = vote->second.first > vote->second.second ? 1 : 2;
            }
        }
        if (a_flagsLog) {
            for (const auto& [flag, vote] : flagVotes) {
                *a_flagsLog += std::format("{}{:X}: {} container / {} player", a_flagsLog->empty() ? "" : "; ", flag, vote.first, vote.second);
            }
        }
        return sides;
    }

    void SendContainerResult(bool a_ok, const std::string& a_message)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        std::string script = "window.dovahhubContainerResult && window.dovahhubContainerResult({\"ok\":";
        script += a_ok ? "true" : "false";
        script += ",\"message\":" + EscapeJavaScriptString(a_message) + "});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // UI thread: the menu's list as the page sees it, plus each entry's side. Also hidden, as in
    // the game's menus: non-playable weapons and armour (creature skins, NPC-only gear).
    bool IsNonPlayableItem(RE::TESBoundObject* a_object)
    {
        if (!IsCarriableItemType(a_object)) {
            return true;  // a leveled list not yet rolled, or not an item at all
        }
        if (const auto* weapon = a_object->As<RE::TESObjectWEAP>()) {
            return weapon->weaponData.flags.any(RE::TESObjectWEAP::Data::Flag::kNonPlayable);
        }
        if (const auto* armor = a_object->As<RE::TESObjectARMO>()) {
            return IsBodyArmor(armor);
        }
        return false;
    }

    // The page's list comes from the two inventories, not the menu's ItemList: right after a move
    // the ItemList can still hold a freed entry, and reading it crashed (51806). GetInventory()
    // returns copies owned by the map, always current.
    void SendContainerSnapshot(RE::ContainerMenu* a_menu, const char* a_why)
    {
        if (!a_menu || !g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        const RE::RefHandle targetHandle = RE::ContainerMenu::GetTargetRefHandle();
        RE::TESObjectREFRPtr target;
        RE::LookupReferenceByHandle(targetHandle, target);
        const char* targetName = target ? target->GetDisplayFullName() : nullptr;
        const bool stealing = RE::ContainerMenu::GetContainerMode() == RE::ContainerMenu::ContainerMode::kSteal;
        const auto museum = BuildMuseumStates();
        // The game's sMissingName is what a display name gives when its text can't be worked out
        // (some journals); those rows show the item's own name instead.
        const std::string missingName = GameSettingString("sMissingName", "Missing Name");

        std::string script = "window.dovahhubSetContainer({\"target\":";
        script += EscapeJavaScriptString(targetName && targetName[0] ? targetName : "Container");
        script += ",\"mode\":";
        script += EscapeJavaScriptString(ContainerModeName(RE::ContainerMenu::GetContainerMode()));
        script += ",\"items\":[";
        std::size_t counts[2] = { 0, 0 };
        std::size_t outfitHidden = 0;
        bool firstEntry = true;
        const auto addSide = [&](RE::TESObjectREFR* a_owner, bool a_isPlayer) {
            if (!a_owner) {
                return;
            }
            for (const auto& [object, entry] : a_owner->GetInventory()) {
                if (!object || entry.first <= 0 || !entry.second || IsNonPlayableItem(object)) {
                    continue;
                }
                auto* data = entry.second.get();
                // A person's outfit items (ExtraOutfitItem) aren't in the game's trade list and can't be
                // taken; only the rest of the stack is offered.
                std::int32_t count = entry.first;
                if (!a_isPlayer && a_owner->As<RE::Actor>() && data->extraLists) {
                    for (auto* extra : *data->extraLists) {
                        if (extra && extra->HasType(RE::ExtraDataType::kOutfitItem)) {
                            count -= (std::max)(1, extra->GetCount());
                        }
                    }
                    if (count <= 0) {
                        ++outfitHidden;
                        continue;
                    }
                }
                const char* name = data->GetDisplayName();
                if (name && missingName == name) {
                    const char* baseName = object->GetName();
                    logger::info("DovahHub: container: {:08X} has no display name (\"{}\"), {} extra data; shown as \"{}\"",
                                 object->GetFormID(), name, data->extraLists && !data->extraLists->empty() ? "with" : "no",
                                 baseName ? baseName : "");
                    name = baseName;
                }
                if (!name || name[0] == '\0') {
                    continue;
                }
                counts[a_isPlayer ? 1 : 0]++;
                if (!firstEntry) {
                    script += ',';
                }
                firstEntry = false;
                script += "{\"index\":-1";
                script += ",\"name\":" + EscapeJavaScriptString(name);
                script += ",\"count\":" + std::to_string(count);
                script += std::string(",\"side\":\"") + (a_isPlayer ? "player" : "container") + "\"";
                script += ",\"formId\":" + EscapeJavaScriptString(std::to_string(object->GetFormID()));
                script += ",\"category\":" + EscapeJavaScriptString(InventoryCategoryLabel(InventoryCategoryRank(object)));
                const char* subtype = ItemSubtype(object);
                script += ",\"subtype\":" + (subtype ? EscapeJavaScriptString(subtype) : std::string("null"));
                script += ",\"weight\":" + JsonNumber(data->GetWeight());
                script += ",\"value\":" + std::to_string(data->GetValue());
                script += std::string(",\"enchanted\":") + (data->IsEnchanted() ? "true" : "false");
                script += std::string(",\"worn\":") + (data->IsWorn() ? "true" : "false");
                // Stolen: an item of yours someone else owns; in a container
                // you'd be stealing from, everything in it.
                const bool stolen = a_isPlayer ? !data->IsOwnedBy(player, true) : stealing;
                script += std::string(",\"stolen\":") + (stolen ? "true" : "false");
                if (const auto* book = object->As<RE::TESObjectBOOK>()) {
                    script += std::string(",\"read\":") + (book->IsRead() ? "true" : "false");
                }
                script += ",\"museum\":" + MuseumStateJson(museum, object->GetFormID());
                script += '}';
            }
        };
        addSide(target.get(), false);
        addSide(player, true);
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: container: snapshot ({}) from the inventories: {} container, {} player{}",
                     a_why, counts[0], counts[1], outfitHidden ? std::format(" ({} outfit item(s) left out)", outfitHidden) : std::string());
    }

    // Closing us closes the game's container too (its CloseMenu control), as leaving the native
    // screen would.
    void RestoreContainerMenu()
    {
        if (!g_containerHidden.exchange(false)) {
            return;
        }
        SKSE::GetTaskInterface()->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
            if (!menu) {
                return;
            }
            if (menu->fxDelegate && menu->uiMovie) {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "CloseMenu", args, 1);
                logger::info("DovahHub: container: closed the game's container menu");
            } else if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::ContainerMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                logger::info("DovahHub: container: asked the container menu to hide");
            }
        });
    }

    void BeginContainerTest()
    {
        if (!g_containerTest.load() || !ModuleOn(Module::Containers) || g_isOpen || g_closePending) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
        if (!menu) {
            logger::info("DovahHub: container test: ContainerMenu not found; nothing done");
            return;
        }
        logger::info("DovahHub: container test: ContainerMenu opened (mode {})", ContainerModeName(RE::ContainerMenu::GetContainerMode()));
        if (menu->fxDelegate) {
            std::string names;
            for (const auto& callback : menu->fxDelegate->callbacks) {
                names += names.empty() ? "" : ", ";
                names += callback.first.c_str();
            }
            logger::info("DovahHub: container test: controls: {}", names);
        }
        g_containerHidden = true;
        SKSE::GetTaskInterface()->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
            if (menu && menu->uiMovie) {
                menu->uiMovie->SetVisible(false);
                logger::info("DovahHub: container test: game menu screen hidden");
            }
        });
        OpenView("container", [](Host::View::ViewHandle) {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
            SendContainerSnapshot(menu.get(), "opened");
        });
        if (!g_isOpen) {
            logger::warn("DovahHub: container test: DovahHub did not open over the container menu");
            RestoreContainerMenu();
            return;
        }
    }

    std::uint32_t ObjectCountIn(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_object)
    {
        if (!a_ref || !a_object) {
            return 0;
        }
        const auto inventory = a_ref->GetInventory([a_object](RE::TESBoundObject& a_candidate) { return &a_candidate == a_object; });
        const auto it = inventory.find(a_object);
        return it == inventory.end() ? 0u : static_cast<std::uint32_t>((std::max)(it->second.first, 0));
    }

    // Page: {action: "transfer", index, count} or {action: "takeAll"}. The game rebuilds the
    // menu's ItemList some frames after a move and can hold freed entries until then, so moves
    // wait a little after the last one.
    std::chrono::steady_clock::time_point g_containerSettleAt{};

    void RunWhenContainerSettled(std::function<void()> a_task)
    {
        SKSE::GetTaskInterface()->AddUITask([a_task = std::move(a_task)]() mutable {
            if (std::chrono::steady_clock::now() < g_containerSettleAt) {
                RunWhenContainerSettled(std::move(a_task));
                return;
            }
            a_task();
        });
    }

    void OnWebContainerAction(const char* a_payload)
    {
        const std::string action = ExtractJsonStringField(a_payload, "action");
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        const int count = static_cast<int>(std::clamp(ExtractJsonNumberField(a_payload, "count").value_or(1.0), 1.0, 100000.0));
        const std::string side = ExtractJsonStringField(a_payload, "side");
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        std::uint32_t formId = 0;
        std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        RunWhenContainerSettled([action, index, count, side, formId]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
            if (!menu || !menu->fxDelegate || !menu->uiMovie) {
                logger::warn("DovahHub: container test: {} ignored, the container menu is gone", action);
                return;
            }
            // The list is rebuilt a frame after a change, so the page's view
            // is re-sent on the next UI tick, not straight away.
            const auto resendLater = []() {
                SKSE::GetTaskInterface()->AddUITask([]() {
                    auto* ui = RE::UI::GetSingleton();
                    const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
                    SendContainerSnapshot(menu.get(), "after change");
                });
            };
            if (action == "takeAll") {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "TakeAllItems", args, 1);
                g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
                logger::info("DovahHub: container test: pressed TakeAllItems");
                SendContainerResult(true, "Took everything.");
                resendLater();
                return;
            }
            auto* list = menu->GetRuntimeData().itemList;
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::TESObjectREFRPtr target;
            RE::LookupReferenceByHandle(RE::ContainerMenu::GetTargetRefHandle(), target);
            if (action != "transfer" || !list) {
                return;
            }
            // Find the entry by item and side: positions shift when the list is rebuilt, so the page's
            // index is only a hint.
            const std::vector<int> sides = ContainerSides(list, target.get(), player, nullptr);
            const int wantSide = side == "container" ? 1 : side == "player" ? 2 : 0;
            const auto matches = [&](int i) {
                if (i < 0 || static_cast<std::size_t>(i) >= list->items.size() || !list->items[i]) return false;
                auto* obj = list->items[i]->data.objDesc ? list->items[i]->data.objDesc->object : nullptr;
                return obj && (formId == 0 || obj->GetFormID() == formId) && (wantSide == 0 || sides[i] == wantSide);
            };
            int found = matches(index) ? index : -1;
            for (int i = 0; found < 0 && i < static_cast<int>(list->items.size()); ++i) {
                if (matches(i)) found = i;
            }
            if (found < 0) {
                bool outfit = false;
                if (auto* actor = target ? target->As<RE::Actor>() : nullptr; actor && formId) {
                    auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(formId);
                    for (const auto& [carried, held] : actor->GetInventory([object](RE::TESBoundObject& a_object) { return &a_object == object; })) {
                        if (held.second && held.second->extraLists) {
                            for (auto* extra : *held.second->extraLists) {
                                outfit = outfit || (extra && extra->HasType(RE::ExtraDataType::kOutfitItem));
                            }
                        }
                    }
                }
                logger::warn("DovahHub: container test: {:08X} ({}) not found in the list ({} rows; {})", formId, side, list->items.size(),
                             outfit ? "an outfit item" : "not an outfit item");
                SendContainerResult(false, "That item isn't there any more.");
                resendLater();
                return;
            }
            auto* item = list->items[found];
            auto* object = item->data.objDesc ? item->data.objDesc->object : nullptr;
            const auto beforePlayer = ObjectCountIn(player, object);
            const auto beforeTarget = ObjectCountIn(target.get(), object);
            // The page says which list the button was in.
            const bool fromContainer = side == "container" ? true : side == "player" ? false : beforeTarget > 0;

            // Highlight the entry as the list does (selectedIndex) and check the game reads back the same
            // entry before pressing. The list won't highlight an entry filtered out of the side being
            // viewed, so then _selectedIndex is set directly; nothing is pressed unless it's the right entry.
            RE::GFxValue selected;
            selected.SetNumber(static_cast<double>(found));
            list->root.SetMember("selectedIndex", selected);
            const char* how = "highlighted";
            if (list->GetSelectedItem() != item) {
                list->root.SetMember("_selectedIndex", selected);
                how = "set _selectedIndex for";
            }
            auto* readBack = list->GetSelectedItem();
            const bool sameEntry = readBack == item;
            logger::info("DovahHub: container test: {} entry {} ({}); the game reads back {}", how, found, item->data.GetName(),
                         sameEntry ? "the same entry" : readBack ? "A DIFFERENT entry" : "no entry");
            if (!sameEntry) {
                SendContainerResult(false, Ui("Couldn't select {0} in the game's menu.", item->data.GetName()));
                return;
            }
            // The entry may be freed by the move, so nothing reads it after.
            const char* rawName = item->data.GetName();
            const std::string name = rawName && rawName[0] ? rawName : "the item";
            item = nullptr;
            RE::GFxValue args[3];
            args[0].SetNumber(0.0);
            args[1].SetNumber(static_cast<double>(count));
            args[2].SetBoolean(fromContainer);
            menu->fxDelegate->Callback(menu->uiMovie.get(), "ItemTransfer", args, 3);
            g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
            const auto afterPlayer = ObjectCountIn(player, object);
            const auto afterTarget = ObjectCountIn(target.get(), object);
            logger::info("DovahHub: container test: ItemTransfer {} x{} ({}): player {} -> {}, container {} -> {}",
                         name, count, fromContainer ? "take" : "store", beforePlayer, afterPlayer, beforeTarget, afterTarget);
            const bool moved = fromContainer ? afterPlayer > beforePlayer : afterTarget > beforeTarget;
            const auto movedCount = fromContainer ? afterPlayer - beforePlayer : afterTarget - beforeTarget;
            SendContainerResult(moved, moved
                ? std::format("{} {} {}", fromContainer ? "Took" : "Gave", movedCount, name)
                : Ui("The game didn't move {0}.", name));
            resendLater();
        });
    }

    void OnWebSetContainerTest(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.containerTest = on;
            g_containerTest.store(on);
            const bool saved = SaveSettings();
            logger::info("DovahHub: container test set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "containerTestSaved" : "saveFailed");
        });
    }

    // --- Trading (experimental). The game's BarterMenu stays open and hidden and we press its own
    // control: doTransaction calls ItemSelect [amount, unit price, isViewingVendorItems]. An
    // entry's owner comes from its filter flag (1024 and up is the vendor's). Unit price is value
    // times the menu's multiplier (SetBarterMultipliers -> _buyMult / _sellMult), rounded as
    // UpdateItemCardInfo does; buying is at least 1. The list is only read once settled (see
    // RunWhenContainerSettled), never straight after a trade. ---
    std::atomic_bool g_barterHidden{ false };

    struct BarterNumbers
    {
        double buyMult = 1.0;
        double sellMult = 1.0;
        double playerGold = -1.0;
        double vendorGold = -1.0;
    };

    BarterNumbers ReadBarterNumbers(RE::BarterMenu* a_menu)
    {
        BarterNumbers numbers;
        if (!a_menu || !a_menu->uiMovie) {
            return numbers;
        }
        const auto read = [&](const char* a_path, double& a_out) {
            RE::GFxValue value;
            if (a_menu->uiMovie->GetVariable(&value, a_path) && value.IsNumber()) {
                a_out = value.GetNumber();
            }
        };
        read("_root.Menu_mc._buyMult", numbers.buyMult);
        read("_root.Menu_mc._sellMult", numbers.sellMult);
        read("_root.Menu_mc._playerGold", numbers.playerGold);
        read("_root.Menu_mc._vendorGold", numbers.vendorGold);
        return numbers;
    }

    std::int32_t BarterUnitPrice(std::int32_t a_value, bool a_vendor, const BarterNumbers& a_numbers)
    {
        const double price = a_vendor ? (std::max)(1.0, a_value * a_numbers.buyMult) : a_value * a_numbers.sellMult;
        return static_cast<std::int32_t>(std::floor(price + 0.5));
    }

    bool IsVendorEntry(RE::ItemList::Item* a_item)
    {
        return a_item->data.GetFilterFlag() >= 1024;
    }

    std::uint32_t PlayerGoldCount()
    {
        auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0xF);
        return ObjectCountIn(RE::PlayerCharacter::GetSingleton(), gold);
    }

    // UI thread, settled list only. Items bought or sold this visit (main thread only).
    std::unordered_set<RE::TESBoundObject*> g_barterTraded;

    void SendBarterSnapshot(RE::BarterMenu* a_menu, const char* a_why)
    {
        if (!a_menu || !g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* list = a_menu->GetRuntimeData().itemList;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto numbers = ReadBarterNumbers(a_menu);
        RE::TESObjectREFRPtr target;
        RE::LookupReferenceByHandle(RE::BarterMenu::GetTargetRefHandle(), target);
        const char* targetName = target ? target->GetDisplayFullName() : nullptr;
        const auto museum = BuildMuseumStates();
        const std::int32_t playerGold = numbers.playerGold >= 0 ? static_cast<std::int32_t>(numbers.playerGold) : static_cast<std::int32_t>(PlayerGoldCount());

        std::string script = "window.dovahhubSetContainer({\"target\":";
        script += EscapeJavaScriptString(targetName && targetName[0] ? targetName : "Merchant");
        script += ",\"mode\":\"barter\"";
        script += ",\"playerGold\":" + std::to_string(playerGold);
        script += ",\"vendorGold\":" + std::to_string(numbers.vendorGold >= 0 ? static_cast<std::int32_t>(numbers.vendorGold) : 0);
        script += ",\"items\":[";
        std::size_t counts[2] = { 0, 0 };
        int compared = 0;
        bool firstEntry = true;
        // The game rebuilds the menu's list a while after a trade, so a traded entry still shows its
        // old count. What each side really holds caps its entries: your inventory, and the vendor's
        // own plus its faction's merchant chest. Entries at 0 are left out.
        std::unordered_map<RE::TESBoundObject*, std::int32_t> playerHas, vendorHas;
        const auto countInto = [](std::unordered_map<RE::TESBoundObject*, std::int32_t>& a_into, RE::TESObjectREFR* a_ref) {
            if (!a_ref) {
                return;
            }
            for (const auto& [object, data] : a_ref->GetInventory()) {
                if (object && data.first > 0) {
                    a_into[object] += data.first;
                }
            }
        };
        countInto(playerHas, player);
        bool vendorKnown = false;
        if (auto* vendorActor = target ? target->As<RE::Actor>() : nullptr) {
            countInto(vendorHas, vendorActor);
            vendorKnown = true;
            if (auto* faction = vendorActor->GetActorRuntimeData().vendorFaction; faction && faction->vendorData.merchantContainer) {
                countInto(vendorHas, faction->vendorData.merchantContainer);
            }
        }
        if (list) {
            for (std::uint32_t index = 0; index < list->items.size(); ++index) {
                auto* item = list->items[index];
                auto* entry = item ? item->data.objDesc : nullptr;
                auto* object = entry ? entry->object : nullptr;
                if (!object || !IsCarriableItemType(object)) {
                    continue;
                }
                const bool vendor = IsVendorEntry(item);
                const char* name = item->data.GetName();
                if (!name || name[0] == '\0') {
                    continue;
                }
                const std::int32_t value = entry->GetValue();
                const std::int32_t price = BarterUnitPrice(value, vendor, numbers);
                // The first few against the list's own numbers (test build).
                if (compared < 6) {
                    RE::GFxValue flashValue;
                    std::string shown = "none";
                    if (item->obj.IsObject() && item->obj.GetMember("value", &flashValue) && flashValue.IsNumber()) {
                        shown = std::format("{:.2f}", flashValue.GetNumber());
                    }
                    logger::info("DovahHub: barter test: {} ({}): value {}, DovahHub price {}, list shows {}",
                                 name, vendor ? "vendor" : "player", value, price, shown);
                    ++compared;
                }
                std::int32_t count = static_cast<std::int32_t>(item->data.GetCount());
                // The vendor's side only for items traded this visit: a
                // mod may stock a merchant from somewhere not counted here.
                if (!vendor || (vendorKnown && g_barterTraded.contains(object))) {
                    const auto& has = vendor ? vendorHas : playerHas;
                    const auto it = has.find(object);
                    count = (std::min)(count, it == has.end() ? 0 : it->second);
                    if (count <= 0) {
                        continue;
                    }
                }
                counts[vendor ? 0 : 1]++;
                if (!firstEntry) {
                    script += ',';
                }
                firstEntry = false;
                script += "{\"index\":" + std::to_string(index);
                script += ",\"name\":" + EscapeJavaScriptString(name);
                script += ",\"count\":" + std::to_string(count);
                script += std::string(",\"side\":\"") + (vendor ? "container" : "player") + "\"";
                script += ",\"formId\":" + EscapeJavaScriptString(std::to_string(object->GetFormID()));
                script += ",\"category\":" + EscapeJavaScriptString(InventoryCategoryLabel(InventoryCategoryRank(object)));
                const char* subtype = ItemSubtype(object);
                script += ",\"subtype\":" + (subtype ? EscapeJavaScriptString(subtype) : std::string("null"));
                script += ",\"weight\":" + JsonNumber(entry->GetWeight());
                script += ",\"value\":" + std::to_string(price);
                script += std::string(",\"enchanted\":") + (entry->IsEnchanted() ? "true" : "false");
                script += std::string(",\"worn\":") + (entry->IsWorn() ? "true" : "false");
                script += std::string(",\"stolen\":") + (!vendor && player && !entry->IsOwnedBy(player, true) ? "true" : "false");
                if (const auto* book = object->As<RE::TESObjectBOOK>()) {
                    script += std::string(",\"read\":") + (book->IsRead() ? "true" : "false");
                }
                script += ",\"museum\":" + MuseumStateJson(museum, object->GetFormID());
                script += '}';
            }
        }
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: barter test: snapshot ({}) of {} entries: {} vendor, {} player; buy x{:.3f}, sell x{:.3f}; gold: you {} (menu {:.0f}, runtime {}), vendor {:.0f} (runtime {})",
                     a_why, list ? list->items.size() : 0, counts[0], counts[1], numbers.buyMult, numbers.sellMult,
                     PlayerGoldCount(), numbers.playerGold, a_menu->GetRuntimeData().playerGold, numbers.vendorGold,
                     a_menu->GetRuntimeData().merchantGold);
    }

    void RestoreBarterMenu()
    {
        if (!g_barterHidden.exchange(false)) {
            return;
        }
        SKSE::GetTaskInterface()->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
            if (!menu) {
                return;
            }
            if (menu->fxDelegate && menu->uiMovie) {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "CloseMenu", args, 1);
                logger::info("DovahHub: barter: closed the game's barter menu");
            } else if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::BarterMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                logger::info("DovahHub: barter: asked the barter menu to hide");
            }
        });
    }

    void BeginBarterTest()
    {
        if (!g_barterTest.load() || !ModuleOn(Module::Containers) || g_isOpen || g_closePending) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
        if (!menu) {
            logger::info("DovahHub: barter test: BarterMenu not found; nothing done");
            return;
        }
        if (menu->fxDelegate) {
            std::string names;
            for (const auto& callback : menu->fxDelegate->callbacks) {
                names += names.empty() ? "" : ", ";
                names += callback.first.c_str();
            }
            logger::info("DovahHub: barter test: BarterMenu opened; controls: {}", names);
        }
        g_barterHidden = true;
        g_barterTraded.clear();
        SKSE::GetTaskInterface()->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
            if (menu && menu->uiMovie) {
                menu->uiMovie->SetVisible(false);
                logger::info("DovahHub: barter test: game menu screen hidden");
            }
        });
        OpenView("barter");
        if (!g_isOpen) {
            logger::warn("DovahHub: barter test: DovahHub did not open over the barter menu");
            RestoreBarterMenu();
            return;
        }
        // The menu fills its list as it opens; read it once that has settled.
        g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
        RunWhenContainerSettled([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
            SendBarterSnapshot(menu.get(), "opened");
        });
    }

    // Page: {formId, side ("container" = the vendor's, "player"), count, index}.
    void OnWebBarterAction(const char* a_payload)
    {
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        const int count = static_cast<int>(std::clamp(ExtractJsonNumberField(a_payload, "count").value_or(1.0), 1.0, 100000.0));
        const bool wantVendor = ExtractJsonStringField(a_payload, "side") == "container";
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        std::uint32_t formId = 0;
        std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        RunWhenContainerSettled([index, count, wantVendor, formId]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
            if (!menu || !menu->fxDelegate || !menu->uiMovie) {
                logger::warn("DovahHub: barter test: trade ignored, the barter menu is gone");
                return;
            }
            const auto resendLater = []() {
                RunWhenContainerSettled([]() {
                    auto* ui = RE::UI::GetSingleton();
                    const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
                    SendBarterSnapshot(menu.get(), "after trade");
                });
            };
            auto* list = menu->GetRuntimeData().itemList;
            if (!list || formId == 0) {
                return;
            }
            const auto matches = [&](int i) {
                if (i < 0 || static_cast<std::size_t>(i) >= list->items.size() || !list->items[i]) return false;
                auto* item = list->items[i];
                auto* obj = item->data.objDesc ? item->data.objDesc->object : nullptr;
                return obj && IsCarriableItemType(obj) && obj->GetFormID() == formId && IsVendorEntry(item) == wantVendor;
            };
            int found = matches(index) ? index : -1;
            for (int i = 0; found < 0 && i < static_cast<int>(list->items.size()); ++i) {
                if (matches(i)) found = i;
            }
            if (found < 0) {
                logger::warn("DovahHub: barter test: {:08X} ({}) not found in the list", formId, wantVendor ? "vendor" : "player");
                SendContainerResult(false, "That item isn't there any more.");
                resendLater();
                return;
            }
            auto* item = list->items[found];
            auto* object = item->data.objDesc->object;
            const char* rawName = item->data.GetName();
            const std::string name = rawName && rawName[0] ? rawName : "the item";
            const auto numbers = ReadBarterNumbers(menu.get());
            const std::int32_t value = item->data.objDesc->GetValue();
            const std::int32_t unit = BarterUnitPrice(value, wantVendor, numbers);
            const int amount = (std::min)(count, static_cast<int>((std::max)(item->data.GetCount(), 1u)));
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto goldBefore = PlayerGoldCount();
            if (wantVendor && static_cast<std::int64_t>(unit) * amount > goldBefore) {
                logger::info("DovahHub: barter test: {} x{} costs {} and you have {} gold; not bought", name, amount, unit * amount, goldBefore);
                SendContainerResult(false, Ui("You can't afford {0}.", name));
                return;
            }

            // Do what a click does. The game reads the side from the menu's own tab (isViewingVendorItems)
            // and the price from the item card it fills on highlight; calling ItemSelect directly bought
            // for 0 gold and sold nothing. So: switch to the item's side (onTabPress), highlight it, check
            // the card, then call the menu's own doTransaction(amount).
            auto& root = menu->GetRuntimeData().root;
            RE::GFxValue lists;
            RE::GFxValue tabConstant;
            const bool haveTab = root.GetMember("inventoryLists", &lists) && lists.IsObject() &&
                                 menu->uiMovie->GetVariable(&tabConstant,
                                     wantVendor ? "skyui.components.TabBar.LEFT_TAB" : "skyui.components.TabBar.RIGHT_TAB") &&
                                 tabConstant.IsNumber();
            if (haveTab && menu->IsViewingVendorItems() != wantVendor) {
                RE::GFxValue event;
                menu->uiMovie->CreateObject(&event);
                event.SetMember("index", tabConstant);
                RE::GFxValue tabArgs[1] = { event };
                lists.Invoke("onTabPress", nullptr, tabArgs, 1);
            }
            const bool sideShown = menu->IsViewingVendorItems() == wantVendor;
            logger::info("DovahHub: barter test: the menu shows {} items{}", menu->IsViewingVendorItems() ? "the vendor's" : "your",
                         haveTab ? "" : " (its tab controls weren't found)");
            if (!sideShown) {
                SendContainerResult(false, wantVendor ? "Couldn't switch the game's menu to the merchant's items." : "Couldn't switch the game's menu to your items.");
                return;
            }

            RE::GFxValue selected;
            selected.SetNumber(static_cast<double>(found));
            list->root.SetMember("selectedIndex", selected);
            const char* how = "highlighted";
            if (list->GetSelectedItem() != item) {
                // Filtered out of the shown category: set it underneath.
                list->root.SetMember("_selectedIndex", selected);
                how = "set _selectedIndex for";
            }
            const bool sameEntry = list->GetSelectedItem() == item;
            logger::info("DovahHub: barter test: {} entry {} ({}, filter {:X}); the game reads back {}", how, found, name,
                         item->data.GetFilterFlag(), sameEntry ? "the same entry" : "A DIFFERENT entry");
            if (!sameEntry) {
                SendContainerResult(false, Ui("Couldn't select {0} in the game's menu.", name));
                return;
            }

            // The card's price is what doTransaction hands the game.
            const auto cardPrice = [&]() -> std::optional<double> {
                RE::GFxValue card, info, price;
                if (root.GetMember("itemCard", &card) && card.IsObject() && card.GetMember("itemInfo", &info) &&
                    info.IsObject() && info.GetMember("value", &price) && price.IsNumber()) {
                    return price.GetNumber();
                }
                return std::nullopt;
            };
            // The menu's card keeps the unrounded buy price (value x buy
            // multiplier); compare rounded.
            const auto cardMatches = [&](const std::optional<double>& a_card) {
                return a_card && std::llround(*a_card) == unit;
            };
            auto card = cardPrice();
            if (!cardMatches(card)) {
                // The highlight event may not have fired (same index as
                // before): ask the menu to refresh the card for this entry.
                RE::GFxValue event;
                menu->uiMovie->CreateObject(&event);
                event.SetMember("index", selected);
                RE::GFxValue highlightArgs[1] = { event };
                root.Invoke("onItemHighlightChange", nullptr, highlightArgs, 1);
                card = cardPrice();
            }
            logger::info("DovahHub: barter test: item card price {} (DovahHub price {}){}",
                         card ? std::format("{:.2f}", *card) : std::string("missing"), unit,
                         cardMatches(card) ? "" : " -- DIFFERENT; the game's card is used");
            if (!card) {
                SendContainerResult(false, Ui("The game's menu has no price for {0}; nothing traded.", name));
                return;
            }

            const auto itemsBefore = ObjectCountIn(player, object);
            item = nullptr;  // may be freed by the trade
            RE::GFxValue transactionArgs[1];
            transactionArgs[0].SetNumber(static_cast<double>(amount));
            const bool called = root.Invoke("doTransaction", nullptr, transactionArgs, 1);
            g_barterTraded.insert(object);
            g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
            const auto goldAfter = PlayerGoldCount();
            const auto itemsAfter = ObjectCountIn(player, object);
            logger::info("DovahHub: barter test: doTransaction({}){} for {} (value {}, buy x{:.3f}, sell x{:.3f}): your {} {} -> {}, gold {} -> {} (expected {}{})",
                         amount, called ? "" : " FAILED TO CALL", name, value, numbers.buyMult, numbers.sellMult, name, itemsBefore, itemsAfter,
                         goldBefore, goldAfter, wantVendor ? "-" : "+", static_cast<std::int64_t>(unit) * amount);
            const bool moved = wantVendor ? itemsAfter > itemsBefore : itemsAfter < itemsBefore;
            const auto movedCount = wantVendor ? itemsAfter - itemsBefore : itemsBefore - itemsAfter;
            const auto goldMoved = wantVendor ? static_cast<std::int64_t>(goldBefore) - goldAfter : static_cast<std::int64_t>(goldAfter) - goldBefore;
            SendContainerResult(moved, moved
                ? std::format("{} {} {} for {} gold", wantVendor ? "Bought" : "Sold", movedCount, name, goldMoved)
                : Ui("The game didn't trade {0}.", name));
            resendLater();
        });
    }

    void OnWebSetBarterTest(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.barterTest = on;
            g_barterTest.store(on);
            const bool saved = SaveSettings();
            logger::info("DovahHub: barter test set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "barterTestSaved" : "saveFailed");
        });
    }

    // --- Improving at a grindstone or armour workbench through the game's own SmithingMenu
    // (experimental, [Crafting] ImproveTest=). The menu stays open with its screen hidden; we show
    // the station screen with the menu's entries in the game's order. Improving presses the menu's
    // own controls (ChooseItem [index], which fills its item card and decides bCanCraft, then
    // CraftButtonPress), so skill, perks, materials and quality names are the game's. Every field
    // the game shows for an entry is logged. ---
    void SendCraftResult(bool ok, const std::string& message);  // below

    // --- The game's questions. A station button can make the game ask first ("Enchant this
    // item?"), but its message box would be hidden behind us. Instead the question (body text and
    // button labels from MessageBoxMenu::GetCurrentMessageBoxData) is shown on the page and
    // answered the way the box would. a_followUp (UI thread) refreshes the station afterwards. ---
    std::function<void()> g_questionFollowUp;

    bool OfferGameQuestion(std::function<void()> a_followUp)
    {
        auto* data = RE::MessageBoxMenu::GetCurrentMessageBoxData();
        if (!data || !g_viewApi || !g_viewApi->IsValid(g_view)) {
            return false;
        }
        const char* body = data->bodyText.c_str();
        std::string script = "window.dovahhubGameQuestion && window.dovahhubGameQuestion({\"text\":";
        script += EscapeJavaScriptString(body ? body : "");
        script += ",\"buttons\":[";
        std::string labels;
        for (std::uint32_t i = 0; i < data->buttonText.size(); ++i) {
            const char* label = data->buttonText[i].c_str();
            if (i) {
                script.push_back(',');
                labels += " | ";
            }
            script += EscapeJavaScriptString(label && *label ? label : (i == 0 ? "Yes" : "No"));
            labels += label ? label : "?";
        }
        script += "]});";
        g_questionFollowUp = std::move(a_followUp);
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: the game asks \"{}\" [{}]; shown on the page", body ? body : "", labels);
        return true;
    }

    // Page: {index} of the button chosen.
    void OnWebAnswerGameQuestion(const char* a_payload)
    {
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        SKSE::GetTaskInterface()->AddUITask([index]() {
            auto followUp = std::move(g_questionFollowUp);
            g_questionFollowUp = nullptr;
            auto* data = RE::MessageBoxMenu::GetCurrentMessageBoxData();
            if (!data || index < 0 || static_cast<std::uint32_t>(index) >= data->buttonText.size()) {
                logger::warn("DovahHub: game question answer {} ignored (no question, or no such button)", index);
            } else {
                // Copied: answering destroys the question.
                const char* text = data->buttonText[index].c_str();
                const std::string label = text ? text : "?";
                // Pressed the way the box itself does: its SWF's ClickCallback calls GameDelegate
                // "buttonPress" [index] and the game's handler does the rest. CommonLib's SelectOption skipped
                // part of that (disenchanting never happened), so it's only a fallback.
                auto* ui = RE::UI::GetSingleton();
                const auto box = ui ? ui->GetMenu(RE::MessageBoxMenu::MENU_NAME) : RE::GPtr<RE::IMenu>{};
                if (box && box->fxDelegate && box->uiMovie) {
                    // [response slot, index], as every GameDelegate call reaches the game (PressMenuControl).
                    RE::GFxValue args[2];
                    args[0].SetNumber(0.0);
                    args[1].SetNumber(static_cast<double>(index));
                    box->fxDelegate->Callback(box->uiMovie.get(), "buttonPress", args, 2);
                    logger::info("DovahHub: answered the game's question with button {} ({}) through its buttonPress", index, label);
                } else {
                    logger::info("DovahHub: answering the game's question with button {} ({}) (no message box menu; SelectOption)", index, label);
                    RE::MessageBoxMenu::SelectOption(index);
                }
            }
            if (followUp) {
                // On a later UI task, so the game's callback has run.
                SKSE::GetTaskInterface()->AddUITask(std::move(followUp));
            }
        });
    }


    using SmithingSubMenu = RE::CraftingSubMenus::SmithingMenu;

    SmithingSubMenu* ImproveSubMenu(RE::CraftingMenu* a_menu)
    {
        auto* sub = a_menu ? a_menu->GetCraftingSubMenu() : nullptr;
        return sub ? skyrim_cast<SmithingSubMenu*>(sub) : nullptr;
    }

    std::string GfxMemberText(const RE::GFxValue& a_object, const char* a_member)
    {
        RE::GFxValue value;
        if (!a_object.IsObject() || !a_object.GetMember(a_member, &value)) {
            return {};
        }
        if (value.IsString()) {
            return value.GetString() ? value.GetString() : "";
        }
        if (value.IsNumber()) {
            return FormatRecordValue(static_cast<float>(value.GetNumber()));
        }
        if (value.IsBool()) {
            return value.GetBool() ? "true" : "false";
        }
        return {};
    }

    // One log line of an object's plain members (strings, numbers, bools).
    std::string GfxMembersText(const RE::GFxValue& a_object)
    {
        std::string text;
        if (!a_object.IsObject()) {
            return a_object.IsString() && a_object.GetString() ? a_object.GetString() : "(not an object)";
        }
        a_object.VisitMembers([&](const char* a_name, const RE::GFxValue& a_value) {
            std::string value;
            if (a_value.IsString()) {
                value = a_value.GetString() ? a_value.GetString() : "";
            } else if (a_value.IsNumber()) {
                value = FormatRecordValue(static_cast<float>(a_value.GetNumber()));
            } else if (a_value.IsBool()) {
                value = a_value.GetBool() ? "true" : "false";
            } else {
                return;
            }
            if (!text.empty()) {
                text += ", ";
            }
            text += std::string(a_name ? a_name : "?") + "=" + value;
        });
        return text;
    }

    bool ImproveCanCraft(SmithingSubMenu* a_smithing)
    {
        RE::GFxValue value;
        if (a_smithing->craftingMenu.IsObject() && a_smithing->craftingMenu.GetMember("bCanCraft", &value) && value.IsBool()) {
            return value.GetBool();
        }
        if (a_smithing->craftingMenu.IsObject() && a_smithing->craftingMenu.Invoke("__get__bCanCraft", &value) && value.IsBool()) {
            return value.GetBool();
        }
        return false;
    }

    // The item an improve entry is for. SmithingItemEntry::item is typed TESForm* in CommonLib but
    // doesn't point at a form (reading it crashed), so it's never read. The entry's tempering
    // recipe names the item instead (BGSConstructibleObject::createdItem, CNAM).
    RE::TESBoundObject* ImproveItemObject(const SmithingSubMenu::SmithingItemEntry& a_entry)
    {
        auto* cobj = a_entry.constructibleObject;
        auto* created = cobj ? cobj->createdItem : nullptr;
        return created ? created->As<RE::TESBoundObject>() : nullptr;
    }

    std::string ImproveEntryName(SmithingSubMenu* a_smithing, std::uint32_t a_index)
    {
        RE::GFxValue entry;
        if (a_smithing->entryList.IsArray() && a_index < a_smithing->entryList.GetArraySize() &&
            a_smithing->entryList.GetElement(a_index, &entry)) {
            if (auto text = GfxMemberText(entry, "text"); !text.empty()) {
                return text;
            }
        }
        if (auto* item = a_index < a_smithing->recipes.size() ? ImproveItemObject(a_smithing->recipes[a_index]) : nullptr) {
            const char* name = item->GetName();
            return name && name[0] ? name : "the item";
        }
        return "the item";
    }

    bool g_improveLogged = false;  // the first entry's fields, once per visit

    void SendImproveSnapshotUnguarded(const char* a_why);

    // A C++ exception escaping a game task ends the game, so here it only leaves the list empty
    // and is logged.
    void SendImproveSnapshot(const char* a_why)
    {
        try {
            SendImproveSnapshotUnguarded(a_why);
        } catch (const std::exception& e) {
            logger::error("DovahHub: improve test: snapshot ({}) failed: {}", a_why, e.what());
        } catch (...) {
            logger::error("DovahHub: improve test: snapshot ({}) failed", a_why);
        }
    }

    void SendImproveSnapshotUnguarded(const char* a_why)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* smithing = ImproveSubMenu(menu.get());
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!smithing || !player) {
            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetCrafting({\"station\":null,\"recipes\":[]});");
            return;
        }
        const char* stationName = smithing->furnitureRef ? smithing->furnitureRef->GetDisplayFullName() : nullptr;
        if ((!stationName || !*stationName) && smithing->furniture) {
            stationName = smithing->furniture->GetName();
        }
        const auto museum = BuildMuseumStates();
        std::string script = "window.dovahhubSetCrafting({\"station\":{\"name\":";
        script += EscapeJavaScriptString(stationName && *stationName ? stationName : "Workbench");
        script += ",\"skill\":\"Smithing\",\"type\":\"improve\"},\"recipes\":[";
        const auto count = smithing->recipes.size();
        std::size_t sent = 0;
        bool statMissingLogged = false;
        std::size_t gameDisabled = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto& recipe = smithing->recipes[i];
            auto* item = ImproveItemObject(recipe);
            if (!item) {
                continue;
            }
            const std::string name = ImproveEntryName(smithing, i);
            std::string materials;
            bool canMake = true;
            if (auto* cobj = recipe.constructibleObject) {
                for (std::uint32_t m = 0; m < cobj->requiredItems.numContainerObjects; ++m) {
                    const auto* entry = cobj->requiredItems.containerObjects[m];
                    if (!entry || !entry->obj) {
                        continue;
                    }
                    const std::int32_t needed = std::abs(entry->count);
                    const std::int32_t have = CraftMaterialCount(player, entry->obj);
                    if (have < needed) {
                        canMake = false;
                    }
                    const char* materialName = entry->obj->GetName();
                    if (!materials.empty()) {
                        materials.push_back(',');
                    }
                    materials += "{\"name\":" + EscapeJavaScriptString(materialName && materialName[0] ? materialName : "Unknown item");
                    materials += ",\"needed\":" + std::to_string(needed);
                    materials += ",\"have\":" + std::to_string(have) + '}';
                }
                // The improve recipe's own conditions (perks such as Daedric
                // Smithing for daedric gear).
                if (canMake && cobj->conditions.head && !cobj->conditions.IsTrue(player, player)) {
                    canMake = false;
                }
            }
            if (!g_improveLogged && i == 0) {
                g_improveLogged = true;
                RE::GFxValue entry;
                const bool haveEntry = smithing->entryList.IsArray() && smithing->entryList.GetElement(0, &entry);
                logger::info("DovahHub: improve test: entry 0 '{}' item {:08X}, list entry {{{}}}; unk08 {:X} unk18 {} unk1C {} unk20 {} unk24 {} bytes {} {} {}",
                             name, item->GetFormID(), haveEntry ? GfxMembersText(entry) : std::string("missing"),
                             recipe.unk08, recipe.unk18, recipe.unk1C, recipe.unk20, recipe.unk24,
                             static_cast<int>(recipe.unk28), static_cast<int>(recipe.unk29), static_cast<int>(recipe.unk2A));
            }
            if (sent++) {
                script.push_back(',');
            }
            script += "{\"id\":" + EscapeJavaScriptString("imp" + std::to_string(i));
            script += ",\"name\":" + EscapeJavaScriptString(name);
            script += ",\"itemFormId\":" + EscapeJavaScriptString(std::to_string(item->GetFormID()));
            script += ",\"count\":1";
            script += ",\"kind\":" + EscapeJavaScriptString(CraftKind(item));
            script += ",\"museum\":" + MuseumStateJson(museum, item->GetFormID());
            script += ",\"subtype\":" + EscapeJavaScriptString(ItemSubtype(item));
            script += ",\"value\":" + std::to_string(RE::TESValueForm::GetFormValue(item));
            if (const float weight = item->GetWeight(); weight >= 0.0f) {
                script += ",\"weight\":" + FormatRecordValue(weight);
            }
            if (const auto* armor = item->As<RE::TESObjectARMO>()) {
                script += ",\"armorClass\":";
                script += armor->IsHeavyArmor() ? "\"heavy\"" : armor->IsLightArmor() ? "\"light\"" : "\"clothing\"";
            }
            // Damage / armour as the game's list entry shows it (with tempering, perks and skill).
            {
                RE::GFxValue listEntry;
                if (smithing->entryList.IsArray() && i < smithing->entryList.GetArraySize() &&
                    smithing->entryList.GetElement(i, &listEntry) && listEntry.IsObject()) {
                    const char* statMember = item->IsWeapon() ? "damage" : item->IsArmor() ? "armor" : nullptr;
                    RE::GFxValue stat;
                    if (statMember && listEntry.GetMember(statMember, &stat) && stat.IsNumber() && std::isfinite(stat.GetNumber())) {
                        script += std::string(",\"") + statMember + "\":" + FormatRecordValue(static_cast<float>(stat.GetNumber()));
                    } else if (statMember && !statMissingLogged) {
                        statMissingLogged = true;
                        logger::info("DovahHub: improve test: '{}' has no {} member; list entry {{{}}}", name, statMember, GfxMembersText(listEntry));
                    }
                }
            }
            // The game's own verdict too: the entry's enabled member is what the menu greys out by, so
            // items already at their best or out of reach sink and grey like the game's.
            {
                RE::GFxValue listEntry;
                RE::GFxValue enabled;
                if (smithing->entryList.IsArray() && i < smithing->entryList.GetArraySize() &&
                    smithing->entryList.GetElement(i, &listEntry) && listEntry.IsObject() &&
                    listEntry.GetMember("enabled", &enabled) && enabled.IsBool() && !enabled.GetBool()) {
                    canMake = false;
                    ++gameDisabled;
                }
            }
            script += ",\"canMake\":";
            script += canMake ? "true" : "false";
            script += ",\"materials\":[" + materials + "]}";
        }
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: improve test: snapshot ({}) of {} entries, {} sent, {} greyed by the game", a_why, count, sent, gameDisabled);
    }

    void RestoreImproveMenu()
    {
        if (!g_improveHidden.exchange(false)) {
            return;
        }
        SKSE::GetTaskInterface()->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            if (!menu) {
                return;
            }
            if (menu->fxDelegate && menu->uiMovie && HasMenuControl(menu.get(), "CloseMenu")) {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "CloseMenu", args, 1);
                logger::info("DovahHub: improve test: closed the game's smithing menu");
            } else {
                RE::CraftingMenu::QuitMenu();
                logger::info("DovahHub: improve test: asked the game's smithing menu to quit");
            }
        });
    }

    // From the crafting menu sink: true when the improve test took this visit.
    bool BeginImproveTest()
    {
        if (!g_improveTest.load() || !ModuleOn(Module::Crafting) || g_isOpen || g_closePending) {
            return false;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* smithing = ImproveSubMenu(menu.get());
        if (!smithing || !smithing->furniture) {
            return false;
        }
        using BenchType = RE::TESFurniture::WorkBenchData::BenchType;
        const auto benchType = smithing->furniture->workBenchData.benchType.get();
        if (benchType != BenchType::kSmithingWeapon && benchType != BenchType::kSmithingArmor) {
            return false;
        }
        if (!HasMenuControl(menu.get(), "ChooseItem") || !HasMenuControl(menu.get(), "CraftButtonPress")) {
            logger::warn("DovahHub: improve test: the smithing menu lacks ChooseItem or CraftButtonPress; left to the game");
            return false;
        }
        logger::info("DovahHub: improve test: {} opened ({} entries, bench type {})",
                     smithing->furniture->GetName() ? smithing->furniture->GetName() : "station", smithing->recipes.size(),
                     static_cast<std::uint32_t>(benchType));
        g_improveHidden = true;
        g_improveVisit = true;
        g_improveLogged = false;
        if (menu->uiMovie) {
            menu->uiMovie->SetVisible(false);
        }
        OpenView("crafting", [](Host::View::ViewHandle) { SendImproveSnapshot("opened"); });
        if (!g_isOpen) {
            logger::warn("DovahHub: improve test: DovahHub did not open over the smithing menu");
            RestoreImproveMenu();
            if (menu->uiMovie) {
                menu->uiMovie->SetVisible(true);
            }
        }
        return true;
    }

    // Page: {index}. Highlights the entry as the game's list does, checks
    // the game will allow it, then presses the craft button.
    void OnWebImproveItem(const char* a_payload)
    {
        const int pageIndex = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        const std::string wanted = ExtractJsonStringField(a_payload, "name");
        RunWhenContainerSettled([pageIndex, wanted]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* smithing = ImproveSubMenu(menu.get());
            if (!smithing || !menu->fxDelegate || !menu->uiMovie) {
                SendCraftResult(false, "The game's smithing menu isn't there any more.");
                return;
            }
            // The game rebuilds its list a moment after an improve (the improved piece splits off its
            // stack), so the page's index can be one off. Find the entry by name (which carries the
            // quality, "(Flawless)"): the page's index first, else the nearest entry with that name.
            const auto count = static_cast<int>(smithing->recipes.size());
            int index = -1;
            if (wanted.empty()) {
                index = pageIndex;
            } else {
                for (int distance = 0; index < 0 && distance < count; ++distance) {
                    for (const int candidate : { pageIndex - distance, pageIndex + distance }) {
                        if (candidate >= 0 && candidate < count &&
                            ImproveEntryName(smithing, static_cast<std::uint32_t>(candidate)) == wanted) {
                            index = candidate;
                            break;
                        }
                    }
                }
            }
            if (index < 0 || index >= count) {
                logger::warn("DovahHub: improve test: '{}' (page index {}) is not in the game's list now", wanted, pageIndex);
                SendCraftResult(false, Ui("{0} isn't in the game's list now.", wanted.empty() ? std::string("That item") : wanted));
                SendImproveSnapshot("item moved");
                return;
            }
            if (index != pageIndex) {
                logger::info("DovahHub: improve test: '{}' moved from {} to {} in the game's list", wanted, pageIndex, index);
            }
            // The game's own greying (the entry's enabled member) is final:
            // its craft flag can still read true for an item at its best.
            {
                RE::GFxValue listEntry;
                RE::GFxValue enabled;
                if (smithing->entryList.IsArray() && static_cast<std::uint32_t>(index) < smithing->entryList.GetArraySize() &&
                    smithing->entryList.GetElement(static_cast<std::uint32_t>(index), &listEntry) && listEntry.IsObject() &&
                    listEntry.GetMember("enabled", &enabled) && enabled.IsBool() && !enabled.GetBool()) {
                    const std::string greyed = ImproveEntryName(smithing, static_cast<std::uint32_t>(index));
                    logger::info("DovahHub: improve test: '{}' is greyed in the game's list; not pressed", greyed);
                    SendCraftResult(false, Ui("The game won't improve {0} any further.", greyed));
                    SendImproveSnapshot("greyed");
                    return;
                }
            }
            const std::string before = ImproveEntryName(smithing, static_cast<std::uint32_t>(index));
            PressMenuControl(menu.get(), "ChooseItem", static_cast<double>(index));
            const bool canCraft = ImproveCanCraft(smithing);
            const std::string requirements = smithing->additionalDescription.IsString() && smithing->additionalDescription.GetString()
                ? smithing->additionalDescription.GetString() : GfxMembersText(smithing->additionalDescription);
            logger::info("DovahHub: improve test: ChooseItem {} '{}': current index {}, can craft {}; item card {{{}}}; requirements \"{}\"; button {{{}}}",
                         index, before, smithing->currentIndex, canCraft, GfxMembersText(smithing->itemInfo), requirements,
                         GfxMembersText(smithing->buttonText));
            if (!canCraft) {
                SendCraftResult(false, Ui("The game won't improve {0} now.", before));
                return;
            }
            RE::GFxValue args[1];
            args[0].SetNumber(0.0);
            menu->fxDelegate->Callback(menu->uiMovie.get(), "CraftButtonPress", args, 1);
            g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
            const bool askedToConfirm = ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME);
            logger::info("DovahHub: improve test: CraftButtonPress on '{}'{}", before,
                         askedToConfirm ? " -- the game opened a message box (confirmation?)" : "");
            const auto finish = [index, before]() {
                auto* ui = RE::UI::GetSingleton();
                const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
                auto* smithing = ImproveSubMenu(menu.get());
                const std::string after = smithing && static_cast<std::size_t>(index) < smithing->recipes.size()
                    ? ImproveEntryName(smithing, static_cast<std::uint32_t>(index)) : std::string();
                logger::info("DovahHub: improve test: after: '{}' -> '{}'", before, after);
                SendImproveSnapshot("after improve");
                // Again once the game has rebuilt its list.
                std::thread([]() {
                    std::this_thread::sleep_for(std::chrono::milliseconds(700));
                    SKSE::GetTaskInterface()->AddUITask([]() { SendImproveSnapshot("after rebuild"); });
                }).detach();
                SendCraftResult(true, after.empty() || after == before
                    ? Ui("Improved {0}.", before) : Ui("{0} is now {1}.", before, after));
            };
            RunWhenContainerSettled([finish]() {
                if (!OfferGameQuestion(finish)) {
                    finish();
                }
            });
        });
    }

    void OnWebSetImproveTest(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.improveTest = on;
            g_improveTest.store(on);
            const bool saved = SaveSettings();
            logger::info("DovahHub: improve test set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "improveTestSaved" : "saveFailed");
        });
    }

    // --- Brewing at an alchemy lab through the game's own AlchemyMenu (experimental,
    // [Crafting] AlchemyScreenTest=). The menu stays open with its screen hidden, as for improving;
    // g_improveHidden / g_improveVisit cover any station screen. Picking presses ChooseItem [index]
    // (the index is the game's ingredientEntries order) and the card shows the game's own result
    // (resultPotion, or unknownPotion when effects aren't known). Brew presses CraftButtonPress, so
    // skill, perks, experience and alchemy mods are the game's. ---
    AlchemySubMenu* AlchemyScreenSubMenu(RE::CraftingMenu* a_menu)
    {
        auto* sub = a_menu ? a_menu->GetCraftingSubMenu() : nullptr;
        return sub ? skyrim_cast<AlchemySubMenu*>(sub) : nullptr;
    }

    std::string AlchemyPotionJson(RE::AlchemyItem* a_potion, bool a_known)
    {
        if (!a_potion) {
            return "null";
        }
        const char* name = a_potion->GetName();
        std::string json = "{\"name\":" + EscapeJavaScriptString(name && *name ? name : "Potion");
        json += a_known ? ",\"known\":true" : ",\"known\":false";
        json += a_potion->IsPoison() ? ",\"poison\":true" : "";
        json += ",\"effects\":[";
        bool first = true;
        for (const auto* effect : a_potion->effects) {
            if (!effect || !effect->baseEffect) {
                continue;
            }
            const char* effectName = effect->baseEffect->GetName();
            if (!first) {
                json.push_back(',');
            }
            first = false;
            json += "{\"name\":" + EscapeJavaScriptString(effectName && *effectName ? effectName : "Unknown effect");
            json += ",\"magnitude\":" + FormatRecordValue(effect->GetMagnitude());
            json += ",\"duration\":" + std::to_string(effect->GetDuration()) + '}';
        }
        return json + "]}";
    }

    void SendAlchemyScreenSnapshot(const char* a_why)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* alchemy = AlchemyScreenSubMenu(menu.get());
        if (!alchemy) {
            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetCrafting({\"station\":null,\"recipes\":[]});");
            return;
        }
        const char* stationName = alchemy->furniture ? alchemy->furniture->GetName() : nullptr;
        std::string script = "window.dovahhubSetCrafting({\"station\":{\"name\":";
        script += EscapeJavaScriptString(stationName && *stationName ? stationName : "Alchemy Lab");
        script += ",\"skill\":\"Alchemy\",\"type\":\"alchemy\",\"preview\":";
        script += alchemy->resultPotion ? AlchemyPotionJson(alchemy->resultPotion, true)
                                        : AlchemyPotionJson(alchemy->unknownPotion, false);
        script += ",\"picked\":" + std::to_string(alchemy->selectedIndexes.size());
        script += "},\"recipes\":[";
        std::size_t sent = 0;
        const auto count = alchemy->ingredientEntries.size();
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto& entry = alchemy->ingredientEntries[i];
            auto* data = entry.ingredient;
            auto* ingredient = data && data->object ? data->object->As<RE::IngredientItem>() : nullptr;
            if (!ingredient) {
                continue;
            }
            const char* name = data->GetDisplayName();
            std::string effects;
            std::uint32_t index = 0;
            for (const auto* effect : ingredient->effects) {
                const auto bit = index++;
                if (!effect || !effect->baseEffect || (ingredient->gamedata.knownEffectFlags & (1u << bit)) == 0) {
                    continue;
                }
                const char* effectName = effect->baseEffect->GetName();
                if (!effects.empty()) {
                    effects.push_back(',');
                }
                effects += EscapeJavaScriptString(effectName && *effectName ? effectName : "Unknown effect");
            }
            if (sent++) {
                script.push_back(',');
            }
            script += "{\"id\":" + EscapeJavaScriptString("alc" + std::to_string(i));
            script += ",\"name\":" + EscapeJavaScriptString(name && *name ? name : "Ingredient");
            script += ",\"itemFormId\":" + EscapeJavaScriptString(std::to_string(ingredient->GetFormID()));
            script += ",\"count\":1,\"kind\":\"ingredient\",\"subtype\":\"\"";
            script += ",\"carried\":" + std::to_string((std::max)(data->countDelta, 0));
            script += ",\"value\":" + std::to_string(RE::TESValueForm::GetFormValue(ingredient));
            if (const float weight = ingredient->GetWeight(); weight >= 0.0f) {
                script += ",\"weight\":" + FormatRecordValue(weight);
            }
            script += entry.isSelected ? ",\"picked\":true" : "";
            script += ",\"canMake\":";
            script += entry.isNotGreyed || entry.isSelected ? "true" : "false";
            script += ",\"effects\":[" + effects + "],\"materials\":[]}";
        }
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: alchemy screen: snapshot ({}) of {} ingredients, {} picked, preview {}", a_why, sent,
                     alchemy->selectedIndexes.size(), AlchemyPreviewText(alchemy));
    }

    bool BeginAlchemyScreen()
    {
        if (!g_alchemyScreen.load() || !ModuleOn(Module::Crafting) || g_isOpen || g_closePending) {
            return false;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* alchemy = AlchemyScreenSubMenu(menu.get());
        if (!alchemy) {
            return false;
        }
        if (!HasMenuControl(menu.get(), "ChooseItem") || !HasMenuControl(menu.get(), "CraftButtonPress")) {
            logger::warn("DovahHub: alchemy screen: the alchemy menu lacks ChooseItem or CraftButtonPress; left to the game");
            return false;
        }
        if (!alchemy->selectedIndexes.empty()) {
            logger::info("DovahHub: alchemy screen: the game's menu already has a selection; left to the game");
            return false;
        }
        logger::info("DovahHub: alchemy screen: alchemy lab opened ({} ingredients)", alchemy->ingredientEntries.size());
        g_improveHidden = true;
        g_improveVisit = true;
        if (menu->uiMovie) {
            menu->uiMovie->SetVisible(false);
        }
        OpenView("crafting", [](Host::View::ViewHandle) { SendAlchemyScreenSnapshot("opened"); });
        if (!g_isOpen) {
            logger::warn("DovahHub: alchemy screen: DovahHub did not open over the alchemy menu");
            RestoreImproveMenu();
            if (menu->uiMovie) {
                menu->uiMovie->SetVisible(true);
            }
        }
        return true;
    }

    // Page: {index}. Picks or unpicks an ingredient, as a click in the
    // game's list does; the game greys out what can no longer combine.
    void OnWebAlchemyPick(const char* a_payload)
    {
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        SKSE::GetTaskInterface()->AddUITask([index]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* alchemy = AlchemyScreenSubMenu(menu.get());
            if (!alchemy || !menu->fxDelegate || !menu->uiMovie || index < 0 ||
                static_cast<std::size_t>(index) >= alchemy->ingredientEntries.size()) {
                return;
            }
            PressMenuControl(menu.get(), "ChooseItem", static_cast<double>(index));
            logger::info("DovahHub: alchemy screen: ChooseItem {} ({}): picked {}", index,
                         AlchemyIngredientName(alchemy, static_cast<std::uint32_t>(index)), AlchemySelectionText(alchemy));
            SendAlchemyScreenSnapshot("pick");
        });
    }

    // Page: {}. Brews what is picked with the game's own craft button.
    void OnWebAlchemyBrew(const char*)
    {
        SKSE::GetTaskInterface()->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* alchemy = AlchemyScreenSubMenu(menu.get());
            if (!alchemy || !menu->fxDelegate || !menu->uiMovie) {
                SendCraftResult(false, "The game's alchemy menu isn't there any more.");
                return;
            }
            if (alchemy->selectedIndexes.size() < 2 || (!alchemy->resultPotion && !alchemy->unknownPotion)) {
                SendCraftResult(false, "Pick two or three ingredients that share an effect.");
                return;
            }
            const std::string preview = AlchemyPreviewText(alchemy);
            const std::string brewed = AlchemyPotionName(alchemy);
            std::vector<std::pair<RE::TESBoundObject*, std::int32_t>> before;
            auto* player = RE::PlayerCharacter::GetSingleton();
            for (const auto index : alchemy->selectedIndexes) {
                if (index < alchemy->ingredientEntries.size()) {
                    auto* data = alchemy->ingredientEntries[index].ingredient;
                    if (data && data->object) {
                        before.emplace_back(data->object, static_cast<std::int32_t>(ObjectCountIn(player, data->object)));
                    }
                }
            }
            RE::GFxValue args[1];
            args[0].SetNumber(0.0);
            menu->fxDelegate->Callback(menu->uiMovie.get(), "CraftButtonPress", args, 1);
            const bool askedToConfirm = ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME);
            std::string used;
            for (const auto& [object, count] : before) {
                const char* name = object->GetName();
                used += std::format("{}{} {} -> {}", used.empty() ? "" : ", ", name ? name : "?", count, ObjectCountIn(player, object));
            }
            logger::info("DovahHub: alchemy screen: CraftButtonPress for {}: {}{}", preview, used,
                         askedToConfirm ? " -- the game opened a message box (confirmation?)" : "");
            const auto finish = [brewed]() {
                SendAlchemyScreenSnapshot("after brew");
                SendCraftResult(true, Ui("Brewed {0}.", brewed));
            };
            SKSE::GetTaskInterface()->AddUITask([finish]() {
                if (!OfferGameQuestion(finish)) {
                    finish();
                }
            });
        });
    }

    void OnWebSetAlchemyScreen(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.alchemyScreen = on;
            g_alchemyScreen.store(on);
            const bool saved = SaveSettings();
            logger::info("DovahHub: alchemy screen test set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "alchemyScreenSaved" : "saveFailed");
        });
    }

    // --- Enchanting and disenchanting through the game's own EnchantConstructMenu (experimental,
    // [Crafting] EnchantTest=). Entries are its listEntries in the game's order; filter flags give
    // the shelf (to enchant, to disenchant, known enchantments, soul gems). A click presses
    // ChooseItem [index]; naming uses RenameItem; Enchant / Disenchant presses CraftButtonPress and
    // the game's question is answered on the page. Strength goes through the game's own slider
    // controls (OnWebEnchantStrength). ---
    using EnchantSubMenu = RE::CraftingSubMenus::EnchantConstructMenu;

    EnchantSubMenu* EnchantScreenSubMenu(RE::CraftingMenu* a_menu)
    {
        auto* sub = a_menu ? a_menu->GetCraftingSubMenu() : nullptr;
        return sub ? skyrim_cast<EnchantSubMenu*>(sub) : nullptr;
    }

    // "item" (to enchant), "disenchant", "effect" (a known enchantment) or
    // "soulgem", from an entry's filter flags.
    const char* EnchantEntryKind(std::uint32_t a_flags)
    {
        if (a_flags & 0x40u) {
            return "soulgem";
        }
        if (a_flags & (0x10u | 0x20u)) {
            return "effect";
        }
        if (a_flags & (0x2u | 0x8u)) {
            return "disenchant";
        }
        if (a_flags & (0x1u | 0x4u)) {
            return "item";
        }
        return "other";
    }

    bool g_enchantLogged = false;

    void SendEnchantSnapshot(const char* a_why)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* enchant = EnchantScreenSubMenu(menu.get());
        if (!enchant) {
            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetCrafting({\"station\":null,\"recipes\":[]});");
            return;
        }
        const char* stationName = enchant->furniture ? enchant->furniture->GetName() : nullptr;
        const auto& selected = enchant->selected;
        const auto entryName = [](RE::CraftingSubMenus::EnchantConstructMenu::CategoryListEntry* a_entry) -> std::string {
            const char* name = a_entry ? a_entry->GetName() : nullptr;
            return name && *name ? name : std::string();
        };
        std::string script = "window.dovahhubSetCrafting({\"station\":{\"name\":";
        script += EscapeJavaScriptString(stationName && *stationName ? stationName : "Arcane Enchanter");
        script += ",\"skill\":\"Enchanting\",\"type\":\"enchant\",\"enchant\":{\"item\":";
        script += EscapeJavaScriptString(entryName(selected.item.get()));
        script += ",\"soulGem\":" + EscapeJavaScriptString(entryName(selected.soulGem.get()));
        script += ",\"name\":" + EscapeJavaScriptString(enchant->customName.c_str() ? enchant->customName.c_str() : "");
        script += ",\"allowed\":" + std::to_string(selected.numEnchantmentsAllowed);
        script += ",\"effects\":[";
        bool firstEffect = true;
        for (const auto& effect : selected.effects) {
            if (!effect) {
                continue;
            }
            if (!firstEffect) {
                script.push_back(',');
            }
            firstEffect = false;
            script += "{\"name\":" + EscapeJavaScriptString(entryName(effect.get()));
            script += ",\"magnitude\":" + FormatRecordValue(effect->magnitude);
            script += ",\"max\":" + FormatRecordValue(effect->maxMagnitude) + '}';
        }
        script += "]}},\"recipes\":[";
        std::size_t sent = 0;
        for (std::uint32_t i = 0; i < enchant->listEntries.size(); ++i) {
            auto* entry = enchant->listEntries[i].get();
            const std::string name = entryName(entry);
            if (!entry || name.empty()) {
                continue;
            }
            const auto flags = entry->filterFlag.underlying();
            const char* kind = EnchantEntryKind(flags);
            if (sent++) {
                script.push_back(',');
            }
            script += "{\"id\":" + EscapeJavaScriptString("enc" + std::to_string(i));
            script += ",\"name\":" + EscapeJavaScriptString(name);
            script += ",\"count\":1,\"kind\":\"other\",\"subtype\":\"\",\"value\":0";
            script += ",\"enchantKind\":" + EscapeJavaScriptString(kind);
            script += ",\"weaponSide\":";
            script += (flags & (0x1u | 0x2u | 0x10u)) ? "true" : "false";
            if (std::string_view(kind) == "effect") {
                auto* effect = static_cast<RE::CraftingSubMenus::EnchantConstructMenu::EnchantmentEntry*>(entry);
                script += ",\"magnitude\":" + FormatRecordValue(effect->magnitude);
                script += ",\"max\":" + FormatRecordValue(effect->maxMagnitude);
            }
            script += entry->selected ? ",\"picked\":true" : "";
            script += ",\"canMake\":";
            script += entry->enabled || entry->selected ? "true" : "false";
            script += ",\"effects\":[],\"materials\":[]}";
        }
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        if (!g_enchantLogged) {
            g_enchantLogged = true;
            logger::info("DovahHub: enchanting test: item card {{{}}}; button {{{}}}", GfxMembersText(enchant->itemInfo),
                         GfxMembersText(enchant->buttonText));
        }
        logger::info("DovahHub: enchanting test: snapshot ({}) of {} entries; item '{}', soul gem '{}', {} effect(s), {} allowed, name '{}'",
                     a_why, sent, entryName(selected.item.get()), entryName(selected.soulGem.get()), selected.effects.size(),
                     selected.numEnchantmentsAllowed, enchant->customName.c_str() ? enchant->customName.c_str() : "");
    }

    bool BeginEnchantTest()
    {
        if (!g_enchantTest.load() || !ModuleOn(Module::Crafting) || g_isOpen || g_closePending) {
            return false;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* enchant = EnchantScreenSubMenu(menu.get());
        if (!enchant) {
            return false;
        }
        if (!HasMenuControl(menu.get(), "ChooseItem") || !HasMenuControl(menu.get(), "CraftButtonPress")) {
            logger::warn("DovahHub: enchanting test: the enchanting menu lacks ChooseItem or CraftButtonPress; left to the game");
            return false;
        }
        logger::info("DovahHub: enchanting test: arcane enchanter opened ({} entries)", enchant->listEntries.size());
        g_improveHidden = true;
        g_improveVisit = true;
        g_enchantLogged = false;
        if (menu->uiMovie) {
            menu->uiMovie->SetVisible(false);
        }
        OpenView("crafting", [](Host::View::ViewHandle) { SendEnchantSnapshot("opened"); });
        if (!g_isOpen) {
            logger::warn("DovahHub: enchanting test: DovahHub did not open over the enchanting menu");
            RestoreImproveMenu();
            if (menu->uiMovie) {
                menu->uiMovie->SetVisible(true);
            }
        }
        return true;
    }

    // Page: {index}. Picks or unpicks an entry, as a click in the game's list.
    void OnWebEnchantPick(const char* a_payload)
    {
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        SKSE::GetTaskInterface()->AddUITask([index]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* enchant = EnchantScreenSubMenu(menu.get());
            if (!enchant || !menu->fxDelegate || !menu->uiMovie || index < 0 ||
                static_cast<std::size_t>(index) >= enchant->listEntries.size()) {
                return;
            }
            // The game's disenchant answer destroys the highlighted entry (listEntries[highlightIndex]),
            // so a disenchant pick goes the way the game's screen does it: the Disenchant category
            // (SetSelectedCategory [0]), the highlight (SetSelectedItem [index]), then ChooseItem.
            if (auto* picked = enchant->listEntries[index].get();
                picked && std::string_view(EnchantEntryKind(picked->filterFlag.underlying())) == "disenchant") {
                if (enchant->currentCategory.underlying() != 0) {
                    PressMenuControl(menu.get(), "SetSelectedCategory", 0.0);
                }
                PressMenuControl(menu.get(), "SetSelectedItem", static_cast<double>(index));
                logger::info("DovahHub: enchanting test: disenchant pick: category {}, highlight {}",
                             enchant->currentCategory.underlying(), enchant->highlightIndex);
            }
            PressMenuControl(menu.get(), "ChooseItem", static_cast<double>(index));
            auto* entry = enchant->listEntries[index].get();
            logger::info("DovahHub: enchanting test: ChooseItem {} ({}, flags {:X}) -> selected {}", index,
                         entry && entry->GetName() ? entry->GetName() : "?", entry ? entry->filterFlag.underlying() : 0u,
                         entry && entry->selected ? "yes" : "no");
            // Picking an enchantment opens the game's strength slider (ShowSlider in the hidden screen);
            // accept its value as confirming the slider does: SliderClose [accepted, value].
            if (entry && entry->selected && (entry->filterFlag.underlying() & (0x10u | 0x20u)) &&
                enchant->sliderEnchantmentIndex >= 0) {
                auto* effect = static_cast<RE::CraftingSubMenus::EnchantConstructMenu::EnchantmentEntry*>(entry);
                RE::GFxValue args[3];
                args[0].SetNumber(0.0);
                args[1].SetBoolean(true);
                args[2].SetNumber(effect->magnitude);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "SliderClose", args, 3);
                logger::info("DovahHub: enchanting test: strength slider accepted at {} (max {}), slider entry {}",
                             effect->magnitude, effect->maxMagnitude, enchant->sliderEnchantmentIndex);
            }
            if (OfferGameQuestion([]() { SendEnchantSnapshot("after question"); })) {
                return;
            }
            SendEnchantSnapshot("pick");
        });
    }

    // Page: {value, name}. Sets a picked enchantment's strength. Its slider closed when it was
    // picked, so reopen it as a click would (ChooseItem twice: unpick, pick) and only once the game
    // shows a slider (sliderEnchantmentIndex >= 0) move and confirm it: CalculateCharge [value],
    // then SliderClose [true, value].
    void OnWebEnchantStrength(const char* a_payload)
    {
        const double value = ExtractJsonNumberField(a_payload, "value").value_or(-1.0);
        const std::string name = ExtractJsonStringField(a_payload, "name");
        SKSE::GetTaskInterface()->AddUITask([value, name]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* enchant = EnchantScreenSubMenu(menu.get());
            if (!enchant || !menu->fxDelegate || !menu->uiMovie || !(value > 0.0)) {
                return;
            }
            // The picked enchantment by name (the first one if no name), and
            // where it sits in the game's list.
            RE::CraftingSubMenus::EnchantConstructMenu::EnchantmentEntry* target = nullptr;
            for (const auto& effect : enchant->selected.effects) {
                const char* effectName = effect ? effect->GetName() : nullptr;
                if (effect && (!target || (effectName && name == effectName))) {
                    target = effect.get();
                    if (name.empty() || (effectName && name == effectName)) {
                        break;
                    }
                }
            }
            int listIndex = -1;
            for (std::uint32_t i = 0; target && i < enchant->listEntries.size(); ++i) {
                if (enchant->listEntries[i].get() == target) {
                    listIndex = static_cast<int>(i);
                    break;
                }
            }
            if (listIndex < 0) {
                logger::warn("DovahHub: enchanting test: strength {} for '{}' ignored, no such picked enchantment", value, name);
                SendEnchantSnapshot("strength");
                return;
            }
            PressMenuControl(menu.get(), "ChooseItem", static_cast<double>(listIndex));
            PressMenuControl(menu.get(), "ChooseItem", static_cast<double>(listIndex));
            auto* entry = enchant->listEntries[listIndex].get();
            if (!entry || !entry->selected || enchant->sliderEnchantmentIndex < 0) {
                logger::warn("DovahHub: enchanting test: re-picking '{}' did not open the game's slider (picked {}, slider entry {}); default strength kept",
                             name, entry && entry->selected ? "yes" : "no", enchant->sliderEnchantmentIndex);
                SendEnchantSnapshot("strength");
                return;
            }
            const double clamped = (std::min)(value, static_cast<double>(enchant->sliderMaxMagnitude > 0.0f ? enchant->sliderMaxMagnitude : value));
            PressMenuControl(menu.get(), "CalculateCharge", clamped);
            RE::GFxValue args[3];
            args[0].SetNumber(0.0);
            args[1].SetBoolean(true);
            args[2].SetNumber(clamped);
            menu->fxDelegate->Callback(menu->uiMovie.get(), "SliderClose", args, 3);
            logger::info("DovahHub: enchanting test: strength of '{}' set to {} (asked {}, slider max {}, slider entry {}, list {})",
                         name, clamped, value, enchant->sliderMaxMagnitude, enchant->sliderEnchantmentIndex, listIndex);
            SendEnchantSnapshot("strength");
        });
    }

    // Page: {name}. Names the item being made, with the menu's own rename.
    void OnWebEnchantRename(const char* a_payload)
    {
        std::string name = ExtractJsonStringField(a_payload, "name");
        if (name.size() > 64) {
            name.resize(64);
        }
        SKSE::GetTaskInterface()->AddUITask([name]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* enchant = EnchantScreenSubMenu(menu.get());
            if (!enchant || !enchant->craftItemPreview || name.empty()) {
                return;
            }
            enchant->RenameItem(name.c_str());
            logger::info("DovahHub: enchanting test: item named '{}'", name);
            SendEnchantSnapshot("rename");
        });
    }

    // Page: {}. When the item card is in naming mode (the game called EditItemName), close it as
    // the card does and answer EndItemRename with the page's name or the game's default. True when
    // it answered.
    bool AnswerEnchantNaming(RE::CraftingMenu* a_menu, EnchantSubMenu* a_enchant)
    {
        if (!a_menu || !a_enchant || !a_menu->fxDelegate || !a_menu->uiMovie || !a_enchant->itemInfo.IsObject()) {
            return false;
        }
        RE::GFxValue naming;
        const bool editing =
            (a_enchant->itemInfo.GetMember("_bEditNameMode", &naming) && naming.IsBool() && naming.GetBool()) ||
            (a_enchant->itemInfo.GetMember("bEditNameMode", &naming) && naming.IsBool() && naming.GetBool());
        if (!editing) {
            return false;
        }
        const char* typed = a_enchant->customName.c_str();
        const std::string name = typed ? typed : "";
        a_enchant->itemInfo.Invoke("EndEditName");
        RE::GFxValue args[3];
        args[0].SetNumber(0.0);
        args[1].SetBoolean(!name.empty());
        args[2].SetString(name.c_str());
        a_menu->fxDelegate->Callback(a_menu->uiMovie.get(), "EndItemRename", args, 3);
        logger::info("DovahHub: enchanting test: the game asked for a name; answered EndItemRename [{}, '{}']", !name.empty(), name);
        return true;
    }

    // The menu's bCanCraft, as its craft button checks it (onCraftButtonPress only calls
    // CraftButtonPress when bCanCraft). Read from the shared CraftingSubMenu's craftingMenu.
    std::optional<bool> CraftMenuCanCraft(RE::CraftingSubMenus::CraftingSubMenu* a_sub)
    {
        RE::GFxValue value;
        if (a_sub && a_sub->craftingMenu.IsObject() && a_sub->craftingMenu.GetMember("bCanCraft", &value) && value.IsBool()) {
            return value.GetBool();
        }
        if (a_sub && a_sub->craftingMenu.IsObject() && a_sub->craftingMenu.Invoke("__get__bCanCraft", &value) && value.IsBool()) {
            return value.GetBool();
        }
        return std::nullopt;
    }

    std::string EnchantStateText(EnchantSubMenu* a_enchant)
    {
        const auto canCraft = CraftMenuCanCraft(a_enchant);
        return std::format("can craft {}, slider shown {}, slider entry {}, cost {}, charge {}, preview {}, button {{{}}}, item card {{{}}}",
                           canCraft ? (*canCraft ? "true" : "false") : "unknown", a_enchant->sliderShown,
                           a_enchant->sliderEnchantmentIndex, a_enchant->enchantmentCost, a_enchant->chargeAmount,
                           a_enchant->craftItemPreview ? "yes" : "no", GfxMembersText(a_enchant->buttonText),
                           GfxMembersText(a_enchant->itemInfo));
    }

    // Page: {}. Enchant (or disenchant) with the game's own craft button. A slider still shown is
    // confirmed first, bCanCraft is respected, the game's state is logged before and after, and
    // its question is looked for once the menu has settled.
    void OnWebEnchantCraft(const char*)
    {
        SKSE::GetTaskInterface()->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* enchant = EnchantScreenSubMenu(menu.get());
            if (!enchant || !menu->fxDelegate || !menu->uiMovie) {
                SendCraftResult(false, "The game's enchanting menu isn't there any more.");
                return;
            }
            logger::info("DovahHub: enchanting test: before craft: {}", EnchantStateText(enchant));
            if (enchant->sliderShown && enchant->sliderEnchantmentIndex >= 0) {
                const auto index = static_cast<std::uint32_t>(enchant->sliderEnchantmentIndex);
                double magnitude = enchant->sliderMaxMagnitude;
                if (index < enchant->listEntries.size() && enchant->listEntries[index]) {
                    magnitude = static_cast<RE::CraftingSubMenus::EnchantConstructMenu::EnchantmentEntry*>(enchant->listEntries[index].get())->magnitude;
                }
                RE::GFxValue args[3];
                args[0].SetNumber(0.0);
                args[1].SetBoolean(true);
                args[2].SetNumber(magnitude);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "SliderClose", args, 3);
                logger::info("DovahHub: enchanting test: the game still showed its slider; confirmed at {} first", magnitude);
            }
            if (const auto canCraft = CraftMenuCanCraft(enchant); canCraft && !*canCraft) {
                logger::info("DovahHub: enchanting test: the menu's bCanCraft is false; not pressed");
                SendCraftResult(false, "The game won't enchant this yet: pick an item, an enchantment and a soul gem.");
                SendEnchantSnapshot("can't craft");
                return;
            }
            // SkyUI's enchanting screen crafts from the game's own input, not CraftButtonPress (that
            // listener is commented out in CraftingMenu.as): the craft key reaches the submenu as the
            // XButton user event. So refresh the submenu's interface (EnchantConstructMenu::UpdateInterface)
            // and send the key the way the menu receives it (ProcessUserEvent); CraftButtonPress is only a
            // fallback. The craft key does nothing while currentCategory is Disenchant, so the Items
            // category is chosen first, as clicking it would.
            if (enchant->currentCategory.underlying() == 0) {
                PressMenuControl(menu.get(), "SetSelectedCategory", 2.0);
                logger::info("DovahHub: enchanting test: category was Disenchant; now {}", enchant->currentCategory.underlying());
            }
            enchant->UpdateInterface();
            logger::info("DovahHub: enchanting test: after UpdateInterface: {}", EnchantStateText(enchant));
            bool handled = false;
            if (auto* events = RE::UserEvents::GetSingleton()) {
                RE::BSFixedString control = events->xButton;
                handled = enchant->ProcessUserEvent(&control);
            }
            logger::info("DovahHub: enchanting test: craft key (XButton) {}", handled ? "handled by the menu" : "not handled");
            if (!handled) {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "CraftButtonPress", args, 1);
                logger::info("DovahHub: enchanting test: CraftButtonPress");
            }
            // Making an enchanted item is a handshake: the press makes the game call EditItemName (the
            // "name your item" box) and it waits for EndItemRename [useNewName, newName] when naming ends.
            // With the menu hidden that box would sit open forever, so when the card is in naming mode it
            // is closed as the card does and answered with the page's name or the game's default.
            if (!AnswerEnchantNaming(menu.get(), enchant)) {
                logger::info("DovahHub: enchanting test: no naming box straight after the press");
            }
            g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
            const auto finish = []() {
                auto* ui = RE::UI::GetSingleton();
                const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
                // Making or destroying an item clears the menu's picks.
                bool crafted = true;
                if (auto* enchant = EnchantScreenSubMenu(menu.get())) {
                    crafted = !enchant->selected.item;
                    logger::info("DovahHub: enchanting test: after craft: {}; item '{}', {} effect(s)", EnchantStateText(enchant),
                                 enchant->selected.item && enchant->selected.item->GetName() ? enchant->selected.item->GetName() : "",
                                 enchant->selected.effects.size());
                }
                SendEnchantSnapshot("after craft");
                SendCraftResult(crafted, crafted ? "Done." : "The game didn't make it; nothing was used.");
            };
            RunWhenContainerSettled([finish]() {
                // The name box may open a frame after the press.
                auto* ui = RE::UI::GetSingleton();
                const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
                if (AnswerEnchantNaming(menu.get(), EnchantScreenSubMenu(menu.get()))) {
                    g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
                    RunWhenContainerSettled([finish]() {
                        if (!OfferGameQuestion(finish)) {
                            finish();
                        }
                    });
                    return;
                }
                if (!OfferGameQuestion(finish)) {
                    finish();
                }
            });
        });
    }

    void OnWebSetEnchantTest(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.enchantTest = on;
            g_enchantTest.store(on);
            const bool saved = SaveSettings();
            logger::info("DovahHub: enchanting test set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "enchantTestSaved" : "saveFailed");
        });
    }

    // --- Gifts through the game's own GiftMenu (experimental, [Crafting] GiftTest=), on the
    // container screen like trading. The gift menu gives the highlighted entry with ItemSelect
    // [amount] from onQuantityMenuSelect; we highlight the entry (selectedIndex, else
    // _selectedIndex) and call the same onQuantityMenuSelect({amount}), so the game's rules (what
    // it accepts, stolen items, the script callback) all run. ---
    void SendGiftSnapshot(const char* a_why)
    {
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::GiftMenu>() : RE::GPtr<RE::GiftMenu>{};
        if (!menu || !g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* list = menu->GetRuntimeData().itemList;
        auto* player = RE::PlayerCharacter::GetSingleton();
        RE::TESObjectREFRPtr receiver;
        RE::LookupReferenceByHandle(RE::GiftMenu::GetReceiverRefHandle(), receiver);
        const char* receiverName = receiver ? receiver->GetDisplayFullName() : nullptr;
        const auto museum = BuildMuseumStates();
        std::string script = "window.dovahhubSetContainer({\"target\":";
        script += EscapeJavaScriptString(receiverName && receiverName[0] ? receiverName : "Recipient");
        script += ",\"mode\":\"gift\",\"items\":[";
        std::size_t sent = 0;
        // The game rebuilds the gift list some time after a gift, so a given item still shows its old
        // count. What you really carry caps every entry, and items you no longer have are left out.
        std::unordered_map<RE::TESBoundObject*, std::int32_t> carried;
        if (player) {
            for (const auto& [object, data] : player->GetInventory()) {
                carried[object] = data.first;
            }
        }
        if (list) {
            for (std::uint32_t index = 0; index < list->items.size(); ++index) {
                auto* item = list->items[index];
                auto* entry = item ? item->data.objDesc : nullptr;
                auto* object = entry ? entry->object : nullptr;
                if (!object || !IsCarriableItemType(object)) {
                    continue;
                }
                const char* name = item->data.GetName();
                if (!name || name[0] == '\0') {
                    continue;
                }
                const auto have = carried.find(object);
                const std::int32_t count = (std::min)(static_cast<std::int32_t>(item->data.GetCount()),
                                                      have == carried.end() ? 0 : have->second);
                if (count <= 0) {
                    continue;
                }
                if (sent++) {
                    script += ',';
                }
                script += "{\"index\":" + std::to_string(index);
                script += ",\"name\":" + EscapeJavaScriptString(name);
                script += ",\"count\":" + std::to_string(count);
                script += ",\"side\":\"player\"";
                script += ",\"formId\":" + EscapeJavaScriptString(std::to_string(object->GetFormID()));
                script += ",\"category\":" + EscapeJavaScriptString(InventoryCategoryLabel(InventoryCategoryRank(object)));
                const char* subtype = ItemSubtype(object);
                script += ",\"subtype\":" + (subtype ? EscapeJavaScriptString(subtype) : std::string("null"));
                script += ",\"weight\":" + JsonNumber(entry->GetWeight());
                script += ",\"value\":" + std::to_string(entry->GetValue());
                script += std::string(",\"enchanted\":") + (entry->IsEnchanted() ? "true" : "false");
                script += std::string(",\"worn\":") + (entry->IsWorn() ? "true" : "false");
                script += std::string(",\"stolen\":") + (player && !entry->IsOwnedBy(player, true) ? "true" : "false");
                script += ",\"museum\":" + MuseumStateJson(museum, object->GetFormID());
                script += '}';
            }
        }
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: gift test: snapshot ({}) of {} entries for {}; value given so far {}", a_why, sent,
                     receiverName ? receiverName : "?", menu->GetRuntimeData().totalValueTransferred);
    }

    void RestoreGiftMenu()
    {
        if (!g_giftHidden.exchange(false)) {
            return;
        }
        SKSE::GetTaskInterface()->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::GiftMenu>() : RE::GPtr<RE::GiftMenu>{};
            if (!menu) {
                return;
            }
            if (menu->fxDelegate && menu->uiMovie) {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "CloseMenu", args, 1);
                logger::info("DovahHub: gift test: closed the game's gift menu");
            } else if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::GiftMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
            }
        });
    }

    void BeginGiftTest()
    {
        if (!g_giftTest.load() || !ModuleOn(Module::Containers) || g_isOpen || g_closePending) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::GiftMenu>() : RE::GPtr<RE::GiftMenu>{};
        if (!menu || !menu->GetRuntimeData().itemList) {
            logger::info("DovahHub: gift test: GiftMenu not found; nothing done");
            return;
        }
        if (menu->fxDelegate) {
            std::string names;
            for (const auto& callback : menu->fxDelegate->callbacks) {
                names += names.empty() ? "" : ", ";
                names += callback.first.c_str();
            }
            logger::info("DovahHub: gift test: GiftMenu opened; controls: {}", names);
        }
        g_giftHidden = true;
        SKSE::GetTaskInterface()->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::GiftMenu>() : RE::GPtr<RE::GiftMenu>{};
            if (menu && menu->uiMovie) {
                menu->uiMovie->SetVisible(false);
            }
        });
        OpenView("gift");
        if (!g_isOpen) {
            logger::warn("DovahHub: gift test: DovahHub did not open over the gift menu");
            RestoreGiftMenu();
            return;
        }
        g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
        RunWhenContainerSettled([]() { SendGiftSnapshot("opened"); });
    }

    // Page: {formId, count, index}.
    void OnWebGiftAction(const char* a_payload)
    {
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        const int count = static_cast<int>(std::clamp(ExtractJsonNumberField(a_payload, "count").value_or(1.0), 1.0, 100000.0));
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        std::uint32_t formId = 0;
        std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        RunWhenContainerSettled([index, count, formId]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::GiftMenu>() : RE::GPtr<RE::GiftMenu>{};
            auto* list = menu ? menu->GetRuntimeData().itemList : nullptr;
            if (!menu || !list || !menu->uiMovie || formId == 0) {
                SendContainerResult(false, "The game's gift menu isn't there any more.");
                return;
            }
            const auto matches = [&](int i) {
                if (i < 0 || static_cast<std::size_t>(i) >= list->items.size() || !list->items[i]) return false;
                auto* obj = list->items[i]->data.objDesc ? list->items[i]->data.objDesc->object : nullptr;
                return obj && obj->GetFormID() == formId;
            };
            int found = matches(index) ? index : -1;
            for (int i = 0; found < 0 && i < static_cast<int>(list->items.size()); ++i) {
                if (matches(i)) found = i;
            }
            if (found < 0) {
                SendContainerResult(false, "That item isn't there any more.");
                g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
                RunWhenContainerSettled([]() { SendGiftSnapshot("missing item"); });
                return;
            }
            auto* item = list->items[found];
            auto* object = item->data.objDesc->object;
            const char* rawName = item->data.GetName();
            const std::string name = rawName && rawName[0] ? rawName : "the item";
            const int amount = (std::min)(count, static_cast<int>((std::max)(item->data.GetCount(), 1u)));
            RE::GFxValue selected;
            selected.SetNumber(static_cast<double>(found));
            list->root.SetMember("selectedIndex", selected);
            if (list->GetSelectedItem() != item) {
                list->root.SetMember("_selectedIndex", selected);
            }
            if (list->GetSelectedItem() != item) {
                SendContainerResult(false, Ui("Couldn't select {0} in the game's menu.", name));
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto before = ObjectCountIn(player, object);
            item = nullptr;  // may be freed by the gift
            RE::GFxValue event;
            menu->uiMovie->CreateObject(&event);
            RE::GFxValue amountValue;
            amountValue.SetNumber(static_cast<double>(amount));
            event.SetMember("amount", amountValue);
            RE::GFxValue args[1] = { event };
            const bool called = menu->GetRuntimeData().root.Invoke("onQuantityMenuSelect", nullptr, args, 1);
            g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
            const auto after = ObjectCountIn(player, object);
            logger::info("DovahHub: gift test: onQuantityMenuSelect({}){} for {}: you {} -> {}", amount, called ? "" : " FAILED TO CALL",
                         name, before, after);
            SendContainerResult(after < before, after < before ? Ui("Gave {0} {1}", before - after, name)
                                                                 : Ui("The game didn't take {0}.", name));
            RunWhenContainerSettled([]() {
                if (!OfferGameQuestion([]() { SendGiftSnapshot("after question"); })) {
                    SendGiftSnapshot("after gift");
                }
            });
        });
    }

    void OnWebSetGiftTest(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        SKSE::GetTaskInterface()->AddTask([on]() {
            g_settings.giftTest = on;
            g_giftTest.store(on);
            const bool saved = SaveSettings();
            logger::info("DovahHub: gift test set to {}{}", on ? "on" : "off", saved ? "" : " (save failed)");
            RefreshSettings(g_view, saved ? "giftTestSaved" : "saveFailed");
        });
    }

    class CraftingMenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(
            const RE::MenuOpenCloseEvent* a_event,
            RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            if (a_event && a_event->menuName == RE::BookMenu::MENU_NAME) {
                const auto token = g_libraryBookReturn.epoch.load();
                const bool opening = a_event->opening;
                const auto* target = opening ? RE::BookMenu::GetTargetForm() : nullptr;
                const RE::FormID formId = target ? target->GetFormID() : 0;
                SKSE::GetTaskInterface()->AddTask([token, opening, formId]() {
                    if (!g_libraryBookReturn.Matches(token)) return;
                    if (!g_libraryBookReturn.OnMenu(opening, formId)) return;
                    g_libraryBookReturn.Cancel();
                    auto* ui = RE::UI::GetSingleton();
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (g_isOpen || g_closePending || !ui || !player || !player->Is3DLoaded() ||
                        ui->IsMenuOpen(RE::BookMenu::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME) ||
                        ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
                        logger::info("DovahHub: library return cancelled because another screen/load is active");
                        return;
                    }
                    logger::info("DovahHub: library book closed; returning to DovahHub");
                    OpenView();
                });
                return RE::BSEventNotifyControl::kContinue;
            }
            if (a_event && a_event->opening &&
                (a_event->menuName == RE::MainMenu::MENU_NAME || a_event->menuName == RE::LoadingMenu::MENU_NAME)) {
                if(a_event->menuName==RE::MainMenu::MENU_NAME) { ++g_storyUiRequest; DovahHub::Biography::SetReady(false); DovahHub::Together::SetReady(false); DovahHub::Scrapbook::SetReady(false); DovahHub::Talk::SetReady(false); DovahHub::Homes::SetReady(false); }
                const auto token = g_libraryBookReturn.epoch.load();
                const bool mainMenu = a_event->menuName == RE::MainMenu::MENU_NAME;
                SKSE::GetTaskInterface()->AddTask([token, mainMenu]() {
                    if (g_libraryBookReturn.Matches(token)) g_libraryBookReturn.Cancel();
                    // Nothing of ours stays over the main menu or a load screen.
                    if (g_isOpen) {
                        logger::info("DovahHub: {} opened while DovahHub was open; closing it", mainMenu ? "the main menu" : "a load screen");
                        CloseView();
                    }
                });
            }
            if (a_event && a_event->opening && a_event->menuName == RE::SleepWaitMenu::MENU_NAME) {
                SKSE::GetTaskInterface()->AddTask([]() {
                    // The menu can open before the lie-down finishes, so any bed state counts (waiting with T
                    // leaves it normal).
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    const auto state = player ? player->AsActorState()->GetSitSleepState() : RE::SIT_SLEEP_STATE::kNormal;
                    if (state == RE::SIT_SLEEP_STATE::kIsSleeping || state == RE::SIT_SLEEP_STATE::kWantToSleep ||
                        state == RE::SIT_SLEEP_STATE::kWaitingForSleepAnim) PlayerAutoOutfitTick(true);
                });
            }
            if (a_event && a_event->menuName == RE::GiftMenu::MENU_NAME) {
                if (a_event->opening && g_giftTest.load()) {
                    SKSE::GetTaskInterface()->AddTask([]() { BeginGiftTest(); });
                } else if (!a_event->opening) {
                    // Closed by the game while we stood in for it (a failed pickpocket, a script ending a gift):
                    // close with it, as the vanilla menu would. If we closed first, Restore* already cleared the flag.
                    if (g_giftHidden.exchange(false)) {
                        SKSE::GetTaskInterface()->AddTask([]() {
                            if (g_isOpen) {
                                logger::info("DovahHub: the game closed its gift menu; closing DovahHub too");
                                CloseView();
                            }
                        });
                    }
                    SKSE::GetTaskInterface()->AddTask([]() {
                        if (g_viewApi && g_viewApi->IsValid(g_view)) {
                            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetContainer && window.dovahhubSetContainer(null);");
                        }
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
            if (a_event && a_event->menuName == RE::BarterMenu::MENU_NAME) {
                if (a_event->opening && g_barterTest.load()) {
                    SKSE::GetTaskInterface()->AddTask([]() { BeginBarterTest(); });
                } else if (!a_event->opening) {
                    // Closed by the game while we stood in for it: close with it. If we closed first, Restore*
                    // already cleared the flag.
                    if (g_barterHidden.exchange(false)) {
                        SKSE::GetTaskInterface()->AddTask([]() {
                            if (g_isOpen) {
                                logger::info("DovahHub: the game closed its trading menu; closing DovahHub too");
                                CloseView();
                            }
                        });
                    }
                    SKSE::GetTaskInterface()->AddTask([]() {
                        if (g_viewApi && g_viewApi->IsValid(g_view)) {
                            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetContainer && window.dovahhubSetContainer(null);");
                        }
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
            if (a_event && a_event->menuName == RE::ContainerMenu::MENU_NAME) {
                if (a_event->opening && g_containerTest.load()) {
                    SKSE::GetTaskInterface()->AddTask([]() { BeginContainerTest(); });
                } else if (!a_event->opening) {
                    // Closed by the game while we stood in for it: close with it. If we closed first, Restore*
                    // already cleared the flag.
                    if (g_containerHidden.exchange(false)) {
                        SKSE::GetTaskInterface()->AddTask([]() {
                            if (g_isOpen) {
                                logger::info("DovahHub: the game closed its container menu; closing DovahHub too");
                                CloseView();
                            }
                        });
                    }
                    // Always: Escape closes us first (g_isOpen false), then the container; skipping the page here
                    // left it on the container screen for the next open.
                    SKSE::GetTaskInterface()->AddTask([]() {
                        if (g_viewApi && g_viewApi->IsValid(g_view)) {
                            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetContainer && window.dovahhubSetContainer(null);");
                        }
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
            if (!a_event || a_event->menuName != RE::CraftingMenu::MENU_NAME) {
                return RE::BSEventNotifyControl::kContinue;
            }
            if (a_event->opening) {
                // The improve test takes grindstones and armour workbenches; anything else goes on as before.
                SKSE::GetTaskInterface()->AddUITask([]() {
                    if (BeginImproveTest() || BeginAlchemyScreen() || BeginEnchantTest()) {
                        return;
                    }
                    if (g_craftingTakeover.load()) {
                        SKSE::GetTaskInterface()->AddTask([]() { BeginCraftingTakeover(); });
                    }
                    if (g_alchemyProbe.load()) {
                        SKSE::GetTaskInterface()->AddTask([]() { BeginAlchemyProbe(); });
                    }
                });
            } else {
                g_improveHidden = false;
                if (g_improveVisit.exchange(false)) {
                    SKSE::GetTaskInterface()->AddTask([]() {
                        if (g_viewApi && g_viewApi->IsValid(g_view)) {
                            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetCrafting({\"station\":null,\"recipes\":[]});");
                        }
                        if (g_isOpen) {
                            CloseView();
                        }
                    });
                }
                SKSE::GetTaskInterface()->AddTask([]() { FinishCraftingTakeover(); });
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void SendCraftResult(bool ok, const std::string& message)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        std::string script = "window.dovahhubCraftResult({\"ok\":";
        script += ok ? "true" : "false";
        script += ",\"message\":";
        script += EscapeJavaScriptString(message);
        script += "});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    void OnWebCraftItem(const char* a_payload)
    {
        // CEF callback thread: copy what we need, act on the game thread.
        const std::string idText = ExtractJsonStringField(a_payload, "id");
        RE::FormID formId = 0;
        const auto [end, error] = std::from_chars(idText.data(), idText.data() + idText.size(), formId, 16);
        if (error != std::errc{} || end != idText.data() + idText.size() || formId == 0) {
            logger::warn("DovahHub: craft request rejected because the payload was malformed");
            return;
        }

        SKSE::GetTaskInterface()->AddTask([formId]() {
            const auto outcome = CraftRecipe(formId);
            if (!outcome.ok) {
                logger::info("DovahHub: craft {:08X} refused ({})", formId, outcome.message);
            }
            // Refresh on the next task so the change has applied, then say
            // how it went (the refreshed lists arrive first).
            SKSE::GetTaskInterface()->AddTask([ok = outcome.ok, message = outcome.message]() {
                std::optional<InventoryMap> inventory;
                if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    inventory.emplace(player->GetInventory());
                }
                const InventoryMap* shared = inventory ? &*inventory : nullptr;
                RefreshCrafting(g_view);
                RefreshInventory(g_view, shared);
                RefreshPlayerName(g_view, shared);
                RefreshLoot(g_view, shared);
                RefreshCharacter(g_view, shared);
                RefreshAlchemy(g_view, shared);
                SendCraftResult(ok, message);
            });
        });
    }

    // The controller for a host whose pages have no gamepad of their own (Magelight): read from
    // XInput itself, since the game's input events needn't reach us while the host holds focus,
    // and pushed to the page at 60 Hz as a standard gamepad.
    namespace XInputFeed
    {
        struct Gamepad
        {
            std::uint16_t buttons;
            std::uint8_t leftTrigger, rightTrigger;
            std::int16_t leftX, leftY, rightX, rightY;
        };
        struct State
        {
            std::uint32_t packet;
            Gamepad pad;
        };
        using GetState = std::uint32_t(__stdcall*)(std::uint32_t, State*);

        GetState Load()
        {
            for (const wchar_t* name : { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" }) {
                if (auto* module = LoadLibraryW(name)) {
                    if (auto* fn = reinterpret_cast<GetState>(GetProcAddress(module, "XInputGetState"))) {
                        return fn;
                    }
                }
            }
            return nullptr;
        }
    }

    void StartGamepadFeed()
    {
        std::thread([]() {
            const auto getState = XInputFeed::Load();
            if (!getState) {
                logger::warn("DovahHub: XInput unavailable; no controller for the page on this host");
                return;
            }
            const auto axis = [](std::int16_t a_value) { return (std::max)(-1.0f, a_value / 32767.0f); };
            std::string last;
            int quiet = 0;
            std::uint32_t user = 0;
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                if (!g_isOpen || !g_viewApi || !g_viewApi->FeedsGamepad() || !g_viewApi->IsValid(g_view)) {
                    last.clear();
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    continue;
                }
                XInputFeed::State state{};
                if (getState(user, &state) != 0) {
                    // Try the other slots now and then; most people have one pad in slot 0.
                    user = (user + 1) % 4;
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                    continue;
                }
                const auto& pad = state.pad;
                const auto script = std::format("window.__dovahhubPad && window.__dovahhubPad({},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f});",
                                                pad.buttons, pad.leftTrigger / 255.0f, pad.rightTrigger / 255.0f,
                                                axis(pad.leftX), axis(pad.leftY), axis(pad.rightX), axis(pad.rightY));
                // Only changes, plus a keepalive so the page knows the pad is still there.
                if (script == last && ++quiet < 30) {
                    continue;
                }
                quiet = 0;
                last = script;
                g_viewApi->PushGamepad(g_view, script.c_str());
            }
        }).detach();
    }

    class InputSink final : public RE::BSTEventSink<RE::InputEvent*>
    {
        // The open combo: first control held while the second is pressed, with the open key's rules
        // (not in a game menu or dialogue, not while already open).
        bool _modifierHeld = false;

        void HandleOpenCombo(const RE::ButtonEvent& a_button)
        {
            if (!g_openComboArmed) {
                return;
            }
            const auto code = a_button.GetIDCode();
            if (code == GamepadCodeFor(g_settings.openModifier)) {
                _modifierHeld = a_button.IsPressed();
                return;
            }
            if (code != GamepadCodeFor(g_settings.openButton) || !a_button.IsDown() || !_modifierHeld || g_isOpen) {
                return;
            }
            if (auto* ui = RE::UI::GetSingleton();
                ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))) {
                return;
            }
            logger::info("DovahHub: controller open combo pressed");
            OpenView();
        }

    public:
        RE::BSEventNotifyControl ProcessEvent(
            RE::InputEvent* const* a_eventList,
            RE::BSTEventSource<RE::InputEvent*>*) override
        {
            if (!a_eventList) {
                return RE::BSEventNotifyControl::kContinue;
            }

            for (auto* event = *a_eventList; event; event = event->next) {
                if (event->eventType != RE::INPUT_EVENT_TYPE::kButton) {
                    continue;
                }

                const auto* button = event->AsButtonEvent();
                if (button && button->GetDevice() == RE::INPUT_DEVICE::kGamepad) {
                    HandleOpenCombo(*button);
                    continue;
                }
                if (!button || button->GetDevice() != RE::INPUT_DEVICE::kKeyboard ||
                    !button->IsDown()) {
                    continue;
                }

                const auto scanCode = button->GetIDCode();
                if (scanCode == g_openScanCode.load()) {
                    // A bare key means bare: other mods bind chords on the same letter (Chronicle's settings
                    // are Shift+N), so leave the press alone while a modifier is held. Ask Windows rather than
                    // the event list, which is what those mods do, so the two agree.
                    const auto held = [](int a_vk) { return (GetAsyncKeyState(a_vk) & 0x8000) != 0; };
                    if (held(VK_SHIFT) || held(VK_CONTROL) || held(VK_MENU)) {
                        if (!g_isOpen) {
                            logger::info("DovahHub: open key ignored because a modifier is held");
                        }
                        continue;
                    }
                    // The open key is an ordinary letter, so only take it in normal play: not while typing in the
                    // console, reading, trading, in another game menu (all pause) or in dialogue (which doesn't).
                    if (auto* ui = RE::UI::GetSingleton();
                        ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))) {
                        if (!g_isOpen) {
                            logger::info("DovahHub: open key ignored because a game menu is open");
                        }
                        continue;
                    }
                    OpenView();
                } else if (scanCode == kEscapeScanCode) {
                    logger::info("DovahHub: Escape/close request");
                    CloseView();
                }
            }

            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void OnInputLoaded()
    {
        if (g_viewApi) {
            return;
        }

        g_viewApi = DovahHub::Web::Wrap(Host::View::Query());
        if (g_viewApi) {
            logger::info("DovahHub: UI host {} acquired during kInputLoaded", g_viewApi->Name());
        } else {
            logger::error("DovahHub: no UI host found (install Magelight UI 1.5+ or Prisma UI 1.5+)");
        }
    }

    // The page's console (Ultralight's UI thread): warnings, errors and the page's own "[wf]" lines.
    void OnPageConsole(int a_level, const char* a_message)
    {
        static std::atomic_int lines{ 0 };
        std::string text = a_message ? a_message : "";
        const bool tagged = text.starts_with("[wf]");
        if ((a_level != 1 && a_level != 2 && !tagged) || lines.fetch_add(1) >= 600) {
            return;
        }
        if (text.size() > 500) {
            text.resize(500);
        }
        for (auto& c : text) {
            if (static_cast<unsigned char>(c) < 0x20) {
                c = ' ';
            }
        }
        if (a_level == 2) {
            logger::error("DovahHub: page console: {}", text);
        } else if (a_level == 1) {
            logger::warn("DovahHub: page console: {}", text);
        } else {
            logger::info("DovahHub: page {}", text);
        }
    }

    void OnDOMReady(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: DOM ready for view {}", view);
        SKSE::GetTaskInterface()->AddTask([view]() {
            // The view starts hidden, so no gamepad polling until the first open.
            if (!g_isOpen && g_viewApi) {
                g_viewApi->ExecuteJavaScript(view, "window.dovahhubClosed && window.dovahhubClosed();");
            }
            if (g_viewApi) {
                const std::string modules = "window.dovahhubSetModules && window.dovahhubSetModules(" + ModuleListJson() + "," +
                                            DovahHub::ModuleHost::PageJson() + ");";
                g_viewApi->ExecuteJavaScript(view, modules.c_str());
                DovahHub::ModuleHost::SetViewReady(true);
            }
            RefreshPlayerName(view);
            // The theme applies before the menu is first shown.
            RefreshSettings(view, "");
            // Meridian recommends (re)configuring input from DOM-ready;
            // native configuration also persists across page reloads.
            ConfigureControllerInput();
        });
    }

    void OnHostFocusLost(Host::View::ViewHandle)
    {
        logger::info("DovahHub: the UI host took focus away");
        SKSE::GetTaskInterface()->AddTask([]() {
            if (g_isOpen && !g_closePending) {
                CloseView();
            }
        });
    }

    void OnWebClose(const char*)
    {
        logger::info("DovahHub: Escape/close request from Meridian page");
        SKSE::GetTaskInterface()->AddTask([]() { CloseView(); });
    }

    void OnWebPing(const char* a_payload)
    {
        const std::string payload = a_payload ? a_payload : "";
        if (payload == "ping") {
            logger::info("DovahHub: web ping received");
            return;
        }

        logger::warn("DovahHub: unexpected web ping payload ({})",
                     a_payload ? payload : "<null>");
    }

    // --- Wardrobe: follower outfits, the way Tailor (heathbrownkeyworks/Tailor, MIT) does them. An
    // outfit is a list of armour records in wardrobe.json (beside notes.txt, backed up with the
    // portraits). Dressing an NPC gives their base a runtime BGSOutfit with those records: old
    // outfit items removed (Actor::RemoveOutfitItems, 19690), the outfit set
    // (TESNPC::SetDefaultOutfit / SetSleepOutfit), its items made in the hidden outfit inventory
    // (InventoryChanges::InitOutfitItems, 16072) and equipped. The outfit change flags are cleared
    // so the runtime form never reaches the save; assignments are re-applied after loading and
    // when an assigned NPC's cell attaches, 50 ms apart (dressing many in one frame can overrun
    // RaceMenu's body-morph memory) and retried until their 3D loads. Unique NPCs only, since the
    // outfit lives on the base. ---
    struct WardrobeItem
    {
        std::string key;  // "plugin|local", FormKey
        std::string name;
    };

    struct WardrobeOutfit
    {
        int id = 0;
        std::string name;
        std::vector<WardrobeItem> items;
    };

    struct WardrobeState
    {
        std::vector<WardrobeOutfit> outfits;
        int nextId = 1;
        std::map<std::string, int> assignments;  // person FormKey -> outfit id
        // Per person, by situation (adventuring, town, home, sleep): 0 = their usual (the assignment
        // above), -1 = their own outfit, else an outfit id.
        std::map<std::string, std::array<int, 4>> situations;
        // A wig (hair-slot armour) and hair colour (0xRRGGBB) per person.
        std::map<std::string, WardrobeItem> wigs;
        std::map<std::string, std::uint32_t> hair;
    };

    enum WardrobeSituation : int
    {
        kWardrobeAdventuring = 0,
        kWardrobeTown,
        kWardrobeHome,
        kWardrobeSleep,
    };
    constexpr std::array<const char*, 4> kWardrobeSituationNames{ "adventuring", "town", "home", "sleep" };

    // Main thread (task queue) only.
    WardrobeState g_wardrobe;
    bool g_wardrobeLoaded = false;
    std::unordered_map<RE::FormID, std::pair<RE::BGSOutfit*, RE::BGSOutfit*>> g_originalOutfits;  // base -> default, sleep
    std::unordered_map<RE::FormID, std::array<RE::BGSOutfit*, 2>> g_wardrobeOutfitForms;          // actor -> pair
    std::atomic<std::uint64_t> g_wardrobeGeneration{ 1 };
    // Assigned actors' FormIDs, for the cell sink (which may run off the
    // main thread): rebuilt whenever assignments change.
    std::mutex g_wardrobeAssignedMutex;
    std::unordered_set<RE::FormID> g_wardrobeAssigned;
    // Main thread: who has situational outfits (polled), what each dressed actor was last put in
    // ({situation, outfit id or 0 = their own}), and who is being previewed (left alone by the poll).
    std::vector<RE::FormID> g_wardrobeSituational;
    std::unordered_map<RE::FormID, std::pair<int, int>> g_wardrobeWorn;
    std::unordered_set<RE::FormID> g_wardrobePreviewing;
    // Location types (Skyrim.esm), as Tailor reads them; checked by editor ID at load.
    RE::BGSKeyword* g_kwPlayerHouse = nullptr;
    std::vector<RE::BGSKeyword*> g_kwTownish;

    RE::TESForm* FormFromKey(std::string_view a_key)
    {
        const auto bar = a_key.rfind('|');
        if (bar == std::string_view::npos) {
            return nullptr;
        }
        std::uint32_t local = 0;
        const auto hex = a_key.substr(bar + 1);
        if (std::from_chars(hex.data(), hex.data() + hex.size(), local, 16).ec != std::errc{}) {
            return nullptr;
        }
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) {
            return nullptr;
        }
        if (auto* form = data->LookupForm(local, a_key.substr(0, bar)); form && FormKey(form) == a_key) {
            return form;
        }
        // A key names the file FormKey read (GetFile(0)), which isn't always the defining file (Lydia's
        // is "Update.esm|000A2C94"). Try the same local ID in every loaded file's range and keep the
        // form whose own key matches. Cached per key.
        static std::unordered_map<std::string, RE::FormID> resolved;  // hits only: a reference may not exist yet
        static std::mutex resolvedMutex;
        const std::string key(a_key);
        {
            const std::lock_guard lock{ resolvedMutex };
            if (const auto it = resolved.find(key); it != resolved.end()) {
                return RE::TESForm::LookupByID(it->second);
            }
        }
        RE::TESForm* match = nullptr;
        for (auto* file : data->files) {
            if (!file || (file->GetCompileIndex() == 0xFF && !file->IsLight())) {
                continue;
            }
            const RE::FormID id = file->IsLight()
                ? (0xFE000000u | (static_cast<RE::FormID>(file->GetSmallFileCompileIndex()) << 12) | (local & 0xFFF))
                : ((static_cast<RE::FormID>(file->GetCompileIndex()) << 24) | (local & 0xFFFFFF));
            auto* form = RE::TESForm::LookupByID(id);
            if (form && FormKey(form) == a_key) {
                match = form;
                break;
            }
        }
        if (match) {
            const std::lock_guard lock{ resolvedMutex };
            resolved.emplace(key, match->GetFormID());
            logger::info("DovahHub: {} found as {:08X}", key, match->GetFormID());
        }
        return match;
    }

    void RebuildWardrobeAssigned();  // below

    std::filesystem::path WardrobePath()
    {
        return GetPortraitDirectory() / "wardrobe.json";
    }

    void LoadWardrobe()
    {
        try {
        g_wardrobeLoaded = true;
        g_wardrobe = {};
        const std::string text = SaveChoices().wardrobe;
        const auto root = nlohmann::json::parse(text, nullptr, false, true);
        if (!root.is_object()) {
            logger::warn("DovahHub: wardrobe.json could not be read; starting empty");
            return;
        }
        g_wardrobe.nextId = root.value("nextId", 1);
        if (const auto it = root.find("outfits"); it != root.end() && it->is_array()) {
            for (const auto& entry : *it) {
                if (!entry.is_object()) {
                    continue;
                }
                WardrobeOutfit outfit;
                outfit.id = entry.value("id", 0);
                outfit.name = entry.value("name", std::string());
                if (const auto items = entry.find("items"); items != entry.end() && items->is_array()) {
                    for (const auto& item : *items) {
                        if (item.is_object() && item.contains("key")) {
                            outfit.items.push_back({ item.value("key", std::string()), item.value("name", std::string()) });
                        }
                    }
                }
                if (outfit.id > 0) {
                    g_wardrobe.nextId = (std::max)(g_wardrobe.nextId, outfit.id + 1);
                    g_wardrobe.outfits.push_back(std::move(outfit));
                }
            }
        }
        if (const auto it = root.find("assignments"); it != root.end() && it->is_object()) {
            for (const auto& [person, id] : it->items()) {
                if (id.is_number_integer()) {
                    g_wardrobe.assignments[person] = id.get<int>();
                }
            }
        }
        if (const auto it = root.find("situations"); it != root.end() && it->is_object()) {
            for (const auto& [person, slots] : it->items()) {
                if (!slots.is_object()) {
                    continue;
                }
                std::array<int, 4> ids{};
                bool any = false;
                for (int i = 0; i < 4; ++i) {
                    const auto value = slots.find(kWardrobeSituationNames[i]);
                    if (value != slots.end() && value->is_number_integer()) {
                        ids[i] = (std::max)(-1, value->get<int>());
                        any = any || ids[i] != 0;
                    }
                }
                if (any) {
                    g_wardrobe.situations[person] = ids;
                }
            }
        }
        if (const auto it = root.find("wigs"); it != root.end() && it->is_object()) {
            for (const auto& [person, wig] : it->items()) {
                if (wig.is_object() && wig.contains("key")) {
                    g_wardrobe.wigs[person] = { wig.value("key", std::string()), wig.value("name", std::string()) };
                }
            }
        }
        if (const auto it = root.find("hair"); it != root.end() && it->is_object()) {
            for (const auto& [person, colour] : it->items()) {
                if (colour.is_number_unsigned()) {
                    g_wardrobe.hair[person] = colour.get<std::uint32_t>() & 0xFFFFFF;
                }
            }
        }
        RebuildWardrobeAssigned();
        logger::info("DovahHub: wardrobe loaded ({} outfit(s), {} assignment(s))", g_wardrobe.outfits.size(), g_wardrobe.assignments.size());
            } catch (const nlohmann::json::exception& error) {
            g_wardrobe = {};
            g_wardrobeLoaded = true;
            SetSaveWardrobe("{}");
            RebuildWardrobeAssigned();
            logger::warn("DovahHub: malformed saved wardrobe ignored: {}", error.what());
        }
    }

    void SaveWardrobe()
    {
        nlohmann::json root;
        root["version"] = 1;
        root["nextId"] = g_wardrobe.nextId;
        root["outfits"] = nlohmann::json::array();
        for (const auto& outfit : g_wardrobe.outfits) {
            nlohmann::json items = nlohmann::json::array();
            for (const auto& item : outfit.items) {
                items.push_back({ { "key", item.key }, { "name", item.name } });
            }
            root["outfits"].push_back({ { "id", outfit.id }, { "name", outfit.name }, { "items", items } });
        }
        root["assignments"] = nlohmann::json::object();
        for (const auto& [person, id] : g_wardrobe.assignments) {
            root["assignments"][person] = id;
        }
        root["situations"] = nlohmann::json::object();
        for (const auto& [person, ids] : g_wardrobe.situations) {
            nlohmann::json slots = nlohmann::json::object();
            for (int i = 0; i < 4; ++i) {
                if (ids[i] != 0) {
                    slots[kWardrobeSituationNames[i]] = ids[i];
                }
            }
            root["situations"][person] = slots;
        }
        root["wigs"] = nlohmann::json::object();
        for (const auto& [person, wig] : g_wardrobe.wigs) {
            root["wigs"][person] = { { "key", wig.key }, { "name", wig.name } };
        }
        root["hair"] = nlohmann::json::object();
        for (const auto& [person, colour] : g_wardrobe.hair) {
            root["hair"][person] = colour;
        }
        SetSaveWardrobe(root.dump());
        RebuildWardrobeAssigned();
    }

    // Everyone the wardrobe dresses: an usual outfit, situational ones, or both.
    std::vector<std::string> WardrobePeople()
    {
        std::set<std::string> people;
        for (const auto& [person, id] : g_wardrobe.assignments) {
            people.insert(person);
        }
        for (const auto& [person, ids] : g_wardrobe.situations) {
            people.insert(person);
        }
        for (const auto& [person, wig] : g_wardrobe.wigs) {
            people.insert(person);
        }
        for (const auto& [person, colour] : g_wardrobe.hair) {
            people.insert(person);
        }
        return { people.begin(), people.end() };
    }

    void RebuildWardrobeAssigned()
    {
        std::unordered_set<RE::FormID> ids;
        for (const auto& person : WardrobePeople()) {
            if (auto* form = FormFromKey(person)) {
                ids.insert(form->GetFormID());
            }
        }
        g_wardrobeSituational.clear();
        for (const auto& [person, slots] : g_wardrobe.situations) {
            if (auto* form = FormFromKey(person)) {
                g_wardrobeSituational.push_back(form->GetFormID());
            }
        }
        const std::lock_guard lock{ g_wardrobeAssignedMutex };
        g_wardrobeAssigned = std::move(ids);
    }

    const WardrobeOutfit* WardrobeOutfitById(int a_id)
    {
        for (const auto& outfit : g_wardrobe.outfits) {
            if (outfit.id == a_id) {
                return &outfit;
            }
        }
        return nullptr;
    }

    // At data load, before any save changes them: each NPC's own outfits,
    // which Reset puts back.
    void CaptureOriginalOutfits()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) {
            return;
        }
        for (auto* npc : data->GetFormArray<RE::TESNPC>()) {
            if (npc) {
                g_originalOutfits[npc->GetFormID()] = { npc->defaultOutfit, npc->sleepOutfit };
            }
        }
        logger::info("DovahHub: wardrobe noted the default outfits of {} NPCs", g_originalOutfits.size());
    }

    // Puts a_outfit on the actor (null leaves them bare of outfit items) and
    // equips what it gives them. a_sleep is their sleep outfit to set.
    bool WardrobeDress(RE::Actor* a_actor, RE::BGSOutfit* a_outfit, RE::BGSOutfit* a_sleep, bool a_now)
    {
        auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!npc || a_actor->IsPlayerRef()) {
            return false;
        }
        a_actor->InitInventoryIfRequired();
        a_actor->RemoveOutfitItems(nullptr);
        npc->SetDefaultOutfit(a_outfit);
        npc->SetSleepOutfit(a_sleep);
        // Runtime outfit forms have temporary FF FormIDs: never save them.
        npc->RemoveChange(RE::TESNPC::ChangeFlags::kDefaultOutfit);
        npc->RemoveChange(RE::TESNPC::ChangeFlags::kSleepOutfit);
        if (!a_outfit) {
            return true;
        }
        auto* inventory = a_actor->GetInventoryChanges();
        if (!inventory) {
            return false;
        }
        inventory->InitOutfitItems(a_outfit, a_actor->GetLevel());
        const auto outfitId = a_outfit->GetFormID();
        std::vector<std::pair<RE::TESBoundObject*, RE::ExtraDataList*>> wear;
        if (inventory->entryList) {
            for (auto* entry : *inventory->entryList) {
                if (!entry || !entry->object || !entry->extraLists) {
                    continue;
                }
                for (auto* extra : *entry->extraLists) {
                    auto* tag = extra ? extra->GetByType<RE::ExtraOutfitItem>() : nullptr;
                    if (tag && tag->id == outfitId) {
                        wear.emplace_back(entry->object, extra);
                    }
                }
            }
        }
        if (auto* equip = RE::ActorEquipManager::GetSingleton(); equip && !a_actor->IsDisabled()) {
            for (const auto& [object, extra] : wear) {
                equip->EquipObject(a_actor, object, extra, 1, nullptr, !a_now, false, false, a_now);
            }
        }
        logger::info("DovahHub: wardrobe dressed {:08X} in outfit {:08X} ({} of {} item(s) made)", a_actor->GetFormID(), outfitId,
                     wear.size(), a_outfit->outfitItems.size());
        return true;
    }

    // --- Wigs. A wig is hair-slot armour that goes into the runtime outfit with the rest, so it's
    // made, worn and remade like any outfit piece and never sits in their inventory. Headgear wins:
    // if anything the outfit gives shares a slot with the wig, the wig is left out. ---
    std::uint32_t WardrobeSlotsOf(RE::TESForm* a_form, int a_depth = 0)
    {
        if (!a_form || a_depth > 4) {
            return 0;
        }
        if (auto* armor = a_form->As<RE::TESObjectARMO>()) {
            return static_cast<std::uint32_t>(armor->bipedModelData.bipedObjectSlots.underlying());
        }
        std::uint32_t slots = 0;
        if (auto* list = a_form->As<RE::TESLevItem>()) {
            for (const auto& entry : list->entries) {
                slots |= WardrobeSlotsOf(entry.form, a_depth + 1);
            }
        }
        return slots;
    }

    RE::TESObjectARMO* WardrobeWigFor(const std::string& a_person)
    {
        const auto it = g_wardrobe.wigs.find(a_person);
        auto* form = it != g_wardrobe.wigs.end() ? FormFromKey(it->second.key) : nullptr;
        return form ? form->As<RE::TESObjectARMO>() : nullptr;
    }

    // Tailor's EnsureArmorAddonRace: a wig made for other races gets this
    // NPC's race added to its best addon, in memory only, so it still shows.
    void WardrobeFitWig(RE::TESObjectARMO* a_wig, RE::TESNPC* a_npc)
    {
        auto* race = a_npc ? a_npc->GetRace() : nullptr;
        if (!a_wig || !race || a_wig->GetArmorAddon(race)) {
            return;
        }
        const auto sex = static_cast<std::uint32_t>(a_npc->GetSex()) == 1 ? 1u : 0u;
        RE::TESObjectARMA* best = nullptr;
        for (auto* addon : a_wig->armorAddons) {
            const char* model = addon ? addon->bipedModels[sex].GetModel() : nullptr;
            if (model && *model && (!best || addon->additionalRaces.size() > best->additionalRaces.size())) {
                best = addon;
            }
        }
        if (best) {
            best->additionalRaces.push_back(race);
            logger::info("DovahHub: wardrobe: wig {:08X} fitted to race {:08X}", a_wig->GetFormID(), race->GetFormID());
        }
    }

    void WardrobeAddWig(RE::Actor* a_actor, std::vector<RE::TESForm*>& a_forms)
    {
        auto* wig = WardrobeWigFor(FormKey(a_actor));
        if (!wig) {
            return;
        }
        std::uint32_t covered = 0;
        for (auto* form : a_forms) {
            covered |= WardrobeSlotsOf(form);
        }
        const auto wigSlots = WardrobeSlotsOf(wig);
        if ((covered & wigSlots) != 0) {
            logger::info("DovahHub: wardrobe: {:08X}'s wig stays off under their headgear", a_actor->GetFormID());
            return;
        }
        WardrobeFitWig(wig, a_actor->GetActorBase());
        a_forms.push_back(wig);
    }

    // Dresses the actor in these records (armour or leveled lists) through their own pair of
    // runtime outfits (the worn one is never edited in place). a_sleep null = same outfit asleep.
    bool WardrobeDressInForms(RE::Actor* a_actor, const std::vector<RE::TESForm*>& a_forms, RE::BGSOutfit* a_sleep, bool a_now)
    {
        auto& pair = g_wardrobeOutfitForms[a_actor->GetFormID()];
        auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::BGSOutfit>();
        for (auto& form : pair) {
            if (!form && factory) {
                form = factory->Create();
            }
        }
        if (!pair[0] || !pair[1]) {
            return false;
        }
        auto* npc = a_actor->GetActorBase();
        auto* next = npc && npc->defaultOutfit == pair[0] ? pair[1] : pair[0];
        next->outfitItems.clear();
        for (auto* form : a_forms) {
            next->outfitItems.push_back(form);
        }
        return WardrobeDress(a_actor, next, a_sleep ? a_sleep : next, a_now);
    }

    // These armour records, plus their wig.
    bool WardrobeDressInItems(RE::Actor* a_actor, const std::vector<std::string>& a_keys, bool a_now, std::string* a_missing)
    {
        std::vector<RE::TESForm*> forms;
        for (const auto& key : a_keys) {
            auto* armor = FormFromKey(key);
            if (armor && armor->Is(RE::FormType::Armor)) {
                forms.push_back(armor);
            } else if (a_missing) {
                *a_missing += (a_missing->empty() ? "" : ", ") + key;
            }
        }
        WardrobeAddWig(a_actor, forms);
        return WardrobeDressInForms(a_actor, forms, nullptr, a_now);
    }

    bool WardrobeRestoreOriginal(RE::Actor* a_actor);  // below

    // Their own outfit -- with their wig, when they have one, through a
    // runtime copy of it (their own sleep outfit is kept for bed).
    bool WardrobeDressOwn(RE::Actor* a_actor)
    {
        auto* npc = a_actor->GetActorBase();
        if (!npc || !WardrobeWigFor(FormKey(a_actor))) {
            return WardrobeRestoreOriginal(a_actor);
        }
        const auto it = g_originalOutfits.find(npc->GetFormID());
        if (it == g_originalOutfits.end()) {
            return false;
        }
        std::vector<RE::TESForm*> forms;
        if (it->second.first) {
            for (auto* form : it->second.first->outfitItems) {
                if (form) {
                    forms.push_back(form);
                }
            }
        }
        WardrobeAddWig(a_actor, forms);
        return WardrobeDressInForms(a_actor, forms, it->second.second, false);
    }

    // --- Hair colour (as Tailor's RetintActorHair). Every hair-tint material on the actor gets a
    // per-actor copy with the colour set: the engine shares hair materials by content, so editing
    // one in place would recolour everyone with that hair. The copy goes through
    // SetMaterial(.., false), which files it in the engine's material cache; ours is freed unless
    // adopted. The NPC record isn't touched, so nothing reaches the save; the colour is reapplied
    // whenever their 3D is rebuilt (after dressing and on cell attach, at 1, 5 and 12 s). A wig
    // without a chosen colour takes their natural hair colour. ---
    bool RetintHairGeometry(RE::BSGeometry* a_geometry, const RE::NiColor& a_colour)
    {
        auto* shader = a_geometry ? a_geometry->lightingShaderProp_cast() : nullptr;
        if (!shader || !shader->material || shader->material->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint) {
            return false;
        }
        auto* old = static_cast<RE::BSLightingShaderMaterialHairTint*>(shader->material);
        if (old->tintColor == a_colour) {
            return false;
        }
        auto* copy = static_cast<RE::BSLightingShaderMaterialHairTint*>(old->Create());
        if (!copy) {
            return false;
        }
        copy->CopyMembers(old);
        copy->tintColor = a_colour;
        shader->SetMaterial(copy, false);
        if (shader->material != copy) {
            delete copy;
        }
        return true;
    }

    bool WardrobeHairTint(RE::Actor* a_actor, RE::NiColor& a_out)
    {
        const auto person = FormKey(a_actor);
        std::uint32_t rgb = 0;
        if (const auto it = g_wardrobe.hair.find(person); it != g_wardrobe.hair.end()) {
            rgb = it->second;
        } else {
            auto* npc = a_actor->GetActorBase();
            if (!npc || !npc->headRelatedData || !npc->headRelatedData->hairColor) {
                return false;
            }
            const auto& c = npc->headRelatedData->hairColor->color;
            rgb = (static_cast<std::uint32_t>(c.red) << 16) | (static_cast<std::uint32_t>(c.green) << 8) | c.blue;
        }
        // Hair tints are byte / 128 (Tailor).
        a_out.red = static_cast<float>((rgb >> 16) & 0xFF) / 128.0f;
        a_out.green = static_cast<float>((rgb >> 8) & 0xFF) / 128.0f;
        a_out.blue = static_cast<float>(rgb & 0xFF) / 128.0f;
        return true;
    }

    void WardrobeRetintHair(RE::Actor* a_actor)
    {
        auto* root = a_actor && a_actor->Is3DLoaded() ? a_actor->Get3D() : nullptr;
        RE::NiColor colour;
        if (!root || !WardrobeHairTint(a_actor, colour)) {
            return;
        }
        int changed = 0;
        RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geometry) {
            changed += RetintHairGeometry(a_geometry, colour) ? 1 : 0;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (changed > 0) {
            logger::info("DovahHub: wardrobe: {:08X} hair retinted ({} material(s))", a_actor->GetFormID(), changed);
        }
    }

    std::unordered_map<RE::FormID, std::uint32_t> g_hairRetintGeneration;  // main thread

    void QueueHairRetint(RE::Actor* a_actor, std::initializer_list<int> a_seconds)
    {
        const auto handle = a_actor->GetHandle();
        const auto id = a_actor->GetFormID();
        const auto generation = ++g_hairRetintGeneration[id];
        const auto loadGeneration = g_wardrobeGeneration.load();
        for (const int seconds : a_seconds) {
            std::thread([handle, id, generation, loadGeneration, seconds]() {
                std::this_thread::sleep_for(std::chrono::seconds(seconds));
                SKSE::GetTaskInterface()->AddTask([handle, id, generation, loadGeneration]() {
                    if (loadGeneration != g_wardrobeGeneration.load() || g_hairRetintGeneration[id] != generation) {
                        return;
                    }
                    if (auto actor = handle.get()) {
                        WardrobeRetintHair(actor.get());
                    }
                });
            }).detach();
        }
    }

    bool WardrobeWantsRetint(const std::string& a_person)
    {
        return g_wardrobe.hair.contains(a_person) || g_wardrobe.wigs.contains(a_person);
    }

    bool WardrobeRestoreOriginal(RE::Actor* a_actor)
    {
        auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!npc) {
            return false;
        }
        const auto it = g_originalOutfits.find(npc->GetFormID());
        if (it == g_originalOutfits.end()) {
            return false;
        }
        // Already in it: nothing to undo (and whatever they were given stays on).
        if (npc->defaultOutfit == it->second.first && npc->sleepOutfit == it->second.second) {
            return true;
        }
        return WardrobeDress(a_actor, it->second.first, it->second.second, false);
    }

    // Bed only once the engine confirms actual sleep (intending to sleep or waiting for the
    // animation isn't sleep). Otherwise the location type decides: player house = home; city,
    // town, settlement, dwelling or inn = town; anywhere else = adventuring.
    int WardrobeSituationOf(RE::Actor* a_actor)
    {
        if (a_actor->AsActorState()->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping) {
            return kWardrobeSleep;
        }
        bool town = false;
        // A bedroom can be a dwelling inside a player-house location. Home wins
        // over Town anywhere in the bounded parent chain.
        auto* location = a_actor->GetCurrentLocation();
        for (int depth = 0; location && depth < 8; ++depth, location = location->parentLoc) {
            if (g_kwPlayerHouse && location->HasKeyword(g_kwPlayerHouse)) return kWardrobeHome;
            for (auto* keyword : g_kwTownish) town |= location->HasKeyword(keyword);
        }
        return town ? kWardrobeTown : kWardrobeAdventuring;
    }

    // The outfit for that situation: its own slot, else their usual, else
    // (0) their own outfit.
    int WardrobeResolve(const std::string& a_person, int a_situation)
    {
        if (const auto it = g_wardrobe.situations.find(a_person); it != g_wardrobe.situations.end()) {
            const int slot = it->second[a_situation];
            if (slot < 0) {
                return 0;
            }
            if (slot > 0 && WardrobeOutfitById(slot)) {
                return slot;
            }
        }
        const auto it = g_wardrobe.assignments.find(a_person);
        return it != g_wardrobe.assignments.end() && WardrobeOutfitById(it->second) ? it->second : 0;
    }

    // What they should wear where they are now (their own outfit when the
    // wardrobe has nothing for them).
    // kMsgOutfitChanged to every plugin listening to "DovahHub".
    // a_reason: what dressed them, "wardrobe" (the Wardrobe tab), "situation" (they moved), "load", "attach"
    // (their cell loaded) or "api" (another mod).
    void DispatchOutfitChanged(const std::string& a_actor, int a_outfit, int a_situation, const char* a_reason)
    {
        static constexpr const char* kNames[] = { "everyday", "town", "home", "bed" };
        const nlohmann::json message{ { "actor", a_actor }, { "outfit", (std::max)(0, a_outfit) },
                                      { "situation", kNames[std::clamp(a_situation, 0, 3)] }, { "reason", a_reason } };
        DovahHub::ModuleHost::Dispatch(DOVAHHUB_API::kMsgOutfitChanged, message.dump());
    }

    // The player's: the same message, with which of the player's own outfits went on.
    void DispatchPlayerOutfitChanged(int a_situation, const char* a_reason)
    {
        static constexpr const char* kNames[] = { "everyday", "town", "home", "bed" };
        const auto worn = DovahHub::PlayerOutfits::LastWorn();
        const nlohmann::json message{ { "actor", "player" }, { "outfit", 0 }, { "situation", kNames[std::clamp(a_situation, 0, 3)] },
                                      { "reason", a_reason }, { "playerOutfit", worn.id }, { "name", worn.name },
                                      { "how", worn.automatic ? "automatic" : "manual" } };
        DovahHub::ModuleHost::Dispatch(DOVAHHUB_API::kMsgOutfitChanged, message.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    }

    bool WardrobeApplyAssigned(RE::Actor* a_actor, bool a_now, const char* a_reason = "wardrobe")
    {
        const int situation = WardrobeSituationOf(a_actor);
        const int id = WardrobeResolve(FormKey(a_actor), situation);
        g_wardrobePreviewing.erase(a_actor->GetFormID());
        g_wardrobeWorn[a_actor->GetFormID()] = { situation, id };
        const auto person = FormKey(a_actor);
        if (WardrobeWantsRetint(person) && a_actor->Is3DLoaded()) {
            QueueHairRetint(a_actor, { 1, 5, 12 });
        }
        const auto* outfit = id > 0 ? WardrobeOutfitById(id) : nullptr;
        DispatchOutfitChanged(person, outfit ? id : 0, situation, a_reason);
        if (!outfit) {
            return WardrobeDressOwn(a_actor);
        }
        std::vector<std::string> keys;
        for (const auto& item : outfit->items) {
            keys.push_back(item.key);
        }
        std::string missing;
        const bool ok = WardrobeDressInItems(a_actor, keys, a_now, &missing);
        if (!missing.empty()) {
            logger::warn("DovahHub: wardrobe outfit '{}' has items not in this game: {}", outfit->name, missing);
        }
        return ok;
    }

    // Who has a re-dress on its way. After a load the queued re-dress and the situation poll
    // could both dress the same person; the poll leaves anyone in here alone, and only one
    // re-dress is queued per person.
    std::mutex g_wardrobePendingMutex;
    std::unordered_set<RE::FormID> g_wardrobePending;

    bool WardrobeReapplyPending(RE::FormID a_id)
    {
        const std::lock_guard lock{ g_wardrobePendingMutex };
        return g_wardrobePending.contains(a_id);
    }

    void ScheduleWardrobeReapply(RE::ActorHandle a_handle, RE::FormID a_id, std::chrono::milliseconds a_delay, int a_tries,
                                 std::uint64_t a_generation, const char* a_reason)
    {
        std::thread([a_handle, a_id, a_delay, a_tries, a_generation, a_reason]() {
            std::this_thread::sleep_for(a_delay);
            SKSE::GetTaskInterface()->AddTask([a_handle, a_id, a_tries, a_generation, a_reason]() {
                if (a_generation != g_wardrobeGeneration.load()) {
                    return;  // a load since: the set was cleared
                }
                const auto done = [a_id]() {
                    const std::lock_guard lock{ g_wardrobePendingMutex };
                    g_wardrobePending.erase(a_id);
                };
                auto actor = a_handle.get();
                if (!actor) {
                    done();
                    return;
                }
                if (!actor->Is3DLoaded()) {
                    if (a_tries > 0) {
                        ScheduleWardrobeReapply(a_handle, a_id, std::chrono::milliseconds(100), a_tries - 1, a_generation, a_reason);
                    } else {
                        done();
                    }
                    return;
                }
                done();
                WardrobeApplyAssigned(actor.get(), false, a_reason);
            });
        }).detach();
    }

    // Re-dresses an assigned actor once their 3D is loaded: a_delay first, then every 100 ms for
    // up to 20 s. Real time, since a task queued from a task can run in the same frame. Nothing
    // is queued if one is already on its way.
    // a_reason is a string literal ("load", "attach"): it outlives the queued task.
    void QueueWardrobeReapply(RE::Actor* a_actor, std::chrono::milliseconds a_delay, const char* a_reason, int a_tries = 200)
    {
        if (!a_actor) {
            return;
        }
        const auto id = a_actor->GetFormID();
        {
            const std::lock_guard lock{ g_wardrobePendingMutex };
            if (!g_wardrobePending.insert(id).second) {
                return;
            }
        }
        ScheduleWardrobeReapply(a_actor->GetHandle(), id, a_delay, a_tries, g_wardrobeGeneration.load(), a_reason);
    }

    std::atomic<int> g_wardrobeStagger{ 0 };
    std::atomic<std::int64_t> g_wardrobeStaggerAt{ 0 };

    std::chrono::milliseconds NextWardrobeStagger()
    {
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (now - g_wardrobeStaggerAt.exchange(now) > 2000) {
            g_wardrobeStagger = 0;
        }
        return std::chrono::milliseconds(50 * g_wardrobeStagger++);
    }

    class WardrobeCellSink final : public RE::BSTEventSink<RE::TESCellAttachDetachEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::TESCellAttachDetachEvent* a_event,
                                              RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override
        {
            if (!a_event || !a_event->attached || !a_event->reference) {
                return RE::BSEventNotifyControl::kContinue;
            }
            auto* actor = a_event->reference->As<RE::Actor>();
            if (!actor || actor->IsPlayerRef()) {
                return RE::BSEventNotifyControl::kContinue;
            }
            bool assigned = false;
            {
                const std::lock_guard lock{ g_wardrobeAssignedMutex };
                assigned = g_wardrobeAssigned.contains(actor->GetFormID());
            }
            if (assigned) {
                QueueWardrobeReapply(actor, NextWardrobeStagger(), "attach");
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void SendWardrobeState(Host::View::ViewHandle a_view = Host::View::INVALID_VIEW_HANDLE);  // below

    // A few times a second, anyone with situational outfits whose situation (or outfit for it)
    // changed is re-dressed, one per pass so several at once are spaced out. Not in combat, not
    // while previewed, not while paused.
    void WardrobePollSituations()
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->GameIsPaused() || g_wardrobeSituational.empty()) {
            return;
        }
        for (const auto id : g_wardrobeSituational) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor || actor->IsPlayerRef() || !actor->Is3DLoaded() || actor->IsDead() || actor->IsDisabled() ||
                actor->IsInCombat() || g_wardrobePreviewing.contains(id) || WardrobeReapplyPending(id)) {
                continue;
            }
            const int situation = WardrobeSituationOf(actor);
            const int outfit = WardrobeResolve(FormKey(actor), situation);
            const auto worn = g_wardrobeWorn.find(id);
            if (worn != g_wardrobeWorn.end() && worn->second.first == situation && worn->second.second == outfit) {
                continue;
            }
            const char* name = actor->GetDisplayFullName();
            logger::info("DovahHub: wardrobe: {} ({:08X}) is now {}; dressing them in {}", name ? name : "?", id,
                         kWardrobeSituationNames[situation], outfit > 0 ? WardrobeOutfitById(outfit)->name : std::string("their own outfit"));
            WardrobeApplyAssigned(actor, false, "situation");
            SendWardrobeState();
            return;
        }
    }

    // The player's automatic outfits, same situations as companions. Not while paused or open,
    // except as the sleep menu opens in bed (so bed clothes go on before sleeping).
    void PlayerAutoOutfitAnnounce(bool ok, const std::string& message)
    {
        if (auto* player = ok ? RE::PlayerCharacter::GetSingleton() : nullptr) {
            DispatchPlayerOutfitChanged(WardrobeSituationOf(player), "situation");
        }
        RE::SendHUDMessage::ShowHUDMessage(DovahHub::NativeText::Text(message).c_str());
        if (!ok) logger::info("DovahHub: {}", message);
        if (g_viewApi && g_viewApi->IsValid(g_view)) SendPlayerOutfitState();
    }
    void PlayerAutoOutfitTick(bool sleepMenu)
    {
        auto* ui = RE::UI::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!g_saveReady.load() || !ui || !player || !player->Is3DLoaded() || g_isOpen || g_closePending) return;
        const auto sleepState = player->AsActorState()->GetSitSleepState();
        const bool bedMenu = (sleepMenu || ui->IsMenuOpen(RE::SleepWaitMenu::MENU_NAME)) &&
            (sleepState == RE::SIT_SLEEP_STATE::kIsSleeping || sleepState == RE::SIT_SLEEP_STATE::kWantToSleep ||
             sleepState == RE::SIT_SLEEP_STATE::kWaitingForSleepAnim);
        // Keep retrying a busy inventory while the bed menu is paused. Waiting
        // with T and other paused menus never count as going to bed.
        if (!bedMenu && ui->GameIsPaused()) return;
        DovahHub::PlayerOutfits::Tick(bedMenu ? static_cast<int>(kWardrobeSleep) : WardrobeSituationOf(player), PlayerOutfitInventoryBusy, PlayerAutoOutfitAnnounce);
    }

    void StartWardrobePoll()
    {
        static std::atomic<bool> pending{ false };
        std::thread([]() {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                if (pending.exchange(true)) {
                    continue;
                }
                SKSE::GetTaskInterface()->AddTask([]() {
                    pending = false;
                    WardrobePollSituations();
                    PlayerAutoOutfitTick(false);
                    SeenPeopleTick();
                });
            }
        }).detach();
    }

    void WardrobeOnDataLoaded()
    {
        CaptureOriginalOutfits();
        // The wardrobe is read when a save loads, not here.
        g_wardrobeLoaded = false;
        g_wardrobe = {};
        // LocTypePlayerHouse; LocTypeCity, LocTypeTown, LocTypeSettlement, LocTypeDwelling, LocTypeInn.
        const auto keyword = [](RE::FormID a_id, std::string_view a_editorId) -> RE::BGSKeyword* {
            auto* form = RE::TESForm::LookupByID<RE::BGSKeyword>(a_id);
            const char* editorId = form ? form->GetFormEditorID() : nullptr;
            if (!form || !editorId || a_editorId != editorId) {
                logger::warn("DovahHub: wardrobe: keyword {:08X} isn't {} ({}); that situation won't be recognised", a_id, a_editorId,
                             editorId ? editorId : "missing");
                return nullptr;
            }
            return form;
        };
        g_kwPlayerHouse = keyword(0x000FC1A3, "LocTypePlayerHouse");
        g_kwTownish.clear();
        for (const auto& [id, editorId] : { std::pair<RE::FormID, std::string_view>{ 0x00013168, "LocTypeCity" },
                                            { 0x00013166, "LocTypeTown" },
                                            { 0x00013167, "LocTypeSettlement" },
                                            { 0x000130DC, "LocTypeDwelling" },
                                            { 0x0001CB87, "LocTypeInn" } }) {
            if (auto* form = keyword(id, editorId)) {
                g_kwTownish.push_back(form);
            }
        }
        logger::info("DovahHub: wardrobe situations: player house {}, {} town keyword(s)", g_kwPlayerHouse ? "found" : "missing", g_kwTownish.size());
        StartWardrobePoll();
        static WardrobeCellSink sink;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESCellAttachDetachEvent>(&sink);
            logger::info("DovahHub: wardrobe cell sink registered");
        }
    }

    void WardrobeOnGameLoad()
    {
        ++g_wardrobeGeneration;
        {
            const std::lock_guard lock{ g_wardrobePendingMutex };
            g_wardrobePending.clear();
        }
        g_wardrobeOutfitForms.clear();
        g_wardrobeWorn.clear();
        g_wardrobePreviewing.clear();
        LoadWardrobe();
        RebuildWardrobeAssigned();
        const auto people = WardrobePeople();
        std::size_t queued = 0;
        for (const auto& person : people) {
            auto* form = FormFromKey(person);
            auto* actor = form ? form->As<RE::Actor>() : nullptr;
            if (actor && actor->Is3DLoaded()) {
                QueueWardrobeReapply(actor, std::chrono::milliseconds(500) + NextWardrobeStagger(), "load");
                ++queued;
            }
        }
        logger::info("DovahHub: wardrobe after load: {} of {} assigned NPC(s) nearby re-dressed", queued, people.size());
    }

    // --- The page's side. ---
    struct ArmorIndexEntry
    {
        RE::TESObjectARMO* armor;
        std::string lower;
    };
    std::vector<ArmorIndexEntry> g_armorIndex;
    std::map<std::string, std::uint32_t> g_wardrobeNaturalHair;  // main thread

    void ClearCharacterFileState()
    {
        g_portraitMap.clear();
        g_noteMap.clear();
        g_personPrefs.clear();
        g_customRanks.clear();
        g_rankOrder.clear();
        g_autoPortraits.clear();
        g_autoPortraitsListed = false;

        g_wardrobeLoaded = false;
        g_wardrobe = {};
        ++g_wardrobeGeneration;
        {
            const std::lock_guard lock{ g_wardrobePendingMutex };
            g_wardrobePending.clear();
        }
        g_wardrobeOutfitForms.clear();
        g_wardrobeWorn.clear();
        g_wardrobePreviewing.clear();
        g_wardrobeSituational.clear();
        g_wardrobeNaturalHair.clear();
        {
            const std::lock_guard lock{ g_wardrobeAssignedMutex };
            g_wardrobeAssigned.clear();
        }
    }

    void OnWebImportLegacyChoices(const char*)
    {
        const auto generation = g_characterGeneration.load();
        SKSE::GetTaskInterface()->AddTask([generation] {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            const auto read = [](const std::filesystem::path& path) {
                std::ifstream file(path, std::ios::binary);
                std::string text;
                char c;
                while (text.size() <= kMaxChoicesBytes && file.get(c)) text += c;
                return text.size() <= kMaxChoicesBytes ? text : std::string{};
            };
            const auto wardrobe = read(WardrobePath());
            const auto parsed = nlohmann::json::parse(wardrobe, nullptr, false);
            const auto ranks = read(GetPortraitDirectory() / "ranks.txt");
            // Merged into what the save already has; the save's own choices win (CharacterChoices.h).
            const auto merged = DovahHub::CharacterChoices::MergeLegacy(SaveChoices(), { parsed.is_object() ? parsed.dump() : "{}", ranks });
            const auto imported = DovahHub::CharacterChoices::Encode(merged.state);
            DovahHub::CharacterChoices::State choices;
            if (!imported || !DovahHub::CharacterChoices::Decode(*imported, 1, choices)) {
                logger::warn("DovahHub: older choices not imported: the merged choices are invalid or over {} bytes", DovahHub::CharacterChoices::MaxBytes);
                g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubLegacyChoicesResult(\"Older choices are invalid or too large; nothing imported.\");");
                return;
            }
            {
                const std::lock_guard lock{ g_saveChoicesMutex };
                g_saveWardrobe = std::move(choices.wardrobe);
                g_saveRanks = std::move(choices.ranks);
            }
            LoadPersonPrefs();
            WardrobeOnGameLoad();
            logger::info("DovahHub: older choices merged into this save: {} outfit(s), {} person(s), {} custom rank(s) added; the save's own choices kept",
                         merged.outfits, merged.people, merged.ranks);
            const auto message = merged.outfits + merged.people + merged.ranks == 0
                ? std::string("Nothing new to import: this save already has those choices.")
                : Ui("Added {0} outfit(s), choices for {1} person(s) and {2} custom rank(s). This save's own choices were kept. Save the game to keep them.",
                              merged.outfits, merged.people, merged.ranks);
            g_viewApi->ExecuteJavaScript(g_view, ("window.dovahhubLegacyChoicesResult(" + EscapeJavaScriptString(message) + ");").c_str());
        });
    }

    std::string ArmorTypeName(RE::TESObjectARMO* a_armor)
    {
        return a_armor->IsHeavyArmor() ? "heavy" : a_armor->IsLightArmor() ? "light" : "clothing";
    }

    bool PlayerOutfitInventoryBusy()
    {
        const auto lock=ReadPlayerExtraLock();
        return lock && (lock->readers!=0 || lock->writeLocked);
    }
    void SendPlayerOutfitState()
    {
        if(!g_viewApi || !g_viewApi->IsValid(g_view))return;
        auto data=DovahHub::PlayerOutfits::Snapshot(PlayerOutfitInventoryBusy);
        if(auto* player=RE::PlayerCharacter::GetSingleton(); player && player->Is3DLoaded() && data.contains("auto")) data["auto"]["situation"]=WardrobeSituationOf(player);
        // Inventory busy: read it again shortly (a few times) rather than leave the page waiting.
        static std::atomic<int> retries{ 0 };
        if (data.value("available", false)) retries = 0;
        else if (data.value("reason", std::string{}) == "lock" && retries.fetch_add(1) < 4) {
            std::thread([]() { std::this_thread::sleep_for(std::chrono::milliseconds(400)); SKSE::GetTaskInterface()->AddTask([]() { SendPlayerOutfitState(); }); }).detach();
        }
        const auto script="window.dovahhubSetPlayerOutfits && window.dovahhubSetPlayerOutfits("+data.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
        g_viewApi->ExecuteJavaScript(g_view,script.c_str());
    }
    void PlayerOutfitResult(bool ok,const std::string& message)
    {
        if(!g_viewApi || !g_viewApi->IsValid(g_view))return;
        const nlohmann::json result={{"ok",ok},{"message",message},{"epoch",DovahHub::PlayerOutfits::Epoch()}};
        const auto script="window.dovahhubPlayerOutfitResult && window.dovahhubPlayerOutfitResult("+result.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
        g_viewApi->ExecuteJavaScript(g_view,script.c_str());
        SendPlayerOutfitState();
        if(!PlayerOutfitInventoryBusy()) {RefreshInventory(g_view);RefreshCharacter(g_view);}
    }
    void OnWebPlayerOutfitsGet(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([](){SendPlayerOutfitState();});
    }
    // An equip that finished: the player was re-dressed.
    void PlayerOutfitEquipResultFrom(bool ok,const std::string& message,const char* reason)
    {
        if(auto* player=ok ? RE::PlayerCharacter::GetSingleton() : nullptr) DispatchPlayerOutfitChanged(WardrobeSituationOf(player),reason);
        PlayerOutfitResult(ok,message);
    }
    void PlayerOutfitEquipResult(bool ok,const std::string& message){PlayerOutfitEquipResultFrom(ok,message,"wardrobe");}
    void OnWebPlayerOutfitChange(const char* payload)
    {
        const std::string request=payload ? payload : "";
        const bool equip=ExtractJsonStringField(payload,"action")=="equip";
        SKSE::GetTaskInterface()->AddTask([request,equip](){DovahHub::PlayerOutfits::Change(request,PlayerOutfitInventoryBusy,equip ? PlayerOutfitEquipResult : PlayerOutfitResult);});
    }

    void SendWardrobeState(Host::View::ViewHandle a_view)
    {
        const auto view = a_view == Host::View::INVALID_VIEW_HANDLE ? g_view : a_view;
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            return;
        }
        nlohmann::json state;
        state["outfits"] = nlohmann::json::array();
        for (const auto& outfit : g_wardrobe.outfits) {
            nlohmann::json items = nlohmann::json::array();
            for (const auto& item : outfit.items) {
                items.push_back({ { "key", item.key }, { "name", item.name }, { "present", FormFromKey(item.key) != nullptr } });
            }
            state["outfits"].push_back({ { "id", outfit.id }, { "name", outfit.name }, { "items", items } });
        }
        state["assignments"] = nlohmann::json::object();
        for (const auto& [person, id] : g_wardrobe.assignments) {
            state["assignments"][person] = id;
        }
        state["situations"] = nlohmann::json::object();
        for (const auto& [person, ids] : g_wardrobe.situations) {
            state["situations"][person] = ids;
        }
        state["wigs"] = nlohmann::json::object();
        for (const auto& [person, wig] : g_wardrobe.wigs) {
            state["wigs"][person] = { { "key", wig.key }, { "name", wig.name }, { "present", FormFromKey(wig.key) != nullptr } };
        }
        state["hair"] = nlohmann::json::object();
        for (const auto& [person, colour] : g_wardrobe.hair) {
            state["hair"][person] = colour;
        }
        // Natural hair colours of the people asked about (the editor's "Natural" swatch).
        state["natural"] = nlohmann::json::object();
        for (const auto& [person, colour] : g_wardrobeNaturalHair) {
            state["natural"][person] = colour;
        }
        // What each dressed person is wearing now, and why.
        state["worn"] = nlohmann::json::object();
        for (const auto& [id, worn] : g_wardrobeWorn) {
            if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                state["worn"][FormKey(actor)] = { { "situation", kWardrobeSituationNames[worn.first] }, { "id", worn.second } };
            }
        }
        const std::string script = "window.dovahhubSetWardrobe && window.dovahhubSetWardrobe(" + state.dump() + ");";
        g_viewApi->ExecuteJavaScript(view, script.c_str());
    }

    // Once a re-dress has finished. The game builds each piece's 3D in the background after the
    // equip, so a view taken too soon catches them half dressed. Every 150 ms (up to 5 s) check
    // that each worn armour piece has its 3D on the biped (partClone), then tell the page to
    // retake the view.
    bool WardrobeDressSettled(RE::Actor* a_actor)
    {
        const auto& biped = a_actor ? a_actor->GetBiped(false) : RE::BSTSmartPointer<RE::BipedAnim>{};
        if (!biped || !a_actor->Is3DLoaded()) {
            return false;
        }
        const auto worn = a_actor->GetInventory([](RE::TESBoundObject& a_object) { return a_object.IsArmor(); });
        for (const auto& [object, entry] : worn) {
            if (!entry.second || !(entry.second->IsWorn(false) || entry.second->IsWorn(true))) {
                continue;
            }
            bool drawn = false;
            for (const auto& part : biped->objects) {
                if (part.item == object && part.partClone) {
                    drawn = true;
                    break;
                }
            }
            if (!drawn) {
                return false;
            }
        }
        return true;
    }

    void NotifyWhenDressed(RE::ActorHandle a_handle, int a_tries = 34)
    {
        std::thread([a_handle, a_tries]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            SKSE::GetTaskInterface()->AddTask([a_handle, a_tries]() {
                auto actor = a_handle.get();
                if (!actor) {
                    return;
                }
                if (!WardrobeDressSettled(actor.get()) && a_tries > 0) {
                    NotifyWhenDressed(a_handle, a_tries - 1);
                    return;
                }
                if (g_isOpen && g_viewApi && g_viewApi->IsValid(g_view)) {
                    const std::string script = std::format("window.dovahhubWardrobeDressed && window.dovahhubWardrobeDressed({{\"refId\":{}}});",
                                                           actor->GetFormID());
                    g_viewApi->ExecuteJavaScript(g_view, script.c_str());
                }
            });
        }).detach();
    }

    void SendWardrobeResult(bool a_ok, const std::string& a_message)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        const nlohmann::json result{ { "ok", a_ok }, { "message", a_message } };
        const std::string script = "window.dovahhubWardrobeResult && window.dovahhubWardrobeResult(" + result.dump() + ");";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // Page: {refId?}. The state, with that person's natural hair colour.
    void OnWebWardrobeGet(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        SKSE::GetTaskInterface()->AddTask([refId]() {
            if (!g_wardrobeLoaded) {
                LoadWardrobe();
            }
            auto* actor = refId >= 1.0 ? RE::TESForm::LookupByID<RE::Actor>(static_cast<RE::FormID>(refId)) : nullptr;
            auto* npc = actor ? actor->GetActorBase() : nullptr;
            if (npc && npc->headRelatedData && npc->headRelatedData->hairColor) {
                const auto& c = npc->headRelatedData->hairColor->color;
                g_wardrobeNaturalHair[FormKey(actor)] = (static_cast<std::uint32_t>(c.red) << 16) | (static_cast<std::uint32_t>(c.green) << 8) | c.blue;
            }
            SendWardrobeState();
        });
    }

    // Page: {q}. Up to 150 playable, named armour records whose name or
    // plugin contains q, by name.
    void OnWebWardrobeSearch(const char* a_payload)
    {
        // {wigs: true}: only hair-slot pieces that aren't helmets or bodies.
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        const bool wigs = request.is_object() && request.value("wigs", false);
        std::string query = ExtractJsonStringField(a_payload, "q");
        std::transform(query.begin(), query.end(), query.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        SKSE::GetTaskInterface()->AddTask([query, wigs]() {
            if (g_armorIndex.empty()) {
                if (auto* data = RE::TESDataHandler::GetSingleton()) {
                    for (auto* armor : data->GetFormArray<RE::TESObjectARMO>()) {
                        if (!armor || IsBodyArmor(armor)) {
                            continue;
                        }
                        const char* name = armor->GetName();
                        if (!name || !*name) {
                            continue;
                        }
                        auto* file = armor->GetFile(0);
                        std::string lower = std::string(name) + " " + (file ? std::string(file->GetFilename()) : std::string());
                        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        g_armorIndex.push_back({ armor, std::move(lower) });
                    }
                    std::sort(g_armorIndex.begin(), g_armorIndex.end(), [](const auto& a, const auto& b) { return a.lower < b.lower; });
                    logger::info("DovahHub: wardrobe indexed {} playable armour record(s)", g_armorIndex.size());
                }
            }
            nlohmann::json items = nlohmann::json::array();
            std::size_t total = 0;
            if (!query.empty()) {
                for (const auto& entry : g_armorIndex) {
                    if (entry.lower.find(query) == std::string::npos) {
                        continue;
                    }
                    if (wigs) {
                        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
                        const auto& slots = entry.armor->bipedModelData.bipedObjectSlots;
                        if (!slots.any(Slot::kHair) || slots.any(Slot::kHead, Slot::kBody)) {
                            continue;
                        }
                    }
                    if (++total > 150) {
                        continue;
                    }
                    auto* armor = entry.armor;
                    auto* file = armor->GetFile(0);
                    items.push_back({ { "key", FormKey(armor) },
                                      { "name", armor->GetName() },
                                      { "plugin", file ? std::string(file->GetFilename()) : std::string() },
                                      { "type", ArmorTypeName(armor) },
                                      { "slots", static_cast<std::uint32_t>(armor->bipedModelData.bipedObjectSlots.underlying()) } });
                }
            }
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
                return;
            }
            const nlohmann::json result{ { "q", query }, { "wigs", wigs }, { "total", total }, { "items", items } };
            const std::string script = "window.dovahhubWardrobeSearchResults && window.dovahhubWardrobeSearchResults(" + result.dump() + ");";
            g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        });
    }

    // Page: {id (0 = new), name, items: [{key, name}]}.
    void OnWebWardrobeSave(const char* a_payload)
    {
        const auto root = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!root.is_object()) {
            return;
        }
        WardrobeOutfit outfit;
        outfit.id = root.value("id", 0);
        outfit.name = root.value("name", std::string());
        if (outfit.name.size() > 80) {
            outfit.name.resize(80);
        }
        if (const auto items = root.find("items"); items != root.end() && items->is_array()) {
            for (const auto& item : *items) {
                if (item.is_object() && item.contains("key") && outfit.items.size() < 32) {
                    outfit.items.push_back({ item.value("key", std::string()), item.value("name", std::string()) });
                }
            }
        }
        SKSE::GetTaskInterface()->AddTask([outfit]() mutable {
            if (!g_wardrobeLoaded) {
                LoadWardrobe();
            }
            if (outfit.name.empty()) {
                outfit.name = "Outfit";
            }
            bool replaced = false;
            for (auto& existing : g_wardrobe.outfits) {
                if (outfit.id > 0 && existing.id == outfit.id) {
                    existing = outfit;
                    replaced = true;
                }
            }
            if (!replaced) {
                outfit.id = g_wardrobe.nextId++;
                g_wardrobe.outfits.push_back(outfit);
            }
            SaveWardrobe();
            logger::info("DovahHub: wardrobe outfit {} '{}' saved ({} item(s))", outfit.id, outfit.name, outfit.items.size());
            SendWardrobeState();
            SendWardrobeResult(true, Ui("Saved {0}.", outfit.name));
        });
    }

    RE::Actor* WardrobeTarget(double a_refId, std::string* a_why)
    {
        auto* actor = a_refId >= 1.0 ? RE::TESForm::LookupByID<RE::Actor>(static_cast<RE::FormID>(a_refId)) : nullptr;
        auto* npc = actor ? actor->GetActorBase() : nullptr;
        if (!actor || actor->IsPlayerRef() || !npc) {
            *a_why = "They aren't here.";
            return nullptr;
        }
        if (!npc->IsUnique()) {
            *a_why = "Only unique characters can be dressed: their outfit is shared with every copy.";
            return nullptr;
        }
        return actor;
    }

    // Page: {refId, items: [keys]}. Puts the items on them now, unsaved.
    void OnWebWardrobePreview(const char* a_payload)
    {
        const auto root = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!root.is_object()) {
            return;
        }
        const double refId = root.value("refId", 0.0);
        std::vector<std::string> keys;
        if (const auto items = root.find("items"); items != root.end() && items->is_array()) {
            for (const auto& key : *items) {
                if (key.is_string() && keys.size() < 32) {
                    keys.push_back(key.get<std::string>());
                }
            }
        }
        SKSE::GetTaskInterface()->AddTask([refId, keys]() {
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor) {
                SendWardrobeResult(false, why);
                return;
            }
            std::string missing;
            g_wardrobePreviewing.insert(actor->GetFormID());
            const bool ok = WardrobeDressInItems(actor, keys, true, &missing);
            NotifyWhenDressed(actor->GetHandle());
            SendWardrobeResult(ok, ok ? (missing.empty() ? "Previewing." : "Previewing; some items aren't in this game.") : "Couldn't dress them.");
        });
    }

    // Page: {refId}. Back to what they wear for real.
    // Page: {refId, force}. Dismisses a companion (Dismiss.h), then sends the companions again once
    // the follower scripts have had a moment.
    void OnWebDismissCompanion(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const bool force = ExtractJsonBoolField(a_payload, "force", false);
        SKSE::GetTaskInterface()->AddTask([refId, force]() {
            auto* actor = refId >= 1.0 ? RE::TESForm::LookupByID<RE::Actor>(static_cast<RE::FormID>(refId)) : nullptr;
            nlohmann::json result;
            if (!actor || actor->IsPlayerRef()) {
                result = { { "ok", false }, { "route", "none" }, { "message", "They aren't here." } };
            } else if (!actor->IsPlayerTeammate()) {
                result = { { "ok", false }, { "route", "none" }, { "message", "They aren't following you." } };
            } else {
                result = DovahHub::Dismiss::Companion(actor, force);
            }
            result["refId"] = static_cast<std::uint32_t>(refId);
            if (g_viewApi && g_viewApi->IsValid(g_view)) {
                const std::string script = "window.dovahhubDismissResult && window.dovahhubDismissResult(" + result.dump() + ");";
                g_viewApi->ExecuteJavaScript(g_view, script.c_str());
            }
            std::thread([]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(2500));
                SKSE::GetTaskInterface()->AddTask([]() {
                    if (g_isOpen) {
                        RefreshCompanions(g_view);
                    }
                });
            }).detach();
        });
    }

    void OnWebWardrobeCancel(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        SKSE::GetTaskInterface()->AddTask([refId]() {
            std::string why;
            if (auto* actor = WardrobeTarget(refId, &why)) {
                WardrobeApplyAssigned(actor, true);
                NotifyWhenDressed(actor->GetHandle());
            }
            SendWardrobeState();
            SendWardrobeResult(true, "");
        });
    }

    // Page: {refId, id}. Assigns outfit id (0 = their own again) and dresses them.
    void OnWebWardrobeAssign(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const int id = static_cast<int>(ExtractJsonNumberField(a_payload, "id").value_or(0.0));
        SKSE::GetTaskInterface()->AddTask([refId, id]() {
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor) {
                SendWardrobeResult(false, why);
                return;
            }
            const auto person = FormKey(actor);
            const auto* outfit = id > 0 ? WardrobeOutfitById(id) : nullptr;
            if (outfit) {
                g_wardrobe.assignments[person] = id;
            } else {
                g_wardrobe.assignments.erase(person);
            }
            SaveWardrobe();
            const bool ok = WardrobeApplyAssigned(actor, true);
            NotifyWhenDressed(actor->GetHandle());
            const char* name = actor->GetDisplayFullName();
            logger::info("DovahHub: wardrobe: {} ({}) now wears {}", name ? name : "?", person, outfit ? outfit->name : std::string("their own outfit"));
            SendWardrobeState();
            // A situational outfit may win where they are now: say so.
            const auto worn = g_wardrobeWorn.find(actor->GetFormID());
            const auto* wearing = worn != g_wardrobeWorn.end() ? WardrobeOutfitById(worn->second.second) : nullptr;
            const std::string usual = outfit ? outfit->name : std::string("their own outfit");
            if (worn != g_wardrobeWorn.end() && worn->second.second != (outfit ? id : 0)) {
                const std::string worn_name = wearing ? wearing->name : std::string("their own outfit");
                SendWardrobeResult(ok, worn->second.first == kWardrobeTown ? Ui("{0} is now their usual; in town they wear {1}.", usual, worn_name) :
                                       worn->second.first == kWardrobeHome ? Ui("{0} is now their usual; at home they wear {1}.", usual, worn_name) :
                                       worn->second.first == kWardrobeSleep ? Ui("{0} is now their usual; asleep they wear {1}.", usual, worn_name) :
                                       Ui("{0} is now their usual; adventuring they wear {1}.", usual, worn_name));
                return;
            }
            SendWardrobeResult(ok, outfit ? Ui("{0} now wears {1}.", name ? name : "They", outfit->name)
                                          : Ui("{0} is back in their own outfit.", name ? name : "They"));
        });
    }

    // Page: {refId, key, name}. Their wig (key "" = none); re-dressed now.
    void OnWebWardrobeWig(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const std::string key = ExtractJsonStringField(a_payload, "key");
        std::string name = ExtractJsonStringField(a_payload, "name");
        if (name.size() > 80) {
            name.resize(80);
        }
        SKSE::GetTaskInterface()->AddTask([refId, key, name]() {
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor) {
                SendWardrobeResult(false, why);
                return;
            }
            auto* form = key.empty() ? nullptr : FormFromKey(key);
            if (!key.empty() && (!form || !form->Is(RE::FormType::Armor))) {
                SendWardrobeResult(false, "That wig isn't in this game.");
                return;
            }
            const auto person = FormKey(actor);
            if (form) {
                g_wardrobe.wigs[person] = { key, name.empty() ? std::string(form->GetName()) : name };
            } else {
                g_wardrobe.wigs.erase(person);
            }
            SaveWardrobe();
            bool ok = true;
            if (actor->Is3DLoaded()) {
                ok = WardrobeApplyAssigned(actor, true);
                NotifyWhenDressed(actor->GetHandle());
                if (!form && !g_wardrobe.hair.contains(person)) {
                    QueueHairRetint(actor, { 1 });
                }
            }
            const char* who = actor->GetDisplayFullName();
            logger::info("DovahHub: wardrobe: {} ({}) wig {}", who ? who : "?", person, form ? key : std::string("removed"));
            SendWardrobeState();
            SendWardrobeResult(ok, form ? "Wig on." : "Wig off.");
        });
    }

    // Page: {refId, colour: "#rrggbb" | ""}. Their hair colour ("" = natural), shown now.
    void OnWebWardrobeHair(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const std::string text = ExtractJsonStringField(a_payload, "colour");
        std::optional<std::uint32_t> colour;
        if (text.size() == 7 && text[0] == '#') {
            std::uint32_t value = 0;
            if (std::from_chars(text.data() + 1, text.data() + 7, value, 16).ec == std::errc{}) {
                colour = value;
            }
        }
        SKSE::GetTaskInterface()->AddTask([refId, colour]() {
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor) {
                SendWardrobeResult(false, why);
                return;
            }
            const auto person = FormKey(actor);
            if (colour) {
                g_wardrobe.hair[person] = *colour;
            } else {
                g_wardrobe.hair.erase(person);
            }
            SaveWardrobe();
            WardrobeRetintHair(actor);
            ++g_hairRetintGeneration[actor->GetFormID()];  // a pending retint must not bring back the old colour
            SendWardrobeState();
        });
    }

    // Page: {refId, situation: "adventuring"|"town"|"home"|"sleep", id}. id 0 = their usual
    // outfit, -1 = their own outfit, else an outfit. Saved, and they're re-dressed now if it
    // changes what they wear.
    void OnWebWardrobeSituation(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const int id = static_cast<int>(ExtractJsonNumberField(a_payload, "id").value_or(0.0));
        const std::string which = ExtractJsonStringField(a_payload, "situation");
        SKSE::GetTaskInterface()->AddTask([refId, id, which]() {
            const auto found = std::find(kWardrobeSituationNames.begin(), kWardrobeSituationNames.end(), which);
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor || found == kWardrobeSituationNames.end()) {
                SendWardrobeResult(false, actor ? "Unknown situation." : why);
                return;
            }
            const int situation = static_cast<int>(found - kWardrobeSituationNames.begin());
            if (id > 0 && !WardrobeOutfitById(id)) {
                SendWardrobeResult(false, "That outfit is gone.");
                return;
            }
            const auto person = FormKey(actor);
            auto slots = g_wardrobe.situations[person];
            slots[situation] = (std::max)(-1, id);
            if (slots == std::array<int, 4>{}) {
                g_wardrobe.situations.erase(person);
            } else {
                g_wardrobe.situations[person] = slots;
            }
            SaveWardrobe();
            const char* name = actor->GetDisplayFullName();
            logger::info("DovahHub: wardrobe: {} ({}) {} outfit set to {}", name ? name : "?", person, which, id);
            bool ok = true;
            if (actor->Is3DLoaded() && !g_wardrobePreviewing.contains(actor->GetFormID())) {
                const int now = WardrobeSituationOf(actor);
                const auto worn = g_wardrobeWorn.find(actor->GetFormID());
                const int target = WardrobeResolve(person, now);
                if (worn == g_wardrobeWorn.end() || worn->second.first != now || worn->second.second != target) {
                    ok = WardrobeApplyAssigned(actor, true);
                    NotifyWhenDressed(actor->GetHandle());
                }
            }
            SendWardrobeState();
            SendWardrobeResult(ok, "Saved.");
        });
    }

    // Page: {id}. Deletes an outfit; anyone wearing it goes back to their own.
    void OnWebWardrobeDelete(const char* a_payload)
    {
        const int id = static_cast<int>(ExtractJsonNumberField(a_payload, "id").value_or(0.0));
        SKSE::GetTaskInterface()->AddTask([id]() {
            std::erase_if(g_wardrobe.outfits, [id](const WardrobeOutfit& o) { return o.id == id; });
            std::vector<std::string> undressed;
            for (auto it = g_wardrobe.assignments.begin(); it != g_wardrobe.assignments.end();) {
                if (it->second == id) {
                    undressed.push_back(it->first);
                    it = g_wardrobe.assignments.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = g_wardrobe.situations.begin(); it != g_wardrobe.situations.end();) {
                bool used = false;
                for (auto& slot : it->second) {
                    if (slot == id) {
                        slot = 0;
                        used = true;
                    }
                }
                if (used) {
                    undressed.push_back(it->first);
                }
                it = it->second == std::array<int, 4>{} ? g_wardrobe.situations.erase(it) : std::next(it);
            }
            SaveWardrobe();
            for (const auto& person : undressed) {
                auto* form = FormFromKey(person);
                if (auto* actor = form ? form->As<RE::Actor>() : nullptr; actor && actor->Is3DLoaded()) {
                    WardrobeApplyAssigned(actor, false);
                }
            }
            SendWardrobeState();
            SendWardrobeResult(true, "Deleted.");
        });
    }

    // --- Wheeler wheel editor. Wheeler (Refined and dTry's original) exports GetWheelerAPI from
    // wheeler.dll: functions that read the player's wheels and add or remove items, which Wheeler
    // saves with its own data. The wheels are shown in our own panel instead of Wheeler's edit
    // mode. Only the leading part of the table we use is copied here, in Wheeler's order
    // (src/bin/API/WheelerAPI.h, API_VERSION 2); every call happens on the game thread. Wheels
    // managed by other plugins (transform, OStim, bridge) are shown but left alone. ---
    namespace WheelerApi
    {
        enum class Result : std::int32_t
        {
            OK = 0,
            InvalidWheelIndex = -1,
            InvalidEntryIndex = -2,
            InvalidItemIndex = -3,
            InvalidFormID = -4,
            FormNotFound = -5,
            UnsupportedFormType = -6,
            WheelNotEmpty = -7,
            LastWheel = -8,
            NotInitialized = -9,
            NotManagedWheel = -10,
            InEditMode = -11,
            EntryNotEmpty = -12,
            InvalidArgument = -13,
            InternalError = -100
        };

        struct WheelConfig;

        struct IWheelerAPI
        {
            std::uint32_t version;
            bool (*IsInitialized)();
            bool (*IsInEditMode)();
            bool (*IsWheelOpen)();
            std::int32_t (*CreateManagedWheel)(const WheelConfig* config);
            Result (*DeleteManagedWheel)(std::int32_t wheelIndex);
            bool (*IsManagedWheel)(std::int32_t wheelIndex);
            std::int32_t (*GetWheelCount)();
            std::int32_t (*GetActiveWheelIndex)();
            Result (*SetActiveWheelIndex)(std::int32_t index);
            bool (*IsWheelEmpty)(std::int32_t wheelIndex);
            std::int32_t (*GetEntryCount)(std::int32_t wheelIndex);
            std::int32_t (*AddEntry)(std::int32_t wheelIndex);
            Result (*DeleteEntry)(std::int32_t wheelIndex, std::int32_t entryIndex);
            bool (*IsEntryEmpty)(std::int32_t wheelIndex, std::int32_t entryIndex);
            std::int32_t (*GetItemCount)(std::int32_t wheelIndex, std::int32_t entryIndex);
            std::int32_t (*AddItemByFormID)(std::int32_t wheelIndex, std::int32_t entryIndex, std::uint32_t formID, std::uint16_t uniqueID);
            Result (*RemoveItem)(std::int32_t wheelIndex, std::int32_t entryIndex, std::int32_t itemIndex);
            Result (*ClearEntry)(std::int32_t wheelIndex, std::int32_t entryIndex);
            std::uint32_t (*GetItemFormID)(std::int32_t wheelIndex, std::int32_t entryIndex, std::int32_t itemIndex);
        };

        using GetApiFn = IWheelerAPI* (*)();

        // Which one answered last: DovahWheel's result codes are its own.
        bool g_dovahWheel = false;

        // DovahWheel's table starts with its own version fields, then Wheeler's leading functions with
        // Wheeler's signatures, so a Wheeler-shaped copy of its pointers serves both.
        IWheelerAPI* FromDovahWheel(const DOVAHWHEEL_API::DovahWheelApi1* a_api)
        {
            static IWheelerAPI adapter{};
            static const DOVAHWHEEL_API::DovahWheelApi1* filled = nullptr;
            if (filled != a_api) {
                const auto copy = [](auto& a_to, auto a_from) { a_to = reinterpret_cast<std::remove_reference_t<decltype(a_to)>>(a_from); };
                adapter.version = 2;
                copy(adapter.IsInitialized, a_api->IsInitialized);
                copy(adapter.IsInEditMode, a_api->IsInEditMode);
                copy(adapter.IsWheelOpen, a_api->IsWheelOpen);
                copy(adapter.CreateManagedWheel, a_api->CreateManagedWheel);
                copy(adapter.DeleteManagedWheel, a_api->DeleteManagedWheel);
                copy(adapter.IsManagedWheel, a_api->IsManagedWheel);
                copy(adapter.GetWheelCount, a_api->GetWheelCount);
                copy(adapter.GetActiveWheelIndex, a_api->GetActiveWheelIndex);
                copy(adapter.SetActiveWheelIndex, a_api->SetActiveWheelIndex);
                copy(adapter.IsWheelEmpty, a_api->IsWheelEmpty);
                copy(adapter.GetEntryCount, a_api->GetEntryCount);
                copy(adapter.AddEntry, a_api->AddEntry);
                copy(adapter.DeleteEntry, a_api->DeleteEntry);
                copy(adapter.IsEntryEmpty, a_api->IsEntryEmpty);
                copy(adapter.GetItemCount, a_api->GetItemCount);
                copy(adapter.AddItemByFormID, a_api->AddItemByFormID);
                copy(adapter.RemoveItem, a_api->RemoveItem);
                copy(adapter.ClearEntry, a_api->ClearEntry);
                copy(adapter.GetItemFormID, a_api->GetItemFormID);
                filled = a_api;
            }
            return &adapter;
        }

        // The table, or null with why not. Looked up each time: cheap, and
        // never holds on to a module that isn't there. DovahWheel first, then Wheeler.
        IWheelerAPI* Get(std::string* a_why)
        {
            if (const auto* dovahWheel = DOVAHWHEEL_API::RequestApi()) {
                if (!g_dovahWheel) {
                    logger::info("DovahHub: wheel editor uses DovahWheel {}", dovahWheel->hostVersion ? dovahWheel->hostVersion : "");
                }
                g_dovahWheel = true;
                auto* api = FromDovahWheel(dovahWheel);
                if (!api->IsInitialized()) {
                    *a_why = "DovahWheel isn't ready yet.";
                    return nullptr;
                }
                return api;
            }
            g_dovahWheel = false;
            auto* module = ::GetModuleHandleW(L"wheeler.dll");
            if (!module) {
                *a_why = "Wheeler isn't installed.";
                return nullptr;
            }
            auto get = reinterpret_cast<GetApiFn>(::GetProcAddress(module, "GetWheelerAPI"));
            auto* api = get ? get() : nullptr;
            if (!api || api->version < 2) {
                *a_why = "This Wheeler version has no wheel API (Wheeler Refined has it).";
                return nullptr;
            }
            if (!api->IsInitialized()) {
                *a_why = "Wheeler isn't ready yet.";
                return nullptr;
            }
            return api;
        }

        const char* ResultText(std::int32_t a_result)
        {
            if (g_dovahWheel) {
                switch (static_cast<DOVAHWHEEL_API::Result>(a_result)) {
                case DOVAHWHEEL_API::Result::Busy: return "Close the wheel first.";
                case DOVAHWHEEL_API::Result::NotFound: return "That slot or wheel is gone.";
                case DOVAHWHEEL_API::Result::Full: return "That wheel is full.";
                case DOVAHWHEEL_API::Result::ReadOnly: return "Another mod looks after that wheel.";
                case DOVAHWHEEL_API::Result::NotReady: return "DovahWheel isn't ready yet.";
                default: return "DovahWheel said no.";
                }
            }
            switch (static_cast<Result>(a_result)) {
            case Result::InvalidWheelIndex: return "That wheel is gone.";
            case Result::InvalidEntryIndex: return "That slot is gone.";
            case Result::InvalidItemIndex: return "That item is no longer in the slot.";
            case Result::FormNotFound: return "That isn't in this game.";
            case Result::UnsupportedFormType: return "Wheeler can't hold that kind of thing.";
            case Result::InEditMode: return "Close Wheeler's edit mode first.";
            case Result::NotInitialized: return "Wheeler isn't ready yet.";
            default: return "Wheeler said no.";
            }
        }
    }

    void SendWheelState(const std::string& a_message = {}, bool a_ok = true)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        nlohmann::json state;
        std::string why;
        auto* api = WheelerApi::Get(&why);
        if (api && WheelerApi::g_dovahWheel && DovahHub::ModuleHost::HasModuleTab("wheel")) {
            api = nullptr;
            why = "DovahWheel's own tab, under Integrations, edits its wheels.";
        }
        state["available"] = api != nullptr;
        state["why"] = why;
        state["wheels"] = nlohmann::json::array();
        state["host"] = api ? (WheelerApi::g_dovahWheel ? "DovahWheel" : "Wheeler") : "";
        const auto* dovahWheel = api && WheelerApi::g_dovahWheel ? DOVAHWHEEL_API::RequestApi() : nullptr;
        auto model = dovahWheel && dovahWheel->GetModelJson ? nlohmann::json::parse(dovahWheel->GetModelJson(), nullptr, false) : nlohmann::json();
        if (model.is_object() && model["wheels"].is_array()) {
            // DovahWheel: names, layouts, owners and action slots too, and the actions other mods
            // offer (0.1.6 lists them; before that only the registered ones already on a wheel).
            state["busy"] = api->IsInEditMode() || api->IsWheelOpen();
            state["active"] = model.value("active", 0);
            nlohmann::json actions = nlohmann::json::object();
            std::int32_t w = 0;
            for (const auto& wheel : model["wheels"]) {
                nlohmann::json out{ { "index", w++ }, { "managed", wheel.value("managed", false) }, { "name", wheel.value("name", std::string()) },
                                    { "layout", wheel.value("layout", std::string()) }, { "owner", wheel.value("owner", std::string()) },
                                    { "entries", nlohmann::json::array() } };
                for (const auto& slot : wheel.value("slots", nlohmann::json::array())) {
                    nlohmann::json entry{ { "items", nlohmann::json::array() } };
                    if (slot.is_object() && slot.contains("action")) {
                        const auto id = slot.value("action", std::string());
                        const bool registered = slot.value("registered", false);
                        entry["action"] = { { "id", id }, { "name", slot.value("name", id) }, { "registered", registered } };
                        if (registered) {
                            actions[id] = slot.value("name", id);
                        }
                    } else if (slot.is_object() && slot.contains("formId")) {
                        const auto formId = slot["formId"].is_number() ? slot["formId"].get<std::uint32_t>() : 0u;
                        entry["items"].push_back({ { "formId", std::to_string(formId) }, { "name", slot.value("name", std::format("{:08X}", formId)) } });
                    }
                    out["entries"].push_back(std::move(entry));
                }
                state["wheels"].push_back(std::move(out));
            }
            state["actions"] = nlohmann::json::array();
            const char* listed = DOVAHWHEEL_API::ActionsJson(dovahWheel);  // nullptr before 0.1.6
            auto offered = listed ? nlohmann::json::parse(listed, nullptr, false) : model["actions"];
            if (offered.is_array()) {
                for (const auto& action : offered) {
                    if (action.is_object() && action.value("id", std::string()).size()) {
                        state["actions"].push_back({ { "id", action.value("id", std::string()) }, { "name", action.value("name", action.value("id", std::string())) },
                                                     { "mod", action.value("mod", std::string()) }, { "description", action.value("description", std::string()) } });
                    }
                }
            } else {
                for (const auto& [id, name] : actions.items()) {
                    state["actions"].push_back({ { "id", id }, { "name", name } });
                }
            }
        } else if (api) {
            state["busy"] = api->IsInEditMode() || api->IsWheelOpen();
            state["active"] = api->GetActiveWheelIndex();
            const auto wheels = api->GetWheelCount();
            for (std::int32_t w = 0; w < wheels && w < 64; ++w) {
                nlohmann::json wheel{ { "index", w }, { "managed", api->IsManagedWheel(w) }, { "name", Ui("Wheel {0}", w + 1) }, { "entries", nlohmann::json::array() } };
                const auto entries = api->GetEntryCount(w);
                for (std::int32_t e = 0; e < entries && e < 64; ++e) {
                    nlohmann::json items = nlohmann::json::array();
                    const auto count = api->GetItemCount(w, e);
                    for (std::int32_t i = 0; i < count && i < 64; ++i) {
                        const auto formId = api->GetItemFormID(w, e, i);
                        auto* form = formId ? RE::TESForm::LookupByID(formId) : nullptr;
                        const char* name = form ? form->GetName() : nullptr;
                        items.push_back({ { "formId", std::to_string(formId) }, { "name", name && *name ? std::string(name) : std::format("{:08X}", formId) } });
                    }
                    wheel["entries"].push_back({ { "items", items } });
                }
                state["wheels"].push_back(wheel);
            }
        }
        if (!a_message.empty()) {
            state["message"] = a_message;
            state["ok"] = a_ok;
        }
        const std::string script = "window.dovahhubSetWheels && window.dovahhubSetWheels(" + state.dump() + ");";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    void OnWebWheelGet(const char*)
    {
        SKSE::GetTaskInterface()->AddTask([]() { SendWheelState(); });
    }

    // The ExtraUniqueID Wheeler tags a carried weapon or armour with, so the
    // wheel slot holds that very piece (the worn one first); 0 = any copy.
    std::uint16_t WheelUniqueIdFor(RE::TESBoundObject* a_object)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* changes = player ? player->GetInventoryChanges() : nullptr;
        if (!a_object || !changes || !changes->entryList || !(a_object->IsWeapon() || a_object->IsArmor())) {
            return 0;
        }
        std::uint16_t first = 0;
        for (auto* entry : *changes->entryList) {
            if (!entry || entry->object != a_object || !entry->extraLists) {
                continue;
            }
            for (auto* extra : *entry->extraLists) {
                auto* unique = extra ? extra->GetByType<RE::ExtraUniqueID>() : nullptr;
                if (!unique) {
                    continue;
                }
                if (extra->HasType(RE::ExtraDataType::kWorn) || extra->HasType(RE::ExtraDataType::kWornLeft)) {
                    return unique->uniqueID;
                }
                if (!first) {
                    first = unique->uniqueID;
                }
            }
        }
        return first;
    }

    // Page: {op, wheel, entry, item, formId, name, layout, action}. op: "add" (formId, decimal; entry
    // -1 = a new slot), "remove" (item), "removeSlot", "addSlot", "clear"; DovahWheel only: "rename"
    // (name), "layout" ("square" | "circle"), "action" (a registered action's id), "try" (open it).
    void OnWebWheelEdit(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        const std::string op = request.value("op", std::string());
        const auto wheel = request.value("wheel", -1);
        const auto entry = request.value("entry", -1);
        const auto item = request.value("item", -1);
        RE::FormID formId = 0;
        if (const auto text = request.value("formId", std::string()); !text.empty()) {
            std::from_chars(text.data(), text.data() + text.size(), formId);
        }
        const std::string text = request.value("name", std::string()).substr(0, 48);
        const std::string layout = request.value("layout", std::string());
        const std::string action = request.value("action", std::string());
        SKSE::GetTaskInterface()->AddTask([op, wheel, entry, item, formId, text, layout, action]() {
            std::string why;
            auto* api = WheelerApi::Get(&why);
            if (api && WheelerApi::g_dovahWheel && DovahHub::ModuleHost::HasModuleTab("wheel")) {
                api = nullptr;
                why = "DovahWheel's own tab, under Integrations, edits its wheels.";
            }
            if (!api) {
                SendWheelState(why, false);
                return;
            }
            const auto* dovahWheel = WheelerApi::g_dovahWheel ? DOVAHWHEEL_API::RequestApi() : nullptr;
            if (op == "try") {
                if (!dovahWheel || !dovahWheel->Open) {
                    SendWheelState("Only DovahWheel can be tried from here.", false);
                    return;
                }
                // DovahHub closes first: the wheel won't open over a menu.
                CloseView();
                std::thread([]() {
                    std::this_thread::sleep_for(std::chrono::milliseconds(400));
                    SKSE::GetTaskInterface()->AddTask([]() {
                        const auto* wheelApi = DOVAHWHEEL_API::RequestApi();
                        const auto result = wheelApi && wheelApi->Open ? wheelApi->Open() : DOVAHWHEEL_API::Result::HostAbsent;
                        logger::info("DovahHub: wheel: try it -> {}", static_cast<int>(result));
                    });
                }).detach();
                return;
            }
            if (api->IsInEditMode() || api->IsWheelOpen()) {
                SendWheelState("Close Wheeler first.", false);
                return;
            }
            if (wheel < 0 || wheel >= api->GetWheelCount()) {
                SendWheelState("That wheel is gone.", false);
                return;
            }
            if (api->IsManagedWheel(wheel)) {
                SendWheelState("Another mod manages that wheel.", false);
                return;
            }
            std::int32_t result = 0;
            bool statusCode = false;
            std::string done;
            if (op == "add") {
                auto* form = formId ? RE::TESForm::LookupByID(formId) : nullptr;
                if (!form) {
                    SendWheelState("That isn't in this game.", false);
                    return;
                }
                std::int32_t slot = entry;
                bool made = false;
                if (slot < 0) {
                    slot = api->AddEntry(wheel);
                    made = slot >= 0;
                }
                if (slot < 0) {
                    result = slot;
                } else {
                    const auto unique = WheelUniqueIdFor(form->As<RE::TESBoundObject>());
                    result = api->AddItemByFormID(wheel, slot, formId, unique);
                    if (result < 0 && made) {
                        api->DeleteEntry(wheel, slot);  // don't leave an empty slot behind
                    }
                    const char* name = form->GetName();
                    done = Ui("Added {0} to wheel {1}, slot {2}.", name && *name ? name : "it", wheel + 1, slot + 1);
                    logger::info("DovahHub: wheel: added {:08X} (unique {}) to wheel {} slot {} -> {}", formId, unique, wheel, slot, result);
                }
            } else if (op == "remove") {
                statusCode = true;
                result = static_cast<std::int32_t>(api->RemoveItem(wheel, entry, item));
                done = "Removed.";
                logger::info("DovahHub: wheel: removed item {} from wheel {} slot {} -> {}", item, wheel, entry, result);
            } else if (op == "addSlot") {
                result = api->AddEntry(wheel);
                done = result >= 0 ? Ui("Slot {0} added.", result + 1) : std::string();
                logger::info("DovahHub: wheel: added a slot to wheel {} -> {}", wheel, result);
            } else if (op == "clear") {
                statusCode = true;
                result = static_cast<std::int32_t>(api->ClearEntry(wheel, entry));
                done = "Slot cleared.";
                logger::info("DovahHub: wheel: cleared wheel {} slot {} -> {}", wheel, entry, result);
            } else if (op == "rename" || op == "layout" || op == "action") {
                if (!dovahWheel) {
                    SendWheelState("Only DovahWheel's wheels can do that.", false);
                    return;
                }
                statusCode = true;
                if (op == "rename") {
                    result = text.empty() ? static_cast<std::int32_t>(DOVAHWHEEL_API::Result::InvalidArgument) :
                                            static_cast<std::int32_t>(dovahWheel->SetWheelText(wheel, text.c_str(), nullptr));
                    done = "Renamed.";
                } else if (op == "layout") {
                    result = layout != "square" && layout != "circle" ? static_cast<std::int32_t>(DOVAHWHEEL_API::Result::InvalidArgument) :
                                                                         static_cast<std::int32_t>(dovahWheel->SetWheelText(wheel, nullptr, layout.c_str()));
                    done = layout == "circle" ? "Drawn as a circle." : "Drawn as a square.";
                } else {
                    result = static_cast<std::int32_t>(dovahWheel->SetEntryAction(wheel, entry, action.c_str()));
                    done = Ui("Put in slot {0}.", entry + 1);
                }
                logger::info("DovahHub: wheel: {} wheel {} slot {} ({}{}{}) -> {}", op, wheel, entry, text, layout, action, result);
            } else if (op == "removeSlot") {
                if (api->GetItemCount(wheel, entry) > 0) {
                    SendWheelState("Empty the slot first.", false);
                    return;
                }
                statusCode = true;
                result = static_cast<std::int32_t>(api->DeleteEntry(wheel, entry));
                done = "Slot removed.";
                logger::info("DovahHub: wheel: removed slot {} from wheel {} -> {}", entry, wheel, result);
            } else {
                return;
            }
            // A status code fails on anything but 0 (DovahWheel's are positive, Wheeler's negative); an
            // index fails below 0 in both.
            const bool failed = statusCode ? result != 0 : result < 0;
            SendWheelState(failed ? WheelerApi::ResultText(result) : done, !failed);
        });
    }

    void OnDataLoaded()
    {
        if (!g_viewApi) {
            logger::warn("DovahHub: skipping view creation because PrismaUI is unavailable");
            return;
        }

        if (g_view != Host::View::INVALID_VIEW_HANDLE) {
            logger::warn("DovahHub: view creation skipped because a view already exists");
            return;
        }

        Host::View::ViewCreateInfo info{};
        info.page = "DovahHub/index.html";  // Data/PrismaUI/views/DovahHub/
        info.initiallyVisible = false;
        info.onDOMReady = OnDOMReady;

        g_view = g_viewApi->CreateView(&info);
        logger::info("DovahHub: view creation returned handle {}", g_view);
        if (g_view == Host::View::INVALID_VIEW_HANDLE) {
            logger::error("DovahHub: failed to create the PrismaUI view");
            return;
        }
        g_viewApi->SetFocusLostListener(OnHostFocusLost);
        logger::info("DovahHub: page console {}", g_viewApi->SetConsoleListener(g_view, OnPageConsole) ?
                                                      "goes to this log (warnings, errors and [wf] lines)" :
                                                      "unavailable (PrismaUI before 1.5)");

        const bool listenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubClose", OnWebClose);
        logger::info("DovahHub: close listener registered ({})",
                     listenerRegistered ? "true" : "false");

        const bool pingListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubPingNative", OnWebPing);
        logger::info("DovahHub: web ping listener registered ({})",
                     pingListenerRegistered ? "true" : "false");

        const bool setPortraitListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubSetPortrait", OnWebSetPortrait);
        logger::info("DovahHub: set-portrait listener registered ({})",
                     setPortraitListenerRegistered ? "true" : "false");

        const bool removePortraitListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubRemovePortrait", OnWebRemovePortrait);
        logger::info("DovahHub: remove-portrait listener registered ({})",
                     removePortraitListenerRegistered ? "true" : "false");

        const bool setPreviewRectListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubSetPreviewRect", OnWebSetPreviewRect);
        logger::info("DovahHub: set-preview-rect listener registered ({})",
                     setPreviewRectListenerRegistered ? "true" : "false");

        const bool loadPreviewModelListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubLoadPreviewModel", OnWebLoadPreviewModel);
        logger::info("DovahHub: load-preview-model listener registered ({})",
                     loadPreviewModelListenerRegistered ? "true" : "false");

        const bool setPreviewCameraListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubSetPreviewCamera", OnWebSetPreviewCamera);
        logger::info("DovahHub: set-preview-camera listener registered ({})",
                     setPreviewCameraListenerRegistered ? "true" : "false");

        const bool getPreviewStatusListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubGetPreviewStatus", OnWebGetPreviewStatus);
        logger::info("DovahHub: get-preview-status listener registered ({})",
                     getPreviewStatusListenerRegistered ? "true" : "false");

        if (g_renderLayerApi) {
            Meridian::UI::RenderLayer::SurfaceCreateInfo surfaceInfo{};
            surfaceInfo.ownerName = "DovahHub";
            surfaceInfo.surfaceName = "item-preview";
            surfaceInfo.x = 0;
            surfaceInfo.y = 0;
            surfaceInfo.width = 1;
            surfaceInfo.height = 1;
            surfaceInfo.zOrder = 0;
            surfaceInfo.initiallyVisible = false;
            g_previewSurface = g_renderLayerApi->CreateSurface(&surfaceInfo);
            logger::info("DovahHub: item-preview surface creation returned handle {}", g_previewSurface);

            surfaceInfo.surfaceName = "people-portrait";
            g_peopleSurface = g_renderLayerApi->CreateSurface(&surfaceInfo);
            logger::info("DovahHub: people-portrait surface creation returned handle {}", g_peopleSurface);
        }

        const std::pair<const char*, Host::View::ListenerCallback> pageListeners[] = {
            { "dovahhubImportLegacyChoices", OnWebImportLegacyChoices },
            { "dovahhubSetNote", OnWebSetNote },
            { "dovahhubSetPersonPrefs", OnWebSetPersonPrefs },
            { "dovahhubSetCustomRanks", OnWebSetCustomRanks },
            { "dovahhubFamilyGet", OnWebFamilyGet },
            { "dovahhubFamilySearch", OnWebFamilySearch },
            { "dovahhubFamilyChange", OnWebFamilyChange },
            { "dovahhubWardrobeGet", OnWebWardrobeGet },
            { "dovahhubPlayerOutfitsGet", OnWebPlayerOutfitsGet },
            { "dovahhubPlayerOutfitChange", OnWebPlayerOutfitChange },
            { "dovahhubWardrobeSearch", OnWebWardrobeSearch },
            { "dovahhubWardrobeSave", OnWebWardrobeSave },
            { "dovahhubWardrobeDelete", OnWebWardrobeDelete },
            { "dovahhubWardrobePreview", OnWebWardrobePreview },
            { "dovahhubWardrobeCancel", OnWebWardrobeCancel },
            { "dovahhubWardrobeAssign", OnWebWardrobeAssign },
            { "dovahhubWardrobeSituation", OnWebWardrobeSituation },
            { "dovahhubWardrobeWig", OnWebWardrobeWig },
            { "dovahhubWardrobeHair", OnWebWardrobeHair },
            { "dovahhubDismissCompanion", OnWebDismissCompanion },
            { "dovahhubWheelGet", OnWebWheelGet },
            { "dovahhubItemDetail", OnWebItemDetail },
            { "dovahhubCharge", OnWebCharge },
            { "dovahhubModAction", OnWebModAction },
            { "dovahhubWheelEdit", OnWebWheelEdit },
            { "dovahhubLoadPersonPortrait", OnWebLoadPersonPortrait },
            { "dovahhubSavePersonPortrait", OnWebSavePersonPortrait },
            { "dovahhubCardPicture", OnWebCardPicture },
            { "dovahhubSaveCard", OnWebSaveCard },
            { "dovahhubSetPeopleRect", OnWebSetPeopleRect },
            { "dovahhubSetCutout", OnWebSetCutout },
            { "dovahhubMuseumPage", OnWebMuseumPage },
            { "dovahhubSetPeopleCamera", OnWebSetPeopleCamera },
            { "dovahhubGetPeopleStatus", OnWebGetPeopleStatus },
            { "dovahhubGetOBodyPreset", OnWebGetOBodyPreset },
            { "dovahhubSaveSettings", OnWebSaveSettings },
            { "dovahhubSetTheme", OnWebSetTheme },
            { "dovahhubSetLanguage", OnWebSetLanguage },
            { "dovahhubSetRelationshipsLayout", OnWebSetRelationshipsLayout },
            { "dovahhubSetCraftingTakeover", OnWebSetCraftingTakeover },
            { "dovahhubSetAlchemyProbe", OnWebSetAlchemyProbe },
            { "dovahhubSetMuseumMarkers", OnWebSetMuseumMarkers },
            { "dovahhubSetOStimEncounters", OnWebSetOStimEncounters },
            { "dovahhubSetHideEncounterCounts", OnWebSetHideEncounterCounts },
            { "dovahhubSetAutoPortraits", OnWebSetAutoPortraits },
            { "dovahhubSetWebAccess", OnWebSetWebAccess },
            { "dovahhubMarkPortraitsKnown", OnWebMarkPortraitsKnown },
            { "dovahhubClearAutoPortraits", OnWebClearAutoPortraits },
            { "dovahhubSetMuseumTab", OnWebSetMuseumTab },
            { "dovahhubSetNativeItem3D", OnWebSetNativeItem3D },
            { "dovahhubSetContainerTest", OnWebSetContainerTest },
            { "dovahhubContainerAction", OnWebContainerAction },
            { "dovahhubSetBarterTest", OnWebSetBarterTest },
            { "dovahhubSetImproveTest", OnWebSetImproveTest },
            { "dovahhubImproveItem", OnWebImproveItem },
            { "dovahhubSetAlchemyScreen", OnWebSetAlchemyScreen },
            { "dovahhubAlchemyPick", OnWebAlchemyPick },
            { "dovahhubAlchemyBrew", OnWebAlchemyBrew },
            { "dovahhubAnswerGameQuestion", OnWebAnswerGameQuestion },
            { "dovahhubSetEnchantTest", OnWebSetEnchantTest },
            { "dovahhubEnchantPick", OnWebEnchantPick },
            { "dovahhubEnchantRename", OnWebEnchantRename },
            { "dovahhubEnchantStrength", OnWebEnchantStrength },
            { "dovahhubEnchantCraft", OnWebEnchantCraft },
            { "dovahhubSetGiftTest", OnWebSetGiftTest },
            { "dovahhubGiftAction", OnWebGiftAction },
            { "dovahhubBarterAction", OnWebBarterAction },
            { "dovahhubSetItem3DPose", OnWebSetItem3DPose },
            { "dovahhubSetItem3DBox", OnWebSetItem3DBox },
            { "dovahhubRotateItem3D", OnWebRotateItem3D },
            { "dovahhubCraftItem", OnWebCraftItem },
            { "dovahhubGetImage", OnWebGetImage },
            { "dovahhubSaveViewState", OnWebSaveViewState },
            { "dovahhubOpenWorldMap", OnWebOpenWorldMap },
            { "dovahhubGetMods", OnWebGetMods },
            { "dovahhubOpenMod", OnWebOpenMod },
            { "dovahhubOpenModPage", OnWebOpenModPage },
            { "dovahhubHighlightModOption", OnWebHighlightModOption },
            { "dovahhubCloseMod", OnWebCloseMod },
            { "dovahhubOpenGameMenu", OnWebOpenGameMenu },
            { "dovahhubInventoryAction", OnWebInventoryAction },
            { "dovahhubMagicAction", OnWebMagicAction },
            { "dovahhubLibraryAction", OnWebLibraryAction },
            { "dovahhubGetMuseum", OnWebGetMuseum },
            { "dovahhubGetStats", OnWebGetStats },
            { "dovahhubGetStory", [](const char* raw){ StoryRequest(raw,false); } },
            { "dovahhubGetHomes", [](const char*) {
                SKSE::GetTaskInterface()->AddTask([]() {
                    if (!PageShowing() || !g_viewApi || !g_viewApi->IsValid(g_view)) return;
                    const auto data = DovahHub::Homes::Snapshot();
                    const auto script = "window.dovahhubSetHomes && window.dovahhubSetHomes(" +
                        data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
                    g_viewApi->ExecuteJavaScript(g_view, script.c_str());
                });
            } },
            { "dovahhubHomesAction", [](const char* raw) {
                const std::string request = raw ? raw : "";
                SKSE::GetTaskInterface()->AddTask([request]() {
                    if (!PageShowing() || !g_viewApi || !g_viewApi->IsValid(g_view)) return;
                    const auto error = DovahHub::Homes::Change(request);
                    const auto submitted = nlohmann::json::parse(request, nullptr, false);
                    nlohmann::json result = { { "ok", error.empty() },
                        { "message", error.empty() ? "Homes list updated. Save your game to keep this choice." : error } };
                    if (submitted.is_object() && submitted.contains("epoch")) result["epoch"] = submitted["epoch"];
                    const auto resultScript = "window.dovahhubHomesResult && window.dovahhubHomesResult(" + result.dump() + ");";
                    g_viewApi->ExecuteJavaScript(g_view, resultScript.c_str());
                    if (error.empty()) {
                        const auto data = DovahHub::Homes::Snapshot();
                        const auto snapshotScript = "window.dovahhubSetHomes && window.dovahhubSetHomes(" +
                            data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
                        g_viewApi->ExecuteJavaScript(g_view, snapshotScript.c_str());
                    }
                });
            } },
            { "dovahhubGetTalk", [](const char* raw) {
                const std::string key = ExtractJsonStringField(raw, "id");
                SKSE::GetTaskInterface()->AddTask([key]() {
                    if (!PageShowing() || !g_viewApi || !g_viewApi->IsValid(g_view)) return;
                    const auto data = DovahHub::Talk::Snapshot(key);
                    const auto script = "window.dovahhubSetTalk && window.dovahhubSetTalk(" +
                        data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
                    g_viewApi->ExecuteJavaScript(g_view, script.c_str());
                });
            } },
            { "dovahhubGetTogether", [](const char* raw) {
                const std::string key = ExtractJsonStringField(raw, "id");
                SKSE::GetTaskInterface()->AddTask([key]() {
                    if (!PageShowing() || !g_viewApi || !g_viewApi->IsValid(g_view)) return;
                    const auto data = DovahHub::Together::Snapshot(key);
                    const auto script = "window.dovahhubSetTogether && window.dovahhubSetTogether(" +
                        data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
                    g_viewApi->ExecuteJavaScript(g_view, script.c_str());
                });
            } },
            { "dovahhubStoryAction", [](const char* raw){ StoryRequest(raw,true); } },
            { "dovahhubLog", OnWebLog },
            { "dovahhubModuleCall", DovahHub::ModuleHost::OnModuleCall },
            { "dovahhubModuleFiles", DovahHub::ModuleHost::OnModuleFiles },
            { "dovahhubModuleSections", DovahHub::ModuleHost::OnModuleSections },
            { "dovahhubKeyOwner", DovahHub::ModuleHost::OnKeyOwner },
            { "dovahhubMenuText", DovahHub::ModuleHost::OnMenuText }
        };
        for (const auto& [name, callback] : pageListeners) {
            const bool registered = g_viewApi->RegisterListener(g_view, name, callback);
            logger::info("DovahHub: {} listener registered ({})", name, registered ? "true" : "false");
        }

        g_leftHandSlot = RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x00013F43);
        logger::info("DovahHub: left-hand equip slot {}", g_leftHandSlot ? "resolved" : "not found; Equip Left disabled");
        g_rightHandSlot = RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x00013F42);
        logger::info("DovahHub: right-hand equip slot {}", g_rightHandSlot ? "resolved" : "not found; Equip Right (spells) disabled");

        LoadSettings();
        ApplyControllerSettings();
        // Web access: the page files, and everything sent fresh when a browser connects.
        DovahHub::Web::Configure({ GetWritableWebDirectory, []() {
            SKSE::GetTaskInterface()->AddTask([]() {
                if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
                    return;
                }
                // The in-game page gets its own refresh when it opens.
                DovahHub::Web::BrowsersOnly(!g_isOpen);
                if (g_saveReady.load()) {
                    RefreshEverything(g_view);
                } else {
                    RefreshSettings(g_view, "");
                }
                DovahHub::Web::BrowsersOnly(false);
            });
        } });
        // HUD lines and the browser pairing page, in DovahHub's language, from the page's catalogue.
        DovahHub::NativeText::Configure({ GetWritableWebDirectory, []() { return std::string(DovahHub::Core::LanguageCode()); } });
        ApplyWebAccess();

        static InputSink inputSink;
        if (auto* inputManager = RE::BSInputDeviceManager::GetSingleton()) {
            inputManager->AddEventSink(&inputSink);
            logger::info("DovahHub: SKSE input sink registered");
            StartGamepadFeed();
        } else {
            logger::error("DovahHub: failed to register SKSE input sink");
        }

        static LootSink lootSink;
        if (auto* scriptEvents = RE::ScriptEventSourceHolder::GetSingleton()) {
            scriptEvents->AddEventSink<RE::TESContainerChangedEvent>(&lootSink);
            logger::info("DovahHub: loot (container-changed) sink registered");
            static ActivateSink activateSink;
            scriptEvents->AddEventSink<RE::TESActivateEvent>(&activateSink);
            logger::info("DovahHub: loot (activation) sink registered for world pickups");
        } else {
            logger::error("DovahHub: failed to register loot sink; Loot history will stay empty");
        }

        static DeathSink deathSink;
        if (auto* scriptEvents = RE::ScriptEventSourceHolder::GetSingleton()) {
            scriptEvents->AddEventSink<RE::TESDeathEvent>(&deathSink);
            logger::info("DovahHub: bestiary (death) sink registered");
        } else {
            logger::error("DovahHub: failed to register death sink; the Bestiary will stay empty");
        }

        static JourneySink journeySink;
        if (auto* source = RE::LevelIncrease::GetEventSource()) {
            source->AddEventSink<RE::LevelIncrease::Event>(&journeySink);
        }
        if (auto* source = RE::LocationDiscovery::GetEventSource()) {
            source->AddEventSink<RE::LocationDiscovery::Event>(&journeySink);
        }
        if (auto* source = RE::DragonSoulsGained::GetEventSource()) {
            source->AddEventSink<RE::DragonSoulsGained::Event>(&journeySink);
        }
        if (auto* source = RE::SkillIncrease::GetEventSource()) {
            source->AddEventSink<RE::SkillIncrease::Event>(&journeySink);
        }
        if (auto* scriptEvents = RE::ScriptEventSourceHolder::GetSingleton()) {
            scriptEvents->AddEventSink<RE::TESQuestStageEvent>(&journeySink);
        }
        logger::info("DovahHub: journey sinks registered");

        static CraftingMenuSink craftingMenuSink;
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&craftingMenuSink);
            logger::info("DovahHub: crafting menu sink registered");
        } else {
            logger::error("DovahHub: failed to register crafting menu sink; crafting stays vanilla");
        }
    }

    void SKSEMessageHandler(SKSE::MessagingInterface::Message* message)
    {
        switch (message->type) {
        case SKSE::MessagingInterface::kPreLoadGame:
            ++g_obodyPresetRequest;
            g_saveReady = false;
            ++g_characterGeneration;
            ClearCharacterFileState();
            if (g_viewApi && g_viewApi->IsValid(g_view)) {
                g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSaveChanging && window.dovahhubSaveChanging();");
            }
            ++g_storyUiRequest;
            DovahHub::Biography::SetReady(false);
            DovahHub::Together::SetReady(false);
            DovahHub::Scrapbook::SetReady(false);
            DovahHub::Talk::SetReady(false);
            DovahHub::Homes::SetReady(false);
            break;
        case SKSE::MessagingInterface::kPostPostLoad:
            logger::info("DovahHub: received kPostPostLoad");
            ConnectOStim();
            DovahHub::ModuleHost::ConnectDovahMenu();
            break;
        case SKSE::MessagingInterface::kInputLoaded:
            logger::info("DovahHub: received kInputLoaded");
            OnInputLoaded();
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            logger::info("DovahHub: received kDataLoaded");
            // Some loaders send this on a loading thread; a task always runs on the game's own.
            SKSE::GetTaskInterface()->AddTask([]() {
                DovahHub::ModuleHost::MarkGameThread();
                logger::info("DovahHub: game thread is {}", ::GetCurrentThreadId());
            });
            StartPlayerLockWatch();
            CheckServedWebDirectory();
            DovahHub::ModuleHost::LoadManifests();
            DetectModules();
            DovahHub::ModuleHost::LogSuite();
            DovahHub::ModuleHost::ConnectDovahMenu();
            DovahHub::Biography::Configure({FormKey,[](){
                const auto* calendar=RE::Calendar::GetSingleton();
                return calendar?FormatGameDate(*calendar)+", "+FormatGameClock(calendar->GetHour()):std::string{};
            },ResolveQuestText,SkillName,
            // What's true of the player's life now, from the other tabs.
            [](){
                std::vector<DovahHub::Biography::LifeFact> facts;
                const auto family=DovahHub::Family::Snapshot(true);
                for(const auto& member:family.value("members",nlohmann::json::array())) {
                    const auto role=member.value("role",std::string{}), name=member.value("name",std::string{});
                    if((role!="spouse" && role!="child") || name.empty()) continue;
                    auto* actor=member.value("actor",0u) ? RE::TESForm::LookupByID<RE::Actor>(member.value("actor",0u)) : nullptr;
                    const auto key=actor ? FormKey(actor) : "family:"+std::to_string(member.value("id",0u));
                    facts.push_back({(role=="spouse" ? "spouse:" : "child:")+key,role=="spouse" ? "marriage" : "adoption",name,key,member.value("adopted",false) ? "adopted" : ""});
                }
                for(const auto& [key,name]:DovahHub::Homes::Owned()) if(!name.empty()) facts.push_back({"home:"+key,"home",name,key});
                for(const auto& companion:DovahHub::Together::Joined()) {
                    DovahHub::Biography::LifeFact fact{"companion:"+companion.value("key",std::string{}),"companion",companion.value("name",std::string{}),companion.value("key",std::string{})};
                    if(fact.subject.empty() || fact.subjectId.empty()) continue;
                    fact.days=companion.value("days",-1.0); fact.date=companion.value("date",std::string{}); fact.place=companion.value("place",std::string{});
                    facts.push_back(std::move(fact));
                }
                const auto stats=DovahHub::VanillaStats::Read();
                if(stats.available) {
                    std::map<std::string,std::uint32_t> values;
                    for(const auto& entry:stats.entries) values[DovahHub::Milestones::Normal(entry.name)]=entry.value;
                    for(const auto& m:DovahHub::Milestones::kTable) {
                        const auto found=values.find(DovahHub::Milestones::Normal(m.counter));
                        if(found==values.end()) continue;
                        for(std::size_t tier=1;tier<=m.Reached(found->second);++tier) {
                            DovahHub::Biography::LifeFact fact{"milestone:"+std::string(m.title)+":"+std::to_string(tier),"milestone",
                                std::string(m.title)+" "+DovahHub::Milestones::kNumerals[tier-1],"",std::string(m.noun)};
                            fact.value=found->second; facts.push_back(std::move(fact));
                        }
                    }
                }
                return facts;
            },
            // The game's own totals, for the story cover.
            [](){
                nlohmann::json totals=nlohmann::json::object();
                const auto stats=DovahHub::VanillaStats::Read();
                for(const auto& entry:stats.entries) {
                    if(entry.name=="Quests Completed") totals["quests"]=entry.value;
                    else if(entry.name=="Dragon Souls Collected") totals["dragons"]=entry.value;
                    else if(entry.name=="Locations Discovered") totals["places"]=entry.value;
                }
                return totals;
            },[](std::string_view key) { return FormFromKey(key); }},ModuleOn(Module::Story));
            DovahHub::Together::Configure({ FormKey,
                []() {
                    const auto* calendar = RE::Calendar::GetSingleton();
                    return calendar ? FormatGameDate(*calendar) : std::string{};
                },
                [](const RE::Actor* actor) { return actor && IsSummonActor(actor, actor->GetActorBase()); } });
            DovahHub::Scrapbook::Configure({ []() { return GetWritableWebDirectory(); }, []() { return g_isOpen || g_closePending; } });
            DovahHub::Biography::OnRecorded([](std::uint64_t id, const std::string& kind) { DovahHub::Scrapbook::Moment(id, kind); });
            DovahHub::Talk::Configure({ FormKey, []() {
                const auto* calendar = RE::Calendar::GetSingleton();
                return calendar ? FormatGameDate(*calendar) : std::string{};
            } });
            DovahHub::Homes::Configure({ FormKey,
                []() {
                    const auto* calendar = RE::Calendar::GetSingleton();
                    return calendar ? FormatGameDate(*calendar) : std::string{};
                },
                [](RE::Actor* actor) {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    return actor && player && (HasTalkedToPlayer(actor, player) || actor->IsPlayerTeammate());
                },
                []() {
                    // Family's spouse and children, by actor.
                    std::map<std::uint32_t, std::string> roles;
                    const auto family = DovahHub::Family::Snapshot();
                    for (const auto& member : family.value("members", nlohmann::json::array())) {
                        const auto actor = member.value("actor", 0u);
                        const auto role = member.value("role", std::string{});
                        if (actor && (role == "spouse" || role == "child")) roles[actor] = role;
                    }
                    return roles;
                } });
            FoldPerSaveFolders(GetPortraitDirectory());
            FoldPerSaveFolders(GetPortraitStore());
            MigratePortraitFolder();
            CarryOverPortraits();
            LoadCustomSkills();
            OnDataLoaded();
            WardrobeOnDataLoaded();
            StartWorldMapBuild();
            if (auto* ui = RE::UI::GetSingleton()) {
                ui->Register(kItem3DMenuName, Item3DMenu::Create);
                logger::info("DovahHub: item 3D test menu registered");
            }
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            // SKSE passes (void*)result (0 or 1), not the address of a bool.
            g_saveReady = message->data != nullptr && message->dataLen == sizeof(bool);
            ClearCharacterFileState();
            DovahHub::Biography::SetReady(g_saveReady.load());
            DovahHub::Together::SetReady(g_saveReady.load());
            DovahHub::Scrapbook::SetReady(g_saveReady.load());
            DovahHub::Talk::SetReady(g_saveReady.load());
            DovahHub::Homes::SetReady(g_saveReady.load());
            if (g_saveReady.load()) SKSE::GetTaskInterface()->AddTask([]() { DropBackgroundJourneyQuests(); });
            ShowServedFolderWarning();
            ResetMcm();
            ResetLootHistory("save loaded");
            WardrobeOnGameLoad();
            ResetMuseumLists();
            ClearDescriptionCache();
            ClearMapMarkerCache();
            ClearPeopleActorCache();
            break;
        case SKSE::MessagingInterface::kNewGame:
            g_saveReady = true;
            ++g_characterGeneration;
            ClearCharacterFileState();
            DovahHub::Biography::SetReady(true);
            DovahHub::Together::SetReady(true);
            DovahHub::Scrapbook::SetReady(true);
            DovahHub::Talk::SetReady(true);
            DovahHub::Homes::SetReady(true);
            ShowServedFolderWarning();
            ResetMcm();
            ResetLootHistory("new game");
            WardrobeOnGameLoad();
            ResetMuseumLists();
            ClearDescriptionCache();
            ClearMapMarkerCache();
            ClearPeopleActorCache();
            break;
        default:
            break;
        }
    }

}

SKSE_EXPORT bool SKSEPlugin_Query(SKSE::QueryInterface*, SKSE::PluginInfo* a_pluginInfo)
{
    a_pluginInfo->infoVersion = SKSE::PluginInfo::kVersion;
    a_pluginInfo->name = Plugin::NAME.data();
    a_pluginInfo->version = Plugin::VERSION.pack();
    return true;
}

// --- What the module host (ModuleHost.cpp) needs from here: the view, the tabs, and the outfit
// calls of DovahHub_API.h on the wardrobe (NPCs, wardrobe.json) and PlayerOutfits ("player",
// per save). Game thread unless a comment says otherwise. ---
namespace DovahHub::Core
{
    namespace
    {
        using DOVAHHUB_API::Result;

        // "Skyrim.esm|0x13BAB" and "Skyrim.esm|00013BAB" name the same form.
        std::string CanonicalKey(std::string_view a_key)
        {
            const auto bar = a_key.rfind('|');
            if (bar == std::string_view::npos || bar == 0) {
                return std::string(a_key);
            }
            auto hex = a_key.substr(bar + 1);
            if (hex.starts_with("0x") || hex.starts_with("0X")) {
                hex.remove_prefix(2);
            }
            std::uint32_t local = 0;
            const auto [end, error] = std::from_chars(hex.data(), hex.data() + hex.size(), local, 16);
            if (error != std::errc{} || end != hex.data() + hex.size()) {
                return std::string(a_key);
            }
            return std::string(a_key.substr(0, bar)) + "|" + HexFormId(local);
        }

        // A unique NPC's reference, from their base: nearby first, then every form (kept once found).
        RE::Actor* ReferenceOf(RE::TESNPC* a_npc)
        {
            static std::unordered_map<RE::FormID, RE::FormID> found;
            if (const auto it = found.find(a_npc->GetFormID()); it != found.end()) {
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(it->second); actor && actor->GetActorBase() == a_npc) {
                    return actor;
                }
            }
            RE::Actor* match = nullptr;
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                lists->ForAllActors([&](RE::Actor* a_actor) {
                    if (a_actor && a_actor->GetActorBase() == a_npc && !a_actor->IsDynamicForm()) {
                        match = a_actor;
                        return RE::BSContainer::ForEachResult::kStop;
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            if (!match) {
                const auto& [map, lock] = RE::TESForm::GetAllForms();
                const RE::BSReadLockGuard guard{ lock };
                if (map) {
                    for (const auto& entry : *map) {
                        auto* actor = entry.second && entry.second->GetFormType() == RE::FormType::ActorCharacter ? entry.second->As<RE::Actor>() : nullptr;
                        if (actor && actor->GetActorBase() == a_npc && !actor->IsDynamicForm()) {
                            match = actor;
                            break;
                        }
                    }
                }
            }
            if (match) {
                found[a_npc->GetFormID()] = match->GetFormID();
            }
            return match;
        }

        struct Target
        {
            RE::Actor* actor = nullptr;
            bool player = false;
            std::string key;  // the wardrobe's person key (the reference's FormKey), or "player"
            Result error = Result::Ok;
        };

        Target ResolveActor(const char* a_key)
        {
            Target target;
            if (!a_key || !*a_key) {
                target.error = Result::InvalidArgument;
                return target;
            }
            const std::string_view key(a_key, strnlen(a_key, 200));
            if (key == "player") {
                target.player = true;
                target.key = "player";
                target.actor = RE::PlayerCharacter::GetSingleton();
                target.error = target.actor ? Result::Ok : Result::NotFound;
                return target;
            }
            auto* form = FormFromKey(CanonicalKey(key));
            auto* actor = form ? form->As<RE::Actor>() : nullptr;
            if (!actor && form && form->Is(RE::FormType::NPC)) {
                actor = ReferenceOf(form->As<RE::TESNPC>());
            }
            auto* npc = actor ? actor->GetActorBase() : nullptr;
            if (!actor || actor->IsPlayerRef() || !npc) {
                target.error = Result::NotFound;
                return target;
            }
            if (!npc->IsUnique()) {
                target.error = Result::InvalidArgument;  // their outfit is every copy's
                return target;
            }
            target.actor = actor;
            target.key = FormKey(actor);
            return target;
        }

        bool NpcBusy(RE::Actor* a_actor)
        {
            return a_actor->IsDead() || a_actor->IsDisabled() || a_actor->IsInCombat() || g_wardrobePreviewing.contains(a_actor->GetFormID());
        }

        bool SameName(std::string_view a_left, std::string_view a_right)
        {
            return a_left.size() == a_right.size() && std::equal(a_left.begin(), a_left.end(), a_right.begin(), [](char x, char y) {
                return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
            });
        }

        // PlayerOutfits::Change answers at once, except for an equip that is under way.
        struct PlayerReply
        {
            bool called = false;
            bool ok = false;
            std::string message;
        };
        PlayerReply g_playerReply;

        void PlayerApiNotify(bool a_ok, const std::string& a_message)
        {
            g_playerReply = { true, a_ok, a_message };
            logger::info("DovahHub: player outfit (module API): {}", a_message);
            if (g_viewApi && g_viewApi->IsValid(g_view)) {
                SendPlayerOutfitState();
            }
        }

        void PlayerApiEquipNotify(bool a_ok, const std::string& a_message)
        {
            g_playerReply = { true, a_ok, a_message };
            logger::info("DovahHub: player outfit (module API): {}", a_message);
            PlayerOutfitEquipResultFrom(a_ok, a_message, "api");
        }

        PlayerReply PlayerChange(nlohmann::json a_request, DovahHub::PlayerOutfits::Notify a_notify)
        {
            a_request["epoch"] = DovahHub::PlayerOutfits::Epoch();
            g_playerReply = {};
            DovahHub::PlayerOutfits::Change(a_request.dump(), PlayerOutfitInventoryBusy, a_notify);
            return g_playerReply;
        }

        bool PlayerPresetExists(std::uint32_t a_id)
        {
            for (const auto& outfit : DovahHub::PlayerOutfits::Presets()["outfits"]) {
                if (outfit.value("id", 0u) == a_id) {
                    return true;
                }
            }
            return false;
        }

        // An outfit id from the API (0xFFFFFFFF = -1), or nullopt when it can't be one.
        std::optional<int> OutfitValue(std::uint32_t a_id)
        {
            if (a_id == 0xFFFFFFFFu) {
                return -1;
            }
            if (a_id > static_cast<std::uint32_t>((std::numeric_limits<int>::max)())) {
                return std::nullopt;
            }
            return static_cast<int>(a_id);
        }

        constexpr std::array<const char*, 4> kApiSituations{ "everyday", "town", "home", "bed" };
    }

    void RunScript(const std::string& a_script)
    {
        if (g_viewApi && g_viewApi->IsValid(g_view)) {
            g_viewApi->ExecuteJavaScript(g_view, a_script.c_str());
        }
    }

    Result OpenRoute(const std::string& a_route)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return Result::NotReady;
        }
        if (!g_isOpen && !InGame()) {
            logger::info("DovahHub: open of tab {} refused: no game loaded yet (main menu or loading)", a_route);
            return Result::NoSave;
        }
        const auto script = "window.dovahhubShowTab && window.dovahhubShowTab(" + EscapeJavaScriptString(a_route) + ");";
        if (g_isOpen) {
            g_viewApi->ExecuteJavaScript(g_view, script.c_str());
            return Result::Ok;
        }
        if (g_closePending || (g_viewApi->HasAnyFocus() && !g_viewApi->HasFocus(g_view))) {
            return Result::Busy;
        }
        // The tab first, so the first frame shown is the right one.
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        return OpenView() ? Result::Ok : Result::Busy;
    }

    bool CoreRouteAvailable(std::string_view a_route)
    {
        static constexpr std::string_view kAlways[] = { "people", "companions", "relationships", "family", "character", "stats",
            "milestones", "wardrobe", "homes", "journey", "library", "bestiary", "loot", "settings" };
        if (std::find(std::begin(kAlways), std::end(kAlways), a_route) != std::end(kAlways)) {
            return true;
        }
        if (a_route == "museum") {
            return g_settings.museumTab;
        }
        static constexpr std::pair<std::string_view, Module> kGated[] = { { "skills", Module::Skills }, { "inventory", Module::Inventory },
            { "magic", Module::Magic }, { "story", Module::Story }, { "quests", Module::Quests }, { "map", Module::Map }, { "mods", Module::Mods } };
        for (const auto& [route, module] : kGated) {
            if (route == a_route) {
                return ModuleOn(module);
            }
        }
        return false;
    }

    std::filesystem::path ViewDirectory()
    {
        return GetWritableWebDirectory();
    }

    const char* LanguageCode()
    {
        return kLanguageCodes[g_languageIndex.load() % std::size(kLanguageCodes)];
    }

    const char* HostName()
    {
        const std::string_view name = g_viewApi ? g_viewApi->Name() : "";
        return name.starts_with("Magelight") ? "Magelight" : name.starts_with("PrismaUI") ? "PrismaUI" : "None";
    }

    std::string OpenKeyName()
    {
        const auto code = g_settings.openScanCode;
        static constexpr std::pair<std::uint32_t, const char*> kKeys[] = {
            { 0x02, "1" }, { 0x03, "2" }, { 0x04, "3" }, { 0x05, "4" }, { 0x06, "5" }, { 0x07, "6" }, { 0x08, "7" }, { 0x09, "8" },
            { 0x0A, "9" }, { 0x0B, "0" }, { 0x10, "Q" }, { 0x11, "W" }, { 0x12, "E" }, { 0x13, "R" }, { 0x14, "T" }, { 0x15, "Y" },
            { 0x16, "U" }, { 0x17, "I" }, { 0x18, "O" }, { 0x19, "P" }, { 0x1E, "A" }, { 0x1F, "S" }, { 0x20, "D" }, { 0x21, "F" },
            { 0x22, "G" }, { 0x23, "H" }, { 0x24, "J" }, { 0x25, "K" }, { 0x26, "L" }, { 0x2C, "Z" }, { 0x2D, "X" }, { 0x2E, "C" },
            { 0x2F, "V" }, { 0x30, "B" }, { 0x31, "N" }, { 0x32, "M" }, { 0x3B, "F1" }, { 0x3C, "F2" }, { 0x3D, "F3" }, { 0x3E, "F4" },
            { 0x3F, "F5" }, { 0x40, "F6" }, { 0x41, "F7" }, { 0x42, "F8" }, { 0x43, "F9" }, { 0x44, "F10" }, { 0x57, "F11" }, { 0x58, "F12" }
        };
        for (const auto& [scan, name] : kKeys) {
            if (scan == code) {
                return name;
            }
        }
        return "N";
    }

    void OpenHub()
    {
        OpenView();
    }

    bool CloseHub()
    {
        if (!g_isOpen || g_closePending) {
            return false;
        }
        CloseView();
        return true;
    }

    std::string ActorKey(std::uint32_t a_refId)
    {
        auto* actor = a_refId ? RE::TESForm::LookupByID<RE::Actor>(a_refId) : nullptr;
        return actor ? FormKey(actor) : std::string();
    }

    std::string GameDate(double a_days)
    {
        const auto* calendar = RE::Calendar::GetSingleton();
        return calendar ? FormatGameDateOfDays(*calendar, a_days) : std::string();
    }

    Result SaveOutfit(const char* a_actor, const char* a_name, std::uint32_t* a_outId)
    {
        if (a_outId) {
            *a_outId = 0;
        }
        if (!g_saveReady.load()) {
            return Result::NoSave;
        }
        std::string name = a_name ? std::string(a_name, strnlen(a_name, 80)) : std::string();
        if (name.find_first_not_of(' ') == std::string::npos) {
            return Result::InvalidArgument;
        }
        const auto target = ResolveActor(a_actor);
        if (target.error != Result::Ok) {
            return target.error;
        }
        if (target.player) {
            const auto existing = DovahHub::PlayerOutfits::PresetIdByName(name);
            const auto reply = PlayerChange({ { "action", "capture" }, { "name", name }, { "id", existing } }, PlayerApiNotify);
            if (!reply.called || !reply.ok) {
                return Result::Refused;
            }
            if (a_outId) {
                *a_outId = DovahHub::PlayerOutfits::PresetIdByName(name);
            }
            return Result::Ok;
        }
        if (NpcBusy(target.actor)) {
            return Result::Refused;
        }
        if (!g_wardrobeLoaded) {
            LoadWardrobe();
        }
        std::vector<WardrobeItem> items;
        const auto worn = target.actor->GetInventory([](RE::TESBoundObject& a_object) { return a_object.IsArmor(); });
        for (const auto& [object, entry] : worn) {
            const auto& data = entry.second;
            auto* armor = object ? object->As<RE::TESObjectARMO>() : nullptr;
            if (!data || !data->IsWorn() || data->IsQuestObject() || !armor || IsBodyArmor(armor)) {
                continue;
            }
            if (items.size() >= 32) {
                break;
            }
            const char* piece = armor->GetName();
            items.push_back({ FormKey(armor), piece ? piece : "" });
        }
        WardrobeOutfit* outfit = nullptr;
        for (auto& existing : g_wardrobe.outfits) {
            if (SameName(existing.name, name)) {
                outfit = &existing;
            }
        }
        if (!outfit) {
            g_wardrobe.outfits.push_back({ g_wardrobe.nextId++, name, {} });
            outfit = &g_wardrobe.outfits.back();
        }
        outfit->items = std::move(items);
        const int id = outfit->id;
        const auto count = outfit->items.size();
        SaveWardrobe();
        SendWardrobeState();
        logger::info("DovahHub: module API saved what {} wears as outfit {} '{}' ({} piece(s))", target.key, id, name, count);
        if (a_outId) {
            *a_outId = static_cast<std::uint32_t>(id);
        }
        return Result::Ok;
    }

    Result EquipOutfit(const char* a_actor, std::uint32_t a_id)
    {
        if (!g_saveReady.load()) {
            return Result::NoSave;
        }
        const auto target = ResolveActor(a_actor);
        if (target.error != Result::Ok) {
            return target.error;
        }
        if (target.player) {
            if (a_id == 0 || a_id == 0xFFFFFFFFu) {
                return Result::InvalidArgument;  // the player has no "own outfit" to go back to
            }
            if (!PlayerPresetExists(a_id)) {
                return Result::NotFound;
            }
            const auto reply = PlayerChange({ { "action", "equip" }, { "id", a_id } }, PlayerApiEquipNotify);
            return reply.called && !reply.ok ? Result::Refused : Result::Ok;
        }
        if (!g_wardrobeLoaded) {
            LoadWardrobe();
        }
        const auto id = OutfitValue(a_id);
        if (!id || *id < 0 || (*id > 0 && !WardrobeOutfitById(*id))) {
            return Result::NotFound;
        }
        if (NpcBusy(target.actor)) {
            return Result::Refused;
        }
        if (*id > 0) {
            g_wardrobe.assignments[target.key] = *id;
        } else {
            g_wardrobe.assignments.erase(target.key);
        }
        SaveWardrobe();
        const auto handle = target.actor->GetHandle();
        SKSE::GetTaskInterface()->AddTask([handle]() {
            const auto actor = handle.get();
            if (!actor) {
                return;
            }
            WardrobeApplyAssigned(actor.get(), true, "api");
            if (g_isOpen) {
                NotifyWhenDressed(handle);
            }
            SendWardrobeState();
        });
        logger::info("DovahHub: module API: {} wears outfit {} as usual", target.key, *id);
        return Result::Ok;
    }

    Result SetSituationOutfit(const char* a_actor, DOVAHHUB_API::Situation a_situation, std::uint32_t a_id)
    {
        if (!g_saveReady.load()) {
            return Result::NoSave;
        }
        const auto situation = static_cast<std::size_t>(a_situation);
        if (situation > 3) {
            return Result::InvalidArgument;
        }
        const auto target = ResolveActor(a_actor);
        if (target.error != Result::Ok) {
            return target.error;
        }
        const auto id = OutfitValue(a_id);
        if (!id) {
            return Result::NotFound;
        }
        if (target.player) {
            const auto wanted = static_cast<std::uint32_t>((std::max)(0, *id));
            if (wanted && !PlayerPresetExists(wanted)) {
                return Result::NotFound;
            }
            auto presets = DovahHub::PlayerOutfits::Presets();
            auto slots = presets["slots"];
            if (!slots.is_array() || slots.size() != 4) {
                slots = nlohmann::json::array({ 0, 0, 0, 0 });
            }
            slots[situation] = wanted;
            const bool enabled = presets.value("automatic", false) || wanted != 0;
            const auto reply = PlayerChange({ { "action", "auto" }, { "enabled", enabled }, { "slots", slots } }, PlayerApiNotify);
            return reply.called && reply.ok ? Result::Ok : Result::Refused;
        }
        if (!g_wardrobeLoaded) {
            LoadWardrobe();
        }
        if (*id > 0 && !WardrobeOutfitById(*id)) {
            return Result::NotFound;
        }
        auto slots = g_wardrobe.situations[target.key];
        slots[situation] = *id;
        if (slots == std::array<int, 4>{}) {
            g_wardrobe.situations.erase(target.key);
        } else {
            g_wardrobe.situations[target.key] = slots;
        }
        // The situation tick re-dresses them when it differs from what they wear.
        SaveWardrobe();
        SendWardrobeState();
        logger::info("DovahHub: module API: {} {} outfit set to {}", target.key, kApiSituations[situation], *id);
        return Result::Ok;
    }

    const char* GetOutfitsJson(const char* a_actor)
    {
        static std::string out;
        nlohmann::json json;
        const auto finish = [&]() -> const char* {
            out = json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            return out.c_str();
        };
        if (!g_saveReady.load()) {
            json = { { "error", "no save loaded" } };
            return finish();
        }
        const bool libraryOnly = !a_actor || !*a_actor;
        const auto target = libraryOnly ? Target{} : ResolveActor(a_actor);
        if (!libraryOnly && target.error != Result::Ok) {
            json = { { "error", target.error == Result::NotFound ? "no such actor" : "not a unique actor" } };
            return finish();
        }
        if (target.player) {
            const auto presets = DovahHub::PlayerOutfits::Presets();
            const auto slots = presets.value("slots", nlohmann::json::array({ 0, 0, 0, 0 }));
            json = { { "outfits", presets["outfits"] }, { "automatic", presets.value("automatic", false) }, { "usual", slots[0] } };
            for (std::size_t i = 0; i < 4; ++i) {
                json["situations"][kApiSituations[i]] = slots[i];
            }
            return finish();
        }
        if (!g_wardrobeLoaded) {
            LoadWardrobe();
        }
        json["outfits"] = nlohmann::json::array();
        for (const auto& outfit : g_wardrobe.outfits) {
            json["outfits"].push_back({ { "id", outfit.id }, { "name", outfit.name } });
        }
        if (!libraryOnly) {
            const auto usual = g_wardrobe.assignments.find(target.key);
            json["usual"] = usual != g_wardrobe.assignments.end() ? usual->second : 0;
            const auto slots = g_wardrobe.situations.find(target.key);
            for (std::size_t i = 0; i < 4; ++i) {
                json["situations"][kApiSituations[i]] = slots != g_wardrobe.situations.end() ? slots->second[i] : 0;
            }
        }
        return finish();
    }
}

extern "C" DLLEXPORT bool SKSEAPI SKSEPlugin_Load(const SKSE::LoadInterface* a_skse)
{
    REL::Module::reset();

    // SKSE::Init starts DovahHub.log afresh, so keep the last session's log beside it first.
    if (const auto directory = SKSE::log::log_directory()) {
        std::error_code error;
        const auto current = *directory / "DovahHub.log";
        if (std::filesystem::exists(current, error)) {
            std::filesystem::copy_file(current, *directory / "DovahHub.previous.log",
                                       std::filesystem::copy_options::overwrite_existing, error);
        }
    }

    SKSE::Init(a_skse);
    DovahHub::ModuleHost::MarkGameThread();
    logger::info("DovahHub: plugin load");
    CarryOverFromWayframe();
    logger::info("DovahHub: SKSE initialized");
    InstallLockTracer();

    const auto* messaging = SKSE::GetMessagingInterface();
    if (!messaging) {
        logger::critical("DovahHub: failed to acquire SKSE messaging interface");
        return false;
    }

    const bool listenerRegistered = messaging->RegisterListener("SKSE", SKSEMessageHandler);
    logger::info("DovahHub: SKSE message listener registration ({})",
                 listenerRegistered ? "true" : "false");
    if (!listenerRegistered) {
        logger::critical("DovahHub: failed to register SKSE message listener");
        return false;
    }

    // Per-character history lives in the SKSE co-save.
    if (const auto* serialization = SKSE::GetSerializationInterface()) {
        serialization->SetUniqueID(kCosaveId);
        serialization->SetSaveCallback(OnCosaveSave);
        serialization->SetLoadCallback(OnCosaveLoad);
        serialization->SetRevertCallback(OnCosaveRevert);
        logger::info("DovahHub: co-save callbacks registered");
    } else {
        logger::error("DovahHub: SKSE serialization unavailable; the Bestiary will not be saved");
    }

    return true;
}
