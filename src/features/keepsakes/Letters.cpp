#include "pch.h"
#include "Plugin.h"

#include "Timer.h"  // DHUB-217: DovahHub's one timer thread (src/Timer.h)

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

// Letters in the game (DKS-12 to DKS-14, DKS-17 to DKS-20): what prompts one (DovahHub's story events: a wedding, a
// child, a home, a milestone; deaths and the game's family records; thirty days from the spouse; a friend's rank
// rising; becoming Thane; wanted posters), the timer and the events. The rest is in the Letters*.cpp files
// (LettersShared.h lists them).
namespace keepsakes::letters::detail
{
    // the game's family records: an NPC's relatives, and how
    struct Relative
    {
        RE::TESNPC* npc;
        bool        spouse;
    };
    std::map<const RE::TESNPC*, std::vector<Relative>> g_family;

    void BuildFamily()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) return;
        std::size_t links = 0;
        for (auto* r : data->GetFormArray<RE::BGSRelationship>()) {
            if (!r || !r->npc1 || !r->npc2) continue;
            const bool family = r->assocType && r->assocType->flags.all(RE::BGSAssociationType::FLAGS::kFamily);
            const bool spouse = r->level == RE::BGSRelationship::RELATIONSHIP_LEVEL::kLover;
            if (!family && !spouse) continue;
            g_family[r->npc1].push_back({ r->npc2, spouse });
            g_family[r->npc2].push_back({ r->npc1, spouse });
            ++links;
        }
        logger::info("Letters: {} family links from the game's relationship records", links);
    }

    // the hold an event happened in: the event's region, else where the player is
    std::string RegionHold(const json::Value& a_event)
    {
        const auto region = a_event["region"].IsString() ? a_event["region"].AsString() : "";
        if (!region.empty()) return region;
        return bounties::HoldName(bounties::PlayerHold());
    }

    // DKS-17: a horse bought from a stablemaster; a week later they write about its extended warranty
    void Warranty(const mail::HorseSale& a_sale, const json::Value& a_event)
    {
        const auto   hold = RegionHold(a_event);
        mail::Letter l;
        l.trigger = mail::Trigger::Warranty;
        l.voice = mail::Voice::Rough;
        if (auto* seller = a_sale.seller.empty() ? nullptr : util::FromKey(a_sale.seller)) {
            const char* name = seller->GetName();
            if (name && *name) l.from = a_sale.seller, l.fromName = name;
        }
        if (l.fromName.empty()) l.fromName = Format("The stablemaster of {0}", util::Language(), { hold });
        l.subject = a_event["subject"].AsString();
        l.place = hold;
        l.key = mail::WarrantyKey(a_sale, hub::Current().warrantyEveryHorse);
        l.variant = Variant(l.key + ":" + a_sale.horse);
        l.after = util::Now() + mail::kWarrantyDays;
        logger::info("Letters: warranty: {} bought from {} ({}); its letter waits until game day {:.1f}", l.subject.empty() ? "a horse" : l.subject, l.fromName,
            a_sale.seller.empty() ? "no seller in the event" : a_sale.seller, l.after);
        Queue(std::move(l));
    }

    // DKS-18: the player has risen in Whiterun (Breezehome, or Thane of Whiterun), so Nazeem writes, once a
    // playthrough, and only while he is a living person (a reanimated Nazeem isn't)
    void Nazeem(std::string_view a_why)
    {
        if (std::ranges::any_of(g_mail.All(), [](const mail::Letter& l) { return l.key == mail::kNazeemKey; })) return;  // already written
        if (const auto why = CannotWrite(mail::kNazeem); !why.empty()) {
            logger::info("Letters: Nazeem would write ({}), but he is {}: no letter", a_why, why);
            return;
        }
        const auto*  npc = util::FromKey(mail::kNazeem);
        mail::Letter l;
        l.trigger = mail::Trigger::Nazeem;
        l.voice = mail::Voice::Snob;
        l.from = std::string(mail::kNazeem);
        l.fromName = npc && npc->GetName() && *npc->GetName() ? npc->GetName() : "Nazeem";
        l.place = bounties::HoldName("Whiterun");
        l.key = std::string(mail::kNazeemKey);
        l.variant = Variant(l.key + ":" + std::string(a_why));
        logger::info("Letters: Nazeem writes ({})", a_why);
        Queue(std::move(l));
    }

    // DKS-20: the first trade with Belethor brings his advert, once a playthrough, while he is a living person
    void Belethor()
    {
        if (std::ranges::any_of(g_mail.All(), [](const mail::Letter& l) { return l.key == mail::kBelethorKey; })) return;  // already sent
        if (const auto why = CannotWrite(mail::kBelethor); !why.empty()) {
            logger::info("Letters: Belethor would send his advert, but he is {}: none", why);
            return;
        }
        const auto*  npc = util::FromKey(mail::kBelethor);
        mail::Letter l;
        l.trigger = mail::Trigger::Belethor;
        l.voice = mail::Voice::Merchant;
        l.from = std::string(mail::kBelethor);
        l.fromName = npc && npc->GetName() && *npc->GetName() ? npc->GetName() : "Belethor";
        l.place = bounties::HoldName("Whiterun");
        l.key = std::string(mail::kBelethorKey);
        l.variant = Variant(l.key + std::to_string(static_cast<int>(util::Now())));
        logger::info("Letters: the first trade with Belethor: his advert follows");
        Queue(std::move(l));
    }

    // a barter with Belethor: his gold, then the player's, when it opens; a trade when the player's gold changed
    // by the time it closes
    std::optional<std::int32_t> g_barterGold;

    void OnStory(const json::Value& a_event)
    {
        const auto kind = a_event["kind"].AsString();
        const auto subject = a_event["subject"].AsString();
        const auto subjectId = a_event["subjectId"].AsString();
        logger::info("Letters: story event {} ({})", kind, subject);
        if (const auto sale = mail::HorseSaleOf(a_event["source"].AsString(), kind, a_event["key"].AsString())) {
            Warranty(*sale, a_event);
            return;
        }
        if (kind == "marriage") {
            g_watch.spouse = subjectId;
            g_watch.together = util::Now();
            for (const auto& friendly : Writers(2, 1, "married:" + subjectId, subjectId)) {  // DKS-71: two friends, not the closest two
                auto l = From(friendly, mail::Trigger::Married, mail::Voice::Warm, "married:" + subjectId + ":" + friendly["key"].AsString());
                l.subject = subject;
                l.gold = 50;
                Queue(std::move(l));
            }
        } else if (kind == "adoption") {
            if (!subjectId.empty() && std::ranges::find(g_watch.children, subjectId) == g_watch.children.end()) g_watch.children.push_back(subjectId);
            for (const auto& friendly : Writers(1, 1, "adopted:" + subjectId)) {
                auto l = From(friendly, mail::Trigger::Adopted, mail::Voice::Warm, "adopted:" + subjectId + ":" + friendly["key"].AsString());
                l.subject = subject;
                Queue(std::move(l));
            }
        } else if (kind == "home") {
            const auto   hold = RegionHold(a_event);
            mail::Letter l;
            l.trigger = mail::Trigger::BoughtHome;
            l.voice = mail::Voice::Formal;
            l.fromName = Format("The steward of {0}", util::Language(), { hold });
            l.subject = subject;
            l.place = hold;
            l.key = "home:" + subjectId;
            l.variant = Variant(l.key);
            Queue(std::move(l));
            // Whiterun's only home for sale is Breezehome, bought from its steward in Dragonsreach
            if (hold == bounties::HoldName("Whiterun") || bounties::PlayerHold() == "Whiterun") Nazeem("bought a home in Whiterun");
        } else if (kind == "milestone") {
            // DKS-71: only milestones a person would hear of and write about (src/core/Writers.cpp); no letter for a
            // nirnroot
            if (mail::MilestoneLine(a_event["key"].AsString()).empty()) {
                logger::info("Letters: milestone {}: not one worth a letter", a_event["key"].AsString());
                return;
            }
            const auto hold = RegionHold(a_event);
            // the tier's name; DovahHub leaves "title" empty for some tiers (Horse Master I, in some games), and the
            // subject has it then
            const auto title = a_event["title"].AsString().empty() ? subject : a_event["title"].AsString();
            // DKS-48: People and the region name the hold their own ways ("Whiterun Hold", "Whiterun", a town): matched
            // by hold key, and where the region is no hold the game knows, the hold the player is in
            auto holdKey = HoldKeyOf(hold);
            if (holdKey.empty()) holdKey = bounties::PlayerHold();
            if (holdKey.empty()) {
                logger::info("Letters: milestone {}: no hold for {}", title, hold);
                return;
            }
            // DKS-71: anyone the player knows in that hold, friends likelier, those who wrote lately less, nobody twice
            // in a week
            auto nearby = Writers(1, 0, a_event["key"].AsString(), {}, holdKey);
            if (nearby.empty()) {
                logger::info("Letters: milestone {}: nobody the player knows in {} who hasn't written this week", title, hold);
                return;
            }
            auto l = From(nearby.front(), mail::Trigger::Milestone, nearby.front()["gameRank"].AsNumber() >= 1 ? mail::Voice::Warm : mail::Voice::Formal,
                "milestone:" + a_event["key"].AsString());
            l.extra = title;
            l.place = hold;
            Queue(std::move(l));
        }
    }

    // DKS-71: an older save's waiting letters these rules would never send (a nirnroot, the same writer twice in a week)
    // are dropped on load
    void DropUnsendable()
    {
        std::size_t dropped = 0;
        for (const auto id : mail::Unsendable(g_mail.All())) {
            if (const auto* l = g_mail.Find(id)) Log(*l, "dropped on load (DKS-71: not sent under the new rules)");
            if (g_mail.Drop(id)) ++dropped;
        }
        if (dropped) logger::info("Letters: {} waiting letters dropped on load (DKS-71)", dropped);
    }

    // DHUB-217: DovahHub's kMsgStoryEvent, told in-process by DovahHub (ModuleHost::Dispatch), not through a listener
    void OnStoryEvent(std::string a_json)
    {
        if (!g_ready) return;
        // DovahHub's story messages didn't always come on the game thread (DKS-16: four other threads in some load
        // orders), and OnStory reads People: copied, and run there
        gamethread::Run("story event", [text = std::move(a_json)] {
            if (!g_ready) return;
            if (const auto event = json::Parse(text)) {
                if ((*event)["source"].AsString() == "keepsakes") return;  // our own moments
                OnStory(*event);
            }
        });
    }

    // someone has died: their family writes. a_dead's facts are read as the death happened (a thrall's commanded
    // mark doesn't outlast it)
    void OnDeath(RE::Actor* a_dead, RE::Actor* a_killer, const mail::Being& a_facts, bool a_teammate)
    {
        const auto* base = a_dead ? a_dead->GetActorBase() : nullptr;
        const auto  it = base ? g_family.find(base) : g_family.end();
        if (it == g_family.end()) return;
        const bool byPlayer = a_killer && a_killer->IsPlayerRef();
        const bool follower = a_teammate;
        if (!byPlayer && !follower) return;
        const auto name = a_dead->GetDisplayFullName() ? std::string(a_dead->GetDisplayFullName()) : std::string();
        // DKS-19: a summon, a thrall wearing off, a reanimated corpse killed again, a pet: no family letters
        if (const auto why = mail::NotMourned(a_facts); !why.empty()) {
            logger::info("Letters: {} died ({}): no family letters", name, why);
            return;
        }
        const auto* hub = People();
        for (const auto& relative : it->second) {
            const auto key = util::FormKey(relative.npc);
            std::string relativeName = relative.npc->GetName() ? relative.npc->GetName() : "";
            // DKS-19: only a living person writes (a dead, missing or reanimated relative doesn't)
            if (const auto why = CannotWrite(key); !why.empty()) {
                logger::info("Letters: {}'s relative {} can't write: {}", name, relativeName, why);
                continue;
            }
            // a killing: only family the player has met (DovahHub's People), and alive
            if (byPlayer) {
                if (!hub) continue;
                const auto person = json::Parse(gamethread::Read("GetPersonJson", hub->GetPersonJson(key.c_str(), 3)));
                if (!person || !(*person)["key"].IsString() || (*person)["dead"].AsBool(false)) continue;
                mail::Letter l;
                l.trigger = mail::Trigger::KilledKin;
                l.from = key;
                l.fromName = (*person)["name"].AsString();
                l.subject = name;
                l.key = "kin:" + util::FormKey(base) + ":" + key;
                l.variant = Variant(l.key);
                // a spouse or parent grieves; a brother or sister may want blood
                l.voice = relative.spouse || l.variant == 0 ? mail::Voice::Grieving : mail::Voice::Threat;
                Queue(std::move(l));
            } else {
                mail::Letter l;
                l.trigger = mail::Trigger::FollowerDied;
                l.voice = mail::Voice::Grieving;
                l.from = key;
                l.fromName = relativeName;
                l.subject = name;
                l.key = "follower:" + util::FormKey(base) + ":" + key;
                l.variant = Variant(l.key);
                Queue(std::move(l));
            }
        }
    }

    // the Jarl's letter to a new Thane of a_hold (a hold key)
    mail::Letter ThaneLetter(std::string_view a_hold)
    {
        const auto   name = bounties::HoldName(a_hold);
        mail::Letter l;
        l.trigger = mail::Trigger::Thane;
        l.voice = mail::Voice::Formal;
        l.fromName = Format("The Jarl of {0}", util::Language(), { name });
        l.place = name;
        l.key = "thane:" + std::string(a_hold);
        l.variant = Variant(l.key);
        return l;
    }

    void OnStage(RE::FormID a_quest, std::uint16_t a_stage)
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data || a_quest != data->LookupFormID(0x087E24, "Skyrim.esm")) return;
        const auto hold = mail::ThaneHold(a_stage);  // FavorJarlsMakeFriends (src/core/Mail.h)
        if (hold.empty()) return;
        logger::info("Letters: Thane of {} (FavorJarlsMakeFriends stage {})", hold, a_stage);
        Queue(ThaneLetter(hold));
        if (hold == "Whiterun") Nazeem("Thane of Whiterun");
    }

    void OnBounty(const bounty::Change& a_change)
    {
        if (a_change.to == bounty::Tier::None || a_change.from != bounty::Tier::None) return;  // only when posters first go up
        const auto hold = bounties::HoldName(a_change.hold);
        const auto friends = Writers(1, 1, std::format("posters:{}:{:.0f}", a_change.hold, util::Now()), {}, a_change.hold);  // DKS-48: by hold key
        if (friends.empty()) {
            logger::info("Letters: posters in {}: no friend there to write (or all wrote this week)", hold);
            return;
        }
        auto l = From(friends.front(), mail::Trigger::Posters, mail::Voice::Warm, std::format("posters:{}:{:.0f}", a_change.hold, util::Now()));
        l.place = hold;
        l.extra = std::to_string(a_change.total);
        Queue(std::move(l));
    }

    // every few seconds: thirty days from the spouse; once a game day: whose rank rose
    void Daily()
    {
        const auto now = util::Now();
        // DKS-48: the family the player leaves at home: the spouse and the adopted children, married or not, each only
        // while they can write (not dead, reanimated, disabled or deleted)
        struct Member
        {
            std::string key;
            RE::Actor*  actor;
            bool        child;
        };
        std::vector<Member> family;
        if (!g_watch.spouse.empty() && CannotWrite(g_watch.spouse).empty())
            if (auto* spouse = ActorOf(g_watch.spouse)) family.push_back({ g_watch.spouse, spouse, false });
        for (const auto& child : g_watch.children)
            if (CannotWrite(child).empty())
                if (auto* kid = ActorOf(child)) family.push_back({ child, kid, true });
        if (!family.empty()) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (g_watch.together < 0) g_watch.together = now;  // an adoption without a wedding starts the count here
            if (std::ranges::any_of(family, [&](const Member& m) { return Near(m.actor, player, 3000.0f); })) g_watch.together = now;
            if (now - g_watch.together >= kAwayDays) {
                const auto block = static_cast<int>(now / kAwayDays);
                for (const auto& m : family) {
                    mail::Letter l;
                    l.trigger = mail::Trigger::LongAway;
                    l.voice = m.child ? mail::Voice::Child : mail::Voice::Warm;
                    l.from = m.key;
                    l.fromName = m.actor->GetDisplayFullName() ? m.actor->GetDisplayFullName() : "";
                    l.key = m.child ? std::format("away:{}:{}", block, m.key) : std::format("away:{}", block);
                    l.variant = Variant(m.child ? std::format("away:{}", block) : l.key);
                    Queue(std::move(l));
                }
                g_watch.together = now;  // the next one in another thirty days
            }
        }
        if (static_cast<int>(now) == static_cast<int>(g_watch.snapshot) && g_watch.snapshot >= 0) return;
        const bool first = g_watch.snapshot < 0;
        g_watch.snapshot = now;
        for (const auto& person : Met()) {
            const auto key = person["key"].AsString();
            const auto rank = static_cast<std::int32_t>(person["gameRank"].AsNumber());
            const auto before = g_watch.ranks.find(key);
            if (!first && before != g_watch.ranks.end() && rank > before->second && rank >= 1) {
                auto l = From(person, mail::Trigger::FriendRankRose, mail::Voice::Warm, std::format("friend:{}:{}", key, rank));
                if (const auto* hub = People())
                    if (const auto detail = json::Parse(gamethread::Read("GetPersonJson", hub->GetPersonJson(key.c_str(), 5))))
                        for (const auto& told : (*detail)["told"].Items())
                            if (told["kind"].AsString() == "conversation" && !told["text"].AsString().empty()) {
                                l.extra = told["text"].AsString();
                                break;
                            }
                l.place = person["hold"].AsString();
                l.gold = l.variant ? 25 : 0;
                Queue(std::move(l));
            }
            g_watch.ranks[key] = rank;
        }
        logger::info("Letters: ranks noted for {} people{}", g_watch.ranks.size(), first ? " (the first day: no letters)" : "");
    }


    struct Sinks final : RE::BSTEventSink<RE::TESDeathEvent>, RE::BSTEventSink<RE::TESQuestStageEvent>, RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            if (!g_ready || !a_event || a_event->menuName != RE::BarterMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
            if (a_event->opening) {
                const auto target = RE::TESObjectREFR::LookupByHandle(RE::BarterMenu::GetTargetRefHandle());
                const auto* actor = target ? target->As<RE::Actor>() : nullptr;
                const auto  belethor = actor && util::FormKey(actor->GetActorBase()) == util::FormKey(util::FromKey(mail::kBelethor));
                gamethread::Run("barter", [belethor] {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    g_barterGold = belethor && player ? std::optional(util::Gold(player)) : std::nullopt;
                });
            } else {
                gamethread::Run("barter", [] {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (g_barterGold && player && util::Gold(player) != *g_barterGold) Belethor();
                    g_barterGold.reset();
                });
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
        {
            if (!g_ready || !a_event || !a_event->dead || !a_event->actorDying) return RE::BSEventNotifyControl::kContinue;
            auto* dying = a_event->actorDying->As<RE::Actor>();
            if (!dying) return RE::BSEventNotifyControl::kContinue;
            const auto dead = dying->GetFormID();
            const auto killer = a_event->actorKiller ? a_event->actorKiller->GetFormID() : 0u;
            const auto lookup = [](RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; };
            // read now: a thrall's or a summon's marks don't outlast its death. DKS-39: only on the game thread, where the
            // actor's effects are safe to walk; a death told on another thread is read when the job runs, from what is left
            if (gamethread::On()) {
                gamethread::Run("death", [dead, killer, lookup, facts = BeingOf(dying), teammate = dying->IsPlayerTeammate()] {
                    if (g_ready) OnDeath(lookup(dead), lookup(killer), facts, teammate);
                });
            } else {
                gamethread::Run("death", [dead, killer, lookup] {
                    auto* actor = lookup(dead);
                    if (g_ready && actor) OnDeath(actor, lookup(killer), BeingOf(actor), actor->IsPlayerTeammate());
                });
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* a_event, RE::BSTEventSource<RE::TESQuestStageEvent>*) override
        {
            if (g_ready && a_event) gamethread::Run("quest stage", [quest = a_event->formID, stage = a_event->stage] { OnStage(quest, stage); });
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // DHUB-217: one beat of DovahHub's shared timer (src/Timer.h, DHUB-193), in place of a sleeping thread of its own
    void Timer()
    {
        if (g_ready) gamethread::Run("letters day", [] {
            // nothing is sent or delivered while the self-test runs: what it queues is put back when it ends
            if (!g_ready || selftest::Running()) return;
            Daily();
            Deliver();
            TrySend();
            Visits();
        });
    }
}

namespace keepsakes::letters
{
    void StoryEvent(std::string a_json) { detail::OnStoryEvent(std::move(a_json)); }

    using namespace detail;

    // ---- the self-test (DKS-23) ----

    std::uint32_t QueueThaneForTest(std::string_view a_hold, std::string& a_why)
    {
        if (!hub::Current().letters) {
            a_why = "letters are switched off";
            return 0;
        }
        auto l = ThaneLetter(a_hold);
        l.key = std::format("selftest:{}:{:.4f}", l.key, util::Now());
        const auto* queued = g_mail.Queue(std::move(l), util::Now());
        if (!queued) a_why = "the queue refused it";
        else Log(*queued, "queued by the self-test");
        return queued ? queued->id : 0;
    }

    std::vector<ThaneGuess> ThaneForTest()
    {
        std::vector<ThaneGuess> out;
        const auto              lang = util::Language();
        for (const auto stage : mail::kThaneStages) {
            const auto hold = mail::ThaneHold(stage);
            const auto letter = ThaneLetter(hold);
            out.push_back({ stage, std::string(hold), bounties::HoldName(hold), mail::Compose(letter, lang, PlayerName()).body });
        }
        return out;
    }

    std::string Report()
    {
        return std::format("{} letters, {} waiting; spouse {}, {} children; {} ranks noted", g_mail.All().size(), g_mail.Waiting(),
            g_watch.spouse.empty() ? "none" : g_watch.spouse, g_watch.children.size(), g_watch.ranks.size());
    }

    void Register()
    {
        RegisterRecords();
        saves::OnForget([] { g_barterGold.reset(); });  // a barter open in the last save isn't this one's (SAVE-LEAK)
        saves::OnLoaded([] {
            g_ready = true;
            NameBooks();
            EndVisitsOnLoad();  // a guest held at the player's home in that save goes free
            FindAwayBooks();
            DropUnsendable();
            const auto* hub = hub::Api();
            logger::info("Letters: {} in this save, {} waiting; DovahHub's story messages {}, People {}", g_mail.All().size(), g_mail.Waiting(),
                hub && DOVAHHUB_API::HasStoryMessages(hub) ? "heard" : "not available (before 0.96.4)",
                People() ? "read" : "not available (before 0.97.0): no letters from friends or kin");
        });
    }

    void Install()
    {
        BuildFamily();
        static Sinks sinks;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESDeathEvent>(&sinks);
            events->AddEventSink<RE::TESQuestStageEvent>(&sinks);
        }
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&sinks);
        }
        bounties::OnChange(OnBounty);
        reading::OnOpen(forms::kLetterFirst, forms::kLetterCount, Read, true);
        // DKS-24: the player's own sealed letters read as notes too (their words, as written)
        reading::OnOpen(forms::kSealedFirst, forms::kSealedCount, [](std::uint32_t a_book) { logger::info("Letters: the player reread their sealed letter in book {}", a_book); }, true);
        InstallMailboxes();
        InstallSealedWatch();
        hub::SetItems("letters", Items);
        hub::SetPageExtras("letters", AddThreads);
        hub::OnSection("people", "Letters", PeopleRows);
        hub::OnRequest("writeOptions", WriteOptions);
        hub::OnRequest("writeLetter", WriteLetter);
        hub::OnSettingsChanged([](const Settings& a_before, const Settings& a_after) {
            if (a_before.Effective() != a_after.Effective()) NameBooks();
        });
        DovahHub::Timer::Shared().Every(std::chrono::seconds(10), detail::Timer, DovahHub::Timer::LogName("Keepsakes: the letters' day"));
    }
}
