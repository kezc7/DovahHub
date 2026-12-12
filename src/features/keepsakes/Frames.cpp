#include "pch.h"
#include "Plugin.h"

#include "Frames.h"
#include "GameThread.h"

#include <filesystem>
#include <fstream>
#include <thread>

#include "api/DovahHeraldry_API.h"
#include "api/DovahStable_API.h"
#include "Dress.h"
#include "Feature.h"
#include "Hub.h"
#include "Placement.h"
#include "Posters.h"
#include "Records.h"
#include "Saves.h"
#include "Textures.h"
#include "Trophies.h"
#include "Util.h"
#include "core/CoSave.h"
#include "core/Forms.h"
#include "core/Frames.h"
#include "core/GameDate.h"
#include "core/Json.h"
#include "core/Localization.h"
#include "core/texture/Dds.h"
#include "core/texture/Parchment.h"
#include "core/texture/Text.h"

namespace keepsakes::walls
{
    namespace
    {
        constexpr std::uint32_t kRecord = 'FRMS';
        constexpr std::int32_t  kWritingBoxCost = 60;  // gold, the first time in a home; moving it is free
        constexpr RE::FormID    kGold = 0x00000F;      // Gold001

        frames::Table                               g_table;  // game thread
        const DOVAHHERALDRY_API::DovahHeraldryApi1* g_heraldry = nullptr;
        const DOVAHSTABLE_API::DovahStableApi1*     g_stable = nullptr;  // DKS-68: the horses, when DovahStable is installed

        enum class What
        {
            Portrait,
            Charter,
        };

        RE::TESBoundObject* Bound(RE::TESForm* a_form) { return a_form ? a_form->As<RE::TESBoundObject>() : nullptr; }

        RE::TESObjectREFR* RefOf(std::uint32_t a_placed)
        {
            const auto* placed = a_placed ? saves::Placed().Find(a_placed) : nullptr;
            return placed ? RE::TESForm::LookupByID<RE::TESObjectREFR>(placed->ref) : nullptr;
        }

        std::string DateWords(double a_days)
        {
            auto* calendar = RE::Calendar::GetSingleton();
            if (!calendar) return {};
            const gamedate::Date now{ static_cast<int>(calendar->GetYear()), static_cast<int>(calendar->GetMonth()), static_cast<int>(calendar->GetDay()) };
            return gamedate::Words(gamedate::At(a_days, now, calendar->GetDaysPassed()), util::Language());
        }

        std::string PlayerName()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetDisplayFullName() ? player->GetDisplayFullName() : "";
        }

        std::string Slot(What a_what, std::uint32_t a_id) { return std::format("{}:{}", a_what == What::Portrait ? "portrait" : "charter", a_id); }

        // ---- the pictures --------------------------------------------------------------------------------------

        void WantPortrait(const frames::Portrait& a_portrait)
        {
            const frames::PortraitSpec spec{ a_portrait.name, util::Language(), a_portrait.id * 7919u + 1u };
            const auto                 ink = a_portrait.Ink();
            const auto inkHash = texture::Hash(std::string_view(reinterpret_cast<const char*>(a_portrait.ink.data()), a_portrait.ink.size()));
            textures::Want(Slot(What::Portrait, a_portrait.id), frames::DescribePortrait(spec, inkHash), frames::kPortraitWidth, frames::kPortraitHeight,
                [spec, ink] { return frames::DrawPortrait(spec, posters::WorkerFonts(spec.language), ink); });
        }

        // the player's arms from DovahHeraldry, as a banner of arms ("cloth", 9:11 over the square): a path under Data,
        // or "" without DovahHeraldry or arms
        std::string ArmsPath()
        {
            const char* path = g_heraldry ? g_heraldry->GetArmsTexture("player", "cloth") : nullptr;
            return path ? path : "";
        }

        void WantCharter(const frames::Charter& a_charter)
        {
            const frames::CharterSpec spec{ a_charter.kind, a_charter.hold, a_charter.home, PlayerName(), DateWords(a_charter.days), util::Language(),
                a_charter.id * 104729u + 3u };
            const auto arms = ArmsPath();
            textures::Want(Slot(What::Charter, a_charter.id), frames::DescribeCharter(spec, arms), frames::kCharterWidth, frames::kCharterHeight,
                [spec, arms] {
                    std::optional<texture::Image> picture;
                    if (!arms.empty()) {
                        std::ifstream             in(std::filesystem::current_path() / "Data" / arms, std::ios::binary);
                        std::vector<std::uint8_t> bytes{ std::istreambuf_iterator<char>(in), {} };
                        if (!bytes.empty()) picture = texture::DecodeDds(bytes);
                    }
                    return frames::DrawCharter(spec, posters::WorkerFonts(spec.language), picture ? &*picture : nullptr);
                });
        }

        void DressOne(What a_what, std::uint32_t a_id, std::uint32_t a_placed)
        {
            auto* ref = RefOf(a_placed);
            if (!ref || !ref->Get3D()) return;
            const auto path = textures::Current(Slot(a_what, a_id));
            if (!path) return;  // still being drawn; dressed when it's ready
            const auto shape = a_what == What::Portrait ? "PortraitFace" : "CharterFace";
            if (const auto result = dress::Dress(ref->Get3D(), shape, *path); result != "already")
                logger::info("Frames: {} {} at home {}: {}", a_what == What::Portrait ? "portrait" : "charter", a_id, result, *path);
        }

        void WantAndDress()
        {
            for (const auto& p : g_table.Portraits())
                if (p.placed) {
                    WantPortrait(p);
                    DressOne(What::Portrait, p.id, p.placed);
                }
            for (const auto& c : g_table.Charters())
                if (c.placed) {
                    WantCharter(c);
                    DressOne(What::Charter, c.id, c.placed);
                }
        }

        // ---- hanging them ---------------------------------------------------------------------------------------

        void TakeDown(What a_what, std::uint32_t a_id, std::uint32_t& a_placed, std::string& a_home, std::string_view a_why)
        {
            if (auto* ref = RefOf(a_placed)) placement::Remove(ref, std::format("{} ({})", Slot(a_what, a_id), a_why));
            saves::Placed().Remove(a_placed);
            textures::Forget(Slot(a_what, a_id));
            logger::info("Frames: {} taken down from {} ({})", Slot(a_what, a_id), a_home, a_why);
            a_placed = 0;
            a_home.clear();
        }

        std::optional<std::string> BeginHang(What a_what, std::uint32_t a_id)
        {
            const bool portrait = a_what == What::Portrait;
            if (portrait ? !g_table.FindPortrait(a_id) : !g_table.FindCharter(a_id)) return std::nullopt;
            const auto home = trophies::OwnedHomeHere();
            if (!home) {
                util::Notify("Portraits and charters are hung in a home you own. Go home first.");
                return std::string(R"({"message":"home"})");
            }
            auto* base = Bound(records::Form(portrait ? forms::kPictureFrame : forms::kCharterFrame));
            if (!base) return std::nullopt;
            if (const auto* hub = hub::Api(); hub && DOVAHHUB_API::Has095(hub) && hub->IsOpen()) hub->Close();
            placement::Session session;
            session.preview = base;
            session.what = Slot(a_what, a_id);
            session.rules.minAbove = 100.0f;
            session.rules.maxAbove = 210.0f;
            session.rules.halfWidth = portrait ? 14.0f : 21.0f;  // the frames' backs (keepsake_models.py), a little inside
            session.rules.halfHeight = portrait ? 18.0f : 27.0f;
            session.confirm = [a_what, a_id, base, home = *home](const wall::Placement& a_where) {
                std::uint32_t* placed = nullptr;
                std::string*   where = nullptr;
                if (a_what == What::Portrait) {
                    if (auto* p = g_table.FindPortrait(a_id)) placed = &p->placed, where = &p->home;
                } else if (auto* c = g_table.FindCharter(a_id)) {
                    placed = &c->placed, where = &c->homeHung;
                }
                if (!placed) return;
                if (*placed) TakeDown(a_what, a_id, *placed, *where, "moved");
                auto* ref = placement::Place(base, a_where, Slot(a_what, a_id));
                if (!ref) {
                    util::Notify("It couldn't be hung here.");
                    hub::Refresh();
                    return;
                }
                const auto pos = ref->GetPosition();
                *placed = saves::Placed().Add({ .kind = a_what == What::Portrait ? cosave::Kind::Portrait : cosave::Kind::Charter, .ref = ref->GetFormID(),
                    .owner = a_id, .cell = util::FormKey(ref->GetParentCell()), .x = pos.x, .y = pos.y, .z = pos.z, .heading = ref->GetAngleZ() });
                *where = home.first;
                logger::info("Frames: {} hung in {}", Slot(a_what, a_id), home.first);
                if (a_what == What::Portrait) {
                    if (const auto* p = g_table.FindPortrait(a_id)) WantPortrait(*p);
                } else if (const auto* c = g_table.FindCharter(a_id)) {
                    WantCharter(*c);
                }
                gamethread::Later("frame dress", [a_what, a_id, id = *placed] { DressOne(a_what, a_id, id); });
                hub::Refresh();
            };
            if (!placement::Begin(std::move(session))) return std::string(R"({"message":"busy"})");
            return std::string("{}");
        }

        // ---- portraits: who can sit for one, and ordering it ----------------------------------------------------------

        // the people closest to the player DovahHub knows: met, alive, and following them or a close friend or more
        // (the game's rank 3, ally; 4, lover), each with whether DovahHub has a picture of them
        struct Sitter
        {
            std::string key, name;
            bool        picture = false;
            bool        horse = false;  // DKS-68: one of DovahStable's horses ("horse:<uuid>")
            std::string path;           // the picture to paint from, a full path; "" for none
        };

        // DKS-68 (DST-97): whether this DovahStable shares its horses' pictures: GetHorsePictureJson is appended to
        // DovahStableApi1 and filled from 0.3.42 on, so an older DovahStable.dll hands out a table without it
        bool StableSharesPictures()
        {
            return g_stable && g_stable->hostVersionNumber >= DOVAHSTABLE_API::kHostWithHorsePicture;
        }

        // DKS-68 (DST-97): a horse's current picture from DovahStable's public API, a full path, or "" for none. A
        // picture that isn't current (the horse has changed since, or it was taken before DovahStable's larger capture,
        // DST-96) isn't painted from: the horse's card in DovahStable takes a new one. The file is only read, never
        // written.
        std::string HorsePicture(std::string_view a_uuid)
        {
            if (!StableSharesPictures()) return {};
            const std::string uuid(a_uuid);
            const auto        picture = json::Parse(gamethread::Read("GetHorsePictureJson", g_stable->GetHorsePictureJson(uuid.c_str())));
            if (!picture || !picture->IsObject() || !(*picture)["path"].IsString() || !(*picture)["current"].AsBool()) return {};
            const auto path = (*picture)["path"].AsString();
            if (path.empty() || path.find("..") != std::string::npos) return {};  // under Data, and nowhere else
            return (std::filesystem::current_path() / "Data" / std::filesystem::path(path)).string();
        }

        // DKS-68: DovahStable's horses that can sit: owned, and alive. Without DovahStable, or with one that can't
        // share its horses' pictures, there's no horse on the list at all.
        void AddHorses(std::vector<Sitter>& a_out)
        {
            if (!g_stable || !StableSharesPictures()) return;
            const auto roster = json::Parse(gamethread::Read("GetHorsesJson", g_stable->GetHorsesJson()));
            if (!roster) return;
            for (const auto& h : (*roster)["horses"].Items()) {
                const auto uuid = h["uuid"].AsString();
                if (uuid.empty() || h["state"].AsString() == "Dead") continue;
                Sitter s{ "horse:" + uuid, h["name"].AsString() };
                s.horse = true;
                s.path = HorsePicture(uuid);
                s.picture = !s.path.empty();
                a_out.push_back(std::move(s));
            }
        }
        std::vector<Sitter> Sitters()
        {
            std::vector<Sitter> out;
            const auto*         hub = hub::Api();
            if (!hub || !DOVAHHUB_API::HasKeepsakes(hub)) return out;
            const auto list = json::Parse(gamethread::Read("GetPeopleJson", hub->GetPeopleJson(500, 0)));
            if (!list) return out;
            for (const auto& p : (*list)["items"].Items()) {
                if (p["dead"].AsBool() || p["met"].AsString().empty()) continue;
                if (!p["following"].AsBool() && p["gameRank"].AsNumber() < 3) continue;
                Sitter s{ p["key"].AsString(), p["name"].AsString() };
                if (s.key.empty() || s.key == "player") continue;
                const auto picture = json::Parse(gamethread::Read("GetPortraitJson", hub->GetPortraitJson(s.key.c_str())));
                s.path = picture && (*picture)["path"].IsString() ? (*picture)["path"].AsString() : std::string();
                s.picture = !s.path.empty();
                out.push_back(std::move(s));
            }
            AddHorses(out);
            // the people by name, then the horses by name
            std::ranges::sort(out, [](const Sitter& a, const Sitter& b) { return a.horse != b.horse ? b.horse : a.name < b.name; });
            return out;
        }

        std::optional<std::string> PortraitOptions(const json::Value&)
        {
            const auto lang = util::Language();
            auto       out = json::Value::Obj();
            if (!gamethread::On()) {
                out.Set("why", json::Value::Str(std::string(Translate("Try again in a moment.", lang))));
                return out.Dump();
            }
            auto*      player = RE::PlayerCharacter::GetSingleton();
            const auto gold = player ? util::Gold(player) : 0;
            auto       people = json::Value::Arr();
            for (const auto& s : Sitters()) {
                auto row = json::Value::Obj();
                row.Set("key", json::Value::Str(s.key));
                row.Set("name", json::Value::Str(s.horse ? Format("{0}, your horse", lang, { s.name }) : s.name));
                auto why = frames::CannotCommission(gold, g_table.Portraits().size(), s.picture, g_table.PortraitOf(s.key) != nullptr);
                // DKS-68: a horse's picture comes from DovahStable's Horses page, which takes a new one when it's out of date
                if (s.horse && !s.picture && !g_table.PortraitOf(s.key))
                    why = "DovahStable has no up-to-date picture of this horse. Open its card on DovahStable's Horses page to take one.";
                row.Set("why", json::Value::Str(std::string(Translate(why, lang))));
                people.Push(std::move(row));
            }
            out.Set("people", std::move(people));
            out.Set("cost", json::Value::Num(frames::kPortraitCost));
            out.Set("gold", json::Value::Num(gold));
            if (out["people"].Size() == 0)
                out.Set("why", json::Value::Str(std::string(Translate("Nobody close to you has sat for DovahHub's pictures yet.", lang))));
            return out.Dump();
        }

        // the order: the picture inked off the game thread, then paid for and kept on it
        std::optional<std::string> PortraitOrder(const json::Value& a_payload)
        {
            const auto lang = util::Language();
            auto       reply = json::Value::Obj();
            const auto key = a_payload["key"].IsString() ? a_payload["key"].AsString() : "";
            const auto* hub = hub::Api();
            if (!gamethread::On() || !hub || !DOVAHHUB_API::HasKeepsakes(hub) || key.empty()) {
                reply.Set("error", json::Value::Str(std::string(Translate("Try again in a moment.", lang))));
                return reply.Dump();
            }
            const auto sitters = Sitters();
            const auto it = std::ranges::find(sitters, key, &Sitter::key);
            auto*      player = RE::PlayerCharacter::GetSingleton();
            auto       why = it == sitters.end() ? std::string_view("DovahHub has no picture of them to paint from.") :
                                                   frames::CannotCommission(player ? util::Gold(player) : 0, g_table.Portraits().size(), it->picture,
                                                       g_table.PortraitOf(key) != nullptr);
            if (it != sitters.end() && it->horse && !it->picture && !g_table.PortraitOf(key))
                why = "DovahStable has no up-to-date picture of this horse. Open its card on DovahStable's Horses page to take one.";
            if (!why.empty()) {
                reply.Set("error", json::Value::Str(std::string(Translate(why, lang))));
                return reply.Dump();
            }
            const auto path = it->path;  // DovahHub's picture of a person; DovahStable's of a horse (DKS-68)
            const auto generation = gamethread::SaveGeneration();
            std::thread([path, key, name = it->name, generation] {
                // DHUB-233: this thread is detached, so nothing thrown here may leave it (as DKS-39 in Posters.cpp): a
                // picture that can't be read or inked is no order, and costs nothing
                bool          ok = false;
                texture::Image ink{};
                try {
                    std::ifstream             in(std::filesystem::path(path), std::ios::binary);
                    std::vector<std::uint8_t> bytes{ std::istreambuf_iterator<char>(in), {} };
                    const auto                photo = texture::DecodePicture(bytes);
                    if (photo) {
                        ink = poster::InkFaceAt(*photo, frames::kInk);
                        ok = true;
                    }
                } catch (const std::exception& e) {
                    logger::error("Frames: the picture for {}'s portrait could not be read ({})", name, e.what());
                } catch (...) {
                    logger::error("Frames: the picture for {}'s portrait could not be read", name);
                }
                gamethread::Run("portrait ordered", [key, name, ink, ok, generation] {
                    if (generation != gamethread::SaveGeneration()) {
                        logger::info("Frames: portrait order from an earlier save dropped");
                        return;
                    }
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(kGold);
                    // Other portraits may have finished while the worker was reading the picture.
                    const auto refusal = frames::CannotCommission(player ? util::Gold(player) : 0, g_table.Portraits().size(), ok,
                        g_table.PortraitOf(key) != nullptr);
                    if (!player || !gold || !refusal.empty()) {
                        logger::warn("Frames: the portrait of {} was not ordered ({})", name, refusal);
                        util::Notify(refusal.empty() ? "The portrait couldn't be ordered." : refusal);
                        hub::Refresh();
                        return;
                    }
                    player->RemoveItem(gold, frames::kPortraitCost, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                    frames::Portrait p;
                    p.key = key;
                    p.name = name;
                    p.ordered = util::Now();
                    p.ready = p.ordered + frames::kPaintingDays;
                    p.SetInk(ink);
                    const auto& added = g_table.AddPortrait(std::move(p));
                    logger::info("Frames: portrait {} of {} ordered for {} gold, ready on day {:.1f}", added.id, name, frames::kPortraitCost, added.ready);
                    util::Notify("The painter has your order. The portrait will be ready in a day.");
                    hub::Refresh();
                });
            }).detach();
            reply.Set("queued", json::Value::Boolean(true));
            return reply.Dump();
        }

        // ---- the writing box (DKS-64) ----------------------------------------------------------------------------

        std::optional<std::string> PlaceWritingBox(const json::Value&)
        {
            const auto home = trophies::OwnedHomeHere();
            if (!home) {
                util::Notify("A writing box is set down in a home you own. Go home first.");
                return std::string(R"({"message":"home"})");
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* base = Bound(records::Form(forms::kWritingBox));
            if (!player || !base) return std::nullopt;
            const auto& existing = g_table.Boxes();
            const bool  moving = std::ranges::any_of(existing, [&](const frames::WritingBox& b) { return b.home == home->second && b.placed; });
            if (!moving && util::Gold(player) < kWritingBoxCost) {
                auto reply = json::Value::Obj();
                reply.Set("error", json::Value::Str(std::string(Translate("You don't have enough gold for that.", util::Language()))));
                return reply.Dump();
            }
            if (const auto* hub = hub::Api(); hub && DOVAHHUB_API::Has095(hub) && hub->IsOpen()) hub->Close();
            placement::Session session;
            session.preview = base;
            session.what = "writing box";
            session.rules.surface = true;
            session.rules.reach = 400.0f;
            session.confirm = [base, home = *home](const wall::Placement& a_where) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                const auto& boxes = g_table.Boxes();
                const auto previous = std::ranges::find(boxes, home.second, &frames::WritingBox::home);
                const auto oldPlaced = previous != boxes.end() ? previous->placed : 0;
                const bool moving = oldPlaced != 0;
                auto* gold = moving ? nullptr : RE::TESForm::LookupByID<RE::TESBoundObject>(kGold);
                if (!moving && (!player || !gold || util::Gold(player) < kWritingBoxCost)) {
                    util::Notify("You don't have enough gold for that.");
                    return;
                }
                auto* ref = placement::Place(base, a_where, "writing box");
                if (!ref) {
                    util::Notify("It couldn't be set down here.");
                    return;
                }
                auto& box = g_table.BoxFor(home.second);
                const auto pos = ref->GetPosition();
                box.placed = saves::Placed().Add({ .kind = cosave::Kind::WritingBox, .ref = ref->GetFormID(), .owner = box.id,
                    .cell = util::FormKey(ref->GetParentCell()), .x = pos.x, .y = pos.y, .z = pos.z, .heading = ref->GetAngleZ() });
                if (moving) {
                    if (auto* old = RefOf(oldPlaced)) placement::Remove(old, "the writing box (moved)");
                    saves::Placed().Remove(oldPlaced);
                } else {
                    player->RemoveItem(gold, kWritingBoxCost, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                }
                logger::info("Frames: writing box {} {} in {}", box.id, moving ? "moved" : "set down", home.first);
                util::Notify("Your writing box is set down. Write your letters at it.");
                hub::Refresh();
            };
            if (!placement::Begin(std::move(session))) return std::string(R"({"message":"busy"})");
            return std::string("{}");
        }

        // ---- the tab's page ---------------------------------------------------------------------------------------

        json::Value Items()
        {
            const auto lang = util::Language();
            const auto now = util::Now();
            auto       items = json::Value::Arr();
            const auto actions = [&](std::string_view a_kind, std::uint32_t a_id, bool a_placed, std::string_view a_confirm) {
                auto       list = json::Value::Arr();
                const auto add = [&](std::string_view a_label, std::string_view a_request, bool a_danger) {
                    auto a = json::Value::Obj();
                    a.Set("label", json::Value::Str(std::string(Translate(a_label, lang))));
                    a.Set("request", json::Value::Str(std::string(a_request)));
                    auto payload = json::Value::Obj();
                    payload.Set("kind", json::Value::Str(std::string(a_kind)));
                    payload.Set("id", json::Value::Num(a_id));
                    a.Set("payload", std::move(payload));
                    a.Set("danger", json::Value::Boolean(a_danger));
                    if (a_danger) {
                        auto confirm = json::Value::Obj();
                        confirm.Set("text", json::Value::Str(std::string(Translate(a_confirm, lang))));
                        confirm.Set("yes", json::Value::Str(std::string(Translate(a_label, lang))));
                        confirm.Set("no", json::Value::Str(std::string(Translate("Keep it", lang))));
                        a.Set("confirm", std::move(confirm));
                    }
                    list.Push(std::move(a));
                };
                if (a_placed) {
                    add("Move", "frameHang", false);
                    add("Take down", "frameTakeDown", true);
                } else {
                    add("Hang it at home", "frameHang", false);
                }
                return list;
            };
            for (const auto& p : g_table.Portraits()) {
                auto item = json::Value::Obj();
                item.Set("id", json::Value::Str(std::format("portrait:{}", p.id)));
                item.Set("title", json::Value::Str(p.name));
                const bool ready = p.Ready(now);
                item.Set("meta", json::Value::Str(!ready ? Format("Ready on the {0}", lang, { DateWords(p.ready) }) :
                                                  p.placed ? Format("Hanging in {0}", lang, { p.home }) :
                                                             std::string(Translate("Ready to hang", lang))));
                auto lines = json::Value::Arr();
                lines.Push(json::Value::Str(Format("A portrait of {0}, ordered on the {1}", lang, { p.name, DateWords(p.ordered) })));
                if (!ready) lines.Push(json::Value::Str(std::string(Translate("The painter is still at work on it.", lang))));
                item.Set("lines", std::move(lines));
                if (ready) item.Set("actions", actions("portrait", p.id, p.placed != 0, "Take the portrait down from the wall?"));
                items.Push(std::move(item));
            }
            for (const auto& c : g_table.Charters()) {
                auto       item = json::Value::Obj();
                const bool thane = c.kind == frames::CharterKind::Thane;
                item.Set("id", json::Value::Str(std::format("charter:{}", c.id)));
                item.Set("title", json::Value::Str(thane ? Format("Charter: Thane of {0}", lang, { c.hold }) : Format("Deed to {0}", lang, { c.home })));
                item.Set("meta", json::Value::Str(c.placed ? Format("Hanging in {0}", lang, { c.homeHung }) : Format("Given on the {0}", lang, { DateWords(c.days) })));
                auto lines = json::Value::Arr();
                lines.Push(json::Value::Str(Format("Given on the {0}", lang, { DateWords(c.days) })));
                lines.Push(json::Value::Str(Format(thane ? "The Jarl of {0}" : "The steward of {0}", lang, { c.hold })));
                item.Set("lines", std::move(lines));
                item.Set("actions", actions("charter", c.id, c.placed != 0, "Take the charter down from the wall?"));
                items.Push(std::move(item));
            }
            return items;
        }

        What KindOf(const json::Value& a_payload) { return a_payload["kind"].AsString() == "charter" ? What::Charter : What::Portrait; }
        std::uint32_t IdOf(const json::Value& a_payload) { return static_cast<std::uint32_t>(a_payload["id"].IsNumber() ? a_payload["id"].AsNumber() : 0); }

        struct Sinks final : RE::BSTEventSink<RE::TESObjectLoadedEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
            {
                if (!a_event || !a_event->loaded || !cosave::IsMadeRef(a_event->formID)) return RE::BSEventNotifyControl::kContinue;
                gamethread::Run("frame loaded", [id = a_event->formID] {
                    const auto* placed = saves::Placed().FindRef(id);
                    if (!placed || (placed->kind != cosave::Kind::Portrait && placed->kind != cosave::Kind::Charter)) return;
                    // its 3D is attached a moment after the event
                    gamethread::Later("frame dress", [] { WantAndDress(); });
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void OnLetterSent(const mail::Letter& a_letter)
    {
        if (a_letter.trigger != mail::Trigger::Thane && a_letter.trigger != mail::Trigger::BoughtHome) return;
        frames::Charter c;
        c.kind = a_letter.trigger == mail::Trigger::Thane ? frames::CharterKind::Thane : frames::CharterKind::Deed;
        c.hold = a_letter.place;
        c.home = c.kind == frames::CharterKind::Deed ? a_letter.subject : std::string();
        c.key = a_letter.key;
        c.days = util::Now();
        if (const auto* added = g_table.AddCharter(std::move(c))) {
            logger::info("Frames: a {} came with the letter {} ({})", added->kind == frames::CharterKind::Thane ? "charter" : "deed", added->key,
                added->kind == frames::CharterKind::Thane ? added->hold : added->home);
            hub::Refresh();
        }
    }

    void Register()
    {
        saves::Register({ kRecord, frames::Table::kVersion, [] { return g_table.Write(); },
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version) { return g_table.Read(a_bytes, a_version); }, [] { g_table.Clear(); } });
        saves::OnLoaded([] {
            WantAndDress();
            logger::info("Frames: {} portraits, {} charters, {} writing boxes in this save", g_table.Portraits().size(), g_table.Charters().size(),
                g_table.Boxes().size());
        });
    }

    void Install()
    {
        static Sinks sinks;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) events->AddEventSink<RE::TESObjectLoadedEvent>(&sinks);
        g_heraldry = feature::HeraldryApi();  // DHUB-217: DovahHub's own Heraldry, in-process
        g_stable = DOVAHSTABLE_API::RequestApi();
        textures::OnReady([](const std::string& a_slot, const std::string&) {
            if (a_slot.starts_with("portrait:") || a_slot.starts_with("charter:")) WantAndDress();
        });
        hub::SetItems("walls", Items);
        hub::OnRequest("portraitOptions", PortraitOptions);
        hub::OnRequest("portraitOrder", PortraitOrder);
        hub::OnRequest("writingBoxPlace", [](const json::Value& a_payload) -> std::optional<std::string> {
            if (gamethread::On()) return PlaceWritingBox(a_payload);
            gamethread::Run("writing box", [a_payload] { PlaceWritingBox(a_payload); });
            return std::string(R"({"queued":true})");
        });
        hub::OnRequest("frameHang", [](const json::Value& a_payload) -> std::optional<std::string> {
            if (gamethread::On()) return BeginHang(KindOf(a_payload), IdOf(a_payload));
            gamethread::Run("frame hang", [what = KindOf(a_payload), id = IdOf(a_payload)] { BeginHang(what, id); });
            return std::string(R"({"queued":true})");
        });
        hub::OnRequest("frameTakeDown", [](const json::Value& a_payload) -> std::optional<std::string> {
            gamethread::Run("frame take down", [what = KindOf(a_payload), id = IdOf(a_payload)] {
                if (what == What::Portrait) {
                    if (auto* p = g_table.FindPortrait(id); p && p->placed) TakeDown(what, id, p->placed, p->home, "taken down by the player");
                } else if (auto* c = g_table.FindCharter(id); c && c->placed) {
                    TakeDown(what, id, c->placed, c->homeHung, "taken down by the player");
                }
                hub::Refresh();
            });
            return std::nullopt;
        });
        // Activate on a frame opens its card; on a writing box, the letter form (DovahHub's tab)
        for (const auto form : { forms::kPictureFrame, forms::kCharterFrame })
            placement::OnActivate(form, [form](RE::TESObjectREFR* a_ref) {
                const auto* placed = saves::Placed().FindRef(a_ref->GetFormID());
                if (!placed) return;
                hub::Open("walls", std::format("{}:{}", form == forms::kPictureFrame ? "portrait" : "charter", placed->owner));
            });
        // without DovahHub, hub::Open says the keepsake opens in DovahHub (DKS-30)
        placement::OnActivate(forms::kWritingBox, [](RE::TESObjectREFR*) { hub::Open("letters", "write"); });
        logger::info("Frames: DovahHeraldry {}", g_heraldry ? "found: charters bear the player's arms" : "not found: charters bear a wax seal");
        logger::info("Frames: DovahStable {}", !g_stable ? std::string("not found: no horses on the portrait list") :
                                               StableSharesPictures() ? std::format("{} found: its horses can sit for portraits", g_stable->hostVersion) :
                                                                        std::format("{} found, but it can't share its horses' pictures: no horses on the portrait list", g_stable->hostVersion));
    }
}
