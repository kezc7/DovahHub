#include "pch.h"
#include "Plugin.h"

#include "SelfTest.h"

#include <chrono>
#include <cmath>

#include "Cloth.h"
#include "GameThread.h"
#include "Herald.h"
#include "Textures.h"
#include "Worn.h"

#include "api/DovahHeraldry_API.h"
#include "core/ArmsStore.h"
#include "core/Json.h"
#include "core/Localization.h"
#include "core/SelfTest.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Generator.h"

namespace dovah::SelfTest
{
    namespace
    {
        using namespace dovah::selftest;
        using namespace dovah::heraldry;
        namespace T = Herald::Testing;
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;

        constexpr RE::FormID     kTestNpc = 0xA2C8E;  // Skyrim.esm's Lydia: a copy of her record is spawned, never Lydia herself
        constexpr RE::FormID     kShield = 0x804;     // DovahHeraldry.esp's heraldic shield
        constexpr std::uint64_t  kStartDelayMs = 5000;
        constexpr std::string_view kShieldShape = "ShieldFace";
        constexpr RE::FormID     kTabard = 0x80D;     // DovahHeraldry.esp's heraldic tabard (DHR-23)
        constexpr std::string_view kTabardShape = "TabardCloth";

        bool                        g_flag = false;    // DovahHub-Heraldry.ini [Debug] bSelfTest
        bool                        g_started = false;  // the flag's run happens once a session
        bool                        g_hubTest = false;  // DovahHub's Diagnostics can run it (0.98.0 and later)

        std::uint64_t Now()
        {
            using namespace std::chrono;
            return static_cast<std::uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
        }

        Outcome Passed(std::string a_detail) { return { Result::Pass, std::move(a_detail) }; }
        Outcome Failed(std::string a_detail) { return { Result::Fail, std::move(a_detail) }; }
        Outcome Skipped(std::string a_detail) { return { Result::Skip, std::move(a_detail) }; }

        // what a run keeps between frames, and what it puts back at the end
        struct State
        {
            bool fromHub = false;
            bool abandoned = false;  // another save was loaded: leave its arms alone

            // put back by the clean-up
            std::optional<Arms> arms;
            bool                provisional = false;
            Earned              earned;
            bool                barding = false;
            bool                opened = false;

            std::uint32_t       stateAt = 0;
            std::optional<Arms> set;
            std::uint32_t       texLook = 0, shieldLook = 0, tabardLook = 0;  // when each step last looked

            RE::ObjectRefHandle actor;
            bool                equipAsked = false;
            bool                tabardAsked = false;

            RE::ObjectRefHandle dropped;
            bool                fallen = false;
            float               z0 = 0.0f, fell = 0.0f;
            std::uint32_t       landedAt = 0, pickedAt = 0;
            int                 layer = -1;
            std::int32_t        playerShields = 0;
            bool                pickAsked = false;
            Worn::SweepCount    sweep;
            std::string         face;  // DHR-61: what the dropped shield's own 3D showed where it lay, before the sweep

            int dragon = 0;  // the dragon step's phase
        };

        std::unique_ptr<State> g_state;
        std::unique_ptr<Run>   g_run;

        RE::TESObjectARMO* ShieldForm()
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            return data ? data->LookupForm<RE::TESObjectARMO>(kShield, "DovahHeraldry.esp") : nullptr;
        }

        RE::Actor* TestActor()
        {
            auto ref = g_state ? g_state->actor.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
            return actor && !actor->IsDeleted() ? actor : nullptr;
        }

        bool Paused()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && ui->GameIsPaused();
        }

        std::int32_t CountOf(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_item)
        {
            if (!a_ref || !a_item) return 0;
            const auto counts = a_ref->GetInventoryCounts();
            const auto it = counts.find(a_item);
            return it == counts.end() ? 0 : it->second;
        }

        std::string SetJson(const Arms& a_arms)
        {
            auto v = json::Value::Obj();
            v.Set("actor", json::Value::Str("player"));
            v.Set("arms", ToJson(a_arms));
            return v.Dump();
        }

        bool IsError(const std::string& a_reply) { return a_reply.empty() || a_reply.find("\"error\"") != std::string::npos; }

        std::string Short(std::string_view a_text) { return std::string(a_text.substr(0, 120)); }

        // ---- the steps -----------------------------------------------------------------------------------------------

        // 1. the Herald tab opens and its page asks for its state
        std::optional<Outcome> StepTab(State& s, std::uint32_t)
        {
            const auto* hub = T::Hub();
            if (!hub) return WithoutHub(T::HubNoticeShown());  // DHR-63
            if (!T::Module()) return Skipped("DovahHub didn't take the Herald tab");
            if (!hub->host || std::string_view(hub->host) == "None") return Skipped("DovahHub found no UI to show its page in");
            if (!s.opened) {
                s.stateAt = T::StateRequests();
                const auto result = hub->OpenTab("heraldry");
                if (result != DOVAHHUB_API::Result::Ok) return Failed(std::format("DovahHub's OpenTab answered {}", static_cast<int>(result)));
                s.opened = true;
                return std::nullopt;
            }
            if (T::StateRequests() <= s.stateAt) return std::nullopt;
            const bool open = hub->IsOpen && hub->IsOpen();
            // back where it was: DovahHub's Settings (its Diagnostics) when it runs the test, otherwise closed
            // closed again, so the steps in the world have the game running; when DovahHub runs the test, the
            // clean-up opens it on Settings again, where its Diagnostics is
            if (DOVAHHUB_API::Has095(hub) && hub->Close && open) hub->Close();
            if (!open) return Failed("the page asked for its state, but DovahHub says it isn't open");
            return Passed("DovahHub is open on the Herald tab, and the page asked for its state");
        }

        // 2. arms set from the page's request are stored
        std::optional<Outcome> StepSet(State& s, std::uint32_t)
        {
            // arms that need nothing earned, seeded from the same words each run
            Arms arms;
            for (int i = 1; i <= 50; ++i) {
                arms = Seeded(Character{ "Self-test", "", "", std::format("selftest-{}", i) });
                if (Missing(arms, Earned{}).empty()) break;
            }
            const auto reply = T::Request("set", SetJson(arms));
            if (IsError(reply)) return Failed("the set request answered " + Short(reply));
            const auto stored = Herald::Store().Get("player");
            if (!stored || !(*stored == arms)) return Failed("the set request answered, but the store doesn't hold the arms set");
            s.set = arms;
            return Passed("stored: " + Blazon(arms));
        }

        // 3. a roll gives other arms, and setting them stores them
        std::optional<Outcome> StepRoll(State& s, std::uint32_t)
        {
            if (!s.set) return Skipped("no arms were set to roll from");
            std::optional<Arms> rolled;
            for (int i = 0; i < 5 && !rolled; ++i) {
                const auto reply = T::Request("roll", R"({"arms":null,"locks":{}})");
                if (IsError(reply)) return Failed("the roll request answered " + Short(reply));
                const auto v = json::Parse(reply);
                auto       arms = v ? FromJson((*v)["arms"]) : std::nullopt;
                if (!arms) return Failed("the roll's reply has no arms in it");
                if (!(*arms == *s.set)) rolled = std::move(arms);
            }
            if (!rolled) return Failed("five rolls gave the same arms as before");
            const auto reply = T::Request("set", SetJson(*rolled));
            if (IsError(reply)) return Failed("setting the rolled arms answered " + Short(reply));
            const auto stored = Herald::Store().Get("player");
            if (!stored || !(*stored == *rolled)) return Failed("the rolled arms were set, but the store doesn't hold them");
            return Passed("rolled and stored: " + Blazon(*rolled));
        }

        // 4. each texture of the new arms is drawn, current, and the right size
        std::optional<Outcome> StepTexturesDrawn(State& s, std::uint32_t a_ms)
        {
            if (!T::BardingInUse()) T::SetBardingInUse(true);  // the barding is drawn only once wanted
            if (a_ms - s.texLook < 500 && a_ms < 40'000) return std::nullopt;
            s.texLook = a_ms;
            static constexpr std::string_view kNames[] = { "cloth", "painted", "cape", "barding", "tabard" };
            static_assert(std::size(kNames) == static_cast<std::size_t>(Textures::Kind::kCount));
            std::vector<std::string>          waiting;
            for (int kind = 0; kind < static_cast<int>(Textures::Kind::kCount); ++kind) {
                const auto svg = T::PlayerSvg(kind);
                if (!svg) return Failed(std::format("the player has no {} drawing", kNames[kind]));
                const auto want = Textures::PathFor(*svg, static_cast<Textures::Kind>(kind));
                const auto now = Textures::Current("player", static_cast<Textures::Kind>(kind));
                if (!now || Cloth::Lower(*now) != Cloth::Lower(want)) {
                    waiting.emplace_back(kNames[kind]);
                    continue;
                }
                std::ifstream file(Textures::FileOf(want), std::ios::binary);
                std::uint8_t  head[20]{};
                if (!file || !file.read(reinterpret_cast<char*>(head), sizeof(head))) return Failed(std::format("the {} texture is current, but {} can't be read", kNames[kind], want));
                const auto size = DdsSize(head);
                const auto expected = static_cast<std::uint32_t>(Textures::Size());
                if (!size) return Failed(std::format("the {} texture {} isn't a DDS file", kNames[kind], want));
                if (size->first != expected || size->second != expected)
                    return Failed(std::format("the {} texture is {}x{}, not {}x{}", kNames[kind], size->first, size->second, expected, expected));
            }
            if (waiting.empty()) return Passed(std::format("cloth, painted, cape, barding and tabard drawn for the new arms, each {}x{}", Textures::Size(), Textures::Size()));
            if (a_ms < 40'000) return std::nullopt;
            std::string list;
            for (const auto& w : waiting) list += (list.empty() ? "" : ", ") + w;
            return Failed("not drawn after 40 s: " + list);
        }

        // 5. a spawned test actor wears a heraldic shield, and its face shows their arms (the DHR-46 blank shield)
        std::optional<Outcome> StepShield(State& s, std::uint32_t a_ms)
        {
            auto* shield = ShieldForm();
            if (!shield) return Skipped("DovahHeraldry.esp's shield isn't loaded");
            if (Paused()) return Skipped("the game is paused (a menu is open), and the shield needs it running: start it from DovahHub-Heraldry.ini to cover this");
            auto* actor = TestActor();
            if (!s.actor) {
                auto* data = RE::TESDataHandler::GetSingleton();
                auto* npc = data ? data->LookupForm<RE::TESNPC>(kTestNpc, "Skyrim.esm") : nullptr;
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!npc || !player) return Skipped("the test actor's record (Skyrim.esm|0xA2C8E) isn't in the load order");
                const auto ref = player->PlaceObjectAtMe(npc, false);
                actor = ref ? ref->As<RE::Actor>() : nullptr;
                if (!actor) return Failed("the test actor couldn't be placed");
                // a few steps in front of the player
                const float angle = player->GetAngleZ();
                auto        at = player->GetPosition();
                at.x += std::sin(angle) * 150.0f;
                at.y += std::cos(angle) * 150.0f;
                actor->SetPosition(at, true);  // the character controller moves with it
                s.actor = actor->CreateRefHandle();
                T::SetTestActor(actor->GetFormID());
                actor->AddObjectToContainer(shield, nullptr, 1, nullptr);
                Herald::UseTextures(std::string(T::kActorKey));
                logger::info("self-test: placed the test actor {:08X}", actor->GetFormID());
                return std::nullopt;
            }
            if (!actor) return Failed("the test actor went away");
            if (!actor->Get3D()) return a_ms < 25'000 ? std::nullopt : std::optional(Failed("the test actor's 3D never loaded"));
            if (!s.equipAsked) {
                if (auto* equip = RE::ActorEquipManager::GetSingleton()) equip->EquipObject(actor, shield, nullptr, 1, nullptr, false, true, false, true);
                s.equipAsked = true;
                return std::nullopt;
            }
            if (a_ms - s.shieldLook < 250 && a_ms < 25'000) return std::nullopt;
            s.shieldLook = a_ms;
            const bool worn = actor->GetWornArmor(Slot::kShield) == shield;
            const auto want = Textures::Current(T::kActorKey, Textures::Kind::Painted);
            std::string found;
            const auto  face = Cloth::DiffuseWorn(actor, false, Slot::kShield, kShieldShape, &found);
            if (worn && want && Cloth::Lower(face) == Cloth::Lower(*want)) {
                // DHR-23: the 3D preview's spec for the same actor puts the same texture on the same shape
                const auto spec = Worn::PreviewSpec(T::kActorKey);
                if (!spec || spec->find("\"ShieldFace\"") == std::string::npos) return Failed("equipped and drawn, but the 3D preview's spec has no ShieldFace override: " + spec.value_or("none"));
                return Passed("equipped, and its face shows the test actor's arms (" + *want + ", on its shape " + found + "); the 3D preview's spec shows them too");
            }
            if (a_ms < 25'000) return std::nullopt;
            if (!worn) return Failed("the test actor has the shield, but it isn't equipped");
            if (!want) return Failed("equipped, but the test actor's shield texture was never drawn");
            return Failed(std::format("equipped, but its face shows \"{}\", not {}", face.empty() ? std::string("nothing") : face, *want));
        }

        // 6. the test actor puts on a heraldic tabard (DHR-23), and its cloth shows their arms; the 3D preview's spec shows
        // the tabard in the cape's place
        std::optional<Outcome> StepTabard(State& s, std::uint32_t a_ms)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* tabard = data ? data->LookupForm<RE::TESObjectARMO>(kTabard, "DovahHeraldry.esp") : nullptr;
            if (!tabard) return Skipped("DovahHeraldry.esp's tabard isn't loaded");
            auto* actor = TestActor();
            if (!actor) return Skipped("there is no test actor (the shield step placed none)");
            if (Paused()) return Skipped("the game is paused (a menu is open), and the tabard needs it running: start it from DovahHub-Heraldry.ini to cover this");
            if (!s.tabardAsked) {
                actor->AddObjectToContainer(tabard, nullptr, 1, nullptr);
                if (auto* equip = RE::ActorEquipManager::GetSingleton()) equip->EquipObject(actor, tabard, nullptr, 1, nullptr, false, true, false, true);
                s.tabardAsked = true;
                return std::nullopt;
            }
            if (a_ms - s.tabardLook < 250 && a_ms < 25'000) return std::nullopt;
            s.tabardLook = a_ms;
            const bool worn = actor->GetWornArmor(Slot::kModChestPrimary) == tabard;
            const auto want = Textures::Current(T::kActorKey, Textures::Kind::Tabard);
            std::string found;
            const auto  cloth = Cloth::DiffuseWorn(actor, false, Slot::kModChestPrimary, kTabardShape, &found);
            if (worn && want && Cloth::Lower(cloth) == Cloth::Lower(*want)) {
                const auto spec = Worn::PreviewSpec(T::kActorKey);
                if (!spec || spec->find("\"TabardCloth\"") == std::string::npos) return Failed("worn and drawn, but the 3D preview's spec has no TabardCloth override: " + spec.value_or("none"));
                if (spec->find("|0x808\"") != std::string::npos) return Failed("worn, but the 3D preview's spec still puts the cape on: " + *spec);
                return Passed("worn, and its cloth shows the test actor's arms (" + *want + ", on its shape " + found + "); the 3D preview's spec shows the tabard in the cape's place");
            }
            if (a_ms < 25'000) return std::nullopt;
            if (!worn) return Failed("the test actor has the tabard, but it isn't worn");
            if (!want) return Failed("worn, but the test actor's tabard texture was never drawn");
            return Failed(std::format("worn, but its cloth shows \"{}\", not {}", cloth.empty() ? std::string("nothing") : cloth, *want));
        }

        // 7. dropped, it falls; the player picks it up and hands it back
        std::optional<Outcome> StepDrop(State& s, std::uint32_t a_ms)
        {
            auto* shield = ShieldForm();
            auto* actor = TestActor();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!s.dropped) {
                if (!shield || !actor || actor->GetWornArmor(Slot::kShield) != shield) return Skipped("the test actor isn't wearing the shield");
                if (Paused()) return Skipped("the game is paused (a menu is open), and a drop needs it running: start it from DovahHub-Heraldry.ini to cover this");
                auto at = actor->GetPosition();
                at.z += 80.0f;  // above the floor, so it has to fall
                s.dropped = actor->RemoveItem(shield, 1, RE::ITEM_REMOVE_REASON::kDropping, nullptr, nullptr, &at);
                if (!s.dropped) return Failed("dropping it made nothing in the world");
                if (const auto placed = s.dropped.get()) s.z0 = placed->GetPositionZ();  // where it starts, before any fall
                return std::nullopt;
            }
            const auto ref = s.dropped.get();
            if (!s.pickAsked) {
                if (!ref || ref->IsDeleted()) return Failed("the dropped shield went away");
                auto* model = ref->Get3D();
                if (!model) return a_ms < 8'000 ? std::nullopt : std::optional(Failed("the dropped shield's 3D never loaded"));
                if (!s.fallen) {
                    s.fallen = true;
                    s.landedAt = a_ms;  // 3 s from when its model is there
                    return std::nullopt;
                }
                if (a_ms - s.landedAt < 3'000) return std::nullopt;
                s.fell = s.z0 - ref->GetPositionZ();
                s.layer = static_cast<int>(model->GetCollisionLayer());
                if (s.fell < 10.0f) return Failed(std::format("it didn't fall: {:.0f} units in 3 s (collision layer {})", s.fell, s.layer));
                if (s.layer != static_cast<int>(RE::COL_LAYER::kWeapon) && s.layer != static_cast<int>(RE::COL_LAYER::kClutter))
                    return Failed(std::format("it fell {:.0f} units, but its collision layer {} isn't one the crosshair picks up", s.fell, s.layer));
                // DHR-61: what its own 3D shows where it lies, read before the sweep below could dress it, so the drop
                // itself must have: a shield of ours on the ground shows the player's arms. The 14 Nov run's shield lay
                // plain until the sweep, 40 ms before it was picked up, and the step passed.
                const auto want = Textures::Current(Textures::Kind::Painted);
                std::string matched;
                s.face = Cloth::Diffuse(model, kShieldShape, &matched);
                if (auto why = GroundFace(!matched.empty(), s.face, want)) return Failed(std::move(*why));
                // DHR-52: the sweep that runs after a load and when the painted texture is new walks the loaded cells
                // and finds this shield (outdoors, every attached cell of the grid; that walk crashed 0.4.16 on AE)
                s.sweep = Worn::SweepShields();
                if (!s.sweep.shields)
                    return Failed(std::format("it fell {:.0f} units, but the sweep of the loaded cells ({} {}) didn't find it", s.fell, s.sweep.cells,
                                              s.sweep.interior ? "interior cell" : "attached exterior cells"));
                s.playerShields = CountOf(player, shield);
                ref->ActivateRef(player, 0, nullptr, 1, false);
                s.pickAsked = true;
                s.pickedAt = a_ms;
                return std::nullopt;
            }
            const bool gone = !ref || ref->IsDeleted() || ref->IsDisabled() || !ref->GetParentCell();
            if (gone && CountOf(player, shield) > s.playerShields) {
                // the test actor's again, so the player's own inventory is as it was
                if (actor) player->RemoveItem(shield, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, actor);
                const bool back = CountOf(player, shield) == s.playerShields;
                return Passed(std::format("it fell {:.0f} units (collision layer {}) and lay showing your arms on its own 3D ({}) before any sweep, the sweep found {} on the ground in {} {}, and it was picked up again{}",
                                          s.fell, s.layer, s.face, s.sweep.shields, s.sweep.cells, s.sweep.interior ? "interior cell" : "attached exterior cells",
                                          back ? "" : "; it stayed with the player, who has one more heraldic shield than before"));
            }
            if (a_ms - s.pickedAt < 4'000) return std::nullopt;
            return Failed(std::format("it fell {:.0f} units (collision layer {}), but activating it didn't pick it up", s.fell, s.layer));
        }

        // 8. the item names follow the language (DHR-37): another one, then back
        std::optional<Outcome> StepNames(State&, std::uint32_t)
        {
            const auto current = Herald::CurrentSettings().Effective();
            const std::string other = current == "de" ? "fr" : "de";
            if (Translate("Heraldic Shield", other) == "Heraldic Shield") return Failed("the catalogue has no " + other + " names");
            T::NameItems(other);
            const auto there = T::CheckNames(other);
            T::NameItems(current);
            const auto back = T::CheckNames(current);
            if (!there.empty()) return Failed("in " + other + ": " + there);
            if (!back.empty()) return Failed("back in " + current + ": " + back);
            return Passed(std::format("named in {} (the shield: {}), then back in {}", other, Translate("Heraldic Shield", other), current));
        }

        // 9. DHR-49: the family from DovahHub, and a stand-in family: the test actor as the spouse (the impaled view), then
        // as the eldest child (the family arms with a label)
        std::optional<Outcome> StepFamily(State&, std::uint32_t)
        {
            T::LookUpSpouse();
            const auto read = T::FamilySummary();
            const auto said = !read.empty() ? read
                              : T::Hub() ? std::string("DovahHub is older than 0.98.3, so there is no family")
                                         : std::string("DovahHub isn't installed, so there is no family");  // DHR-63
            const auto* api = static_cast<const DOVAHHERALDRY_API::DovahHeraldryApi1*>(DovahHeraldry_RequestApi(DOVAHHERALDRY_API::kApiVersion1));
            if (!api || !api->GetArmsSvg) return Failed(said + "; the API has no GetArmsSvg");
            const auto mine = Herald::Store().Get("player");
            if (!TestActor() || !mine) return Passed(said + "; no test actor to stand in");
            const std::string key(T::kActorKey);
            heraldry::Family stand;
            stand.spouses.push_back({ key, "the test actor" });
            T::UseFamily(stand);
            const char* svg = api->GetArmsSvg("player", "impaled");
            const bool  impaled = svg && std::string_view(svg).find("<svg") != std::string_view::npos;
            stand = {};
            stand.children.push_back({ key, "the test actor", 1 });
            T::UseFamily(stand);
            const auto child = T::ArmsOf(key);
            const bool marked = child && *child == ChildArms(*mine, 1);
            // DHR-21: the API draws a child's arms too, as DovahHub's Family page asks for them
            const char* childSvg = api->GetArmsSvg(key.c_str(), "shield");
            const bool  drawn = childSvg && std::string_view(childSvg).find("<svg") != std::string_view::npos;
            T::UseFamily(std::nullopt);
            if (!impaled) return Failed(said + "; with the test actor as spouse, the impaled view drew nothing");
            if (!marked) return Failed(said + "; as the eldest child, the test actor doesn't bear the family arms with a label");
            if (!drawn) return Failed(said + "; as the eldest child, the test actor bears the family arms, but the API draws nothing for them");
            return Passed(said + "; the test actor as spouse is impaled, and as the eldest child bears the family arms with a label, which the API draws; put back");
        }

        // 10. the dragon-soul handler (DHR-20): no soul opens nothing, one soul opens the dragon
        std::optional<Outcome> StepDragon(State& s, std::uint32_t a_ms)
        {
            const auto putBack = [&] {
                T::SetEarned(s.earned);
                T::QuietStory(false);
            };
            if (s.dragon == 0) {
                T::QuietStory(true);
                T::SetEarned({});
                T::FeedSouls(0.0f);
                s.dragon = 1;
                return std::nullopt;
            }
            if (s.dragon == 1) {
                if (T::EarnedNow().Has(Grant::Dragon)) {
                    putBack();
                    return Failed("no soul taken, yet the dragon opened");
                }
                T::FeedSouls(1.0f);  // the handler grants it a frame later, as in play
                s.dragon = 2;
                return std::nullopt;
            }
            if (T::EarnedNow().Has(Grant::Dragon)) {
                // DHR-20, thanes: the game's record of who is Thane where reads, and opens just those holds' cantons
                std::vector<heraldry::Hold> thane;
                const auto                  bad = T::ReadThaneRecord(thane);
                const auto                  offices = T::ReadOffices();  // DHR-20, guild offices
                T::SetEarned({});
                T::CheckThanes();
                T::CheckOffices();
                const auto earned = T::EarnedNow();
                putBack();
                std::string held;
                for (const auto& r : heraldry::OfficeRecords()) {
                    const bool is = std::ranges::find(offices, r.grant) != offices.end();
                    if (is != earned.Has(r.grant)) return Failed(std::format("the game says {} {}, but its charge {}", heraldry::Name(r.grant), is ? "is held" : "isn't held", is ? "stayed closed" : "opened"));
                    if (is) held += (held.empty() ? "" : ", ") + std::string(heraldry::Name(r.grant));
                }
                if (!bad.empty()) return Failed("the dragon opens as it should, but the Thanes' record doesn't read: " + bad);
                std::string holds;
                for (int h = 0; h < static_cast<int>(heraldry::Hold::kCount); ++h) {
                    const auto hold = static_cast<heraldry::Hold>(h);
                    const bool is = std::ranges::find(thane, hold) != thane.end();
                    if (is != earned.Has(heraldry::ThaneOf(hold))) return Failed(std::format("the Thanes' record says {} for {}, but its canton {}", is ? "Thane" : "not Thane", heraldry::HoldName(hold), is ? "stayed closed" : "opened"));
                    if (is) holds += (holds.empty() ? "" : ", ") + std::string(heraldry::HoldName(hold));
                }
                return Passed(std::format("no soul: the dragon stays closed; one soul: it opens (Your Story's line held back); the Thanes' record reads ({}); "
                                          "the guilds' offices read ({}); {}; put back",
                                          holds.empty() ? "Thane of no hold yet" : "Thane of " + holds, held.empty() ? "none held yet" : held, T::ReadDeeds()));
            }
            if (a_ms < 3'000) return std::nullopt;
            putBack();
            return Failed("a soul taken, but the dragon didn't open");
        }

        // 11. the co-save records read back the same
        std::optional<Outcome> StepCosave(State&, std::uint32_t)
        {
            std::string summary;
            const auto  bad = T::RoundTrip(summary);
            if (!bad.empty()) return Failed("read back differently: " + bad + " (" + summary + ")");
            return Passed("written, read back and written again the same: " + summary);
        }

        // 12. everything put back
        std::optional<Outcome> StepCleanup(State& s, std::uint32_t)
        {
            std::vector<std::string> notBack;
            T::QuietStory(false);
            T::NameItems(Herald::CurrentSettings().Effective());
            if (auto ref = s.dropped.get(); ref && !ref->IsDeleted() && !ref->IsDisabled() && ref->GetParentCell()) {
                ref->Disable();
                ref->SetDelete(true);
            }
            if (auto* actor = TestActor()) {
                actor->Disable();
                actor->SetDelete(true);
            }
            T::SetTestActor(0);
            T::ForgetActor(std::string(T::kActorKey));
            if (const auto* hub = T::Hub(); hub && s.opened) {
                if (s.fromHub) hub->OpenTab("settings");  // back to its Diagnostics
                else if (DOVAHHUB_API::Has095(hub) && hub->IsOpen && hub->IsOpen() && hub->Close) hub->Close();
            }
            if (s.abandoned) {
                notBack.emplace_back("the arms, earned parts and barding of the save it started in (another save was loaded)");
            } else {
                T::SetEarned(s.earned);
                auto& store = Herald::Store();
                if (s.arms) store.Set("player", *s.arms);
                else store.Erase("player");
                store.SetProvisional("player", s.provisional);
                T::Changed("player");
                if (!s.barding && T::BardingInUse()) T::SetBardingInUse(false);
                T::UseFamily(std::nullopt);
                const auto now = store.Get("player");
                if (!(now == s.arms)) notBack.emplace_back("the player's arms");
                if (store.Provisional("player") != s.provisional) notBack.emplace_back("whether the player's arms are provisional");
                if (!(T::EarnedNow() == s.earned)) notBack.emplace_back("the earned parts");
            }
            std::string list;
            for (const auto& n : notBack) list += (list.empty() ? "" : "; ") + n;
            if (!list.empty()) {
                logger::warn("self-test: not put back: {}", list);
                return Failed("not put back: " + list);
            }
            return Passed(std::format("your arms are back ({}), and the test actor, its shield and tabard are gone", s.arms ? Blazon(*s.arms) : std::string("none yet")));
        }

        // ---- running it ----------------------------------------------------------------------------------------------

        void Finish()
        {
            const bool fromHub = g_state && g_state->fromHub;
            if (fromHub && g_hubTest) T::Hub()->FinishSelfTest(T::Module());
            logger::info("self-test: finished");
            g_run.reset();
            g_state.reset();
        }

        void Tick()
        {
            if (!g_run) return;
            if (g_run->Tick(Now())) {
                GameThread::Defer("the self-test", Tick);
                return;
            }
            Finish();
        }

        void Begin(bool a_fromHub)
        {
            GameThread::Note("starting the self-test");
            g_state = std::make_unique<State>();
            auto& s = *g_state;
            s.fromHub = a_fromHub;
            s.arms = Herald::Store().Get("player");
            s.provisional = Herald::Store().Provisional("player");
            s.earned = T::EarnedNow();
            s.barding = T::BardingInUse();

            using Poll = std::optional<Outcome> (*)(State&, std::uint32_t);
            const std::pair<std::string_view, std::pair<Poll, std::uint32_t>> table[] = {
                { "tab", { &StepTab, 20'000 } },        { "set", { &StepSet, 5'000 } },       { "roll", { &StepRoll, 5'000 } },
                { "textures", { &StepTexturesDrawn, 45'000 } }, { "shield", { &StepShield, 30'000 } }, { "tabard", { &StepTabard, 30'000 } }, { "drop", { &StepDrop, 20'000 } },
                { "names", { &StepNames, 5'000 } },     { "family", { &StepFamily, 5'000 } }, { "dragon", { &StepDragon, 5'000 } },
                { "cosave", { &StepCosave, 5'000 } },   { "cleanup", { &StepCleanup, 10'000 } },
            };
            std::vector<Step> steps;
            for (const auto name : kSteps) {
                const auto it = std::ranges::find(table, name, [](const auto& a_row) { return a_row.first; });
                Step       step{ std::string(name) };
                if (it != std::end(table)) {
                    step.timeoutMs = it->second.second;
                    step.poll = [poll = it->second.first](std::uint32_t a_ms) { return g_state ? poll(*g_state, a_ms) : std::optional(Skipped("the run was cleared")); };
                }
                step.always = name == "cleanup";
                steps.push_back(std::move(step));
            }
            Sinks sinks;
            sinks.line = [](const std::string& a_line) { logger::info("{}", a_line); };
            if (a_fromHub && g_hubTest) sinks.step = [](const std::string& a_json) { T::Hub()->ReportSelfTestStep(T::Module(), a_json.c_str()); };
            g_run = std::make_unique<Run>(std::move(steps), std::move(sinks));
            logger::info("self-test: started ({}); it changes this save, then puts back what it can", a_fromHub ? "DovahHub's Diagnostics" : "DovahHub-Heraldry.ini [Debug] bSelfTest=1");
            Tick();
        }

        void HubStart(const char* a_runJson, void*)
        {
            GameThread::Note("DovahHub starting the self-test");
            logger::info("self-test: DovahHub asks for a run ({})", a_runJson ? a_runJson : "{}");
            if (g_run) {
                if (g_hubTest) {
                    T::Hub()->ReportSelfTestStep(T::Module(), StepJson("start", Result::Fail, "a run was going already").c_str());
                    T::Hub()->FinishSelfTest(T::Module());
                }
                return;
            }
            Begin(true);
        }

        void WaitToStart(std::uint64_t a_at)
        {
            if (Now() < a_at) {
                GameThread::Defer("the self-test's start", [a_at] { WaitToStart(a_at); });
                return;
            }
            if (!g_run) Begin(false);
        }
    }

    void Install()
    {
        std::ifstream file(Herald::SettingsPath(), std::ios::binary);  // DHUB-215: DovahHub-Heraldry.ini
        if (file) {
            const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            g_flag = Settings::FromIni(text).selfTest;
        }
        if (g_flag) logger::info("self-test: [Debug] bSelfTest=1: it runs once, {} s after the first save loaded", kStartDelayMs / 1000);
        if (const auto* hub = T::Hub(); DOVAHHUB_API::HasSelfTest(hub) && T::Module()) {
            const auto result = hub->RegisterSelfTest(T::Module(), &HubStart, nullptr);
            g_hubTest = result == DOVAHHUB_API::Result::Ok;
            logger::info("self-test: DovahHub's Diagnostics {}", g_hubTest ? "can run it" : "refused it");
        }
    }

    void OnGameLoaded()
    {
        if (!g_flag || g_started) return;
        g_started = true;
        T::SelfTestFlagOff();  // one run per setting of the flag, even if this one never finishes
        const auto at = Now() + kStartDelayMs;
        GameThread::Defer("the self-test's start", [at] { WaitToStart(at); });
    }

    void Abandon()
    {
        if (!g_run || !g_state) return;
        g_state->abandoned = true;
        g_run->Stop("another save was loaded");
        logger::warn("self-test: a save was loaded during the run; it stops, and leaves that save's arms alone");
    }
}
