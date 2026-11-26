#include "pch.h"
#include "Character.h"
#include "HubView.h"
#include "JsEscape.h"
#include "SafeNumber.h"
#include "PeopleFacts.h"
#include "UiText.h"

// DHUB-195: moved from main.cpp's hub/Character.inc as it was, into a translation unit of its own. the Character sheet (read-only player numbers: actor values, the player's spells, two globals and the bounties)
namespace DovahHub::Character
{
    // The names this section used in main.cpp.
    using DovahHub::Inventory::InventoryMap;
    using DovahHub::Inventory::InventoryOf;
    using DovahHub::HubView::g_viewApi;
    using DovahHub::JsEscape::EscapeJavaScriptString;
    using DovahHub::SafeNumber::FormatRecordValue;
    using DovahHub::PeopleFacts::ResolvePlayerName;
    using DovahHub::Ui;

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

    using DovahHub::JsEscape::AppendStringArray;  // DHUB-195: src/JsEscape.h

    void RefreshCharacter(Host::View::ViewHandle view, const InventoryMap* sharedInventory)  // its default is in the header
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
}
