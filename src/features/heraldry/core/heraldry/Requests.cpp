#include "core/heraldry/Requests.h"
#include "core/heraldry/Pack.h"

#include <algorithm>
#include <format>
#include <vector>

#include "core/Json.h"
#include "core/Localization.h"
#include "core/Utf8.h"
#include "core/heraldry/Armory.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Drawn.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"

namespace dovah::heraldry
{
    namespace
    {
        using json::Value;

        constexpr std::size_t kMaxSpecs = 200;  // a render request's limit; replies are budgeted anyway

        Value Error(std::string a_code)
        {
            auto v = Value::Obj();
            v.Set("error", Value::Str(std::move(a_code)));
            return v;
        }

        // DHR-20: the grants these arms need and this save hasn't earned: with Unlocks on, every part earned in play.
        // DHR-68: a Thane's canton is borne only by the hold's Thane, whatever the setting, so with it off that alone.
        bool Gated(Grant a_grant, const RequestContext& c) { return c.settings().unlocks || HoldOf(a_grant).has_value(); }

        std::vector<Grant> LockedIn(const Arms& a_arms, const RequestContext& c)
        {
            if (!c.earned) return {};
            auto out = Missing(a_arms, c.earned());
            std::erase_if(out, [&](Grant g) { return !Gated(g, c); });
            return out;
        }

        Value Strings(const std::vector<std::string>& a_list)
        {
            auto v = Value::Arr();
            for (const auto& s : a_list) v.Push(Value::Str(s));
            return v;
        }

        // the arms with everything the page shows beside them; the main view is the large shield, so it has the grain
        // a banner with what the page shows beside it; the main view is large (it has the grain)
        Value DescribedBanner(const Banner& a_banner, const RequestContext& c)
        {
            auto v = Value::Obj();
            v.Set("banner", ToJson(a_banner));
            v.Set("svg", Value::Str(RenderBanner(a_banner, { "dhr-ban-", 0, c.settings().finish, true })));
            v.Set("code", Value::Str(EncodeBanner(a_banner)));
            return v;
        }

        Value Described(const Arms& a_arms, const RequestContext& c)
        {
            auto v = Value::Obj();
            v.Set("arms", ToJson(a_arms));
            RenderOptions options{ "dhr-main-", 0, c.settings().finish, true };
            options.spots = true;  // the page drags the charges (DHR-40)
            v.Set("svg", Value::Str(RenderSvg(a_arms, options)));
            v.Set("blazon", Value::Str(Blazon(a_arms)));
            v.Set("code", Value::Str(Encode(a_arms)));
            v.Set("problems", Strings(Problems(a_arms)));
            // DHR-20: the parts these arms bear that aren't earned yet: they keep them, so options keeping them aren't greyed
            std::vector<std::string> locked;
            for (const auto g : LockedIn(a_arms, c)) locked.emplace_back(Name(g));
            v.Set("locked", Strings(locked));
            // DHR-51: the packs these arms need that aren't loaded: their charges show as stand-ins
            std::vector<std::string> missing;
            for (const auto& g : a_arms.groups)
                if (!g.pack.empty() && !PackRegistry::Global().Find(g.pack)) {
                    const auto pack = g.pack.substr(0, g.pack.find('/'));
                    if (std::ranges::find(missing, pack) == missing.end()) missing.push_back(pack);
                }
            v.Set("missingPacks", Strings(missing));
            return v;
        }

        // DHR-51: the charges the loaded packs give, for the Herald tab's Packs, named in the chosen language
        Value PacksRequest(const RequestContext& c)
        {
            const auto language = c.settings().Effective();
            auto       list = Value::Arr();
            for (const auto& p : PackRegistry::Global().All()) {
                auto one = Value::Obj();
                one.Set("id", Value::Str("pack:" + p->Id()));
                one.Set("pack", Value::Str(p->pack));
                one.Set("label", Value::Str(p->Label(language)));
                one.Set("armed", Value::Boolean(p->armed));  // DHR-89: its drawing has claws and teeth, a tongue
                one.Set("langued", Value::Boolean(p->langued));
                list.Push(std::move(one));
            }
            auto v = Value::Obj();
            v.Set("packs", std::move(list));
            return v;
        }

        std::string ActorOf(const Value& a_payload)
        {
            const auto& actor = a_payload["actor"].AsString();
            return actor.empty() ? std::string("player") : Utf8Prefix(actor, 64);
        }

        // a follower's arms with what the page shows beside them, and how they come by them
        Value FollowerState(const std::string& a_actor, const RequestContext& c)
        {
            const auto arms = MemberArms(c, a_actor);
            auto       v = arms ? Described(*arms, c) : Value::Obj();
            v.Set("actor", Value::Str(a_actor));
            // DHR-49: a child of the family: their place, so the page offers the family arms back
            const auto family = c.family ? c.family() : Family{};
            if (const auto* child = family.Child(a_actor)) v.Set("child", Value::Num(child->order));
            if (!arms) v.Set("arms", Value());
            v.Set("difference", Value::Str(std::string(Name(c.store.DifferenceOf(a_actor)))));
            v.Set("own", Value::Boolean(c.store.Get(a_actor).has_value()));
            v.Set("language", Value::Str(c.settings().Effective()));
            v.Set("rule", Value::Boolean(c.settings().rule));
            v.Set("banner", Value());
            v.Set("mode", Value::Str("heraldic"));
            v.Set("game", Value::Num(c.game ? c.game() : 0));
            return v;
        }

        Value OfferOf(const Arms& a_arms, const RequestContext& c);  // DHR-20, augmentations (below)

        Value State(const Value& a_payload, const RequestContext& c)
        {
            const auto actor = ActorOf(a_payload);
            if (actor != "player") return FollowerState(actor, c);
            if (actor == "player") ReseedForStone(c);
            auto arms = c.store.Get(actor);
            if (!arms && actor == "player") {
                const auto who = c.player();
                arms = Seeded(who);
                c.store.Set(actor, *arms);
                // before a stone, the arms lean on the race alone: they wait for the stone (DHR-38)
                c.store.SetProvisional(actor, who.stone.empty());
                c.log(std::format("arms seeded for the player ({}, {}): {}{}", who.race.empty() ? "unknown race" : who.race, who.stone.empty() ? "no stone" : who.stone,
                                  Blazon(*arms), who.stone.empty() ? " (provisional: seeded again when you take a standing stone, unless you change them first)" : ""));
                c.changed(actor);
            }
            auto v = arms ? Described(*arms, c) : Value::Obj();
            v.Set("actor", Value::Str(actor));
            if (!arms) v.Set("arms", Value());
            v.Set("language", Value::Str(c.settings().Effective()));
            v.Set("rule", Value::Boolean(c.settings().rule));
            const auto banner = c.banners.Get(actor);
            v.Set("banner", banner ? DescribedBanner(*banner, c) : Value());
            v.Set("mode", Value::Str(banner && c.banners.Shown(actor) ? "banner" : "heraldic"));
            v.Set("game", Value::Num(c.game ? c.game() : 0));
            // DHR-20: what is still to be earned ("locked", from Described, is what these arms bear of it); DHR-68: the
            // Thanes' cantons whatever the setting
            {
                auto toEarn = Value::Arr();
                if (c.earned)
                    for (int g = 0; g < static_cast<int>(Grant::kCount); ++g)
                        if (!c.earned().Has(static_cast<Grant>(g)) && Gated(static_cast<Grant>(g), c)) toEarn.Push(Value::Str(std::string(Name(static_cast<Grant>(g)))));
                v.Set("toEarn", std::move(toEarn));
                // DHR-68: the holds whose Thane the game couldn't say, which the Thane's canton row leaves out
                std::vector<std::string> unread;
                if (c.thaneUnread)
                    for (const auto hold : c.thaneUnread()) unread.emplace_back(Name(hold));
                v.Set("thaneUnread", Strings(unread));
            }
            // DHR-20, augmentations: a canton earned and not answered yet, offered once (never put on by itself)
            if (actor == "player") v.Set("offer", arms ? OfferOf(*arms, c) : Value());
            // DHR-21: whom the player has married, so the page can offer the impaled arms
            if (actor == "player") {
                const auto spouse = SpouseOf(c);
                if (spouse) {
                    auto s = Value::Obj();
                    s.Set("key", Value::Str(spouse->key));
                    s.Set("name", Value::Str(spouse->name));
                    v.Set("spouse", std::move(s));
                } else {
                    v.Set("spouse", Value());
                }
            }
            return v;
        }

        // ---- banners --------------------------------------------------------------------------------------------------
        Value BannerSet(const Value& a_payload, const RequestContext& c)
        {
            const auto banner = BannerFromJson(a_payload["banner"]);
            if (!banner) return Error("banner");
            const auto actor = ActorOf(a_payload);
            c.banners.Set(actor, *banner);
            c.log(std::format("banner set for {}: {} layers", actor, banner->layers.size()));
            if (c.banners.Shown(actor)) c.changed(actor);
            auto v = DescribedBanner(*banner, c);
            v.Set("actor", Value::Str(actor));
            return v;
        }

        // the heraldic arms or the banner; the first switch to the banner starts it from the arms
        Value BannerMode(const Value& a_payload, const RequestContext& c)
        {
            const auto& mode = a_payload["mode"].AsString();
            if (mode != "banner" && mode != "heraldic") return Error("mode");
            const auto actor = ActorOf(a_payload);
            if (mode == "banner" && !c.banners.Get(actor)) {
                const auto arms = c.store.Get(actor);
                c.banners.Set(actor, arms ? BannerFromArms(*arms) : Banner{});
            }
            if (c.banners.Get(actor)) c.banners.Show(actor, mode == "banner");
            c.log(std::format("{} shows {}", actor, mode == "banner" ? "the banner" : "the heraldic arms"));
            c.changed(actor);
            auto       v = Value::Obj();
            const auto banner = c.banners.Get(actor);
            v.Set("mode", Value::Str(mode));
            v.Set("banner", banner ? DescribedBanner(*banner, c) : Value());
            v.Set("actor", Value::Str(actor));
            return v;
        }

        // "Make a banner from these arms": replaces the banner with a copy of the arms
        Value BannerFromArmsRequest(const Value& a_payload, const RequestContext& c)
        {
            const auto actor = ActorOf(a_payload);
            const auto arms = c.store.Get(actor);
            if (!arms) return Error("arms");
            const auto banner = BannerFromArms(*arms);
            c.banners.Set(actor, banner);
            if (c.banners.Shown(actor)) c.changed(actor);
            auto v = DescribedBanner(banner, c);
            v.Set("actor", Value::Str(actor));
            return v;
        }

        // colours only; the page stores the result with banner-set, so it can be undone like any change
        Value BannerRoll(const Value& a_payload, const RequestContext& c)
        {
            const auto banner = BannerFromJson(a_payload["banner"]);
            if (!banner) return Error("banner");
            Random random(c.seed());
            return DescribedBanner(RollColours(random, *banner), c);
        }

        // thumbnails: the art and background pickers
        Value BannerRender(const Value& a_payload, const RequestContext& c)
        {
            const auto& list = a_payload["banners"];
            if (!list.IsArray() || list.Size() > kMaxSpecs) return Error("banners");
            std::vector<Banner> banners;
            for (std::size_t i = 0; i < list.Size(); ++i) {
                auto b = BannerFromJson(list[i]);
                if (!b) return Error(std::format("banner {}", i));
                banners.push_back(std::move(*b));
            }
            const auto first = std::min(static_cast<std::size_t>(std::max(0.0, a_payload["first"].AsNumber(0))), banners.size());
            const auto batch = RenderBannerBatch(banners, first, "dhr-b", c.settings().finish);
            auto       v = Value::Obj();
            v.Set("svgs", Strings(batch.svgs));
            v.Set("next", Value::Num(static_cast<double>(batch.next)));
            v.Set("more", Value::Boolean(batch.more));
            return v;
        }

        // SVGs for a thumbnail grid, as many as fit one reply from first on, each with its rule-of-tincture problems
        Value Render(const Value& a_payload, const RequestContext& c)
        {
            const auto& specs = a_payload["specs"];
            if (!specs.IsArray() || specs.Size() > kMaxSpecs) return Error("specs");
            std::vector<Arms> list;
            for (std::size_t i = 0; i < specs.Size(); ++i) {
                auto arms = FromJson(specs[i]);
                if (!arms) return Error(std::format("spec {}", i));
                list.push_back(std::move(*arms));
            }
            const auto first = std::min(static_cast<std::size_t>(std::max(0.0, a_payload["first"].AsNumber(0))), list.size());
            // DHR-43: "view" closes in on where a picker's choice is: "chief" (the chief's middle charge), "chiefStrip"
            // (the whole chief), "chiefEdge" (the chief's lower edge) or "centre" (the field's centre); anything else, the
            // whole shield
            const auto& name = a_payload["view"].AsString();
            const auto  view = name == "chief" ? View::ChiefCharge : name == "chiefStrip" ? View::Chief : name == "chiefEdge" ? View::ChiefEdge : name == "centre" ? View::Centre : name == "achievement" ? View::Achievement : View::Whole;
            const auto  batch = RenderBatch(list, first, "dhr-t", c.settings().finish, kReplyBudget, view);
            auto       problems = Value::Arr();
            for (std::size_t i = first; i < batch.next; ++i) {
                auto p = Problems(list[i]);
                for (const auto g : LockedIn(list[i], c)) p.push_back("locked:" + std::string(Name(g)));
                problems.Push(Strings(p));
            }
            auto v = Value::Obj();
            v.Set("svgs", Strings(batch.svgs));
            v.Set("problems", std::move(problems));
            v.Set("next", Value::Num(static_cast<double>(batch.next)));
            v.Set("more", Value::Boolean(batch.more));
            return v;
        }

        // DHR-99: a coat as it can be quartered: never itself marshalled
        Arms Unmarshalled(Arms a_arms)
        {
            a_arms.marshal = Marshal::None;
            a_arms.quartered.clear();
            return a_arms;
        }

        // DHR-99: arms quartered with the spouse's follow theirs: when the spouse's arms are set, and when the player's
        // are (the coat they were chosen with may be older)
        void QuarterWithSpouse(const RequestContext& c, std::string_view a_actor)
        {
            const auto spouse = SpouseOf(c);
            if (!spouse) return;
            auto mine = c.store.Get("player");
            if (!mine || mine->marshal != Marshal::QuarterlySpouse) return;
            if (a_actor != "player" && a_actor != spouse->key) return;
            const auto theirs = MemberArms(c, spouse->key);
            if (!theirs || !theirs->paint.empty()) return;
            const auto coat = Unmarshalled(*theirs);
            if (mine->quartered.size() == 1 && mine->quartered[0] == coat) return;
            mine->quartered = { coat };
            c.store.Set("player", *mine);
            c.log(std::format("arms set for the player: {} (quartered with the spouse's, which changed)", Blazon(*mine)));
            if (a_actor != "player") c.changed("player");
        }

        // DHR-99: {} -> {"spouse": {"key","name","arms"}, "designs": [{"name","arms"}]}: the coats the player's arms can
        // be quartered with (the spouse's only when married; saved designs that are neither painted nor quartered)
        Value QuarterCoats(const RequestContext& c)
        {
            auto v = Value::Obj();
            if (const auto spouse = SpouseOf(c))
                if (const auto theirs = MemberArms(c, spouse->key); theirs && theirs->paint.empty()) {
                    auto s = Value::Obj();
                    s.Set("key", Value::Str(spouse->key));
                    s.Set("name", Value::Str(spouse->name));
                    s.Set("arms", ToJson(Unmarshalled(*theirs)));
                    v.Set("spouse", std::move(s));
                }
            auto designs = Value::Arr();
            if (c.readArmory)
                for (const auto& d : ReadArmory(c.readArmory()))
                    if (const auto arms = Decode(d.code); arms && arms->paint.empty() && arms->marshal == Marshal::None) {
                        auto one = Value::Obj();
                        one.Set("name", Value::Str(d.name));
                        one.Set("arms", ToJson(*arms));
                        designs.Push(std::move(one));
                    }
            v.Set("designs", std::move(designs));
            return v;
        }

        Value Set(const Value& a_payload, const RequestContext& c)
        {
            const auto arms = FromJson(a_payload["arms"]);
            if (!arms) return Error("arms");
            const auto actor = ActorOf(a_payload);
            if (actor != "player" && arms->marshal != Marshal::None) return Error("arms");  // DHR-99: the player's only
            // DHR-20: a part not earned yet can't be added; one the arms already bear stays. DHR-91: the arms they bear
            // now, a follower's or child's from the player's too (with a difference, or the family's with their mark)
            if (const auto locked = LockedIn(*arms, c); !locked.empty()) {
                const auto before = MemberArms(c, actor);
                const auto had = before ? LockedIn(*before, c) : std::vector<Grant>{};
                for (const auto g : locked)
                    if (std::ranges::find(had, g) == had.end()) return Error("locked");
            }
            c.store.Set(actor, *arms);
            if (actor != "player" && c.store.DifferenceOf(actor) != Difference::None) {
                c.store.SetDifference(actor, Difference::None);  // edited: their own arms from now on
                c.log(std::format("{} bears their own arms now", actor));
            }
            const bool wasProvisional = c.store.Provisional(actor);
            c.store.SetProvisional(actor, false);  // the player's own choice now: a stone no longer reseeds them
            c.log(std::format("arms set for {}: {}{}", actor, Blazon(*arms), wasProvisional ? " (yours now: no longer seeded again by a stone)" : ""));
            QuarterWithSpouse(c, actor);  // DHR-99
            c.changed(actor);
            auto v = Described(actor == "player" ? *c.store.Get("player") : *arms, c);
            v.Set("actor", Value::Str(actor));
            if (actor != "player") {
                // DHR-49: what the page shows beside someone else's arms, as their state says it
                v.Set("own", Value::Boolean(true));
                v.Set("difference", Value::Str(std::string(Name(c.store.DifferenceOf(actor)))));
                const auto family = c.family ? c.family() : Family{};
                if (const auto* child = family.Child(actor)) v.Set("child", Value::Num(child->order));
            }
            return v;
        }

        // DHR-20, augmentations: {"grant","hold"} for the next canton to offer, null when none
        Value OfferOf(const Arms& a_arms, const RequestContext& c)
        {
            if (!c.earned) return Value();
            const auto grant = NextOffer(c.earned(), a_arms);
            if (!grant) return Value();
            auto v = Value::Obj();
            v.Set("grant", Value::Str(std::string(Name(*grant))));
            if (const auto hold = HoldOf(*grant)) v.Set("hold", Value::Str(std::string(HoldLabel(*hold))));
            return v;
        }

        // DHR-20, augmentations: {"grant","accept"}: yes puts the canton on the player's arms, in the canton's place;
        // either answer is kept, so it isn't offered again. The reply is the player's state.
        Value OfferRequest(const Value& a_payload, const RequestContext& c)
        {
            const auto name = a_payload["grant"].IsString() ? a_payload["grant"].AsString() : std::string();
            std::optional<Grant> grant;
            for (int g = 0; g < static_cast<int>(Grant::kCount); ++g)
                if (Name(static_cast<Grant>(g)) == name) grant = static_cast<Grant>(g);
            if (!grant || !OffersCanton(*grant) || !c.earned || !c.earned().Has(*grant)) return Error("grant");
            if (a_payload["accept"].IsBool() && a_payload["accept"].AsBool()) {
                const auto now = c.store.Get("player");
                if (!now) return Error("arms");
                const auto arms = WithCanton(*now, *grant);
                if (!Structure(arms).empty()) return Error("arms");
                c.store.Set("player", arms);
                c.store.SetProvisional("player", false);
                c.log(std::format("arms set for the player: {} (the {} canton, offered)", Blazon(arms), Name(*grant)));
                c.changed("player");
            } else {
                c.log(std::format("the {} canton offered: not now", Name(*grant)));
            }
            if (c.answer) c.answer(*grant);
            auto state = Value::Obj();
            state.Set("actor", Value::Str("player"));
            return State(state, c);
        }

        // DHR-23: {"actor"[, "horse": true]} -> {"spec": DovahHub's preview JSON}, for the page to ask DovahHub with
        // mod.requestPreview; with "horse", their barded horse, or {"wait": "drawing"} while its barding is drawn
        Value PreviewRequest(const Value& a_payload, const RequestContext& c)
        {
            const bool horse = a_payload["horse"].IsBool() && a_payload["horse"].AsBool();
            const auto spec = c.previewSpec ? c.previewSpec(ActorOf(a_payload), horse) : std::nullopt;
            const auto parsed = spec ? json::Parse(*spec) : std::nullopt;
            if (!parsed || !parsed->IsObject()) return Error(horse ? "preview-horse" : "preview");
            if ((*parsed)["wait"].IsString()) {
                auto v = Value::Obj();
                v.Set("wait", (*parsed)["wait"]);
                return v;
            }
            auto v = Value::Obj();
            v.Set("spec", *parsed);
            return v;
        }

        Value PaintEditor(const RequestContext& c)
        {
            auto shapes = Value::Obj();
            for (int i = 0; i < static_cast<int>(Shape::kCount); ++i) {
                const auto shape = static_cast<Shape>(i);
                auto geometry = Value::Obj();
                geometry.Set("path", Value::Str(std::string(ShieldPath(shape))));
                auto box = Value::Arr();
                for (const auto n : ShieldBox(shape)) box.Push(Value::Num(n));
                geometry.Set("box", std::move(box));
                shapes.Set(std::string(Name(shape)), std::move(geometry));
            }
            auto colours = Value::Arr();
            const auto finish = c.settings().finish;
            for (int i = 0; i < kBaseTinctures; ++i)
                colours.Push(Value::Str(std::string(Hex(static_cast<Tincture>(i), finish))));
            auto v = Value::Obj();
            v.Set("shapes", std::move(shapes));
            v.Set("colours", std::move(colours));
            v.Set("side", Value::Num(kDrawnSide));
            return v;
        }

        // DHR-98: {"arms"} -> {"painted", "cape", "tabard", "barding", "cloth"}: the arms as each piece wears them, the
        // documents Drawings.cpp draws into the textures (unlit, the finish's edge), for the Herald tab's "How it wears"
        // strip. Each with ids of its own, so the five sit on one page.
        Value WearsRequest(const Value& a_payload, const RequestContext& c)
        {
            const auto arms = FromJson(a_payload["arms"]);
            if (!arms) return Error("arms");
            const auto finish = c.settings().finish;
            const auto draw = [&](const char* a_id, bool RenderOptions::*a_form) {
                RenderOptions options{ a_id, 0, finish, false };
                options.*a_form = true;
                return Value::Str(RenderSvg(*arms, options));
            };
            auto v = Value::Obj();
            v.Set("painted", draw("dhr-w-sh-", &RenderOptions::shield));
            v.Set("cape", draw("dhr-w-cp-", &RenderOptions::cape));
            v.Set("tabard", draw("dhr-w-tb-", &RenderOptions::tabard));
            v.Set("barding", draw("dhr-w-bd-", &RenderOptions::barding));
            v.Set("cloth", draw("dhr-w-cl-", &RenderOptions::cloth));
            return v;
        }

        // DHR-99: {"arms", "other"} -> {"impaled", "quartered", "painted", "cape", "tabard", "barding", "cloth"}: two coats
        // marshalled, impaled and quarterly, and the quartered coat as each piece wears it. For looking at quartering
        // before the arms can bear it (nothing is stored).
        Value QuarteredPreview(const Value& a_payload, const RequestContext& c)
        {
            const auto arms = FromJson(a_payload["arms"]);
            const auto other = FromJson(a_payload["other"]);
            if (!arms || !other) return Error("arms");
            const auto finish = c.settings().finish;
            const auto draw = [&](const char* a_id, bool RenderOptions::*a_form) {
                RenderOptions options{ a_id, 0, finish, a_form == nullptr };
                if (a_form) options.*a_form = true;
                return Value::Str(RenderQuartered(*arms, *other, options));
            };
            auto v = Value::Obj();
            v.Set("impaled", Value::Str(RenderImpaled(*arms, *other, { "dhr-qp-imp-", 0, finish, true })));
            v.Set("quartered", draw("dhr-qp-q-", nullptr));
            v.Set("painted", draw("dhr-qp-sh-", &RenderOptions::shield));
            v.Set("cape", draw("dhr-qp-cp-", &RenderOptions::cape));
            v.Set("tabard", draw("dhr-qp-tb-", &RenderOptions::tabard));
            v.Set("barding", draw("dhr-qp-bd-", &RenderOptions::barding));
            v.Set("cloth", draw("dhr-qp-cl-", &RenderOptions::cloth));
            return v;
        }

        Value RollRequest(const Value& a_payload, const RequestContext& c)
        {
            Arms base;
            if (!a_payload["arms"].IsNull()) {
                auto arms = FromJson(a_payload["arms"]);
                if (!arms) return Error("arms");
                base = std::move(*arms);
            }
            const auto& l = a_payload["locks"];
            Locks       locks;
            locks.shape = l["shape"].AsBool();
            locks.field = l["field"].AsBool();
            locks.tinctures = l["tinctures"].AsBool();
            locks.ordinaries = l["ordinaries"].AsBool();
            locks.fieldCharges = l["fieldCharges"].AsBool();
            locks.chiefCharges = l["chiefCharges"].AsBool();
            Random   random(c.seed());
            Leanings lean;
            if (c.settings().unlocks && c.earned) lean.barred = Barred(c.earned());  // DHR-20
            auto rolled = Roll(random, base, locks, lean);
            rolled.achievement = base.achievement;  // DHR-50: a roll changes the shield, not what is round it
            // DHR-99: and quartered arms stay quartered: the roll is the first coat's, the other coat kept
            rolled.marshal = base.marshal;
            rolled.quartered = base.quartered;
            return Described(rolled, c);
        }

        // DovahHub's Settings tab asks for the current values
        Value SettingsValues(const RequestContext& c)
        {
            auto v = Value::Obj();
            v.Set("language", Value::Str(c.settings().language));
            v.Set("rule", Value::Boolean(c.settings().rule));
            v.Set("finish", Value::Str(std::string(Name(c.settings().finish))));
            v.Set("homeBanners", Value::Boolean(c.settings().homeBanners));
            v.Set("unlocks", Value::Boolean(c.settings().unlocks));
            return v;
        }

        // {key, value}: the player changed a setting
        Value Setting(const Value& a_payload, const RequestContext& c)
        {
            const auto& key = a_payload["key"].AsString();
            if (key == "rule") {
                if (!a_payload["value"].IsBool()) return Error("value");
                auto s = c.settings();
                s.rule = a_payload["value"].AsBool();
                c.saveSettings(s);
                c.log(std::format("rule of tincture {}", s.rule ? "on" : "off"));
                return Value::Obj();
            }
            if (key == "unlocks") {
                if (!a_payload["value"].IsBool()) return Error("value");
                auto s = c.settings();
                s.unlocks = a_payload["value"].AsBool();
                c.saveSettings(s);
                c.log(std::format("earned parts {}", s.unlocks ? "on" : "off"));
                return Value::Obj();
            }
            if (key == "homeBanners") {
                if (!a_payload["value"].IsBool()) return Error("value");
                auto s = c.settings();
                s.homeBanners = a_payload["value"].AsBool();
                c.saveSettings(s);
                c.log(std::format("home banners {}", s.homeBanners ? "on" : "off"));
                return Value::Obj();
            }
            if (key == "finish") {
                const auto finish = FinishNamed(a_payload["value"].AsString());
                if (!finish) return Error("value");
                auto s = c.settings();
                s.finish = *finish;
                c.saveSettings(s);
                c.log(std::format("finish set to {}", Name(*finish)));
                return Value::Obj();
            }
            if (key != "language") return Error("key");
            const auto& value = a_payload["value"].AsString();
            if (value != Settings::kFollow && !IsLanguage(value)) return Error("value");
            auto s = c.settings();
            s.language = value;
            c.saveSettings(s);
            c.log(std::format("language set to {} (showing {})", value, s.Effective()));
            return Value::Obj();
        }

        // {tab, actor}: DovahHub's Character tab shows the player's blazon under "Arms"
        // DHR-23: the gallery, everyone's arms in this save the family's own cards don't show: me, the followers with
        // me, then anyone else given arms or a difference, each once, at most kMaxGallery. The Herald tab's Family view
        // shows it, or DovahHub's Family page does (DHR-53).
        struct GalleryEntry
        {
            std::string key, name;
            const char* role;  // "me", "follower", "other"
            Arms        arms;
        };

        std::vector<GalleryEntry> Gallery(const RequestContext& c, const Family& a_family)
        {
            constexpr std::size_t     kMaxGallery = 40;
            std::vector<GalleryEntry> out;
            std::vector<std::string>  seen;
            for (const auto& s : a_family.spouses) seen.push_back(s.key);
            for (const auto& child : a_family.children) seen.push_back(child.key);
            const auto add = [&](const std::string& a_key, std::string a_name, const char* a_role) {
                if (a_key.empty() || std::ranges::find(seen, a_key) != seen.end() || out.size() >= kMaxGallery) return;
                seen.push_back(a_key);
                const auto arms = a_key == "player" ? c.store.Get("player") : MemberArms(c, a_key);
                if (!arms) return;
                out.push_back({ a_key, a_name.empty() ? a_key : std::move(a_name), a_role, *arms });
            };
            add("player", c.player ? c.player().name : std::string(), "me");
            if (c.party)
                for (const auto& m : c.party()) add(m.key, m.name, "follower");
            auto kept = c.store.Actors();
            for (const auto& k : c.store.Differenced()) kept.push_back(k);
            for (const auto& k : kept)
                if (k != "player") add(k, c.actor ? c.actor(k).name : std::string(), "other");
            return out;
        }

        // DHR-23: a row of DovahHub's section, its label as DovahHub draws it (up to 40 characters, never empty); with an
        // action, its value is a button
        Value Row(std::string_view a_label, std::string a_value, std::string_view a_action = {})
        {
            auto row = Value::Obj();
            row.Set("label", Value::Str(std::string(a_label)));
            row.Set("value", Value::Str(std::move(a_value)));
            if (!a_action.empty()) row.Set("action", Value::Str(std::string(a_action)));
            return row;
        }

        // DHR-23: DovahHub's Family page, its details showing someone: who they are in the family, their blazon, and
        // the Herald tab's two family buttons as buttons there
        Value FamilySection(const Value& a_payload, const RequestContext& c)
        {
            auto        rows = Value::Arr();
            const auto& key = a_payload["actor"].AsString();
            if (key.empty() || key == "player" || key.size() > 64) return rows;
            const auto  language = c.settings().Effective();
            const auto  T = [&](std::string_view a_text) { return std::string(Translate(a_text, language)); };
            const auto  family = c.family ? c.family() : Family{};
            const auto* child = family.Child(key);
            const bool  own = c.store.Get(key).has_value() || c.store.DifferenceOf(key) != Difference::None;
            // "Child 2 · crescent": the mark is a heraldic term, English as the blazon is (as on the Herald tab)
            if (child && child->order) rows.Push(Row(T("Arms"), T("Child") + " " + std::to_string(child->order) + " · " + std::string(Name(BirthMark(child->order)))));
            else if (a_payload["role"].AsString() == "spouse") rows.Push(Row(T("Arms"), T("Spouse")));
            if (const auto arms = MemberArms(c, key)) rows.Push(Row(T("Blazon"), Utf8Prefix(Blazon(*arms), 120)));
            if (c.openFor) rows.Push(Row(T("Arms"), T("Edit their arms"), "edit"));
            if (child && own) rows.Push(Row(T("Arms"), T("Use the family arms"), "reset"));
            return rows;
        }

        // DHR-53: the gallery as DovahHub's Family page shows it, under the family: each shield's bearer, who they are
        // to me, the blazon and Edit their arms. DovahHub draws the shields itself (GetArmsSvg), so no SVG.
        Value GallerySection(const RequestContext& c)
        {
            auto       shields = Value::Arr();
            const auto language = c.settings().Effective();
            const auto T = [&](std::string_view a_text) { return std::string(Translate(a_text, language)); };
            const auto family = c.family ? c.family() : Family{};
            for (const auto& g : Gallery(c, family)) {
                auto one = Value::Obj();
                one.Set("key", Value::Str(g.key));
                one.Set("name", Value::Str(Utf8Prefix(g.name, 80)));
                // "With me now · bordure": the difference is a heraldic term, English as the blazon is
                const std::string_view role = g.role;
                auto caption = T(role == "me" ? "My own arms" : role == "follower" ? "With me now" : "Given arms in this save");
                if (const auto d = c.store.DifferenceOf(g.key); d != Difference::None) caption += " · " + std::string(Name(d));
                one.Set("caption", Value::Str(Utf8Prefix(caption, 60)));
                one.Set("blazon", Value::Str(Utf8Prefix(Blazon(g.arms), 200)));
                if (c.openFor) {
                    one.Set("action", Value::Str("edit"));
                    one.Set("actionLabel", Value::Str(Utf8Prefix(T("Edit their arms"), 40)));
                }
                shields.Push(std::move(one));
            }
            return shields;
        }

        // DHR-23: a button on DovahHub's Family page pressed: {} (DovahHub then asks for the rows again)
        Value SectionAction(const Value& a_payload, const RequestContext& c)
        {
            const auto& key = a_payload["actor"].AsString();
            const auto& tab = a_payload["tab"].AsString();
            // DHR-53: the gallery's Edit their arms, the player's own shield included
            if (tab == "familyGallery") {
                if (a_payload["action"].AsString() == "edit" && c.openFor && !key.empty() && key.size() <= 64) {
                    c.log(std::format("the Herald tab opened on {} from DovahHub's Family page (the gallery)", key));
                    c.openFor(key);
                }
                return Value::Obj();
            }
            if (tab != "family" || key.empty() || key == "player" || key.size() > 64) return Value::Obj();
            const auto& action = a_payload["action"].AsString();
            if (action == "edit" && c.openFor) {
                c.log(std::format("the Herald tab opened on {} from DovahHub's Family page", key));
                c.openFor(key);
            } else if (action == "reset") {
                c.store.Erase(key);
                c.store.SetDifference(key, Difference::None);
                c.log(std::format("{} bears the family's arms again (DovahHub's Family page)", key));
                c.changed(key);
            }
            return Value::Obj();
        }

        Value Section(const Value& a_payload, const RequestContext& c)
        {
            if (a_payload["tab"].AsString() == "family") return FamilySection(a_payload, c);  // DHR-23
            if (a_payload["tab"].AsString() == "familyGallery") return GallerySection(c);     // DHR-53
            auto rows = Value::Arr();
            if (a_payload["tab"].AsString() != "character") return rows;
            const auto arms = c.store.Get("player");
            if (!arms) return rows;
            auto row = Value::Obj();
            if (c.banners.Shown("player") && c.banners.Get("player")) {
                row.Set("label", Value::Str(std::string(Translate("Arms", c.settings().Effective()))));
                row.Set("value", Value::Str(std::string(Translate("A banner of your own design", c.settings().Effective()))));
                rows.Push(std::move(row));
                return rows;
            }
            row.Set("label", Value::Str(std::string(Translate("Blazon", c.settings().Effective()))));
            row.Set("value", Value::Str(Utf8Prefix(Blazon(*arms), 120)));
            rows.Push(std::move(row));
            return rows;
        }

        // DHUB-58: DovahHub sends its language with its own requests; remember it for "Follow DovahHub"
        void NoteHubLanguage(const Value& a_payload, const RequestContext& c)
        {
            const auto& language = a_payload["language"].AsString();
            if (!IsLanguage(language)) return;
            auto s = c.settings();
            if (s.lastHubLanguage == language) return;
            s.lastHubLanguage = language;
            c.saveSettings(s);
            c.log(std::format("DovahHub's language is {}", language));
        }

        // DHR-41: the player and their party; anyone whose arms are kept but who isn't with the player now comes after
        Value Party(const RequestContext& c)
        {
            auto list = Value::Arr();
            auto self = Value::Obj();
            self.Set("key", Value::Str("player"));
            self.Set("name", Value::Str(c.player().name));
            self.Set("self", Value::Boolean(true));
            if (c.wearing) self.Set("wears", Strings(c.wearing("player")));  // DHR-100: yours too
            list.Push(std::move(self));
            // DHR-21: the spouse, at home or with the player, so their arms can be set for the impalement
            const auto               spouse = SpouseOf(c);
            const auto               family = c.family ? c.family() : Family{};
            std::vector<std::string> seen{ "player" };
            const auto add = [&](const std::string& a_key, const std::string& a_name, bool a_here) {
                if (std::ranges::find(seen, a_key) != seen.end() || a_name.empty()) return;
                seen.push_back(a_key);
                auto one = Value::Obj();
                one.Set("key", Value::Str(a_key));
                one.Set("name", Value::Str(a_name));
                one.Set("here", Value::Boolean(a_here));
                one.Set("difference", Value::Str(std::string(Name(c.store.DifferenceOf(a_key)))));
                if (spouse && a_key == spouse->key) one.Set("spouse", Value::Boolean(true));
                if (const auto* child = family.Child(a_key)) one.Set("child", Value::Num(child->order));  // DHR-49
                one.Set("livery", Value::Boolean(BearsLivery(c, a_key)));  // DHR-100
                if (c.wearing) one.Set("wears", Strings(c.wearing(a_key)));
                list.Push(std::move(one));
            };
            if (c.party)
                for (const auto& m : c.party()) add(m.key, m.name, true);
            if (spouse) add(spouse->key, spouse->name, false);
            for (const auto& child : family.children)
                if (!child.key.empty()) add(child.key, child.name, false);
            auto kept = c.store.Actors();
            for (const auto& k : c.store.Differenced()) kept.push_back(k);
            for (const auto& k : kept)
                if (k != "player" && c.actor) add(k, c.actor(k).name, false);
            auto v = Value::Obj();
            // DHR-23: opened from DovahHub's Family page on someone: show them (once)
            if (const auto focus = c.takeFocus ? c.takeFocus() : std::string(); !focus.empty()) {
                if (c.actor) add(focus, c.actor(focus).name, false);
                if (std::ranges::find(seen, focus) != seen.end()) v.Set("focus", Value::Str(focus));
            }
            v.Set("party", std::move(list));
            v.Set("livery", Value::Str(std::string(Name(c.store.Livery()))));  // DHR-100
            return v;
        }

        // DHR-100: {"kind": "none" | "bordure" | "label" | "crescent" | "mullet"} -> the party, as "party" gives it: the
        // save's house livery set. Everyone it changes is drawn again.
        Value LiveryRequest(const Value& a_payload, const RequestContext& c)
        {
            const auto kind = FromName<Difference>(a_payload["kind"].AsString());
            if (!kind) return Error("kind");
            std::vector<std::string> before;
            if (c.party)
                for (const auto& m : c.party())
                    if (BearsLivery(c, m.key)) before.push_back(m.key);
            c.store.SetLivery(*kind);
            if (*kind == Difference::None) c.log("house livery: off; followers given nothing bear their own arms");
            else c.log(std::format("house livery: followers given nothing bear your arms with a {}", Name(*kind)));
            if (c.party)
                for (const auto& m : c.party())
                    if (BearsLivery(c, m.key) || std::ranges::find(before, m.key) != before.end()) c.changed(m.key);
            return Party(c);
        }

        Value DifferenceRequest(const Value& a_payload, const RequestContext& c)
        {
            const auto actor = ActorOf(a_payload);
            if (actor == "player") return Error("actor");
            // "copy": a copy of the player's arms as they are now, theirs to edit from here on, linked to nothing
            if (a_payload["kind"].AsString() == "copy") {
                const auto mine = c.store.Get("player");
                if (!mine) return Error("arms");
                c.store.Set(actor, *mine);
                c.store.SetDifference(actor, Difference::None);
                c.log(std::format("{} bears a copy of your arms: {}", actor, Blazon(*mine)));
                c.changed(actor);
                return FollowerState(actor, c);
            }
            const auto kind = FromName<Difference>(a_payload["kind"].AsString());
            if (!kind) return Error("kind");
            c.store.SetDifference(actor, *kind);
            c.log(std::format("{} bears {}", actor, *kind == Difference::None ? std::string("their own arms") : "your arms with a " + std::string(Name(*kind))));
            c.changed(actor);
            return FollowerState(actor, c);
        }

        // DHR-19: a typed blazon as arms (not stored: the page sets them, so Undo takes them back), or where it stops making
        // sense
        Value Parse(const Value& a_payload, const RequestContext& c)
        {
            const auto shape = a_payload["shape"].IsString() ? FromName<Shape>(a_payload["shape"].AsString()) : std::nullopt;
            const auto read = ParseBlazon(a_payload["text"].IsString() ? a_payload["text"].AsString() : std::string(), shape.value_or(Shape::Heater));
            if (!read.arms) {
                auto v = Error("blazon");
                v.Set("at", Value::Num(static_cast<double>(read.at)));
                v.Set("length", Value::Num(static_cast<double>(read.length)));
                return v;
            }
            return Described(*read.arms, c);
        }

        // DHR-19: the armory, kept in its own file so every save shares it
        Value DesignList(const std::vector<Design>& a_designs)
        {
            auto list = Value::Arr();
            for (const auto& d : a_designs) {
                const auto arms = Decode(d.code);
                if (!arms) continue;
                auto item = Value::Obj();
                item.Set("name", Value::Str(d.name));
                item.Set("blazon", Value::Str(Blazon(*arms)));
                item.Set("arms", ToJson(*arms));
                list.Push(std::move(item));
            }
            auto v = Value::Obj();
            v.Set("designs", std::move(list));
            return v;
        }

        Value ArmoryRequest(const Value& a_payload, const RequestContext& c)
        {
            if (!c.readArmory || !c.writeArmory) return Error("armory");
            auto       designs = ReadArmory(c.readArmory());
            const auto op = a_payload["op"].IsString() ? a_payload["op"].AsString() : std::string("list");
            if (op == "list") return DesignList(designs);
            const auto name = CleanDesignName(a_payload["name"].IsString() ? a_payload["name"].AsString() : std::string());
            if (!name) return Error("name");
            if (op == "load") {
                const auto* d = FindDesign(designs, *name);
                const auto  arms = d ? Decode(d->code) : std::nullopt;
                if (!arms) return Error("missing");
                return Described(*arms, c);
            }
            if (op == "save") {
                const auto arms = FromJson(a_payload["arms"]);
                if (!arms) return Error("arms");
                // a name already kept is saved over (the page asks first), keeping its place in the list
                if (const auto* d = FindDesign(designs, *name)) designs[static_cast<std::size_t>(d - designs.data())] = { *name, Encode(*arms) };
                else if (designs.size() >= kMaxDesigns) return Error("full");
                else designs.push_back({ *name, Encode(*arms) });
                if (!c.writeArmory(WriteArmory(designs))) return Error("armory");
                c.log(std::format("armory: saved \"{}\"", *name));
                return DesignList(designs);
            }
            if (op == "delete") {
                const auto* d = FindDesign(designs, *name);
                if (!d) return Error("missing");
                designs.erase(designs.begin() + (d - designs.data()));
                if (!c.writeArmory(WriteArmory(designs))) return Error("armory");
                c.log(std::format("armory: deleted \"{}\"", *name));
                return DesignList(designs);
            }
            return Error("op");
        }

        // DHR-21: the player's arms impaled with their spouse's (the spouse's own, or generated from who they are)
        Value Impaled(const RequestContext& c)
        {
            const auto spouse = SpouseOf(c);
            if (!spouse) return Error("spouse");
            const auto mine = c.store.Get("player");
            if (!mine) return Error("arms");
            const auto theirs = ArmsFor(c.store, spouse->key, [&] { return c.actor ? c.actor(spouse->key) : Character{ spouse->name, "", "", spouse->key }; });
            if (!theirs) return Error("arms");
            auto v = Value::Obj();
            v.Set("svg", Value::Str(RenderImpaled(*mine, *theirs, { "dhr-imp-", 0, c.settings().finish, true })));
            v.Set("blazon", Value::Str(Blazon(*mine) + "; impaling " + Blazon(*theirs)));
            v.Set("spouse", Value::Str(spouse->name));
            return v;
        }

        // DHR-49: the family page: the couple's arms impaled, then each spouse and child with their arms, the children
        // in birth order with their mark
        Value FamilyRequest(const RequestContext& c)
        {
            const auto family = c.family ? c.family() : Family{};
            const auto mine = c.store.Get("player");
            auto       members = Value::Arr();
            int        n = 0;
            const auto put = [&](const FamilyMember& m, const char* a_role, const std::optional<Arms>& a_arms) {
                auto one = Value::Obj();
                one.Set("key", Value::Str(m.key));
                one.Set("name", Value::Str(m.name));
                one.Set("role", Value::Str(a_role));
                one.Set("dead", Value::Boolean(m.dead));
                one.Set("own", Value::Boolean(!m.key.empty() && c.store.Get(m.key).has_value()));
                one.Set("editable", Value::Boolean(!m.key.empty()));
                if (m.order) {
                    one.Set("order", Value::Num(m.order));
                    one.Set("mark", Value::Str(std::string(Name(BirthMark(m.order)))));
                }
                if (a_arms) {
                    one.Set("svg", Value::Str(RenderSvg(*a_arms, { "dhr-fam" + std::to_string(n++) + "-", 0, c.settings().finish, false })));
                    one.Set("blazon", Value::Str(Blazon(*a_arms)));
                } else {
                    one.Set("svg", Value());
                }
                members.Push(std::move(one));
            };
            // DHR-23: on DovahHub's Family page instead, when it shows them; the gallery stays here
            const bool onHub = c.familyOnHub && c.familyOnHub();
            if (!onHub) {
                for (const auto& s : family.spouses) put(s, "spouse", MemberArms(c, s.key));
                for (const auto& child : family.children)
                    put(child, "child", child.key.empty() ? (mine ? std::optional(ChildArms(*mine, child.order)) : std::nullopt) : MemberArms(c, child.key));
            }
            auto v = Value::Obj();
            v.Set("members", std::move(members));
            v.Set("onHub", Value::Boolean(onHub));
            // DHR-23: the gallery; DHR-53: on DovahHub's Family page instead, when it shows it
            {
                const bool galleryOnHub = c.galleryOnHub && c.galleryOnHub();
                auto       gallery = Value::Arr();
                if (!galleryOnHub)
                    for (const auto& g : Gallery(c, family)) {
                        auto one = Value::Obj();
                        one.Set("key", Value::Str(g.key));
                        one.Set("name", Value::Str(g.name));
                        one.Set("role", Value::Str(g.role));
                        one.Set("difference", Value::Str(std::string(Name(c.store.DifferenceOf(g.key)))));
                        one.Set("svg", Value::Str(RenderSvg(g.arms, { "dhr-gal" + std::to_string(gallery.Size()) + "-", 0, c.settings().finish, false })));
                        one.Set("blazon", Value::Str(Blazon(g.arms)));
                        gallery.Push(std::move(one));
                    }
                v.Set("gallery", std::move(gallery));
                v.Set("galleryOnHub", Value::Boolean(galleryOnHub));
            }
            const auto* spouse = family.Spouse();
            const auto  theirs = spouse ? MemberArms(c, spouse->key) : std::nullopt;
            if (mine && theirs && !onHub) {
                v.Set("impaled", Value::Str(RenderImpaled(*mine, *theirs, { "dhr-fam-imp-", 0, c.settings().finish, false })));
                v.Set("impaledBlazon", Value::Str(Blazon(*mine) + "; impaling " + Blazon(*theirs)));
            } else {
                v.Set("impaled", Value());
            }
            return v;
        }

        // DHR-49: a child (or spouse) goes back to the arms the family gives them: their own forgotten
        Value FamilyReset(const Value& a_payload, const RequestContext& c)
        {
            const auto actor = ActorOf(a_payload);
            if (actor == "player") return Error("actor");
            c.store.Erase(actor);
            c.store.SetDifference(actor, Difference::None);
            c.log(std::format("{} bears the family's arms again", actor));
            c.changed(actor);
            return FollowerState(actor, c);
        }

        Value Import(const Value& a_payload, const RequestContext& c)
        {
            const auto& code = a_payload["code"].AsString();
            if (const auto banner = DecodeBanner(code)) {
                auto v = DescribedBanner(*banner, c);
                v.Set("kind", Value::Str("banner"));
                return v;
            }
            const auto arms = Decode(code);
            if (!arms) return Error("code");
            auto v = Described(*arms, c);
            v.Set("kind", Value::Str("arms"));
            return v;
        }
    }

    std::optional<PartyMember> SpouseOf(const RequestContext& c)
    {
        if (c.family) {
            const auto family = c.family();
            if (const auto* s = family.Spouse()) return PartyMember{ s->key, s->name.empty() ? s->key : s->name };
            return std::nullopt;
        }
        return c.spouse ? c.spouse() : std::nullopt;
    }

    namespace
    {
        bool IsSpouse(const RequestContext& c, std::string_view a_actor)
        {
            const auto spouse = SpouseOf(c);
            return spouse && spouse->key == a_actor;
        }
    }

    std::optional<Arms> MemberArms(const RequestContext& c, std::string_view a_actor)
    {
        if (a_actor != "player" && !c.store.Get(a_actor) && c.store.DifferenceOf(a_actor) == Difference::None) {
            const auto family = c.family ? c.family() : Family{};
            if (const auto* child = family.Child(a_actor))
                if (const auto mine = c.store.Get("player")) return ChildArms(*mine, child->order);
            // DHR-100: the house livery, for anyone given nothing of their own but the spouse (whose own arms are
            // impaled with the player's) and the children (who bear the family's with their mark, above)
            if (const auto livery = c.store.Livery(); livery != Difference::None && !IsSpouse(c, a_actor))
                if (const auto mine = c.store.Get("player")) return Differenced(*mine, livery);
        }
        return ArmsFor(c.store, a_actor, [&] { return c.actor ? c.actor(a_actor) : Character{}; });
    }

    bool BearsLivery(const RequestContext& c, std::string_view a_actor)
    {
        if (a_actor == "player" || c.store.Livery() == Difference::None || c.store.Get(a_actor) || c.store.DifferenceOf(a_actor) != Difference::None) return false;
        const auto family = c.family ? c.family() : Family{};
        return !family.Child(a_actor) && !IsSpouse(c, a_actor) && c.store.Get("player").has_value();
    }

    std::optional<Arms> ArmsFor(const ArmsStore& a_store, std::string_view a_actor, const std::function<Character()>& a_who)
    {
        if (a_actor == "player") return a_store.Get("player");
        if (const auto d = a_store.DifferenceOf(a_actor); d != Difference::None)
            if (const auto mine = a_store.Get("player")) return Differenced(*mine, d);
        if (auto own = a_store.Get(a_actor)) return own;
        return Seeded(a_who());
    }

    bool ReseedForStone(const RequestContext& c)
    {
        if (!c.store.Provisional("player") || !c.store.Get("player")) return false;
        const auto who = c.player();
        if (who.stone.empty()) return false;
        const auto arms = Seeded(who);
        c.store.Set("player", arms);
        c.store.SetProvisional("player", false);
        c.log(std::format("arms seeded again for the player, who took the {} stone ({}): {}", who.stone, who.race.empty() ? "unknown race" : who.race, Blazon(arms)));
        c.changed("player");
        return true;
    }

    bool ChangesTheSave(std::string_view a_request)
    {
        return std::ranges::find(kSaveChanges, a_request) != kSaveChanges.end();
    }

    std::optional<std::string> HandleRequest(std::string_view a_request, std::string_view a_payload, const RequestContext& a_context)
    {
        const auto payload = json::Parse(a_payload);
        if (!payload) return Error("json").Dump();
        // DHR-115: a change made on the page while it still showed another save (an undo before the state reply after a
        // load, or a change delivered late) is refused, so that save's arms never land in this one; the page reloads
        if (ChangesTheSave(a_request) && a_context.game) {
            const auto& game = (*payload)["game"];
            if (game.IsNumber() && static_cast<std::uint32_t>(game.AsNumber()) != a_context.game()) {
                a_context.log(std::format("{} from the page of another save (game {}, now {}) refused", a_request, static_cast<std::uint32_t>(game.AsNumber()), a_context.game()));
                return Error("game").Dump();
            }
        }
        if (a_request == "settings" || a_request == "section" || a_request == "setting" || a_request == "action" || a_request == "sectionAction") NoteHubLanguage(*payload, a_context);
        if (a_request == "settings") return SettingsValues(a_context).Dump();
        if (a_request == "setting") return Setting(*payload, a_context).Dump();
        if (a_request == "section") return Section(*payload, a_context).Dump();
        if (a_request == "sectionAction") return SectionAction(*payload, a_context).Dump();  // DHR-23: DovahHub's Family page
        if (a_request == "state") return State(*payload, a_context).Dump();
        if (a_request == "party") return Party(a_context).Dump();
        if (a_request == "difference") return DifferenceRequest(*payload, a_context).Dump();
        if (a_request == "livery") return LiveryRequest(*payload, a_context).Dump();  // DHR-100
        if (a_request == "render") return Render(*payload, a_context).Dump();
        if (a_request == "set") return Set(*payload, a_context).Dump();
        if (a_request == "offer") return OfferRequest(*payload, a_context).Dump();  // DHR-20, augmentations
        if (a_request == "preview") return PreviewRequest(*payload, a_context).Dump();  // DHR-23
        if (a_request == "roll") return RollRequest(*payload, a_context).Dump();
        if (a_request == "paint-editor") return PaintEditor(a_context).Dump();
        if (a_request == "wears") return WearsRequest(*payload, a_context).Dump();  // DHR-98
        if (a_request == "quartered-preview") return QuarteredPreview(*payload, a_context).Dump();  // DHR-99
        if (a_request == "quarter-coats") return QuarterCoats(a_context).Dump();  // DHR-99
        if (a_request == "import") return Import(*payload, a_context).Dump();
        if (a_request == "parse") return Parse(*payload, a_context).Dump();
        if (a_request == "armory") return ArmoryRequest(*payload, a_context).Dump();
        if (a_request == "impaled") return Impaled(a_context).Dump();
        if (a_request == "family") return FamilyRequest(a_context).Dump();  // DHR-49
        if (a_request == "packs") return PacksRequest(a_context).Dump();    // DHR-51
        if (a_request == "family-reset") return FamilyReset(*payload, a_context).Dump();
        if (a_request == "banner-set") return BannerSet(*payload, a_context).Dump();
        if (a_request == "banner-mode") return BannerMode(*payload, a_context).Dump();
        if (a_request == "banner-from-arms") return BannerFromArmsRequest(*payload, a_context).Dump();
        if (a_request == "banner-roll") return BannerRoll(*payload, a_context).Dump();
        if (a_request == "banner-render") return BannerRender(*payload, a_context).Dump();
        return std::nullopt;
    }

    std::string SettingsSchema(const Settings& a_settings)
    {
        const auto lang = a_settings.Effective();
        const auto tr = [&](std::string_view a_key) { return Value::Str(std::string(Translate(a_key, lang))); };
        auto       options = Value::Arr();
        auto       follow = Value::Obj();
        follow.Set("value", Value::Str(std::string(Settings::kFollow)));
        follow.Set("label", tr("Follow DovahHub"));
        options.Push(std::move(follow));
        for (std::size_t i = 0; i < kLanguageCodes.size(); ++i) {
            auto option = Value::Obj();
            option.Set("value", Value::Str(std::string(kLanguageCodes[i])));
            option.Set("label", Value::Str(std::string(kLanguageNames[i])));
            options.Push(std::move(option));
        }
        auto language = Value::Obj();
        language.Set("key", Value::Str("language"));
        language.Set("label", tr("Language"));
        language.Set("type", Value::Str("choice"));
        language.Set("options", std::move(options));
        language.Set("value", Value::Str(a_settings.language));
        language.Set("note", Value::Str(std::string(Translate("Follow DovahHub uses DovahHub's language once DovahHub shares it; until then, English.", lang)) + " " +
                                        std::string(Translate("Translations other than English are machine translations; corrections welcome.", lang))));
        auto rule = Value::Obj();
        rule.Set("key", Value::Str("rule"));
        rule.Set("label", tr("Follow the rule of tincture"));
        rule.Set("type", Value::Str("toggle"));
        rule.Set("value", Value::Boolean(a_settings.rule));
        rule.Set("note", tr("No metal on metal or colour on colour: options that would break it are greyed. Turn this off to choose any colours."));
        // the finish names in the order the renderer has them
        constexpr std::string_view kFinishLabels[] = { "Enamel and paint", "Enamel", "Quiet", "Flat", "Weathered" };  // DHR-101: the last
        static_assert(std::size(kFinishLabels) == static_cast<std::size_t>(Finish::kCount));
        auto finishes = Value::Arr();
        for (std::size_t i = 0; i < std::size(kFinishLabels); ++i) {
            auto option = Value::Obj();
            option.Set("value", Value::Str(std::string(Name(static_cast<Finish>(i)))));
            option.Set("label", tr(kFinishLabels[i]));
            finishes.Push(std::move(option));
        }
        auto finish = Value::Obj();
        finish.Set("key", Value::Str("finish"));
        finish.Set("label", tr("Finish"));
        finish.Set("type", Value::Str("choice"));
        finish.Set("options", std::move(finishes));
        finish.Set("value", Value::Str(std::string(Name(a_settings.finish))));
        finish.Set("note", tr("How the arms are painted. Enamel and paint adds a faint paint grain to the large shield; thumbnails never have it. Flat is the original plain look."));
        auto homeBanners = Value::Obj();
        homeBanners.Set("key", Value::Str("homeBanners"));
        homeBanners.Set("label", tr("Banners in my homes"));
        homeBanners.Set("type", Value::Str("toggle"));
        homeBanners.Set("value", Value::Boolean(a_settings.homeBanners));
        homeBanners.Set("note", tr("Hangs the design you show on a wall of each home you own. Turn this off to take them down."));
        auto list = Value::Arr();
        list.Push(std::move(language));
        list.Push(std::move(rule));
        // DHR-20: parts earned in play
        auto unlocks = Value::Obj();
        unlocks.Set("key", Value::Str("unlocks"));
        unlocks.Set("label", tr("Earn some parts in play"));
        unlocks.Set("type", Value::Str("toggle"));
        unlocks.Set("value", Value::Boolean(a_settings.unlocks));
        unlocks.Set("note", Value::Str(std::string(Translate("On: some parts are mine to bear once earned: the dragon by taking a dragon's soul, the sun by walking in Sovngarde, a hold's canton by being made its Thane, the eye with rays, battle-axe, lozenge over a ring and open hand by becoming Arch-Mage, Harbinger, Guild Master or the Listener, the horse in every posture by a foal of mine (DovahStable), and the cogwheel by building a Reclamator (DovahWorks). Off: every part is open from the start.", lang)) + " " +
                                        std::string(Translate("Whichever way this is set, a hold's canton is mine to bear only once I'm its Thane.", lang))));  // DHR-68
        list.Push(std::move(finish));
        list.Push(std::move(homeBanners));
        list.Push(std::move(unlocks));
        auto schema = Value::Obj();
        schema.Set("title", Value::Str("DovahHeraldry"));
        schema.Set("settings", std::move(list));
        return schema.Dump();
    }
}
