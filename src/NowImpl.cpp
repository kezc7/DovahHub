#include "pch.h"
#include "NowImpl.h"
#include "GameClock.h"
#include "HubView.h"
#include "GameThread.h"
#include "WebAccess.h"
#include "api/Chronicle_API.h"
#include "api/DFC_API.h"
#include "api/DovahDamage_API.h"
#include "FeatureHost.h"
#include "JsonRead.h"
#include "ModuleHost.h"
#include "ModuleRegistry.h"
#include "NowSections.h"
#include "PeopleFacts.h"
#include "SaveLifecycle.h"
#include <atomic>
#include <mutex>

// DHUB-195: moved from main.cpp's hub/Now.inc as it was, into a translation unit of its own.
namespace DovahHub
{
    using DovahHub::GameClock::FormatGameClock;
    using DovahHub::GameClock::FormatGameDate;
    using DovahHub::HubView::g_saveReady;
    using DovahHub::PeopleFacts::HoldOf;

    // ---- DHUB-100: the Now snapshot, for browsers, live while the in-game menu is closed ----------------------------
    // Built on the game thread from the wardrobe poll (every 300 ms): each poll in combat, every third (about once a
    // second) otherwise, and only while a browser is connected. Web::PublishNow keeps the last one behind a pointer
    // swap; browsers get what changed. DHUB-102 adds the quick actions and DHUB-103 the modules' "now" sections.
    namespace NowImpl
    {
        using Json = nlohmann::json;

        std::mutex stateMutex;  // Reset runs from the co-save revert (any thread); Tick/ModuleSections on the game thread
        std::atomic<int> ticks{ 0 };
        std::atomic<std::uint64_t> snapshotEpoch{ 1 };
        Json last;  // the last published snapshot (under stateMutex)
        // DHUB-102 fills this in.
        std::function<Json()> g_quickActions;
        Json ModuleSections(std::uint64_t a_epoch);

        Json Bar(RE::Actor* a_actor, RE::ActorValue a_value)
        {
            const float now = a_actor->AsActorValueOwner()->GetActorValue(a_value);
            const float max = a_actor->GetActorValueMax(a_value);
            return { std::lround((std::max)(0.0f, now)), std::lround((std::max)(1.0f, max)) };
        }

        Json Effects(RE::PlayerCharacter* a_player)
        {
            Json out = Json::array();
            auto* target = a_player->AsMagicTarget();
            auto* effects = target ? target->GetActiveEffectList() : nullptr;
            if (!effects) return out;
            std::set<std::string> seen;
            for (auto* effect : *effects) {
                if (!effect || out.size() >= 12) continue;
                if (effect->flags.any(RE::ActiveEffect::Flag::kInactive, RE::ActiveEffect::Flag::kDispelled)) continue;
                const auto* base = effect->GetBaseObject();
                if (!base || base->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHideInUI)) continue;
                const float left = effect->duration > 0 ? effect->duration - effect->elapsedSeconds : -1.0f;
                if (effect->duration > 0 && left <= 0) continue;
                const char* spellName = effect->spell ? effect->spell->GetName() : nullptr;
                const char* name = spellName && *spellName ? spellName : base->GetName();
                if (!name || !*name || !seen.insert(name).second) continue;
                out.push_back({ { "name", name }, { "left", left < 0 ? -1 : std::lround(left) } });
            }
            return out;
        }

        Json Followers(RE::PlayerCharacter* a_player)
        {
            Json out = Json::array();
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) return out;
            lists->ForAllActors([&](RE::Actor* a_actor) {
                if (!a_actor || a_actor == a_player || !a_actor->IsPlayerTeammate() || out.size() >= 12) return RE::BSContainer::ForEachResult::kContinue;
                const char* name = a_actor->GetDisplayFullName();
                if (!name || !*name) return RE::BSContainer::ForEachResult::kContinue;
                const auto* state = a_actor->AsActorState();
                const char* how = a_actor->IsDead() ? "dead" : state->IsBleedingOut() ? "down" :
                                  a_actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kWaitingForPlayer) > 0 ? "waiting" : "following";
                out.push_back({ { "name", name }, { "health", Bar(a_actor, RE::ActorValue::kHealth) }, { "state", how } });
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return out;
        }

        Json Chronicle()
        {
            Json out = Json::array();
            const auto* chat = CHRONICLE_API::RequestApi();
            if (!chat || !chat->GetMessages || !chat->GetLastId) return out;
            const auto lastId = chat->GetLastId();
            CHRONICLE_API::Query query{};
            query.size = sizeof(query);
            query.sinceId = lastId > 12 ? lastId - 12 : 0;
            query.limit = 12;
            struct Lines
            {
                std::deque<Json> lines;
            } lines;
            chat->GetMessages(&query, [](const CHRONICLE_API::Message* a_message, void* a_user) {
                auto& kept = static_cast<Lines*>(a_user)->lines;
                if (!a_message || !a_message->text || !*a_message->text) return true;
                kept.push_back({ { "speaker", a_message->speaker ? a_message->speaker : "" }, { "text", std::string(a_message->text).substr(0, 240) },
                                 { "hour", a_message->gameHour } });
                if (kept.size() > 4) kept.pop_front();
                return true;
            }, &lines);
            for (auto& line : lines.lines) out.push_back(std::move(line));
            return out;
        }

        Json Fight(RE::PlayerCharacter* a_player)
        {
            Json out = { { "inCombat", a_player->IsInCombat() } };
            const auto* damage = DovahHub::FeatureHost::DamageApi2();  // DHUB-213: the Damage feature, in-process
            if (!damage || !damage->GetTotals) return out;
            DOVAHDAMAGE_API::Totals totals{};
            totals.size = sizeof(totals);
            if (damage->GetTotals(&totals) != DOVAHDAMAGE_API::Result::Ok) return out;
            out["dealt"] = std::lround(totals.dealt);
            out["taken"] = std::lround(totals.taken);
            out["kills"] = totals.kills;
            out["biggest"] = std::lround(totals.biggestHit);
            return out;
        }

        Json Build(RE::PlayerCharacter* a_player)
        {
            // DHUB-199: the save this snapshot is from; a quick action sends it back, so a tap on a page still showing the
            // last save (a phone woken after a load, before its stream is back) is refused rather than run here.
            Json snapshot = { { "available", true }, { "save", DovahHub::SaveLifecycle::Lifecycle().Epoch().load() } };
            std::string place;
            if (auto* location = a_player->GetCurrentLocation(); location && location->GetName()) place = location->GetName();
            else if (auto* cell = a_player->GetParentCell(); cell && cell->GetName()) place = cell->GetName();
            snapshot["place"] = place;
            snapshot["hold"] = HoldOf(a_player->GetCurrentLocation());
            if (auto* calendar = RE::Calendar::GetSingleton()) {
                snapshot["time"] = FormatGameClock(calendar->GetHour());
                snapshot["date"] = FormatGameDate(*calendar);
            }
            snapshot["health"] = Bar(a_player, RE::ActorValue::kHealth);
            snapshot["magicka"] = Bar(a_player, RE::ActorValue::kMagicka);
            snapshot["stamina"] = Bar(a_player, RE::ActorValue::kStamina);
            snapshot["effects"] = Effects(a_player);
            snapshot["followers"] = Followers(a_player);
            snapshot["chronicle"] = Chronicle();
            snapshot["fight"] = Fight(a_player);
            if (g_quickActions) snapshot["actions"] = g_quickActions();
            return snapshot;
        }

        void Publish(std::uint64_t a_epoch, Json a_snapshot)
        {
            const std::lock_guard lock{ stateMutex };
            if (a_epoch != snapshotEpoch.load()) return;
            Json diff = Json::object();
            for (const auto& [key, value] : a_snapshot.items()) {
                if (!last.contains(key) || last[key] != value) diff[key] = value;
            }
            for (const auto& [key, value] : last.items()) {
                if (!a_snapshot.contains(key)) diff[key] = nullptr;
            }
            if (diff.empty() && !last.empty()) return;
            last = std::move(a_snapshot);
            DovahHub::Web::PublishNow(last.dump(-1, ' ', false, Json::error_handler_t::replace), diff.dump(-1, ' ', false, Json::error_handler_t::replace));
        }

        // The wardrobe poll, every 300 ms, on the game thread.
        void Tick()
        {
            if (DovahHub::Web::Clients() == 0) {
                ticks = 0;
                return;  // nobody is watching: no snapshot, and no "now" section is asked for
            }
            const auto current = snapshotEpoch.load();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            const bool ready = g_saveReady.load() && player && player->Is3DLoaded() && !(ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME));
            const bool combat = ready && player->IsInCombat();
            if (!combat && ++ticks < 3) return;
            ticks = 0;
            if (!ready) {
                Publish(current, { { "available", false } });
                return;
            }
            auto snapshot = Build(player);
            snapshot["sections"] = ModuleSections(current);
            Publish(current, std::move(snapshot));
        }

        // DHUB-103: each module with a "now" section, asked at most once a second on the game thread; rows from the cache.
        DovahHub::NowSections::Cache sections;
        Json ModuleSections(std::uint64_t a_epoch)
        {
            const auto now = static_cast<std::int64_t>(GetTickCount64());
            std::map<std::string, std::string> titles;
            for (const auto& module : DovahHub::Modules::Modules().List()) {
                const auto section = module.sections.find("now");
                if (section == module.sections.end() || !module.onRequest) continue;
                titles[module.id] = section->second;
                bool askNow = false;
                {
                    const std::lock_guard lock{ stateMutex };
                    if (a_epoch != snapshotEpoch.load()) return Json::array();
                    askNow = sections.ShouldAsk(module.id, now);
                }
                if (!askNow) continue;
                const Json ask{ { "tab", "now" }, { "language", DovahHub::Core::LanguageCode() } };
                const auto payload = ask.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                const DovahHub::Modules::Registry::Call call{ DovahHub::Modules::Modules(), module.handle };  // DHUB-159
                const char* raw = !call ? nullptr : module.onRequest("section", payload.c_str(), module.user);
                const auto reply = raw ? Json::parse(std::string_view(raw, strnlen(raw, DovahHub::Modules::kMaxSettingsBytes)), nullptr, false) : Json();
                Json rows = Json();
                if (reply.is_array()) {
                    rows = Json::array();
                    for (const auto& row : reply) {
                        if (rows.size() >= 16 || !row.is_object()) continue;
                        const auto label = DovahHub::JsonRead::Value(row, "label", std::string()).substr(0, 40);
                        if (label.empty()) continue;
                        const auto& value = row.contains("value") ? row["value"] : Json();
                        rows.push_back({ { "label", label }, { "value", (value.is_string() ? value.get<std::string>() : value.is_number() || value.is_boolean() ? value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) : std::string()).substr(0, 120) } });
                    }
                }
                {
                    const std::lock_guard lock{ stateMutex };
                    if (a_epoch != snapshotEpoch.load()) return Json::array();
                    sections.Answer(module.id, rows, now);
                }
            }
            const std::lock_guard lock{ stateMutex };
            return a_epoch == snapshotEpoch.load() ? sections.View(titles, now) : Json::array();
        }

        void Reset()
        {
            const std::lock_guard lock{ stateMutex };
            ++snapshotEpoch;
            ticks = 0;
            last = { { "available", false } };
            sections = {};
            DovahHub::Web::ClearNow();
        }
    }
}
