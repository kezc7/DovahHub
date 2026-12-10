#include "pch.h"
#include "Plugin.h"

#include "Trophies.h"
#include "GameThread.h"

#include <chrono>
#include <map>

#include "api/DovahDamage_API.h"
#include "api/DovahHeraldry_API.h"
#include "Dress.h"
#include "Hub.h"
#include "Placement.h"
#include "Records.h"
#include "Saves.h"
#include "SelfTest.h"
#include "Util.h"
#include "core/Forms.h"
#include "core/GameDate.h"
#include "core/Gates.h"
#include "core/Localization.h"
#include "core/Trophy.h"
#include "Feature.h"

namespace keepsakes::trophies
{
    namespace
    {
        constexpr std::uint32_t kRecord = 'TROP';

        trophy::Table                                        g_table;      // game thread
        std::map<RE::FormID, std::chrono::steady_clock::time_point> g_fights;  // when each foe went for the player
        constexpr std::size_t                                       kFightsKept = 256;  // past this, hour-old fights go (DKS-39)
        float                                                g_bestHit = 0;  // the biggest hit DovahDamage has told us of
        const DOVAHDAMAGE_API::DovahDamageApi1*              g_damage = nullptr;
        const DOVAHHERALDRY_API::DovahHeraldryApi1*          g_heraldry = nullptr;

        // DKS-58: what the player's own hits did to each foe, for a teammate's finish (game thread). DovahDamage counts
        // the player's damage in total only, so the rise in that total after a hit goes to the foes hit since the last
        // reading.
        struct Hits
        {
            std::uint32_t hits = 0;
            double        damage = 0;
        };
        std::map<RE::FormID, Hits>  g_hits;
        std::vector<RE::FormID>     g_hitSince;     // foes hit since DovahDamage's total was last read
        double                      g_dealt = -1;   // the player's damage dealt as last read; -1: not read since the load
        constexpr std::size_t       kHitsKept = 256;
        constexpr std::string_view                           kPlaqueFace = "PlaqueFace";

        // ---- mounting (DKS-10) ----------------------------------------------------------------------------------

        struct Home
        {
            std::string name, cell;
        };

        // the home the player stands in, when they own it: DovahHub's owned homes and their cells (0.97), else the
        // game's own player-house keyword on the location
        std::optional<Home> HomeHere()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            if (!cell || !cell->IsInteriorCell()) return std::nullopt;
            const auto key = util::FormKey(cell);
            if (const auto* hub = hub::Api(); hub && DOVAHHUB_API::HasKeepsakes(hub)) {
                if (const auto homes = json::Parse(gamethread::Read("GetHomesJson", hub->GetHomesJson()))) {
                    for (const auto& home : (*homes)["items"].Items())
                        for (const auto& c : home["cells"].Items())
                            if (c.IsString() && c.AsString() == key) return Home{ home["name"].AsString(), key };
                }
                return std::nullopt;
            }
            for (auto* location = player->GetCurrentLocation(); location; location = location->parentLoc)
                if (location->HasKeywordString("LocTypePlayerHouse")) return Home{ location->GetName() ? location->GetName() : "", key };
            return std::nullopt;
        }

        const forms::TrophyFamily* FamilyInfo(std::string_view a_family)
        {
            const auto it = std::ranges::find(forms::kTrophyFamilies, a_family, &forms::TrophyFamily::key);
            return it == forms::kTrophyFamilies.end() ? nullptr : &*it;
        }

        RE::TESBoundObject* Bound(RE::TESForm* a_form) { return a_form ? a_form->As<RE::TESBoundObject>() : nullptr; }

        RE::TESBoundObject* PieceOf(const trophy::Record& a_record)
        {
            const auto* info = FamilyInfo(a_record.family);
            if (!info) return nullptr;
            if (!a_record.mask.empty())
                if (auto* mask = Bound(util::FromKey(a_record.mask))) return mask;
            auto* data = RE::TESDataHandler::GetSingleton();
            return data ? Bound(data->LookupForm(info->form.local, info->form.plugin)) : nullptr;
        }

        RE::TESObjectREFR* PlacedRef(std::uint32_t a_placed)
        {
            const auto* p = a_placed ? saves::Placed().Find(a_placed) : nullptr;
            return p ? RE::TESForm::LookupByID<RE::TESObjectREFR>(p->ref) : nullptr;
        }

        void DressPlaque(RE::TESObjectREFR* a_plaque)
        {
            if (!a_plaque || !a_plaque->Get3D() || !g_heraldry) return;
            const char* path = g_heraldry->GetArmsTexture("player", "painted");
            if (!path || !*path) return;  // no arms yet: the carved board stays
            const auto result = dress::Dress(a_plaque->Get3D(), kPlaqueFace, path);
            if (result != "already") logger::info("Trophy: plaque {:08X} {}: {}", a_plaque->GetFormID(), result, path);
        }

        // DKS-44: a skull's plaque is sized to the skull. The scale is the reference's own, and set again whenever the
        // plaque loads (from the trophy's family), so it holds whatever the save keeps of it.
        void SizePlaque(RE::TESObjectREFR* a_plaque, std::string_view a_family)
        {
            const float scale = trophy::LayoutFor(a_family, 150.0f).plaqueScale;
            if (!a_plaque || scale == 1.0f) return;
            const auto want = static_cast<std::uint16_t>(std::lround(scale * 100.0f));
            if (auto& data = a_plaque->GetReferenceRuntimeData(); data.refScale != want) {
                data.refScale = want;
                a_plaque->AddChange(RE::TESObjectREFR::ChangeFlags::kScale);
            }
            if (auto* root = a_plaque->Get3D(); root && root->local.scale != scale) {
                root->local.scale = scale;
                RE::NiUpdateData update;
                root->Update(update);
            }
        }

        // DKS-39: a mask or a club hung as a trophy is the game's own item, so it is a loose physics object again whenever
        // its 3D loads: held still each time, not only when it was hung. A Hearthfire trophy is a static and has no physics.
        // DKS-47: the save keeps no motion type, so between its 3D loading and this the item may have fallen: it goes back
        // to where it was hung (the placed table's place and heading) once it is fixed
        void HoldStill(RE::TESObjectREFR* a_ref)
        {
            const auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
            if (!base || !(base->Is(RE::FormType::Armor) || base->Is(RE::FormType::Weapon))) return;
            a_ref->SetMotionType(RE::hkpMotion::MotionType::kFixed, false);  // DHUB-217: 8b032fa names it from hkpMotion
            a_ref->SetActivationBlocked(true);
            if (const auto* placed = saves::Placed().FindRef(a_ref->GetFormID()); placed && placed->kind == cosave::Kind::Trophy) {
                const RE::NiPoint3 hung{ placed->x, placed->y, placed->z };
                if (a_ref->GetPosition().GetDistance(hung) > 0.5f || std::fabs(a_ref->GetAngleZ() - placed->heading) > 0.001f ||
                    std::fabs(a_ref->GetAngleX()) > 0.001f || std::fabs(a_ref->GetAngleY()) > 0.001f) {
                    a_ref->data.angle = RE::NiPoint3{ 0.0f, 0.0f, placed->heading };  // the angle first, then the position (DovahHeraldry)
                    a_ref->SetPosition(hung);
                    logger::info("Trophy: {:08X} put back where it was hung", a_ref->GetFormID());
                }
            }
        }

        std::uint32_t Remember(RE::TESObjectREFR* a_ref, cosave::Kind a_kind, std::uint32_t a_owner)
        {
            if (!a_ref) return 0;
            const auto pos = a_ref->GetPosition();
            return saves::Placed().Add({ .kind = a_kind, .ref = a_ref->GetFormID(), .owner = a_owner, .cell = util::FormKey(a_ref->GetParentCell()),
                .x = pos.x, .y = pos.y, .z = pos.z, .heading = a_ref->GetAngleZ() });
        }

        void TakeDown(trophy::Record& a_record, std::string_view a_why)
        {
            for (auto* id : { &a_record.plaque, &a_record.piece, &a_record.mount }) {
                if (auto* ref = PlacedRef(*id)) placement::Remove(ref, std::format("trophy part of {} ({})", a_record.name, a_why));
                saves::Placed().Remove(*id);
                *id = 0;
            }
            logger::info("Trophy: {} taken down from {} ({})", a_record.name, a_record.home, a_why);
            a_record.home.clear();
            a_record.homeCell.clear();
        }

        void SetNames(const trophy::Record& a_record);
        void StoryMounted(const trophy::Record& a_record);

        void Mount(std::uint32_t a_id, const wall::Placement& a_where, const Home& a_home)
        {
            auto* record = g_table.Find(a_id);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!record || !player) return;
            // DKS-44: the wall's frame where the player aimed: across it (a piece's own +X when it faces out), out from it
            const RE::NiPoint3 out{ std::sin(a_where.heading), std::cos(a_where.heading), 0 };
            const RE::NiPoint3 across{ std::cos(a_where.heading), -std::sin(a_where.heading), 0 };
            const RE::NiPoint3 wall{ a_where.position.x, a_where.position.y, 0 };
            // the floor where the pedestal will stand (or in front of the wall), by a ray down
            const auto probe = trophy::LayoutFor(record->family, 150.0f);
            const auto below = wall + out * std::max(probe.stand.out, 20.0f) + RE::NiPoint3{ 0, 0, a_where.position.z };
            float      floor = player->GetPositionZ();
            if (const auto hit = placement::Ray(player->GetParentCell(), below + RE::NiPoint3{ 0, 0, 40 }, below - RE::NiPoint3{ 0, 0, 600 })) floor = hit->point.z;
            const auto layout = trophy::LayoutFor(record->family, a_where.position.z - floor);
            const auto at = [&](const trophy::WallPoint& a_point, float a_yaw) {
                const auto p = wall + across * a_point.across + out * a_point.out;
                return wall::Placement{ { p.x, p.y, floor + a_point.up }, a_where.heading + a_yaw };
            };

            auto*              piece = PieceOf(*record);
            const auto         what = std::format("trophy {}", record->name);
            auto*              plaqueForm = Bound(records::Form(forms::kTrophyPlaque));
            RE::TESObjectREFR* mount = nullptr;
            switch (layout.hang) {
            case trophy::Hang::Plinth:
                mount = placement::PlaceIn(Bound(records::Form(layout.large ? forms::kPedestalLarge : forms::kPedestalSmall)), player,
                    at(layout.stand, 0), what + " (pedestal)");
                break;
            case trophy::Hang::MaskMount:
                mount = placement::PlaceIn(Bound(records::Form(forms::kMaskMount)), player, at(layout.stand, 0), what + " (mount)");
                break;
            case trophy::Hang::ClubMount:
                mount = placement::PlaceIn(Bound(records::Form(forms::kClubMount)), player, at(layout.stand, 0), what + " (mount)");
                break;
            case trophy::Hang::Plaque:
                break;
            }
            RE::TESObjectREFR* placedPiece = piece ? placement::PlaceIn(piece, player, at(layout.piece, layout.yaw), what) : nullptr;
            if (placedPiece) HoldStill(placedPiece);  // a mask or a club: the game's own item, held still and not to be taken
            RE::TESObjectREFR* plaque = placement::PlaceIn(plaqueForm, player, at(layout.plaque, 0), what + " (plaque)");
            SizePlaque(plaque, record->family);
            if (layout.hang != trophy::Hang::Plaque && !mount) {
                logger::error("Trophy: {} could not be mounted (no pedestal or mount)", record->name);
                for (auto* ref : { plaque, placedPiece })
                    if (ref) placement::Remove(ref, "a half-hung trophy");
                util::Notify("The trophy couldn't be hung here.");
                hub::Refresh();  // DKS-47: a trophy being moved came down before this; the tab shows it down
                return;
            }
            if (!plaque || !placedPiece) {
                logger::error("Trophy: {} could not be mounted (plaque {}, trophy {}); nothing is left half-hung", record->name, plaque != nullptr,
                    placedPiece != nullptr);
                for (auto* ref : { plaque, placedPiece, mount })
                    if (ref) placement::Remove(ref, "a half-hung trophy");
                util::Notify("The trophy couldn't be hung here.");
                hub::Refresh();
                return;
            }
            record->plaque = Remember(plaque, cosave::Kind::Plaque, record->id);
            record->piece = Remember(placedPiece, cosave::Kind::Trophy, record->id);
            record->mount = Remember(mount, cosave::Kind::Mount, record->id);
            record->home = a_home.name;
            record->homeCell = a_home.cell;
            logger::info("Trophy: {} mounted in {} (floor {:.0f}, {}, plaque at {:.0f} scale {:.2f})", record->name, a_home.name, floor,
                layout.hang == trophy::Hang::Plinth ? (layout.large ? "on the large pedestal" : "on the small pedestal")
                : layout.hang == trophy::Hang::Plaque ? "on its plaque" : "on its mount",
                layout.plaque.up, layout.plaqueScale);
            SetNames(*record);
            DressPlaque(plaque);
            StoryMounted(*record);
            hub::Refresh();
        }

        // from the tab: close DovahHub and let the player aim at a wall
        std::optional<std::string> BeginMount(std::uint32_t a_id)
        {
            auto* record = g_table.Find(a_id);
            if (!record) return std::nullopt;
            const auto home = HomeHere();
            if (!home) {
                util::Notify("Trophies are hung in a home you own. Go home first.");
                return std::string(R"({"message":"home"})");
            }
            if (const auto* hub = hub::Api(); hub && DOVAHHUB_API::Has095(hub) && hub->IsOpen()) hub->Close();
            const auto         hang = trophy::DisplayFor(record->family).hang;
            placement::Session session;
            session.preview = Bound(records::Form(hang == trophy::Hang::ClubMount ? forms::kClubMount
                                                  : hang == trophy::Hang::MaskMount ? forms::kMaskMount
                                                                                    : forms::kTrophyPlaque));
            session.what = "trophy " + record->name;
            // DKS-54: a standing trophy's pedestal shows where it will stand (gates::kFootprint)
            if (hang == trophy::Hang::Plinth) {
                const auto layout = trophy::LayoutFor(record->family, 150.0f);
                session.extras.push_back({ Bound(records::Form(layout.large ? forms::kPedestalLarge : forms::kPedestalSmall)), layout.stand.across, layout.stand.out,
                    layout.stand.up, true });
            }
            session.rules.minAbove = 90.0f;
            session.rules.maxAbove = 240.0f;
            // DKS-39: a trophy being moved comes down only when its new place is confirmed: cancelling, timing out or a
            // busy placer leaves it where it hung
            session.confirm = [a_id, home = *home](const wall::Placement& a_where) {
                if (auto* moving = g_table.Find(a_id); moving && moving->Mounted()) TakeDown(*moving, "moved");
                Mount(a_id, a_where, home);
            };
            if (!placement::Begin(std::move(session))) return std::string(R"({"message":"busy"})");
            return std::string("{}");
        }

        std::string RaceId(const RE::Actor* a_actor)
        {
            const auto* race = a_actor ? a_actor->GetRace() : nullptr;
            const char* id = race ? race->GetFormEditorID() : nullptr;
            return id ? id : "";
        }

        std::string PlaceOf(RE::Actor* a_actor)
        {
            if (const auto* location = a_actor->GetCurrentLocation(); location && location->GetName() && *location->GetName()) return location->GetName();
            const auto* cell = a_actor->GetParentCell();
            return cell && cell->GetName() ? cell->GetName() : "";
        }

        // a dragon priest's own mask: the priest mask in its inventory (worn or carried)
        std::string PriestMask(RE::Actor* a_actor)
        {
            for (const auto& [object, count] : a_actor->GetInventoryCounts()) {
                auto* armor = object && count > 0 ? object->As<RE::TESObjectARMO>() : nullptr;
                const char* model = armor ? armor->worldModels[0].GetModel() : nullptr;
                if (!model) continue;
                std::string path(model);
                std::ranges::transform(path, path.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (path.find("dragonpriest") != std::string::npos) return util::FormKey(armor);
            }
            return {};
        }

        // DovahDamage's numbers for the foe; hits land on the frame after, so this is read again next frame
        void FillFight(trophy::Record& a_record, RE::FormID a_ref)
        {
            if (!g_damage) return;
            DOVAHDAMAGE_API::ActorStats stats{};
            stats.size = sizeof(stats);
            if (g_damage->GetActor(a_ref, &stats) != DOVAHDAMAGE_API::Result::Ok) return;
            if (stats.hitsTaken < a_record.hitsTaken) return;  // the earlier reading had more
            a_record.damageTaken = stats.taken;
            a_record.hitsTaken = stats.hitsTaken;
            if (stats.lastHitSource && *stats.lastHitSource) a_record.blow = stats.lastHitSource;
        }

        bool BiggestHit(const std::string& a_name)
        {
            if (!g_damage) return false;
            DOVAHDAMAGE_API::Totals totals{};
            totals.size = sizeof(totals);
            if (g_damage->GetTotals(&totals) != DOVAHDAMAGE_API::Result::Ok) return false;
            const bool record = totals.biggestHit > g_bestHit && totals.biggestHitTarget && a_name == totals.biggestHitTarget;
            g_bestHit = std::max(g_bestHit, totals.biggestHit);
            return record;
        }

        // DKS-47: the game's own mark of a Legendary dragon (Dawnguard's DLC1LegendaryDragon keyword, on the dragon or on
        // the leveled dragon it was made from), so it holds in every language. The English word in the name stays as
        // well, for creatures other mods call Legendary.
        bool Legendary(RE::Actor* a_victim)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* keyword = data ? data->LookupForm<RE::BGSKeyword>(0x00CD59, "Dawnguard.esm") : nullptr;
            if (!keyword) return false;
            if (a_victim->HasKeyword(keyword)) return true;
            const auto* leveled = a_victim->extraList.GetByType<RE::ExtraLeveledCreature>();
            for (auto* from : { leveled ? leveled->templateBase : nullptr, leveled ? leveled->originalBase : nullptr })
                if (const auto* npc = from ? from->As<RE::TESNPC>() : nullptr; npc && npc->HasKeyword(keyword)) return true;
            return false;
        }

        // DKS-47: a summon, a thrall or a reanimated corpse (as letters see them, LettersPeople.cpp BeingOf)
        bool Raised(RE::Actor* a_victim)
        {
            const auto life = a_victim->AsActorState() ? a_victim->AsActorState()->GetLifeState() : RE::ACTOR_LIFE_STATE::kAlive;
            return a_victim->IsSummoned() || a_victim->IsCommandedActor() || life == RE::ACTOR_LIFE_STATE::kReanimate ||
                   (a_victim->AsMagicTarget() && a_victim->AsMagicTarget()->HasEffectWithArchetype(RE::EffectArchetypes::ArchetypeID::kReanimate));
        }

        // DKS-58: a follower, or a summon or a thrall the player commands
        bool Teammate(RE::Actor* a_actor)
        {
            if (!a_actor || a_actor->IsPlayerRef()) return false;
            if (a_actor->IsPlayerTeammate()) return true;
            if (!a_actor->IsCommandedActor()) return false;
            const auto commander = a_actor->GetCommandingActor().get();
            return commander && commander->IsPlayerRef();
        }

        // the rise in the player's damage dealt since the last reading, shared among the foes hit since then
        void ReadDealt()
        {
            if (!g_damage) return;
            DOVAHDAMAGE_API::Totals totals{};
            totals.size = sizeof(totals);
            if (g_damage->GetTotals(&totals) != DOVAHDAMAGE_API::Result::Ok) return;
            const double rise = g_dealt < 0 ? 0 : std::max(0.0, totals.dealt - g_dealt);
            g_dealt = totals.dealt;
            if (rise > 0 && !g_hitSince.empty())
                for (const auto id : g_hitSince) g_hits[id].damage += rise / static_cast<double>(g_hitSince.size());
            g_hitSince.clear();
        }

        void OnHit(RE::FormID a_target)
        {
            if (g_hits.size() >= kHitsKept && !g_hits.contains(a_target)) g_hits.clear();  // a long session's list stays short
            ++g_hits[a_target].hits;
            if (!g_damage) return;
            if (g_dealt < 0) ReadDealt();  // the first reading since the load: the hit lands in the counters next frame
            if (std::ranges::find(g_hitSince, a_target) == g_hitSince.end()) g_hitSince.push_back(a_target);
            gamethread::Later("trophy hit", [] { ReadDealt(); });
        }

        void OnDeath(RE::Actor* a_victim, RE::Actor* a_killer)
        {
            if (!hub::Current().trophies) return;
            const auto family = std::string(trophy::FamilyOfRace(RaceId(a_victim)));
            const auto id = a_victim->GetFormID();
            const auto started = g_fights.find(id);
            double     seconds = 0;
            if (started != g_fights.end()) {
                seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started->second).count();
                g_fights.erase(started);
            }
            if (family.empty()) return;
            const auto* base = a_victim->GetActorBase();
            const auto* race = a_victim->GetRace();
            trophy::Kill kill;
            kill.family = family;
            kill.name = a_victim->GetDisplayFullName() ? a_victim->GetDisplayFullName() : "";
            kill.race = race && race->GetName() ? race->GetName() : "";
            kill.level = a_victim->GetLevel();
            kill.legendary = (base && base->IsUnique()) || Legendary(a_victim) || kill.name.find("Legendary") != std::string::npos;
            kill.raised = Raised(a_victim);
            if (kill.raised) {
                logger::info("Trophy: no ({} {}: a summon, a thrall or a reanimated corpse)", kill.name, family);
                return;
            }
            // DKS-58: the player's own blow, or a teammate's after real damage of the player's
            ReadDealt();
            const auto hits = g_hits.contains(id) ? g_hits[id] : Hits{};
            g_hits.erase(id);
            trophy::Credit credit;
            credit.byPlayer = a_killer && a_killer->IsPlayerRef();
            credit.byTeammate = Teammate(a_killer);
            credit.playerHits = hits.hits;
            credit.playerDamage = g_damage ? hits.damage : -1;
            credit.health = a_victim->AsActorValueOwner() ? a_victim->AsActorValueOwner()->GetPermanentActorValue(RE::ActorValue::kHealth) : 0;
            if (const auto why = trophy::Credited(credit); !why.empty()) {
                logger::info("Trophy: no ({} {}: {}; the player's hits {}, damage {:.0f} of {:.0f})", kill.name, family, why, credit.playerHits,
                    credit.playerDamage, credit.health);
                return;
            }
            const auto finisher = credit.byPlayer ? std::string() : std::string(a_killer->GetDisplayFullName() ? a_killer->GetDisplayFullName() : "");
            kill.biggestHit = BiggestHit(kill.name);
            const auto reason = g_table.Judge(kill);
            if (reason.empty()) {
                logger::info("Trophy: no ({} {}, level {}: the {} family's best is {})", kill.name, family, kill.level, family, g_table.Best(family));
                return;
            }
            trophy::Record record;
            record.family = family;
            record.name = kill.name;
            record.race = kill.race;
            record.level = kill.level;
            record.place = PlaceOf(a_victim);
            record.cell = util::FormKey(a_victim->GetParentCell());
            record.days = util::Now();
            record.reason = reason;
            record.fightSeconds = seconds;
            record.finisher = finisher;
            if (family == "dragonPriest") record.mask = PriestMask(a_victim);
            FillFight(record, id);
            const auto& added = g_table.Add(std::move(record));
            logger::info("Trophy: {} ({}, level {}) at {}: {}; {} damage taken in {} hits, killing blow {}, {:.0f} s{}", added.name, family, added.level,
                added.place, reason, added.damageTaken, added.hitsTaken, added.blow.empty() ? "unknown" : added.blow, added.fightSeconds,
                added.finisher.empty() ? "" : std::format("; finished by {} after {} hits of the player's", added.finisher, credit.playerHits));
            util::Notify("Trophy: {0} (level {1})", { added.name, std::to_string(added.level) });
            gamethread::Later("trophy fight", [trophyId = added.id, id] {
                if (auto* r = g_table.Find(trophyId)) FillFight(*r, id);
            });
            hub::Refresh();
        }

        // the Bestiary's kills from before Keepsakes, so an old save's first troll isn't news. Once per save.
        void Seed()
        {
            if (g_table.Seeded()) return;
            const auto* hub = hub::Api();
            if (!hub || !DOVAHHUB_API::HasKeepsakes(hub)) return;
            const auto list = json::Parse(gamethread::Read("GetBestiaryJson", hub->GetBestiaryJson(500, 0)));
            if (!list) return;
            // the Bestiary names races as the game shows them: matched to families through the game's own races
            std::map<std::string, std::string> families;
            if (auto* data = RE::TESDataHandler::GetSingleton())
                for (auto* race : data->GetFormArray<RE::TESRace>())
                    if (race && race->GetName() && *race->GetName())
                        if (const auto family = trophy::FamilyOfRace(race->GetFormEditorID() ? race->GetFormEditorID() : ""); !family.empty())
                            families.emplace(race->GetName(), family);
            std::size_t seeded = 0;
            for (const auto& entry : (*list)["items"].Items()) {
                const auto it = families.find(entry["race"].IsString() ? entry["race"].AsString() : "");
                if (it == families.end()) continue;
                g_table.Seed(it->second, static_cast<std::uint32_t>(entry["maxLevel"].AsNumber()));
                ++seeded;
            }
            g_table.SetSeeded();
            logger::info("Trophy: seeded from the Bestiary ({} entr{} of trophy families)", seeded, seeded == 1 ? "y" : "ies");
        }

        std::string DateWords(double a_days)
        {
            auto* calendar = RE::Calendar::GetSingleton();
            if (!calendar) return {};
            const gamedate::Date now{ static_cast<int>(calendar->GetYear()), static_cast<int>(calendar->GetMonth()), static_cast<int>(calendar->GetDay()) };
            return gamedate::Words(gamedate::At(a_days, now, calendar->GetDaysPassed()), util::Language());
        }

        json::Value Items()
        {
            const auto lang = util::Language();
            auto       items = json::Value::Arr();
            // the hall of fame: pinned first, then the newest first (DKS-59). Hidden ones are listed too, marked, and the page
            // leaves them out unless asked.
            for (const auto* it : g_table.HallOfFame(true)) {
                const auto& r = *it;
                auto        item = json::Value::Obj();
                item.Set("id", json::Value::Str(std::format("trophy:{}", r.id)));
                item.Set("pinned", json::Value::Boolean(r.pinned));
                item.Set("hidden", json::Value::Boolean(r.hidden));
                item.Set("superseded", json::Value::Boolean(g_table.Superseded(r)));
                item.Set("inscription", json::Value::Str(r.inscription));
                item.Set("family", json::Value::Str(r.family));
                item.Set("trophy", json::Value::Num(r.id));  // DKS-59: the inscription field sends it back
                item.Set("title", json::Value::Str(r.name));
                item.Set("meta", json::Value::Str(Format("Level {0}", lang, { std::to_string(r.level) })));
                auto lines = json::Value::Arr();
                lines.Push(json::Value::Str(Format("{0}, {1}", lang, { r.place, DateWords(r.days) })));
                if (r.fightSeconds > 0) lines.Push(json::Value::Str(Format("The fight lasted {0} seconds.", lang, { std::to_string(static_cast<int>(r.fightSeconds + 0.5)) })));
                if (!r.blow.empty()) lines.Push(json::Value::Str(Format("The killing blow: {0}", lang, { r.blow })));
                if (!r.finisher.empty()) lines.Push(json::Value::Str(Format("Finished by {0}", lang, { r.finisher })));
                if (r.hitsTaken > 0)
                    lines.Push(json::Value::Str(Format("It took {0} damage in {1} hits.", lang, { std::to_string(static_cast<int>(r.damageTaken + 0.5)), std::to_string(r.hitsTaken) })));
                if (r.Mounted()) lines.Push(json::Value::Str(Format("Mounted in {0}", lang, { r.home })));
                // DKS-59: bettered since by a kill of the same family
                if (g_table.Superseded(r)) {
                    const auto mounted = std::ranges::any_of(g_table.All(), [&](const trophy::Record& o) { return o.family == r.family && o.level > r.level && o.Mounted(); });
                    lines.Push(json::Value::Str(Format(mounted ? "A higher {0} is on your wall" : "You have a higher {0} now", lang, { r.name })));
                }
                item.Set("lines", std::move(lines));
                auto       actions = json::Value::Arr();
                const auto action = [&](std::string_view a_label, std::string_view a_request, bool a_danger, std::string_view a_flag = {}, bool a_value = false) {
                    auto a = json::Value::Obj();
                    a.Set("label", json::Value::Str(std::string(Translate(a_label, lang))));
                    a.Set("request", json::Value::Str(std::string(a_request)));
                    auto payload = json::Value::Obj();
                    payload.Set("id", json::Value::Num(r.id));
                    if (!a_flag.empty()) payload.Set(std::string(a_flag), json::Value::Boolean(a_value));
                    a.Set("payload", std::move(payload));
                    a.Set("danger", json::Value::Boolean(a_danger));
                    if (a_danger) {
                        // DKS-50: the page asks first, in these words
                        auto confirm = json::Value::Obj();
                        confirm.Set("text", json::Value::Str(Format("Take the {0} down from the wall?", lang, { r.name })));
                        confirm.Set("yes", json::Value::Str(std::string(Translate(a_label, lang))));
                        confirm.Set("no", json::Value::Str(std::string(Translate("Keep it", lang))));
                        a.Set("confirm", std::move(confirm));
                    }
                    actions.Push(std::move(a));
                };
                if (r.Mounted()) {
                    action("Move", "trophyMount", false);
                    action("Take down", "trophyTakeDown", true);
                } else {
                    action("Mount on a wall here", "trophyMount", false);
                }
                // DKS-59: the Hall of Fame's own order
                action(r.pinned ? "Unpin" : "Pin", "trophyPin", false, "pinned", !r.pinned);
                action(r.hidden ? "Show again" : "Hide", "trophyHide", false, "hidden", !r.hidden);
                item.Set("actions", std::move(actions));
                items.Push(std::move(item));
            }
            return items;
        }

        std::string DateWords(double a_days);

        // the plaque's crosshair name: "Frost Troll, Ironbind Barrow, 17th of Frostfall", in the shown language
        void SetNames(const trophy::Record& a_record)
        {
            auto* plaque = PlacedRef(a_record.plaque);
            if (!plaque) return;
            auto name = Format("{0}, {1}, {2}#trophy", util::Language(), { a_record.name, a_record.place, DateWords(a_record.days) });
            // DKS-59: the player's own words after it, once they have seen it
            if (gates::kInscriptionOnPlaque && !a_record.inscription.empty()) name += ": " + a_record.inscription;
            plaque->SetDisplayName(RE::BSFixedString(name), true);
        }

        void StoryMounted(const trophy::Record& a_record)
        {
            const auto* hub = hub::Api();
            if (!hub || !hub::Module() || !DOVAHHUB_API::Has095(hub)) return;
            if (selftest::Running()) {
                logger::info("Trophy: no story event for {} (the self-test's trophy)", a_record.name);
                return;
            }
            auto e = json::Value::Obj();
            e.Set("key", json::Value::Str(std::format("trophy:{}:mounted:{:.2f}", a_record.id, util::Now())));
            e.Set("kind", json::Value::Str("note"));
            e.Set("subject", json::Value::Str(a_record.name));
            e.Set("text", json::Value::Str(Format("I mounted my trophy, the {0}, in {1}.", util::Language(), { a_record.name, a_record.home })));
            logger::info("Trophy: story \"mounted {} in {}\": {}", a_record.name, a_record.home, static_cast<int>(hub->AddStoryEvent(hub::Module(), e.Dump().c_str())));
        }

        // DovahHub's Bestiary, beside a foe: the trophies of that name
        json::Value BestiaryRows(const json::Value& a_payload)
        {
            const auto lang = util::Language();
            const auto name = a_payload["actor"].IsString() ? a_payload["actor"].AsString() : "";
            auto       rows = json::Value::Arr();
            for (const auto& r : g_table.All()) {
                if (r.name != name || rows.Size() >= 16) continue;
                auto row = json::Value::Obj();
                row.Set("label", json::Value::Str(std::string(Translate("Trophy", lang))));
                const auto level = Format("Level {0}", lang, { std::to_string(r.level) });
                row.Set("value", json::Value::Str(r.Mounted() ? Format("{0}, {1}", lang, { level, Format("Mounted in {0}", lang, { r.home }) }) : level));
                rows.Push(std::move(row));
            }
            return rows;
        }

        void TextureReady(std::string a_json);

        // the old DovahHeraldry.dll's kMsgTextureReady, while it is what's installed (DovahHub's own Heraldry tells
        // HeraldryTextureReady in-process)
        void OnHeraldry(SKSE::MessagingInterface::Message* a_message)
        {
            if (!a_message || a_message->type != DOVAHHERALDRY_API::kMsgTextureReady || !a_message->data) return;
            TextureReady(static_cast<const char*>(a_message->data));
        }

        void TextureReady(std::string a_json)
        {
            // DKS-47: DovahHeraldry sends this on the game thread; the plaques' 3D is touched only there whatever thread it
            // comes on (as Letters' StoryEvent)
            gamethread::Run("heraldry texture ready", [text = std::move(a_json)] {
                const auto message = json::Parse(text);
                if (!message || (*message)["actor"].AsString() != "player" || (*message)["finish"].AsString() != "painted") return;
                for (const auto& r : g_table.All()) DressPlaque(PlacedRef(r.plaque));
            });
        }

        struct Sinks final : RE::BSTEventSink<RE::TESDeathEvent>, RE::BSTEventSink<RE::TESCombatEvent>, RE::BSTEventSink<RE::TESObjectLoadedEvent>,
                             RE::BSTEventSink<RE::TESHitEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
            {
                // what we place is made in the game (FF......); the placed table is read on the game thread (DKS-39)
                if (!a_event || !a_event->loaded || !cosave::IsMadeRef(a_event->formID)) return RE::BSEventNotifyControl::kContinue;
                gamethread::Run("trophy loaded", [id = a_event->formID] {
                    const auto* placed = saves::Placed().FindRef(id);
                    if (!placed) return;
                    // its 3D is attached a moment after the event
                    if (placed->kind == cosave::Kind::Plaque)
                        gamethread::Later("plaque dress", [id, owner = placed->owner] {
                            auto* plaque = RE::TESForm::LookupByID<RE::TESObjectREFR>(id);
                            if (const auto* record = g_table.Find(owner)) SizePlaque(plaque, record->family);
                            DressPlaque(plaque);
                        });
                    else if (placed->kind == cosave::Kind::Trophy)
                        gamethread::Later("trophy held still", [id] { HoldStill(RE::TESForm::LookupByID<RE::TESObjectREFR>(id)); });
                });
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
            {
                // DKS-58: the player's kill, or a teammate's (the rule is in trophy::Credited)
                if (!a_event || !a_event->dead || !a_event->actorDying || !a_event->actorKiller) return RE::BSEventNotifyControl::kContinue;
                auto* killer = a_event->actorKiller->As<RE::Actor>();
                if (!killer || (!killer->IsPlayerRef() && !killer->IsPlayerTeammate() && !killer->IsCommandedActor())) return RE::BSEventNotifyControl::kContinue;
                gamethread::Run("trophy death", [id = a_event->actorDying->GetFormID(), by = killer->GetFormID()] {
                    if (auto* victim = RE::TESForm::LookupByID<RE::Actor>(id)) OnDeath(victim, RE::TESForm::LookupByID<RE::Actor>(by));
                });
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent* a_event, RE::BSTEventSource<RE::TESHitEvent>*) override
            {
                // DKS-58: the player's own hits, for a teammate's finish
                if (!a_event || !a_event->cause || !a_event->cause->IsPlayerRef() || !a_event->target) return RE::BSEventNotifyControl::kContinue;
                gamethread::Run("trophy hit", [id = a_event->target->GetFormID()] { OnHit(id); });
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESCombatEvent* a_event, RE::BSTEventSource<RE::TESCombatEvent>*) override
            {
                if (!a_event || !a_event->actor || !a_event->targetActor || !a_event->targetActor->IsPlayerRef()) return RE::BSEventNotifyControl::kContinue;
                if (a_event->newState == RE::ACTOR_COMBAT_STATE::kCombat)
                    gamethread::Run("fight", [id = a_event->actor->GetFormID(), at = std::chrono::steady_clock::now()] {
                        // DKS-39: a foe is forgotten when the player kills it or the save changes; one that went for the
                        // player an hour ago and was never killed is forgotten too, so a long session's list stays short
                        if (g_fights.size() >= kFightsKept) std::erase_if(g_fights, [at](const auto& a_fight) { return at - a_fight.second > std::chrono::hours(1); });
                        g_fights.try_emplace(id, at);
                    });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    std::optional<std::pair<std::string, std::string>> OwnedHomeHere()
    {
        const auto home = HomeHere();
        if (!home) return std::nullopt;
        return std::pair{ home->name, home->cell };
    }

    std::vector<Shown> MountedHere()
    {
        std::vector<Shown> out;
        auto*              player = RE::PlayerCharacter::GetSingleton();
        const auto*        cell = player ? player->GetParentCell() : nullptr;
        const char*        arms = g_heraldry ? g_heraldry->GetArmsTexture("player", "painted") : nullptr;
        for (const auto& r : g_table.All()) {
            auto* piece = r.Mounted() ? PlacedRef(r.piece) : nullptr;
            if (piece && piece->Is3DLoaded() && piece->GetParentCell() == cell) out.push_back({ r.id, piece->GetFormID(), r.name, arms && *arms });
        }
        return out;
    }

    std::uint32_t MountForTest(const wall::Placement& a_where, std::string& a_why)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* cell = player ? player->GetParentCell() : nullptr;
        if (!cell) {
            a_why = "the player is in no cell";
            return 0;
        }
        trophy::Record record;
        record.family = "dragonPriest";
        record.name = "Self-test dragon priest";
        record.race = "Self-test";
        record.level = 1;
        record.place = cell->GetName() ? cell->GetName() : "";
        record.cell = util::FormKey(cell);
        record.days = util::Now();
        record.reason = "self-test";
        const auto id = g_table.Add(std::move(record)).id;
        if (!PieceOf(*g_table.Find(id)) || !records::Form(forms::kMaskMount) || !records::Form(forms::kTrophyPlaque)) {
            a_why = "a form is missing (the mask, the mount or the plaque)";
            return id;
        }
        Mount(id, a_where, Home{ "the self-test's wall", util::FormKey(cell) });
        if (!g_table.Find(id)->Mounted()) a_why = "it could not be hung (the log says why)";
        return id;
    }

    std::string CheckMounted(std::uint32_t a_id)
    {
        const auto* record = g_table.Find(a_id);
        if (!record) return "no record";
        if (!record->Mounted()) return "not recorded as mounted";
        auto*       player = RE::PlayerCharacter::GetSingleton();
        const auto* cell = player ? player->GetParentCell() : nullptr;
        std::string wrong;
        const auto  check = [&](std::uint32_t a_placed, std::string_view a_part, RE::TESForm* a_base) {
            auto* ref = PlacedRef(a_placed);
            std::string why;
            if (!ref) why = "not in the world";
            else if (ref->IsDisabled() || ref->IsDeleted()) why = "disabled";
            else if (ref->GetParentCell() != cell) why = "in another cell";
            else if (!ref->Is3DLoaded()) why = "not loaded";
            else if (a_base && ref->GetBaseObject() != a_base) why = "the wrong object";
            if (!why.empty()) wrong += std::format("{}{} {}", wrong.empty() ? "" : "; ", a_part, why);
            return ref;
        };
        check(record->plaque, "the plaque", records::Form(forms::kTrophyPlaque));
        check(record->mount, "the mount", records::Form(forms::kMaskMount));
        if (auto* piece = check(record->piece, "the mask", PieceOf(*record)); piece && !piece->IsActivationBlocked()) wrong += std::string(wrong.empty() ? "" : "; ") + "the mask can be taken";
        return wrong;
    }

    std::string Report()
    {
        std::size_t mounted = 0;
        for (const auto& r : g_table.All()) mounted += r.Mounted();
        return std::format("{} trophies, {} mounted; DovahDamage {}", g_table.All().size(), mounted, g_damage ? "found" : "not found");
    }

    void Register()
    {
        saves::Register({ kRecord, trophy::Table::kVersion, [] { return g_table.Write(); },
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version) { return g_table.Read(a_bytes, a_version); },
            [] {
                g_table.Clear();
                g_fights.clear();
                g_bestHit = 0;
                g_hits.clear();  // DKS-58: DovahDamage counts from the load too
                g_hitSince.clear();
                g_dealt = -1;
            } });
        saves::OnLoaded([] {
            // a new game has killed nothing: the Bestiary DovahHub holds at that moment may still be the last save's
            if (saves::IsNewGame()) g_table.SetSeeded();
            else Seed();
            for (const auto& r : g_table.All()) {
                SetNames(r);
                // DKS-47: a trophy whose 3D loaded before the save's records were read had no record to look up then
                if (!r.Mounted()) continue;
                if (auto* plaque = PlacedRef(r.plaque); plaque && plaque->Get3D()) {
                    SizePlaque(plaque, r.family);
                    DressPlaque(plaque);
                }
                if (auto* piece = PlacedRef(r.piece); piece && piece->Is3DLoaded()) HoldStill(piece);
            }
            logger::info("Trophy: {} trophies in this save", g_table.All().size());
        });
    }

    void HeraldryTextureReady(std::string a_json) { TextureReady(std::move(a_json)); }

    void Install()
    {
        static Sinks sinks;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESDeathEvent>(&sinks);
            events->AddEventSink<RE::TESCombatEvent>(&sinks);
            events->AddEventSink<RE::TESObjectLoadedEvent>(&sinks);
            events->AddEventSink<RE::TESHitEvent>(&sinks);
        }
        g_heraldry = feature::HeraldryApi();  // DHUB-217: DovahHub's own Heraldry, in-process
        if (auto* messaging = SKSE::GetMessagingInterface()) messaging->RegisterListener("DovahHeraldry", OnHeraldry);
        logger::info("Trophy: DovahHeraldry {}", g_heraldry ? "found: plaques bear the player's arms" : "not found: plaques are plain carved boards");
        const auto id = [](const json::Value& a_payload) {
            const auto& v = a_payload["id"];
            return static_cast<std::uint32_t>(v.IsNumber() ? v.AsNumber() : 0);
        };
        hub::OnSection("bestiary", "Trophies", BestiaryRows);
        hub::OnSettingsChanged([](const Settings& a_before, const Settings& a_after) {
            if (a_before.Effective() != a_after.Effective())
                for (const auto& r : g_table.All()) SetNames(r);
        });
        hub::OnRequest("trophyMount", [id](const json::Value& a_payload) -> std::optional<std::string> {
            // it reads DovahHub's homes and closes DovahHub: game thread only (DKS-16). A request that came elsewhere
            // is done there a moment later; the tab redraws when the mount begins.
            if (gamethread::On()) return BeginMount(id(a_payload));
            gamethread::Run("trophy mount", [trophy = id(a_payload)] { BeginMount(trophy); });
            return std::string(R"({"queued":true})");
        });
        // DKS-59: the Hall of Fame's own curation, and the player's inscription (the page's controls come after the player's
        // look at the mockup; the requests are here now)
        hub::OnRequest("trophyPin", [id](const json::Value& a_payload) -> std::optional<std::string> {
            gamethread::Run("trophy pin", [trophy = id(a_payload), pinned = a_payload["pinned"].IsBool() ? a_payload["pinned"].AsBool() : true] {
                if (auto* record = g_table.Find(trophy)) {
                    record->pinned = pinned;
                    if (pinned) record->hidden = false;
                    logger::info("Trophy: {} {}", record->name, pinned ? "pinned" : "unpinned");
                }
                hub::Refresh();
            });
            return std::string("{}");
        });
        hub::OnRequest("trophyHide", [id](const json::Value& a_payload) -> std::optional<std::string> {
            gamethread::Run("trophy hide", [trophy = id(a_payload), hidden = a_payload["hidden"].IsBool() ? a_payload["hidden"].AsBool() : true] {
                if (auto* record = g_table.Find(trophy)) {
                    record->hidden = hidden;
                    if (hidden) record->pinned = false;
                    logger::info("Trophy: {} {}", record->name, hidden ? "hidden from the Hall of Fame" : "shown in the Hall of Fame again");
                }
                hub::Refresh();
            });
            return std::string("{}");
        });
        hub::OnRequest("trophyInscribe", [id](const json::Value& a_payload) -> std::optional<std::string> {
            auto text = trophy::CleanInscription(a_payload["text"].IsString() ? a_payload["text"].AsString() : "");
            gamethread::Run("trophy inscribe", [trophy = id(a_payload), text] {
                if (auto* record = g_table.Find(trophy)) {
                    record->inscription = text;
                    logger::info("Trophy: {} inscribed ({} characters)", record->name, text.size());
                    SetNames(*record);
                }
                hub::Refresh();
            });
            auto reply = json::Value::Obj();
            reply.Set("text", json::Value::Str(text));
            return reply.Dump();
        });
        hub::OnRequest("trophyTakeDown", [id](const json::Value& a_payload) -> std::optional<std::string> {
            // removes placed references from the world: on the game thread (DKS-16)
            gamethread::Run("trophy take down", [trophy = id(a_payload)] {
                if (auto* record = g_table.Find(trophy); record && record->Mounted()) TakeDown(*record, "taken down by the player");
                hub::Refresh();
            });
            return std::nullopt;
        });
        placement::OnActivate(forms::kTrophyPlaque, [](RE::TESObjectREFR* a_ref) {
            const auto* placed = saves::Placed().FindRef(a_ref->GetFormID());
            if (const auto* record = placed ? g_table.Find(placed->owner) : nullptr) hub::Open("trophies", std::format("trophy:{}", record->id));
        });
        g_damage = feature::DamageApi();  // DHUB-217: DovahHub's own Damage, in-process
        logger::info("Trophy: DovahDamage {}", g_damage ? std::string(g_damage->hostVersion) + " found: fights have their numbers" : "not found: trophies have no fight numbers");
        hub::SetItems("trophies", Items);
    }
}
