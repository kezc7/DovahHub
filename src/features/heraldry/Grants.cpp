#include "pch.h"
#include "Plugin.h"

#include "HeraldParts.h"

#include <chrono>
#include <thread>

#include "GameThread.h"
#include "core/ArmsStore.h"
#include "core/Json.h"
#include "core/Localization.h"
#include "api/DovahStable_API.h"  // DHUB-217: one copy, in src/api
#include "dovah-api/DovahWorks_API.h"

namespace dovah::Herald::detail
{
    // ---- DHR-20: earned heraldry -----------------------------------------------------------------------------------
    // Game thread. A grant opens its part (it never changes anyone's arms) and is told once in Your Story.
    void GrantPart(Grant a_grant, std::string_view a_why)
    {
        if (g_earned.Has(a_grant)) return;
        g_earned.Add(a_grant);
        logger::info("earned: {} ({})", Name(a_grant), a_why);
        if (g_quietStory) logger::info("earned: Your Story's line held back (the self-test)");
        else if (g_hub && g_module && DOVAHHUB_API::Has095(g_hub)) {
            // the line in the language chosen for DovahHeraldry, as the Herald tab is
            const auto  lang = g_settings.Effective();
            const bool  sun = a_grant == Grant::Sovngarde;
            std::string text, subject;
            // DHR-20, guild offices: the office's charge and its line
            static constexpr std::array<std::pair<std::string_view, std::string_view>, 4> kOffices{ {
                { "Eye with rays", "I became Arch-Mage, and the eye with rays is mine to bear on my arms." },
                { "Battle-axe", "I became Harbinger, and the battle-axe is mine to bear on my arms." },
                { "Lozenge over a ring", "I became Guild Master, and the lozenge over a ring is mine to bear on my arms." },
                { "Open hand", "I became the Listener, and the open hand is mine to bear on my arms." },
            } };
            if (a_grant == Grant::Foal || a_grant == Grant::Reclamator) {
                // DHR-20, sibling deeds
                const bool foal = a_grant == Grant::Foal;
                subject = std::string(Translate(foal ? "Rampant horse" : "Cogwheel", lang));
                text = std::string(Translate(foal ? "A foal of mine was born, and the horse in every posture is mine to bear on my arms."
                                                  : "I built my first Reclamator, and the cogwheel is mine to bear on my arms.",
                                             lang));
            } else if (IsOffice(a_grant)) {
                const auto& [label, line] = kOffices[static_cast<std::size_t>(a_grant) - static_cast<std::size_t>(Grant::ArchMage)];
                subject = std::string(Translate(label, lang));
                text = std::string(Translate(line, lang));
            } else if (const auto hold = HoldOf(a_grant)) {
                // DHR-20, thanes: "Whiterun: I was made its Thane, ..."; the hold is the line's subject
                subject = std::string(Translate(HoldLabel(*hold), lang));
                text = std::string(Translate("{0}: I was made its Thane, and its canton is mine to bear on my arms.", lang));
                if (const auto at = text.find("{0}"); at != std::string::npos) text.replace(at, 3, subject);
            } else {
                subject = std::string(Translate(sun ? "Sun" : "Dragon", lang));
                text = std::string(Translate(sun ? "I walked in Sovngarde, and the sun is mine to bear on my arms." : "I took a dragon's soul, and the dragon is mine to bear on my arms.", lang));
            }
            const auto event = std::format(R"({{"key":"heraldry:{}","kind":"achieved","subject":"{}","text":"{}"}})", Name(a_grant), JsonEscape(subject), JsonEscape(text));
            const auto  result = g_hub->AddStoryEvent(g_module, event.c_str());
            logger::info("earned: Your Story {}", result == DOVAHHUB_API::Result::Ok ? "has the line" : result == DOVAHHUB_API::Result::Duplicate ? "has it already" : "didn't take the line");
        }
    }

    // the first dragon soul: when one is taken, and on load for a save that has souls to spend already
    void CheckDragonSouls()
    {
        GameThread::Note("the dragon soul check");
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (player && player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kDragonSouls) > 0) GrantPart(Grant::Dragon, "a dragon soul");
    }

    struct SoulSink final : RE::BSTEventSink<RE::DragonSoulsGained::Event>
    {
        RE::BSEventNotifyControl ProcessEvent(const RE::DragonSoulsGained::Event* a_event, RE::BSTEventSource<RE::DragonSoulsGained::Event>*) override
        {
            if (a_event && a_event->souls > 0) GameThread::Defer("the dragon soul grant", [] { GrantPart(Grant::Dragon, "a dragon soul taken"); });
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    SoulSink g_soulSink;

    // DHR-20, part 2: Sovngarde, when the player stands in it, and on load for a save past its quest (MQ305)
    void CheckSovngarde()
    {
        GameThread::Note("the Sovngarde check");
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!data || !player) return;
        auto*      world = data->LookupForm<RE::TESWorldSpace>(0x2EE41, "Skyrim.esm");     // Sovngarde
        auto*      quest = data->LookupForm<RE::TESQuest>(0x46EF2, "Skyrim.esm");         // MQ305, Sovngarde
        const bool there = world && player->GetWorldspace() == world;
        if (there || (quest && quest->IsCompleted())) GrantPart(Grant::Sovngarde, there ? "standing in Sovngarde" : "Sovngarde's quest done");
    }

    bool ThanesLeft();   // DHR-20, thanes: a hold whose canton isn't earned yet
    bool OfficesLeft();  // DHR-20, guild offices: an office whose charge isn't earned yet

    struct PlaceSink final : RE::BSTEventSink<RE::TESActorLocationChangeEvent>
    {
        RE::BSEventNotifyControl ProcessEvent(const RE::TESActorLocationChangeEvent* a_event, RE::BSTEventSource<RE::TESActorLocationChangeEvent>*) override
        {
            // DHR-94: what is earned is the game thread's: looked at there
            if (!a_event || a_event->actor.get() != RE::PlayerCharacter::GetSingleton()) return RE::BSEventNotifyControl::kContinue;
            GameThread::Defer("the Sovngarde check", [] { if (!g_earned.Has(Grant::Sovngarde)) CheckSovngarde(); });
            GameThread::Defer("the thane check", [] { if (ThanesLeft()) CheckThanes(); });
            GameThread::Defer("the guild office check", [] { if (OfficesLeft()) CheckOffices(); });
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    PlaceSink g_placeSink;

    // DHR-20, thanes: who the player is Thane of, as the game keeps it (Earned.h's ThaneRecords): the variables the
    // jarl's ceremony sets on FavorJarlsMakeFriends' script. On load, a little after a thane quest moves on, and on
    // each change of place while a hold is still to be earned.
    ThaneRead ReadThanes()
    {
        ThaneRead out;
        auto*     data = RE::TESDataHandler::GetSingleton();
        auto*     vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto*     quest = data ? data->LookupForm<RE::TESQuest>(kThaneQuest, "Skyrim.esm") : nullptr;
        auto*     policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        // DHR-68: a hold not read is no hold's Thane, and left out of the Thane's canton row
        const auto all = [&] {
            for (const auto& r : ThaneRecords()) out.unread.push_back(r.hold);
        };
        if (!quest || !policy) return all(), out.why = "Skyrim.esm's FavorJarlsMakeFriends isn't there", out;
        RE::BSTSmartPointer<RE::BSScript::Object> script;
        const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
        if (!vm->FindBoundObject(handle, std::string(kThaneScript).c_str(), script) || !script) return all(), out.why = "FavorJarlsMakeFriendsScript isn't on its quest", out;
        out.script = true;
        for (const auto& r : ThaneRecords()) {
            bool thane = false;
            int  read = 0;
            for (const auto name : { r.imperial, r.sons }) {
                const auto* v = script->GetVariable(RE::BSFixedString(std::string(name)));
                if (!v) {
                    out.missing.emplace_back(name);
                    continue;
                }
                ++read;
                if (v->IsInt() && v->GetSInt() != 0) thane = true;
            }
            if (thane) out.thane.push_back(r.hold);
            if (!read) out.unread.push_back(r.hold);
        }
        return out;
    }

    void CheckThanes()
    {
        GameThread::Note("the thane check");
        static bool told = false;  // what couldn't be read, once a session
        const auto  read = ReadThanes();
        if (!told && (!read.script || !read.missing.empty())) {
            told = true;
            logger::warn("thanes: {}, so {} Thane's canton is opened by play", read.script ? "FavorJarlsMakeFriendsScript has no " + read.missing.front() : read.why,
                         read.script ? "that hold's" : "no");
        }
        for (const auto hold : read.thane) GrantPart(ThaneOf(hold), std::format("Thane of {}", HoldName(hold)));
        if (read.unread != g_thaneUnread) {
            g_thaneUnread = read.unread;
            std::string names;
            for (const auto hold : g_thaneUnread) names += (names.empty() ? "" : ", ") + std::string(HoldName(hold));
            logger::info("thanes: the Thane's canton row leaves out {}", names.empty() ? std::string("no hold") : names);  // DHR-68
        }
    }

    // DHR-20, guild offices: who heads a guild, as the game keeps it (Earned.h's OfficeRecords): a faction the
    // questline's last stage puts the player in, or that questline's quest completed. On load, a little after one of
    // those quests moves on, and on each change of place while an office is left.
    std::vector<Grant> ReadOffices()
    {
        std::vector<Grant> out;
        auto*              data = RE::TESDataHandler::GetSingleton();
        auto*              player = RE::PlayerCharacter::GetSingleton();
        if (!data || !player) return out;
        for (const auto& r : OfficeRecords()) {
            bool held = false;
            if (r.faction)
                if (const auto* faction = data->LookupForm<RE::TESFaction>(r.faction, "Skyrim.esm")) held = player->IsInFaction(faction);
            if (r.quest)
                if (const auto* quest = data->LookupForm<RE::TESQuest>(r.quest, "Skyrim.esm")) held = held || quest->IsCompleted();
            if (held) out.push_back(r.grant);
        }
        return out;
    }

    void CheckOffices()
    {
        GameThread::Note("the guild office check");
        for (const auto grant : ReadOffices()) GrantPart(grant, "the office held");
    }

    // DHR-20, sibling deeds: what DovahStable and DovahWorks say, each only when installed
    DeedsRead ReadDeeds()
    {
        DeedsRead out;
        if (const auto* stable = DOVAHSTABLE_API::RequestApi(); stable && stable->GetHorsesJson && stable->GetHorseJson) {
            out.stable = true;
            // a foal born in the player's stable carries a "Born" bond entry while it is among its last twelve
            const auto roster = json::Parse(stable->GetHorsesJson() ? std::string(stable->GetHorsesJson()) : std::string());
            if (roster && (*roster)["horses"].IsArray())
                for (const auto& horse : (*roster)["horses"].Items()) {
                    if (!horse["uuid"].IsString()) continue;
                    const char* raw = stable->GetHorseJson(horse["uuid"].AsString().c_str());
                    const auto  sheet = json::Parse(raw ? std::string(raw) : std::string());
                    if (!sheet || !(*sheet)["log"].IsArray()) continue;
                    for (const auto& entry : (*sheet)["log"].Items())
                        if (entry["what"].IsString() && entry["what"].AsString() == "Born") out.foal = true;
                    if (out.foal) break;
                }
        }
        if (const auto* works = DOVAHWORKS_API::RequestApi(); works && works->GetMachinesJson) {
            out.works = true;
            const char* raw = works->GetMachinesJson();
            const auto  machines = json::Parse(raw ? std::string(raw) : std::string());
            if (machines && machines->IsArray())
                for (const auto& m : machines->Items())
                    if (m["machine"].IsString() && m["machine"].AsString() == "reclamator") out.reclamator = true;
        }
        return out;
    }

    void CheckDeeds()
    {
        GameThread::Note("the sibling deeds check");
        const auto read = ReadDeeds();
        if (read.foal) GrantPart(Grant::Foal, "a foal in DovahStable's stable");
        if (read.reclamator) GrantPart(Grant::Reclamator, "a Reclamator built in DovahWorks");
    }

    void OnStableMessage(SKSE::MessagingInterface::Message* a_message)
    {
        if (a_message && a_message->type == DOVAHSTABLE_API::kBorn)
            GameThread::Defer("the sibling deeds check", [] { if (!g_earned.Has(Grant::Foal)) GrantPart(Grant::Foal, "a foal born in DovahStable"); });
    }

    void OnWorksMessage(SKSE::MessagingInterface::Message* a_message)
    {
        if (a_message && a_message->type == DOVAHWORKS_API::kMsgNetworkChanged)
            GameThread::Defer("the sibling deeds check", [] { if (!g_earned.Has(Grant::Reclamator)) CheckDeeds(); });
    }

    // on load, a few seconds on, once DovahStable and DovahWorks have read the save too
    void CheckDeedsSoon()
    {
        if (g_earned.Has(Grant::Foal) && g_earned.Has(Grant::Reclamator)) return;
        GameThread::After("the sibling deeds check", std::chrono::seconds(5), [] { CheckDeeds(); });  // DHR-94: on the pump
    }

    bool OfficesLeft()
    {
        return std::ranges::any_of(OfficeRecords(), [](const OfficeRecord& r) { return !g_earned.Has(r.grant); });
    }

    bool ThanesLeft()
    {
        for (int h = 0; h < static_cast<int>(Hold::kCount); ++h)
            if (!g_earned.Has(ThaneOf(static_cast<Hold>(h)))) return true;
        return false;
    }

    // the jarls' thane quests (Favor250 to Favor258, Riften's FreeformRiftenThane): the ceremony's fragment sets the
    // variable after the stage is set, so look a moment later
    struct StageSink final : RE::BSTEventSink<RE::TESQuestStageEvent>
    {
        RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* a_event, RE::BSTEventSource<RE::TESQuestStageEvent>*) override
        {
            static constexpr std::uint32_t kQuests[] = { 0xA2C86, 0x65BDF, 0xA2C9B, 0xA2C9E, 0xA2CA6, 0xA34CE, 0xA34D4, 0xA34D7, 0xA34DE };
            // DHR-20, guild offices: MG08, C06, TGLeadership, DB04
            static constexpr std::uint32_t kOfficeQuests[] = { 0x1F258, 0x1CEF6, 0xD7D69, 0x1EA53 };
            if (!a_event) return RE::BSEventNotifyControl::kContinue;
            auto*      data = RE::TESDataHandler::GetSingleton();
            const auto is = [&](std::uint32_t id) {
                const auto* q = data ? data->LookupForm<RE::TESQuest>(id, "Skyrim.esm") : nullptr;
                return q && q->GetFormID() == a_event->formID;
            };
            // DHR-94: which holds and offices are left is the game thread's to say, at 1.5 and 7.5 s, on the pump
            const bool thane = std::ranges::any_of(kQuests, is);
            const bool office = std::ranges::any_of(kOfficeQuests, is);
            for (const int ms : { 1500, 7500 }) {
                if (thane) GameThread::After("the thane check", std::chrono::milliseconds(ms), [] { if (ThanesLeft()) CheckThanes(); });
                if (office) GameThread::After("the guild office check", std::chrono::milliseconds(ms), [] { if (OfficesLeft()) CheckOffices(); });
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    StageSink g_stageSink;
    Earned   g_earned;            // game thread; read by requests (also on the game thread)
    std::vector<Hold> g_thaneUnread;  // DHR-68: the holds whose Thane the game couldn't say, from the last check
    bool     g_quietStory = false;

    void InstallGrants()
    {
        if (auto* souls = RE::DragonSoulsGained::GetEventSource()) souls->AddEventSink(&g_soulSink);
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESActorLocationChangeEvent>(&g_placeSink);
            events->AddEventSink<RE::TESQuestStageEvent>(&g_stageSink);  // DHR-20, thanes
        }
        // DHR-20, sibling deeds: DovahStable's births and DovahWorks' machines
        if (auto* messaging = SKSE::GetMessagingInterface()) {
            messaging->RegisterListener("DovahStable", OnStableMessage);
            messaging->RegisterListener("DovahWorks", OnWorksMessage);
        }
    }

    void FeedSouls(float a_souls)
    {
        RE::DragonSoulsGained::Event event{};
        event.souls = a_souls;
        g_soulSink.ProcessEvent(&event, nullptr);
    }
}
