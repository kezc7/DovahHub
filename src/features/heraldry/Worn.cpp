#include "pch.h"
#include "Plugin.h"

#include "Worn.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <set>
#include <thread>

#include "Cloth.h"
#include "GameThread.h"
#include "Herald.h"
#include "Textures.h"

#include "api/DovahHeraldry_API.h"

namespace dovah::Worn
{
    namespace
    {
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;

        constexpr std::string_view kPlugin = "DovahHeraldry.esp";
        constexpr std::string_view kPlainBarding = "textures\\DovahHeraldry\\barding.dds";  // the cloth it ships with

        struct Item
        {
            RE::FormID         id;
            std::string_view   editorId;
            std::string_view   name;   // for the log
            std::string_view   shape;  // the shape the mesh scripts name
            Textures::Kind     kind;
            Slot               slot;
            bool               firstPerson;  // shown in first person too (the player's)
            bool               horse = false;  // a horse's (DHR-42): the arms it was given, not its own
            RE::TESObjectARMO* form = nullptr;
        };

        Item g_items[] = {
            { 0x804, "DovahHeraldry_Shield", "shield", "ShieldFace", Textures::Kind::Painted, Slot::kShield, true },
            { 0x808, "DovahHeraldry_Cape", "cape", "CapeCloth", Textures::Kind::Cape, Slot::kModChestPrimary, false },
            { 0x80B, "DovahHeraldry_Barding", "barding", "BardingCloth", Textures::Kind::Barding, Slot::kModBack, false, true },  // slot 47
            // DHR-23: slot 46 as the cape's, so it is worn instead of one; its inside is in the same shape
            { 0x80D, "DovahHeraldry_Tabard", "tabard", "TabardCloth", Textures::Kind::Tabard, Slot::kModChestPrimary, false },
        };

        std::set<RE::FormID> g_barded;  // horses seen wearing the barding, to dress again when arms are drawn; game thread

        void BardingReady(RE::Actor* a_horse, const std::string& a_key, const std::string& a_path)
        {
            // the plain cloth: no actor, no path
            std::string path;
            if (!a_key.empty())
                for (const char c : a_path) {
                    if (c == '\\' || c == '"') path += '\\';
                    path += c;
                }
            const auto json = std::format(R"({{"horse":"{:08X}","actor":"{}","path":"{}"}})", a_horse->GetFormID(), JsonEscape(a_key), path);  // DHR-94: the key escaped
            if (auto* messaging = SKSE::GetMessagingInterface())
                messaging->Dispatch(DOVAHHERALDRY_API::kMsgBardingReady, const_cast<char*>(json.c_str()), static_cast<std::uint32_t>(json.size() + 1), nullptr);
        }

        void Look()
        {
            static bool looked = false;
            if (looked) return;
            looked = true;
            auto* data = RE::TESDataHandler::GetSingleton();
            for (auto& item : g_items) {
                item.form = data ? data->LookupForm<RE::TESObjectARMO>(item.id, kPlugin) : nullptr;
                if (item.form) logger::info("worn: {} has the heraldic {}", kPlugin, item.name);
                else logger::warn("worn: {} (or its {}, {}) is not loaded; no heraldic {}", kPlugin, item.name, item.editorId, item.name);
            }
        }

        bool Wears(RE::Actor* a_actor, const Item& a_item)
        {
            return a_actor && a_item.form && a_actor->GetWornArmor(a_item.slot) == a_item.form;
        }

        bool WearsOurs(RE::Actor* a_actor)
        {
            return std::ranges::any_of(g_items, [&](const Item& a_item) { return Wears(a_actor, a_item); });
        }

        // what an actor wears of ours, dressed with their arms: the player's in both views, a follower's (DHR-41) as
        // others see them. Logs only when something changed or failed.
        void Dress(RE::Actor* a_actor, std::string_view a_why)
        {
            GameThread::Note("dressing what an actor wears");
            Look();
            if (!a_actor) return;
            // the actor's own key; a reference made in play (a DovahStable foal) has none. DHR-75: a horse's barding
            // shows the arms it was given whatever the horse is, so only the actor's own items need a key.
            const auto own = Herald::KeyOf(a_actor);
            for (const auto& item : g_items) {
                if (!Wears(a_actor, item)) continue;
                if (item.horse) {
                    // a barded horse: the arms it was given, or its plain cloth
                    g_barded.insert(a_actor->GetFormID());
                    const auto key = Herald::BardingKey(a_actor->GetFormID());
                    std::optional<std::string> path = key.empty() ? std::optional<std::string>(std::string(kPlainBarding)) : Textures::Current(key, item.kind);
                    if (!path) {
                        Herald::UseTextures(key);  // drawn, then dressed when ready
                        logger::info("worn: horse {:08X}'s barding shows its plain cloth for now ({}'s arms still being drawn) ({})", a_actor->GetFormID(), key, a_why);
                        continue;
                    }
                    std::string found;
                    const auto  result = Cloth::DressWorn(a_actor, false, item.slot, item.shape, *path, &found);
                    if (result == "already") continue;
                    logger::info("worn: horse {:08X}'s barding {} ({}, {})", a_actor->GetFormID(), result == "dressed" ? (key.empty() ? std::string("shows its plain cloth") : "shows " + key + "'s arms") : "is not dressed yet",
                        result == "dressed" ? *path + "; its shape " + found : result, a_why);
                    if (result == "dressed") BardingReady(a_actor, key, *path);
                    continue;
                }
                if (own.empty()) continue;
                const auto& key = own;
                const bool  player = key == "player";
                const auto  who = player ? std::string("your") : key + "'s";
                const auto path = Textures::Current(key, item.kind);
                if (!path) {
                    if (!player) Herald::UseTextures(key);  // drawn, then dressed when ready
                    logger::info("worn: {} {} shows its plain {} for now (no arms yet, or still being drawn) ({})", who, item.name, item.kind == Textures::Kind::Painted ? "face" : "cloth", a_why);
                    continue;
                }
                for (const bool firstPerson : { false, true }) {
                    if (firstPerson && (!item.firstPerson || !player)) continue;
                    std::string found;
                    const auto  result = Cloth::DressWorn(a_actor, firstPerson, item.slot, item.shape, *path, &found);
                    if (result == "already") continue;
                    logger::info("worn: {} {} ({} person) {} ({}, {})", who, item.name, firstPerson ? "first" : "third", result == "dressed" ? "shows the arms" : "not dressed yet",
                        result == "dressed" ? *path + "; its shape " + found : result, a_why);
                }
            }
        }

        // a shield of ours lying in the world shows the player's arms too
        void DressLoose(RE::TESObjectREFR* a_ref)
        {
            GameThread::Note("dressing a shield on the ground");
            const auto& shield = g_items[0];
            const auto  path = Textures::Current(shield.kind);
            if (!a_ref || !path) return;
            const auto result = Cloth::Dress(a_ref->Get3D(), shield.shape, *path);
            if (result != "already") logger::info("worn: the shield {:08X} on the ground {}", a_ref->GetFormID(), result == "dressed" ? "shows your arms" : std::string(result));
        }

        // DHR-52: the loaded cells are walked here, not with RE::TES::ForEachReference, which also walks the
        // worldspace's sky cell through TES::worldSpace. 0.4.16 was built with CommonLib's SE layout of TES, which put
        // worldSpace at 0x140; on AE it is at 0x148, and 0x140 once held two floats, which GetSkyCell took for a
        // worldspace. Since DST-48 the shared CommonLib copy builds the AE layouts (SKYRIM_SUPPORT_AE), and the check
        // below holds worldSpace where AE has it. A shield on the ground lies in the cell it was dropped in, never the
        // sky cell, so the walk stays as it is.
        static_assert(offsetof(RE::TES, gridCells) == 0x78 && offsetof(RE::TES, interiorCell) == 0xC0);
        static_assert(offsetof(RE::TES, worldSpace) == 0x148, "TES::worldSpace is at 0x148 on AE (DST-48)");

        SweepCount DressLoadedShields()
        {
            SweepCount  count;
            const auto& shield = g_items[0];
            auto*       tes = RE::TES::GetSingleton();
            if (!shield.form || !tes) return count;
            const auto walk = [&](RE::TESObjectCELL* a_cell) {
                if (!a_cell) return;
                ++count.cells;
                a_cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                    if (a_ref && a_ref->GetBaseObject() == shield.form && a_ref->Get3D()) {
                        ++count.shields;
                        DressLoose(a_ref);
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            };
            if (auto* inside = tes->interiorCell) {
                count.interior = true;
                walk(inside);
            } else if (auto* grid = tes->gridCells) {
                for (std::uint32_t x = 0; x < grid->length; ++x)
                    for (std::uint32_t y = 0; y < grid->length; ++y)
                        if (auto* cell = grid->GetCell(x, y); cell && cell->IsAttached()) walk(cell);
            }
            return count;
        }

        // Menus load their own model, unrelated to the actor's or a dropped reference's 3D. Selection can change
        // and finish loading at any frame while a menu stays open, so check the small preview list each frame.
        bool PreviewMenuOpen()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && (ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) || ui->IsMenuOpen(RE::CraftingMenu::MENU_NAME) ||
                          ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME) || ui->IsMenuOpen(RE::BarterMenu::MENU_NAME) ||
                          ui->IsMenuOpen(RE::GiftMenu::MENU_NAME));
        }

        void DressPreview()
        {
            GameThread::Note("dressing a shield menu preview");
            const auto& shield = g_items[0];
            auto* manager = RE::Inventory3DManager::GetSingleton();
            if (!shield.form || !manager) return;
            const auto path = Textures::Current(shield.kind);
            if (!path) return;
            for (auto& model : manager->GetRuntimeData().loadedModels) {
                if (model.itemBase != shield.form && model.modelObj != shield.form) continue;
                const auto result = Cloth::Dress(model.spModel.get(), shield.shape, *path);
                if (result == "dressed") logger::info("worn: the shield menu preview shows your arms ({})", *path);
            }
        }

        bool g_previewQueued = false;  // game thread only; at most one pending frame check

        void WatchPreview()
        {
            g_previewQueued = false;
            if (!PreviewMenuOpen()) return;
            DressPreview();
            g_previewQueued = true;
            GameThread::Defer("watching shield menu previews", WatchPreview);
        }

        void StartPreviewWatch()
        {
            if (g_previewQueued || !PreviewMenuOpen()) return;
            g_previewQueued = true;
            GameThread::Defer("watching shield menu previews", WatchPreview);
        }

        // The game attaches worn 3D a frame or more after the event that causes it, and sooner or later depending on
        // load: dress at a few moments after. Each is cheap when everything is dressed already.
        void Soon(RE::ActorHandle a_actor, std::string a_why)
        {
            // DHR-94: at 0.15, 0.75 and 2.75 s, on the pump
            for (const int ms : { 150, 750, 2750 })
                GameThread::After("dressing what an actor wears", std::chrono::milliseconds(ms), [a_actor, a_why] {
                    if (auto actor = a_actor.get()) Dress(actor.get(), a_why);
                });
        }

        void SoonPlayer(std::string a_why)
        {
            if (auto* player = RE::PlayerCharacter::GetSingleton()) Soon(player->CreateRefHandle(), std::move(a_why));
        }

        // A shield of ours dropped or loaded in the world, dressed where it lies 0.15, 0.6, 2 and 4 s later. DHR-61: a
        // drop's events don't always name the new reference (the 14 Nov run: neither the container event nor the load
        // event found the dropped shield, which showed its plain face until the self-test's sweep 3 s later), so when
        // the handle doesn't resolve, the loaded cells are walked for it instead.
        void SoonLoose(RE::ObjectRefHandle a_shield, const char* a_why)
        {
            // DHR-94: at 0.15, 0.6, 2 and 4 s, on the pump
            bool first = true;
            for (const int ms : { 150, 600, 2000, 4000 }) {
                GameThread::After("dressing a shield on the ground", std::chrono::milliseconds(ms), [a_shield, a_why, first] {
                    if (auto ref = a_shield.get(); ref && ref->GetBaseObject() == g_items[0].form) {
                        if (ref->Get3D()) DressLoose(ref.get());  // not yet loaded: the next attempt, or its load event
                        return;
                    }
                    const auto count = DressLoadedShields();
                    if (first)
                        logger::info("worn: a shield of ours {} without naming it; walked {} {} and found {} on the ground", a_why, count.cells,
                            count.interior ? "interior cell" : "attached exterior cells", count.shields);
                });
                first = false;
            }
        }

        bool Ours(RE::FormID a_base)
        {
            return std::ranges::any_of(g_items, [&](const Item& a_item) { return a_item.form && a_item.form->GetFormID() == a_base; });
        }

        // DHR-116: an equip, looked at on the pump. Whether the actor wears ours reads their worn armour, which the sink
        // must not do: it can run off the game thread (the 3D-loaded event does, CONTEXT.md section 5).
        void Equipped(const RE::NiPointer<RE::TESObjectREFR>& a_ref, RE::FormID a_base, bool a_equipped)
        {
            GameThread::Note("an equip");
            auto* actor = a_ref ? a_ref->As<RE::Actor>() : nullptr;
            if (!actor) return;
            if (!Ours(a_base) && !WearsOurs(actor)) return;
            for (const auto& item : g_items)
                if (item.form && a_base == item.form->GetFormID() && a_equipped)
                    logger::info("worn: {} put on the heraldic {}", actor->IsPlayerRef() ? std::string("you") : Herald::KeyOf(actor), item.name);
            Soon(actor->CreateRefHandle(), "equipped");
        }

        // DHR-116: an actor's 3D loaded, looked at on the pump (the player, or someone wearing ours)
        void Loaded(RE::ActorHandle a_actor)
        {
            GameThread::Note("an actor's 3D loaded");
            auto actor = a_actor.get();
            if (actor && (actor->IsPlayerRef() || WearsOurs(actor.get()))) Soon(a_actor, "3D loaded");
        }

        struct Sink final : RE::BSTEventSink<RE::TESEquipEvent>, RE::BSTEventSink<RE::TESObjectLoadedEvent>,
                            RE::BSTEventSink<RE::TESContainerChangedEvent>, RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && a_event->opening) GameThread::Defer("starting shield menu previews", StartPreviewWatch);
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                if (a_event && !a_event->newContainer && g_items[0].form && a_event->baseObj == g_items[0].form->GetFormID())
                    SoonLoose(a_event->reference, "was dropped");
                return RE::BSEventNotifyControl::kContinue;
            }

            // equipping anything rebuilds the actor's worn 3D, so any equip can take them back to plain
            RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent* a_event, RE::BSTEventSource<RE::TESEquipEvent>*) override
            {
                // DHR-116: only what the event says is kept; the rest is looked at on the pump
                if (!a_event || !a_event->actor) return RE::BSEventNotifyControl::kContinue;
                GameThread::Defer("an equip", [ref = a_event->actor, base = a_event->baseObject, equipped = a_event->equipped] { Equipped(ref, base, equipped); });
                return RE::BSEventNotifyControl::kContinue;
            }

            // an actor's 3D after a load or a cell change (the player, or a follower wearing ours); a shield of ours
            // lying in the world
            RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
            {
                if (!a_event || !a_event->loaded) return RE::BSEventNotifyControl::kContinue;
                auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_event->formID);
                if (!ref) return RE::BSEventNotifyControl::kContinue;
                // DHR-116: an actor is handed to the pump as it is; what they wear is read there (our forms were looked up at kDataLoaded)
                if (auto* actor = ref->As<RE::Actor>()) {
                    GameThread::Defer("an actor's 3D loaded", [handle = actor->CreateRefHandle()] { Loaded(handle); });
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (!g_items[0].form || ref->GetBaseObject() != g_items[0].form) return RE::BSEventNotifyControl::kContinue;
                SoonLoose(ref->CreateRefHandle(), "was loaded");
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // With HDT-SMP loaded, the cloth we make is worn as its physics meshes: the tabard (DHR-57, tools/blender/
        // tabard_model.py) with the cloth below the belt on XPMSSE's skirt bones and Tabard.xml swinging them; the
        // barding (DHR-58, barding_model.py) with its flanks on chains of its own and BardingSMP.xml swinging them.
        // Without SMP those bones would ride stiffly with the body or not move at all, so then the armor addons keep
        // their plain meshes. Only our own paths are changed: a mod that points an addon at its own meshes keeps them.
        struct PhysicsMeshes
        {
            RE::FormID       addon;
            std::string_view name, how;
            std::string_view plain[RE::SEXES::kTotal];
            const char*      physics[RE::SEXES::kTotal];
        };

        void UsePhysicsMeshes()
        {
            static constexpr PhysicsMeshes kMeshes[] = {
                { 0x80E, "tabard", "swings below the belt", { "DovahHeraldry\\Tabard.nif", "DovahHeraldry\\TabardF.nif" },
                    { "DovahHeraldry\\TabardSMP.nif", "DovahHeraldry\\TabardFSMP.nif" } },
                { 0x80C, "barding", "swings down the flanks", { "DovahHeraldry\\Barding.nif", "DovahHeraldry\\Barding.nif" },
                    { "DovahHeraldry\\BardingSMP.nif", "DovahHeraldry\\BardingSMP.nif" } },
            };
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) return;
            if (!REX::W32::GetModuleHandleW(L"hdtSMP64.dll")) {
                logger::info("worn: no HDT-SMP loaded, so the tabard and the barding hang without physics");
                return;
            }
            const auto same = [](std::string_view a, std::string_view b) {
                return a.size() == b.size() &&
                       std::ranges::equal(a, b, [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); });
            };
            for (const auto& item : kMeshes) {
                auto* addon = data->LookupForm<RE::TESObjectARMA>(item.addon, kPlugin);
                if (!addon) continue;
                std::string said;
                for (const auto sex : { RE::SEXES::kMale, RE::SEXES::kFemale }) {
                    auto&             model = addon->bipedModels[sex];
                    const std::string now = model.GetModel() ? model.GetModel() : "";
                    const bool        ours = same(now, item.plain[sex]);
                    if (ours) model.SetModel(item.physics[sex]);
                    said += std::format("{}{} {}", said.empty() ? "" : ", ", ours ? "wears" : "keeps", ours ? item.physics[sex] : now);
                }
                logger::info("worn: HDT-SMP is loaded, so the {} {}: {}", item.name, item.how, said);
            }
        }
    }

    void Install()
    {
        UsePhysicsMeshes();
        static Sink sink;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESEquipEvent>(&sink);
            events->AddEventSink<RE::TESObjectLoadedEvent>(&sink);
            events->AddEventSink<RE::TESContainerChangedEvent>(&sink);
        }
        if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
        // new arms: dress the actor whose texture it is now
        Textures::OnReady([](const std::string& a_actor, Textures::Kind a_kind, const std::string&) {
            if (a_kind == Textures::Kind::Cloth) return;
            if (a_actor == "player" && a_kind == Textures::Kind::Painted) {
                DressLoadedShields();
                DressPreview();
            }
            if (a_kind == Textures::Kind::Barding) {
                // every barded horse showing these arms; one no longer there is forgotten
                for (auto it = g_barded.begin(); it != g_barded.end();) {
                    auto* horse = RE::TESForm::LookupByID<RE::Actor>(*it);
                    if (!horse) { it = g_barded.erase(it); continue; }
                    if (Herald::BardingKey(*it) == a_actor) Dress(horse, "new arms");
                    ++it;
                }
                return;
            }
            if (auto* actor = Herald::ActorOf(a_actor)) Dress(actor, "new arms");
        });
        Look();
    }

    void Refresh()
    {
        g_barded.clear();
        SoonPlayer("game loaded");
        GameThread::Defer("refreshing loaded shields", [] {
            DressLoadedShields();
            StartPreviewWatch();
        });
    }

    SweepCount SweepShields()
    {
        return DressLoadedShields();
    }

    namespace
    {
        // a record as DovahHub's preview names it ("Plugin.esp|0x1234"), or "" for one made at run time
        std::string FormKey(const RE::TESForm* a_form)
        {
            const auto* file = a_form ? a_form->GetFile(0) : nullptr;
            if (!a_form || !file) return {};
            return std::format("{}|0x{:X}", file->GetFilename(), a_form->GetLocalFormID());
        }

        std::string Escape(std::string_view a_text)
        {
            std::string out;
            for (const char c : a_text) {
                if (c == '\\' || c == '"') out += '\\';
                out += c;
            }
            return out;
        }

        // DHR-23: the barded horse showing these arms: one dressed this session with them, else, for the player, the
        // horse last ridden; nullopt when there is none to show
        std::optional<std::string> HorseSpec(const std::string& a_who)
        {
            const auto* barding = std::ranges::find_if(g_items, [](const Item& a_item) { return a_item.horse; });
            if (!barding->form) return std::nullopt;
            RE::Actor* horse = nullptr;
            for (const auto id : g_barded)
                if (auto* h = RE::TESForm::LookupByID<RE::Actor>(id); h && Herald::BardingKey(id) == a_who) {
                    horse = h;
                    break;
                }
            if (!horse && a_who == "player")
                if (auto* player = RE::PlayerCharacter::GetSingleton()) horse = player->QLastRiddenMount().get().get();
            if (!horse) {
                logger::info("worn: no barded horse to show in 3D for {}: none showing their arms this session{}", a_who, a_who == "player" ? ", and no horse ridden" : "");
                return std::nullopt;
            }
            const auto path = Textures::Current(a_who, Textures::Kind::Barding);
            if (!path) {
                Herald::UseTextures(a_who);  // drawn on demand; the page asks again in a moment
                return std::string(R"({"wait":"drawing"})");
            }
            // a horse of a plugin's, loaded and showing these arms already: a copy of its live 3D, with its own coat and
            // saddle
            const auto horseKey = FormKey(horse);
            if (!horseKey.empty() && Wears(horse, *barding) && Cloth::Lower(Cloth::DiffuseWorn(horse, false, barding->slot, barding->shape)) == Cloth::Lower(*path)) {
                logger::info("worn: the 3D view shows horse {:08X} as it is, in {}'s barding", horse->GetFormID(), a_who);
                return std::format(R"({{"actor":"{}"}})", horseKey);
            }
            // otherwise built from its records: its base and race wearing the barding with these arms (the base's coat)
            const auto baseKey = FormKey(horse->GetActorBase()), raceKey = FormKey(horse->GetRace()), bardingKey = FormKey(barding->form);
            if (baseKey.empty() || raceKey.empty() || bardingKey.empty()) {
                logger::info("worn: no 3D view of horse {:08X}: its base or race was made at run time", horse->GetFormID());
                return std::nullopt;
            }
            logger::info("worn: the 3D view builds horse {:08X} from its records, in {}'s barding", horse->GetFormID(), a_who);
            return std::format(R"({{"base":"{}","race":"{}","sex":0,"armor":["{}"],"overrides":[{{"match":"{}","diffuse":"{}"}}]}})", baseKey, raceKey, bardingKey,
                               barding->shape, Escape(*path));
        }
    }

    std::optional<std::string> PreviewSpec(std::string_view a_actor, bool a_horse)
    {
        GameThread::Note("the 3D preview's spec");
        Look();
        if (a_horse) return HorseSpec(std::string(a_actor));
        const auto key = [](const RE::TESForm* a_form) { return FormKey(a_form); };
        const auto escape = [](std::string_view a_text) { return Escape(a_text); };
        auto* actor = a_actor == "player" ? RE::PlayerCharacter::GetSingleton() : Herald::ActorOf(a_actor);
        auto* base = actor ? actor->GetActorBase() : nullptr;
        auto* race = actor ? actor->GetRace() : nullptr;
        const auto baseKey = key(base), raceKey = key(race);
        if (baseKey.empty() || raceKey.empty()) {
            logger::info("worn: no 3D preview for {}: {}", a_actor, actor ? "its base or race has no plugin (made at run time)" : "not loaded");
            return std::nullopt;
        }
        std::string armor, overrides;
        const std::string who(a_actor);
        // the tabard and the cape share slot 46: the tabard in the cape's place when the bearer wears one
        const bool tabard = std::ranges::any_of(g_items, [&](const Item& a_item) { return a_item.kind == Textures::Kind::Tabard && Wears(actor, a_item); });
        for (const auto& item : g_items) {
            if (item.horse || !item.form) continue;
            if (item.kind == (tabard ? Textures::Kind::Cape : Textures::Kind::Tabard)) continue;
            const auto armorKey = key(item.form);
            if (armorKey.empty()) continue;
            armor += (armor.empty() ? "\"" : ",\"") + armorKey + "\"";
            if (const auto path = Textures::Current(who, item.kind))
                overrides += std::format(R"({}{{"match":"{}","diffuse":"{}"}})", overrides.empty() ? "" : ",", item.shape, escape(*path));
        }
        if (armor.empty()) return std::nullopt;
        return std::format(R"({{"base":"{}","race":"{}","sex":{},"armor":[{}],"overrides":[{}]}})", baseKey, raceKey,
                           base->GetSex() == RE::SEX::kFemale ? 1 : 0, armor, overrides);
    }

    std::vector<std::string> WornBy(std::string_view a_actor)
    {
        GameThread::Note("what a party member wears");
        std::vector<std::string> out;
        auto* actor = a_actor == "player" ? RE::PlayerCharacter::GetSingleton() : Herald::ActorOf(a_actor);
        if (actor)
            for (const auto& item : g_items)
                if (!item.horse && item.form && Wears(actor, item)) out.emplace_back(item.name);
        for (const auto id : g_barded)
            if (Herald::BardingKey(id) == a_actor) {
                out.emplace_back("barding");
                break;
            }
        return out;
    }

    void DressSoon(RE::Actor* a_actor, std::string_view a_why)
    {
        if (a_actor) Soon(a_actor->CreateRefHandle(), std::string(a_why));
    }
}
