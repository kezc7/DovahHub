#include "pch.h"
#include "Magic.h"
#include "HubView.h"
#include "InventoryRules.h"
#include "JsEscape.h"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// DHUB-195: moved from main.cpp's hub/Museum.inc (the spell rows) and hub/Magic.inc (the actions, descriptions and the
// spell refresh) as it was, into a translation unit of its own. The Magic tab.
namespace DovahHub::Magic
{
    // The names this section used in main.cpp.
    using DovahHub::HubView::g_viewApi;
    using DovahHub::JsEscape::EscapeJavaScriptString;
    using DovahHub::InventoryRules::g_rightHandSlot;
    using DovahHub::InventoryRules::g_leftHandSlot;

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
}
