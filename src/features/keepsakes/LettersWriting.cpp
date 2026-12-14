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
#include "core/CarePackage.h"
#include "core/Mail.h"
#include "core/Outbox.h"
#include "core/Senders.h"

// Letters: the player's own (DKS-22, DKS-24). The page's requests, the desk, sealing, delivery on the letter's day, and
// the answers (which pick up what the player wrote, and say yes or no to an invitation).
namespace keepsakes::letters::detail
{
    // ---- the player's own letters (DKS-22) ---------------------------------------------------------------------

    std::int32_t Carried(RE::FormID a_form)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* object = data ? data->LookupForm<RE::TESBoundObject>(a_form, "Skyrim.esm") : nullptr;
        if (!player || !object) return 0;
        const auto counts = player->GetInventoryCounts();
        const auto it = counts.find(object);
        return it == counts.end() ? 0 : it->second;
    }

    bool TakeFromPlayer(RE::FormID a_form, std::int32_t a_count)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* object = data ? data->LookupForm<RE::TESBoundObject>(a_form, "Skyrim.esm") : nullptr;
        if (!player || !object || a_count <= 0) return a_count <= 0;
        player->RemoveItem(object, a_count, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
        return true;
    }

    // the hold key a place name belongs to ("Whiterun Hold" or "Whiterun" -> "Whiterun"), or "". DKS-48: People's hold
    // and DovahHub's story region may also name a town or a city (inside one, the region is the town's name, "Windhelm"):
    // the game's location of that name, and the hold it lies in. Kept once found; names don't change in a session.
    std::string HoldKeyOf(std::string_view a_hold)
    {
        if (a_hold.empty()) return {};
        for (const auto& hold : bounties::Holds())
            if (a_hold == hold.key || a_hold == bounties::HoldName(hold.key)) return std::string(hold.key);
        static std::map<std::string, std::string, std::less<>> found;
        if (const auto it = found.find(a_hold); it != found.end()) return it->second;
        std::string key;
        auto*       data = RE::TESDataHandler::GetSingleton();
        if (!data) return {};
        for (auto* location : data->GetFormArray<RE::BGSLocation>()) {
            if (!location || !location->GetName() || a_hold != location->GetName()) continue;
            for (auto* up = location->parentLoc; up && key.empty(); up = up->parentLoc)
                for (const auto& hold : bounties::Holds())
                    if (up->GetFormID() == data->LookupFormID(hold.location, "Skyrim.esm")) key = std::string(hold.key);
            if (!key.empty()) break;
        }
        found.emplace(std::string(a_hold), key);
        return key;
    }

    // Actor.SetRelationshipRank(player, rank), the game's own, through the script VM (game thread)
    bool SetRank(RE::Actor* a_actor, std::int32_t a_rank)
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!policy || !a_actor || !player) return false;
        const auto handle = policy->GetHandleForObject(RE::Actor::FORMTYPE, a_actor);
        if (handle == policy->EmptyHandle()) return false;
        std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ RE::MakeFunctionArguments(static_cast<RE::Actor*>(player), std::move(a_rank)) };
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
        return vm->DispatchMethodCall(handle, "Actor", "SetRelationshipRank", arguments.get(), none);
    }

    // whom the player can write to: everyone People lists whom they've met and who can write back (Met)
    std::vector<json::Value> Writable() { return Met(); }

    // DKS-24: at a desk, where the inkwell and quill on it are the player's to use: an inkwell set down within reach, or
    // a noble's writing desk
    bool AtDesk()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* cell = player ? player->GetParentCell() : nullptr;
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!cell || !data) return false;
        // DKS-64: and the player's own writing box
        const auto*                     box = records::Form(forms::kWritingBox);
        const std::array<RE::FormID, 4> desks{ data->LookupFormID(kInkwell, "Skyrim.esm"), data->LookupFormID(kNobleDesk1, "Skyrim.esm"),
            data->LookupFormID(kNobleDesk2, "Skyrim.esm"), box ? box->GetFormID() : 0xFFFFFFFFu };
        bool       found = false;
        const auto look = [&](RE::TESObjectREFR* a_ref) {
            const auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
            if (base && !a_ref->IsDisabled() && !a_ref->IsDeleted() && std::ranges::find(desks, base->GetFormID()) != desks.end()) {
                found = true;
                return RE::BSContainer::ForEachResult::kStop;
            }
            return RE::BSContainer::ForEachResult::kContinue;
        };
        // DKS-48: outside, every loaded cell around the player (a desk across a cell border is still within reach)
        if (auto* tes = RE::TES::GetSingleton(); tes && !cell->IsInteriorCell()) tes->ForEachReferenceInRange(player, kDeskReach, look);
        else cell->ForEachReferenceInRange(player->GetPosition(), kDeskReach, look);
        return found;
    }

    std::vector<Home> Homes()
    {
        std::vector<Home> out;
        const auto*       hub = People();
        if (!hub) return out;
        const auto homes = json::Parse(gamethread::Read("GetHomesJson", hub->GetHomesJson()));
        if (!homes) return out;
        for (const auto& h : (*homes)["items"].Items()) {
            Home home;
            home.name = h["name"].AsString();
            for (const auto& c : h["cells"].Items())
                if (c.IsString() && !c.AsString().empty()) home.cells += (home.cells.empty() ? "" : ";") + c.AsString();
            if (!home.name.empty() && !home.cells.empty()) out.push_back(std::move(home));
        }
        return out;
    }

    std::int32_t RankOf(std::string_view a_key)
    {
        if (const auto* hub = People())
            if (const auto person = json::Parse(gamethread::Read("GetPersonJson", hub->GetPersonJson(std::string(a_key).c_str(), 0))))
                return static_cast<std::int32_t>((*person)["gameRank"].AsNumber());
        return 0;
    }

    // the page asks what it can offer: who, what for, where they're writing, the costs, and why not when it can't
    std::optional<std::string> WriteOptions(const json::Value& a_payload)
    {
        const auto lang = util::Language();
        if (!gamethread::On()) {
            auto busy = json::Value::Obj();
            busy.Set("why", json::Value::Str(std::string(Translate("Try again in a moment.", lang))));
            return busy.Dump();
        }
        mail::WriteCheck check{ Carried(kQuill) > 0, Carried(kInkwell) > 0, Carried(kPaper), Carried(kGold), g_outbox.OnTheirWay(), AtDesk() };
        const auto here = bounties::PlayerHold();
        auto       people = json::Value::Arr();
        for (const auto& p : Writable()) {
            const auto days = mail::DeliveryDays(here, HoldKeyOf(p["hold"].AsString()));
            auto       row = json::Value::Obj();
            row.Set("key", json::Value::Str(p["key"].AsString()));
            row.Set("name", json::Value::Str(p["name"].AsString()));
            row.Set("days", json::Value::Num(days));
            row.Set("postage", json::Value::Num(mail::Postage(days)));
            people.Push(std::move(row));
        }
        const auto homes = Homes();
        auto       homeRows = json::Value::Arr();
        for (const auto& h : homes) {
            auto row = json::Value::Obj();
            row.Set("key", json::Value::Str(h.cells));
            row.Set("name", json::Value::Str(h.name));
            homeRows.Push(std::move(row));
        }
        auto purposes = json::Value::Arr();
        for (const auto purpose : mail::kPurposes) {
            if (purpose == mail::Purpose::Invite && homes.empty()) continue;  // nowhere to invite anyone to
            auto row = json::Value::Obj();
            row.Set("value", json::Value::Str(std::string(mail::PurposeName(purpose))));
            row.Set("label", json::Value::Str(std::string(Translate(mail::PurposeKey(purpose), lang))));
            purposes.Push(std::move(row));
        }
        auto out = json::Value::Obj();
        out.Set("why", json::Value::Str(std::string(Translate(mail::CannotSend(check, 0), lang))));
        if (people.Size() == 0 && out["why"].AsString().empty())
            out.Set("why", json::Value::Str(std::string(Translate("Nobody you've met can take a letter yet.", lang))));
        out.Set("where", json::Value::Str(check.desk                     ? std::string(Translate("You're at a desk: its quill and inkwell are yours to use.", lang)) :
                                          check.quill && check.inkwell ? std::string(Translate("You write with your own quill and inkwell.", lang)) :
                                                                         std::string()));
        out.Set("gold", json::Value::Num(check.gold));
        out.Set("maxGift", json::Value::Num(std::min(mail::kMaxGift, check.gold)));
        out.Set("maxText", json::Value::Num(static_cast<double>(mail::kMaxText)));
        // DKS-55: Reply on a letter's card asks with whom; that person, if they can take a letter, is chosen first
        if (const auto& to = a_payload["to"]; to.IsString())
            for (const auto& p : people.Items())
                if (p["key"].AsString() == to.AsString()) out.Set("to", json::Value::Str(to.AsString()));
        out.Set("people", std::move(people));
        out.Set("purposes", std::move(purposes));
        out.Set("homes", std::move(homeRows));
        return out.Dump();
    }

    // the page's letter: checked again here, paid for, sealed and sent with the courier (DKS-70: no mailbox to post it at)
    std::optional<std::string> WriteLetter(const json::Value& a_payload)
    {
        const auto lang = util::Language();
        const auto fail = [&](std::string_view a_key) {
            auto out = json::Value::Obj();
            out.Set("error", json::Value::Str(std::string(Translate(a_key, lang))));
            return out.Dump();
        };
        if (!gamethread::On()) return fail("Try again in a moment.");
        if (!hub::Current().letters) return fail("Letters are turned off in Settings.");
        const auto key = a_payload["to"].IsString() ? a_payload["to"].AsString() : "";
        const auto purpose = mail::PurposeOf(a_payload["purpose"].IsString() ? a_payload["purpose"].AsString() : "");
        const auto text = mail::CleanText(a_payload["text"].IsString() ? a_payload["text"].AsString() : "");
        if (!purpose) return fail("Choose what the letter is for.");
        const json::Value* person = nullptr;
        const auto         people = Writable();
        for (const auto& p : people)
            if (p["key"].AsString() == key) person = &p;
        if (!person) return fail("Choose who to write to.");
        std::int32_t gold = 0;
        if (*purpose == mail::Purpose::Gift) {
            const double asked = a_payload["gold"].IsNumber() ? a_payload["gold"].AsNumber() : 0;
            gold = static_cast<std::int32_t>(std::clamp(asked, 0.0, static_cast<double>(mail::kMaxGift)));
            if (gold <= 0) return fail("Choose how much gold to send.");
        }
        Home home;
        if (*purpose == mail::Purpose::Invite) {
            const auto chosen = a_payload["home"].IsString() ? a_payload["home"].AsString() : "";
            for (const auto& h : Homes())
                if (h.cells == chosen) home = h;
            if (home.cells.empty()) return fail("Choose which home to invite them to.");
        }
        const auto here = bounties::PlayerHold();
        const auto toHold = HoldKeyOf((*person)["hold"].AsString());
        const auto days = mail::DeliveryDays(here, toHold);
        const auto cost = mail::Postage(days) + gold;
        mail::WriteCheck check{ Carried(kQuill) > 0, Carried(kInkwell) > 0, Carried(kPaper), Carried(kGold), g_outbox.OnTheirWay(), AtDesk() };
        if (const auto why = mail::CannotSend(check, cost); !why.empty()) return fail(why);
        mail::Outgoing o;
        o.purpose = *purpose;
        o.to = key;
        o.toName = (*person)["name"].AsString();
        o.toHold = toHold;
        o.text = text;
        o.gold = gold;
        o.home = home.cells;
        o.homeName = home.name;
        // DKS-49, DKS-70: sent first, paid for once it is
        const auto id = std::optional(g_outbox.Send(std::move(o), util::Now(), days));
        TakeFromPlayer(kPaper, 1);
        TakeFromPlayer(kGold, cost);
        const auto* sealed = g_outbox.Find(*id);
        logger::info("Letters: the player wrote to {} ({}{}, {} gold with it, {} postage, at {}); sealed and sent with the courier, {:.0f} day{} on the road",
            sealed->toName, mail::PurposeName(sealed->purpose), sealed->homeName.empty() ? "" : " to " + sealed->homeName, sealed->gold, cost - sealed->gold,
            check.desk ? "a desk" : "their own quill and inkwell", days, days == 1 ? "" : "s");
        util::Notify("Your letter to {0} is on its way.", { sealed->toName });
        if (const auto* hub = hub::Api(); hub && hub::Module() && DOVAHHUB_API::Has095(hub)) {
            auto e = json::Value::Obj();
            e.Set("key", json::Value::Str(std::format("wrote:{}", *id)));
            e.Set("kind", json::Value::Str("note"));
            e.Set("subject", json::Value::Str(sealed->toName));
            e.Set("text", json::Value::Str(Format("I wrote to {0}.", lang, { sealed->toName })));
            hub->AddStoryEvent(hub::Module(), e.Dump().c_str());
        }
        hub::Refresh();
        auto out = json::Value::Obj();
        out.Set("ok", json::Value::Boolean(true));
        out.Set("id", json::Value::Str(std::format("sent:{}", *id)));
        return out.Dump();
    }

    // the names an answer may pick up: everyone the player has met, and the holds
    std::vector<std::string> PeopleNames()
    {
        std::vector<std::string> out;
        for (const auto& p : Met())
            if (!p["name"].AsString().empty()) out.push_back(p["name"].AsString());
        return out;
    }
    std::vector<std::string> PlaceNames()
    {
        std::vector<std::string> out;
        for (const auto& hold : bounties::Holds()) out.push_back(bounties::HoldName(hold.key));
        return out;
    }

    // one of the player's letters whose day has come: delivered and answered, or brought back (game thread)
    void DeliverOne(mail::Outgoing* o, double now)
    {
        const double road = std::max(1.0, o->days > 0 ? o->days : o->arrives - o->written);
        mail::Letter l;
        l.place = o->toHold.empty() ? std::string() : bounties::HoldName(o->toHold);
        l.queued = now;
        l.after = now + road;  // the answer has the same road back
        if (const auto why = CannotWrite(o->to); !why.empty()) {
            g_outbox.Settle(o->id, mail::Outgoing::State::Returned, now);
            logger::info("Letters: the player's letter to {} came back: {} is {}", o->toName, o->toName, why);
            // DHUB-246: with Letters off no letter is queued (Queue), so the gold can't come back with one: it comes
            // straight back to the player instead of being lost
            if (!hub::Current().letters) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* coins = RE::TESForm::LookupByID<RE::TESBoundObject>(kGold);
                if (o->gold > 0 && player && coins) {
                    player->AddObjectToContainer(coins, nullptr, o->gold, nullptr);
                    logger::info("Letters: letters are off, so the {} gold sent with it went straight back to the player", o->gold);
                }
                util::Notify("My letter to {0} came back undelivered.", { o->toName });
                return;
            }
            l.trigger = mail::Trigger::Returned;
            l.voice = mail::Voice::Formal;
            l.fromName = std::string(Translate("The courier", util::Language()));
            l.subject = o->toName;
            l.gold = o->gold;  // back with the letter
            l.key = std::format("returned:{}", o->id);
            l.after = now;
            Queue(std::move(l));
            return;
        }
        g_outbox.Settle(o->id, mail::Outgoing::State::Delivered, now);
        auto*        actor = ActorOf(o->to);
        std::int32_t rank = RankOf(o->to);
        if (o->gold > 0 && actor)
            if (auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(kGold)) actor->AddObjectToContainer(gold, nullptr, o->gold, nullptr);
        if (const auto after = mail::RankAfter(o->purpose, rank, o->gold); after && actor) {
            const bool set = SetRank(actor, *after);
            logger::info("Letters: {} read the player's letter: relationship {} -> {}{}", o->toName, rank, *after, set ? "" : " (not set: no script handle)");
            rank = *after;
        }
        switch (o->purpose) {
        case mail::Purpose::KeepInTouch: l.trigger = mail::Trigger::ReplyKeepInTouch; break;
        case mail::Purpose::Thank: l.trigger = mail::Trigger::ReplyThank; break;
        case mail::Purpose::Apologise: l.trigger = mail::Trigger::ReplyApology; break;
        case mail::Purpose::Gift: l.trigger = mail::Trigger::ReplyGift; break;
        case mail::Purpose::Invite: l.trigger = mail::Accepts(rank) ? mail::Trigger::ReplyInvite : mail::Trigger::ReplyInviteDeclined; break;
        }
        l.voice = rank >= 1 ? (Rough(o->to) ? mail::Voice::Rough : mail::Voice::Warm) : mail::Voice::Formal;
        l.from = o->to;
        l.fromName = o->toName;
        l.extra = o->purpose == mail::Purpose::Gift ? std::to_string(o->gold) : mail::FirstWords(o->text);
        if (o->purpose == mail::Purpose::Invite) {
            l.place = o->homeName;
            if (l.trigger == mail::Trigger::ReplyInvite) {
                // they set out when the answer does, and the road is the same
                o->visit = mail::Outgoing::Visit::Accepted;
                o->visitDay = now + road;
                l.extra = DateWords(o->visitDay);
                logger::info("Letters: {} accepts the invitation to {}: they'll come on day {:.1f} if the player is home", o->toName, o->homeName, o->visitDay);
            } else {
                o->visit = mail::Outgoing::Visit::Declined;
                logger::info("Letters: {} declines the invitation to {} (relationship {})", o->toName, o->homeName, rank);
            }
        }
        // DKS-24: the answer picks up what the player wrote
        l.about = mail::ReadAbout(o->text, PeopleNames(), PlaceNames(), o->toName);
        l.key = std::format("reply:{}", o->id);
        l.variant = Variant(l.key);
        // DKS-65: a friend with a trade sometimes sends a little of it back
        if (actor) {
            std::vector<std::uint32_t> factions;
            for (const auto job : { mail::kJobBlacksmith, mail::kJobApothecary, mail::kJobInnkeeper, mail::kJobInnServer, mail::kJobFarmer, mail::kJobHostler,
                     mail::kJobMiner, mail::kJobPriest })
                if (auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(job); faction && actor->IsInFaction(faction)) factions.push_back(job);
            const auto trade = mail::TradeOf(factions, rank >= 4);  // 4: a lover, which a spouse is
            if (const auto gift = mail::CarePackage(l.trigger, trade, rank, l.key)) {
                l.care = static_cast<std::uint8_t>(trade);
                logger::info("Letters: {}'s answer comes with a care package ({} x {:08X})", o->toName, gift->count, gift->form);
            }
        }
        logger::info("Letters: the player's letter reached {} ({}); an answer follows{}", o->toName, mail::PurposeName(o->purpose),
            l.about.topic == mail::Topic::None ? "" : std::format(", picking up \"{}\"", l.about.what));
        Queue(std::move(l));
    }

    // the player's letters whose day has come (the timer)
    void Deliver()
    {
        const auto now = util::Now();
        for (auto* o : g_outbox.Due(now)) DeliverOne(o, now);
    }
}

namespace keepsakes::letters
{
    using namespace detail;

    std::uint32_t WriteForTest(RE::Actor* a_actor, std::string_view a_text, std::string& a_why)
    {
        if (!hub::Current().letters) {
            a_why = "letters are switched off";
            return 0;
        }
        if (!a_actor) {
            a_why = "no test person";
            return 0;
        }
        mail::Outgoing o;
        o.purpose = mail::Purpose::Thank;
        o.to = util::FormKey(a_actor);
        o.toName = a_actor->GetDisplayFullName() ? a_actor->GetDisplayFullName() : "";
        o.toHold = bounties::PlayerHold();
        o.text = mail::CleanText(a_text);
        const auto days = mail::DeliveryDays(o.toHold, o.toHold);
        const auto id = g_outbox.Send(std::move(o), util::Now(), days);
        const auto* sent = g_outbox.Find(id);
        logger::info("Letters: the self-test wrote to {} ({}, {}); due in {:.0f} day{} (no paper, ink or postage taken)", sent->toName, sent->to,
            mail::PurposeName(sent->purpose), days, days == 1 ? "" : "s");
        hub::Refresh();
        return id;
    }

    std::uint32_t InviteForTest(RE::Actor* a_actor, std::string_view a_text, std::string& a_why)
    {
        auto*       player = RE::PlayerCharacter::GetSingleton();
        const auto* cell = player ? player->GetParentCell() : nullptr;
        if (!a_actor || !cell) {
            a_why = "no test person";
            return 0;
        }
        mail::Outgoing o;
        o.purpose = mail::Purpose::Invite;
        o.to = util::FormKey(a_actor);
        o.toName = a_actor->GetDisplayFullName() ? a_actor->GetDisplayFullName() : "";
        o.toHold = bounties::PlayerHold();
        o.text = mail::CleanText(a_text);
        o.home = util::FormKey(cell);  // the self-test's home: where the player stands
        o.homeName = cell->GetName() && *cell->GetName() ? cell->GetName() : "the self-test's home";
        const auto id = g_outbox.Send(std::move(o), util::Now(), mail::DeliveryDays(bounties::PlayerHold(), bounties::PlayerHold()));
        logger::info("Letters: the self-test sent an invitation to {} as the tab does (no paper or postage taken)", g_outbox.Find(id)->toName);
        return id;
    }

    bool AtDeskForTest() { return AtDesk(); }

    std::string DeliverNowForTest(std::uint32_t a_outgoing)
    {
        auto* o = g_outbox.Find(a_outgoing);
        if (!o) return "no such letter";
        if (o->state == mail::Outgoing::State::Sealed) return "it is still sealed: it was never posted";
        if (o->state != mail::Outgoing::State::OnItsWay) return "it was already settled";
        const auto now = util::Now();
        logger::info("Letters: self-test shortcut: the letter to {} is delivered now, {:.1f} days early (it was due on day {:.1f})", o->toName, o->arrives - now,
            o->arrives);
        o->arrives = now;
        DeliverOne(o, now);
        return o->state == mail::Outgoing::State::Delivered ? std::string() :
               o->state == mail::Outgoing::State::Returned  ? std::string("it came back undelivered") :
                                                              std::string("it is still on its way");
    }

    std::uint32_t AnswerForTest(std::uint32_t a_outgoing)
    {
        const auto key = std::format("reply:{}", a_outgoing);
        for (const auto& l : g_mail.All())
            if (l.key == key) return l.id;
        return 0;
    }

    TestAnswer AnswerTextForTest(std::uint32_t a_letter)
    {
        TestAnswer out;
        const auto* l = g_mail.Find(a_letter);
        if (!l) return out;
        out.trigger = std::string(mail::Name(l->trigger));
        out.about = l->about.what;
        out.aboutLine = mail::About(*l, util::Language());
        out.body = mail::Compose(*l, util::Language(), PlayerName()).body;
        return out;
    }
}
