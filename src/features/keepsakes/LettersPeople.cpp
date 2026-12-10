#include "pch.h"
#include "Plugin.h"

#include "Letters.h"
#include "LettersShared.h"
#include "GameThread.h"
#include <chrono>
#include <map>
#include <thread>
#include "Bounties.h"
#include "Hub.h"
#include "Reading.h"
#include "Records.h"
#include "Saves.h"
#include "SelfTest.h"
#include "Util.h"
#include "core/Forms.h"
#include "core/GameDate.h"
#include "core/LetterText.h"
#include "core/Localization.h"
#include "core/Mail.h"
#include "core/Outbox.h"
#include "core/Senders.h"

// Letters: who can write, and who they are (DovahHub's People, the game's own facts about an actor; DKS-19).
namespace keepsakes::letters::detail
{
    // A unique NPC's reference, from their base: nearby first, then every form (kept once found). After DovahHub's
    // ReferenceOf (same author).
    RE::Actor* ReferenceOf(const RE::TESNPC* a_npc)
    {
        static std::unordered_map<RE::FormID, RE::FormID> found;
        if (const auto it = found.find(a_npc->GetFormID()); it != found.end())
            if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(it->second); actor && actor->GetActorBase() == a_npc) return actor;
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
            if (map)
                for (const auto& entry : *map) {
                    auto* actor = entry.second && entry.second->GetFormType() == RE::FormType::ActorCharacter ? entry.second->As<RE::Actor>() : nullptr;
                    if (actor && actor->GetActorBase() == a_npc && !actor->IsDynamicForm()) {
                        match = actor;
                        break;
                    }
                }
        }
        if (match) found[a_npc->GetFormID()] = match->GetFormID();
        return match;
    }

    // the actor a sender's key names: a reference (DovahHub's People), or a base NPC (the game's family records,
    // a stablemaster)
    RE::Actor* ActorOf(std::string_view a_key)
    {
        auto* form = a_key.empty() ? nullptr : util::FromKey(a_key);
        if (!form) return nullptr;
        if (auto* actor = form->As<RE::Actor>()) return actor;
        if (const auto* npc = form->As<RE::TESNPC>()) return ReferenceOf(npc);
        return nullptr;
    }

    // DKS-19: what the game says about someone, for mail::CannotWrite and mail::NotMourned (src/core/Senders.h)
    mail::Being BeingOf(RE::Actor* a_actor)
    {
        mail::Being b;
        if (!a_actor) return b;
        b.found = true;
        // DKS-48: the keywords are looked up once (People's every row comes through here)
        enum : std::size_t { kNPC, kCreature, kAnimal, kUndead, kGhost, kDaedra, kDwarven, kVampire, kCount };
        static std::array<RE::BGSKeyword*, kCount> keywords{};
        static bool                                looked = false;
        if (!looked) {
            if (auto* data = RE::TESDataHandler::GetSingleton()) {
                constexpr std::array<RE::FormID, kCount> ids{ 0x013794, 0x013795, 0x013798, 0x013796, 0x0D205E, 0x013797, 0x01397A, 0x0A82BB };
                for (std::size_t i = 0; i < kCount; ++i) keywords[i] = data->LookupForm<RE::BGSKeyword>(ids[i], "Skyrim.esm");
                looked = true;
            }
        }
        const auto race = a_actor->GetRace();
        const auto has = [&](std::size_t a_keyword) {
            auto* keyword = keywords[a_keyword];
            return keyword && (a_actor->HasKeyword(keyword) || (race && race->HasKeyword(keyword)));
        };
        b.person = has(kNPC);                           // ActorTypeNPC
        b.creature = has(kCreature) || has(kAnimal);    // ActorTypeCreature, ActorTypeAnimal
        b.undead = has(kUndead);                        // ActorTypeUndead
        b.ghost = has(kGhost);                          // ActorTypeGhost
        b.vampire = has(kVampire);                      // Vampire
        b.daedra = has(kDaedra);                        // ActorTypeDaedra
        b.automaton = has(kDwarven);                    // ActorTypeDwarven
        const auto life = a_actor->AsActorState() ? a_actor->AsActorState()->GetLifeState() : RE::ACTOR_LIFE_STATE::kAlive;
        b.reanimated = life == RE::ACTOR_LIFE_STATE::kReanimate ||
                       (a_actor->AsMagicTarget() && a_actor->AsMagicTarget()->HasEffectWithArchetype(RE::EffectArchetypes::ArchetypeID::kReanimate));
        b.dead = a_actor->IsDead();
        b.commanded = a_actor->IsCommandedActor();
        b.summoned = a_actor->IsSummoned();
        b.disabled = a_actor->IsDisabled();
        b.deleted = a_actor->IsDeleted();
        return b;
    }

    // "" when the sender a key names may write now; else why not
    std::string CannotWrite(std::string_view a_key) { return std::string(mail::CannotWrite(BeingOf(ActorOf(a_key)))); }

    const DOVAHHUB_API::DovahHubApi1* People() { return hub::Api() && DOVAHHUB_API::HasKeepsakes(hub::Api()) ? hub::Api() : nullptr; }

    // everyone DovahHub's People lists, alive
    std::vector<json::Value> Met()
    {
        std::vector<json::Value> out;
        const auto*              hub = People();
        if (!hub) return out;
        // DKS-48: DovahHub gives at most 500 a page; every page is read (a long playthrough meets more)
        constexpr std::uint32_t kPage = 500, kPages = 40;
        for (std::uint32_t page = 0; page < kPages; ++page) {
            const auto list = json::Parse(gamethread::Read("GetPeopleJson", hub->GetPeopleJson(kPage, page * kPage)));
            if (!list) break;
            const auto& items = (*list)["items"].Items();
            for (const auto& p : items) {
                if (p["dead"].AsBool(false)) continue;
                // DKS-19: People lists whoever the player met; only living people write
                if (!CannotWrite(p["key"].AsString()).empty()) continue;
                out.push_back(p);
            }
            const auto total = (*list)["total"].IsNumber() ? static_cast<std::uint64_t>((*list)["total"].AsNumber()) : 0;
            if (items.size() < kPage || (page + 1) * static_cast<std::uint64_t>(kPage) >= total) break;
        }
        return out;
    }

    // friends (game rank Friend or better), the closest first, at most a_count, never a_not; a_hold is a hold key
    // ("Whiterun"), and People's "hold" is matched by its hold key too (DKS-48: it may be "Whiterun Hold", a town, or
    // the game's name in the shown language)
    std::vector<json::Value> Friends(std::size_t a_count, std::string_view a_not, std::string_view a_hold)
    {
        auto people = Met();
        std::erase_if(people, [&](const json::Value& p) {
            return p["gameRank"].AsNumber() < 1 || p["key"].AsString() == a_not || (!a_hold.empty() && HoldKeyOf(p["hold"].AsString()) != a_hold);
        });
        std::ranges::stable_sort(people, [](const json::Value& a, const json::Value& b) { return a["gameRank"].AsNumber() > b["gameRank"].AsNumber(); });
        if (people.size() > a_count) people.resize(a_count);
        return people;
    }

    std::vector<json::Value> Writers(std::size_t a_count, double a_minRank, std::string_view a_seed, std::string_view a_not, std::string_view a_hold)
    {
        auto people = Met();
        std::erase_if(people, [&](const json::Value& p) {
            return p["gameRank"].AsNumber() < a_minRank || p["key"].AsString() == a_not || (!a_hold.empty() && HoldKeyOf(p["hold"].AsString()) != a_hold);
        });
        std::vector<mail::Candidate> candidates;
        for (const auto& p : people) candidates.push_back({ p["key"].AsString(), p["gameRank"].AsNumber() });
        std::vector<json::Value> out;
        for (const auto& key : mail::PickWriters(candidates, g_mail.All(), util::Now(), a_count, a_seed))
            if (const auto it = std::ranges::find_if(people, [&](const json::Value& p) { return p["key"].AsString() == key; }); it != people.end())
                out.push_back(*it);
        return out;
    }

    std::uint32_t Variant(std::string_view a_key) { return static_cast<std::uint32_t>(std::hash<std::string_view>{}(a_key) % 2); }

    // DKS-48: within reach of each other: in the same cell, or both outside in the same worldspace (outdoors the cells
    // are a grid, and two refs a step apart can stand in two of them)
    bool Near(const RE::TESObjectREFR* a_one, const RE::TESObjectREFR* a_other, float a_reach)
    {
        const auto* one = a_one ? a_one->GetParentCell() : nullptr;
        const auto* other = a_other ? a_other->GetParentCell() : nullptr;
        if (!one || !other) return false;
        const bool together = one == other ||
                              (!one->IsInteriorCell() && !other->IsInteriorCell() && a_one->GetWorldspace() && a_one->GetWorldspace() == a_other->GetWorldspace());
        return together && a_one->GetPosition().GetDistance(a_other->GetPosition()) <= a_reach;
    }

    // a guard, or the player's housecarl, writes roughly
    bool Rough(std::string_view a_key)
    {
        auto* form = util::FromKey(a_key);
        auto* actor = form ? form->As<RE::Actor>() : nullptr;
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* housecarls = data ? data->LookupForm<RE::TESFaction>(0x0A2C8D, "Skyrim.esm") : nullptr;  // PlayerHousecarlFaction
        return actor && (actor->IsGuard() || (housecarls && actor->IsInFaction(housecarls)));
    }

    mail::Letter From(const json::Value& a_person, mail::Trigger a_trigger, mail::Voice a_voice, std::string a_key)
    {
        if (a_voice == mail::Voice::Warm && a_trigger != mail::Trigger::LongAway && Rough(a_person["key"].AsString())) a_voice = mail::Voice::Rough;
        mail::Letter l;
        l.trigger = a_trigger;
        l.voice = a_voice;
        l.from = a_person["key"].AsString();
        l.fromName = a_person["name"].AsString();
        l.key = std::move(a_key);
        l.variant = Variant(l.key);
        return l;
    }

    std::string PlayerName()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        return player && player->GetDisplayFullName() ? player->GetDisplayFullName() : "";
    }
}
