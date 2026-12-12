#include "pch.h"
#include "GameThread.h"
#include "Talk.h"
#include "api/Chronicle_API.h"
#include <atomic>
#include <charconv>
#include <cstddef>
#include <chrono>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace DovahHub::Talk
{
    namespace
    {
        Store store;
        Helpers helpers;
        std::mutex mutex;
        std::atomic<bool> ready{ false };
        std::atomic<std::uint64_t> epoch{ 1 };
        bool loadedRecord = false;

        // One line being spoken, per speaker. Game thread only.
        struct Speaking
        {
            std::uint64_t token = 0;
            RE::FormID info = 0;
            std::string key, name, kind, quest;
            std::vector<std::string> texts;
            std::int64_t started = 0, lastPoll = 0;
        };
        std::unordered_map<RE::FormID, Speaking> speaking;
        std::mutex speakingMutex;
        std::atomic<std::size_t> following{ 0 };  // speaking.size(), for the follower thread
        std::int64_t NowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
        std::uint64_t nextToken = 1;

        std::string Name(const char* value) { return value ? Clip(value, 160) : std::string{}; }

        // Which lines are kept, from the topic's own type. Combat, detection,
        // crime, service and breath lines are not kept.
        std::string KindOf(const RE::TESTopicInfo* info, bool toYou)
        {
            const auto* topic = info ? info->parentTopic : nullptr;
            if (!topic) return {};
            using S = RE::DIALOGUE_DATA::Subtype;
            switch (topic->data.subtype.get()) {
            case S::kRumors: return "rumour";
            case S::kHello: return toYou ? "greeting" : std::string{};
            case S::kIdle: return "chatter";
            case S::kCustom:
            case S::kUnk3:
            case S::kForceGreet:
            case S::kScene:
            case S::kSharedInfo:
            case S::kAgree:
            case S::kRefuse:
            case S::kFollow:
            case S::kShowRelationships:
            case S::kGift:
            case S::kAskGift:
            case S::kFavor:
            case S::kAskFavor:
            {
                if (!toYou) return "overheard";
                const auto* quest = topic->ownerQuest;
                const bool questLine = quest && quest->GetType() != RE::QUEST_DATA::Type::kNone && quest->GetFullName() && *quest->GetFullName();
                return questLine ? "quest" : "conversation";
            }
            default:
                return {};
            }
        }

        // The subtitle the game is showing for this speaker now, if any.
        std::string Subtitle(RE::FormID speaker)
        {
            auto* manager = RE::SubtitleManager::GetSingleton();
            if (!manager) return {};
            RE::BSSpinLockGuard locker(manager->lock);
            for (auto& info : manager->subtitles) {
                const auto ref = info.speaker.get();
                if (ref && ref->GetFormID() == speaker && info.subtitle.c_str()) return Clip(info.subtitle.c_str(), kMaxText);
            }
            return {};
        }

        void Poll(RE::FormID speaker, std::uint64_t token)
        {
            const std::lock_guard lock{ speakingMutex };
            const auto it = speaking.find(speaker);
            if (it == speaking.end() || it->second.token != token) return;
            auto text = Subtitle(speaker);
            if (!text.empty() && (it->second.texts.empty() || it->second.texts.back() != text) && it->second.texts.size() < 8) {
                it->second.texts.push_back(std::move(text));
            }
        }

        void Commit(RE::FormID speaker, std::uint64_t token)
        {
            Speaking line;
            {
                const std::lock_guard lock{ speakingMutex };
                const auto it = speaking.find(speaker);
                if (it == speaking.end() || it->second.token != token) return;
                line = std::move(it->second);
                speaking.erase(it);
                following = speaking.size();
            }
            if (line.texts.empty()) return;  // no subtitle was shown (subtitles may be off)
            std::string text;
            for (const auto& part : line.texts) text += (text.empty() ? "" : " ") + part;
            double days = 0;
            if (const auto* calendar = RE::Calendar::GetSingleton()) days = calendar->GetDaysPassed();
            std::string place;
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                if (auto* location = player->GetCurrentLocation()) place = Name(location->GetName());
            }
            const std::lock_guard lock{ mutex };
            store.Add(line.key, line.name, days, helpers.date ? helpers.date() : std::string{}, place, std::move(text), line.kind, line.quest);
        }

        // The game draws a line's subtitle once its voice starts and changes it for each response, so
        // read each speaker's a few times a second while it plays (about 15 s) and keep the line 3 s
        // later. One follower thread serves everyone.
        void PollAll()
        {
            if (!ready.load()) return;
            const auto now = NowMs();
            std::vector<std::pair<RE::FormID, std::uint64_t>> toPoll, done;
            {
                const std::lock_guard lock{ speakingMutex };
                for (auto& [speaker, line] : speaking) {
                    const auto age = now - line.started;
                    if (age >= 18350) done.emplace_back(speaker, line.token);
                    else if (age <= 15350 && now - line.lastPoll >= 250) {
                        line.lastPoll = now;
                        toPoll.emplace_back(speaker, line.token);
                    }
                }
            }
            for (const auto& [speaker, token] : toPoll) Poll(speaker, token);
            for (const auto& [speaker, token] : done) Commit(speaker, token);
        }

        void StartFollower()
        {
            static std::atomic<bool> started{ false }, pending{ false };
            if (started.exchange(true)) return;
            std::thread([]() {
                for (;;) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(150));
                    if (!following.load() || pending.exchange(true)) continue;
                    DovahHub::GameThread::Defer([]() { pending = false; PollAll(); });
                }
            }).detach();
        }

        void Begin(RE::FormID speaker, RE::FormID infoId)
        {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(speaker);
            auto* info = RE::TESForm::LookupByID<RE::TESTopicInfo>(infoId);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!actor || !info || !player || actor == player || actor->IsDead()) return;
            auto* base = actor->GetActorBase();
            if (!base || !base->IsUnique()) return;  // named people, not guards and bandits
            const auto name = Name(PersonName(actor));
            const auto key = helpers.key ? helpers.key(actor) : std::string{};
            if (name.empty() || key.empty()) return;
            const auto* topics = RE::MenuTopicManager::GetSingleton();
            const auto handle = actor->GetHandle();
            const bool toYou = topics && (topics->IsCurrentSpeaker(handle) || topics->lastSpeaker == handle);
            const auto kind = KindOf(info, toYou);
            if (kind.empty()) return;
            // A new line from the same speaker ends the last one.
            std::uint64_t prevToken = 0;
            {
                const std::lock_guard lock{ speakingMutex };
                if (const auto previous = speaking.find(speaker); previous != speaking.end()) prevToken = previous->second.token;
            }
            if (prevToken) Commit(speaker, prevToken);
            std::string quest;
            if (kind == "quest" && info->parentTopic && info->parentTopic->ownerQuest && helpers.key) quest = helpers.key(info->parentTopic->ownerQuest);
            const std::lock_guard lock{ speakingMutex };
            const auto token = nextToken++;
            speaking[speaker] = { token, infoId, key, name, kind, std::move(quest), {}, NowMs(), 0 };
            following = speaking.size();
        }

        // With Chronicle installed it is the one capture of what NPCs say: its "npc" lines come here
        // instead of DovahHub reading the subtitles itself.
        CHRONICLE_API::SubscriptionId chronicle = 0;

        // Chronicle writes "Skyrim.esm|0x000D4E"; DovahHub's keys are "Skyrim.esm|00000D4E".
        std::string OurKey(std::string_view key)
        {
            const auto bar = key.rfind('|');
            if (bar == std::string_view::npos || bar == 0) return std::string(key);
            auto hex = key.substr(bar + 1);
            if (hex.starts_with("0x") || hex.starts_with("0X")) hex.remove_prefix(2);
            std::uint32_t local = 0;
            const auto [end, error] = std::from_chars(hex.data(), hex.data() + hex.size(), local, 16);
            if (error != std::errc{} || end != hex.data() + hex.size()) return std::string(key);
            char buffer[9]{};
            std::snprintf(buffer, sizeof(buffer), "%08X", local);
            return std::string(key.substr(0, bar)) + "|" + buffer;
        }

        // Game thread, as Chronicle captures the line.
        void OnChronicleLine(const CHRONICLE_API::Message* m, void*)
        {
            using Message = CHRONICLE_API::Message;
            if (!m || m->size < offsetof(Message, place) + sizeof(m->place) || !ready.load()) return;
            if (m->kind != CHRONICLE_API::Kind::Subtitle || !m->speakerFormId || !m->text || !*m->text) return;
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(m->speakerFormId);
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* base = actor ? actor->GetActorBase() : nullptr;
            if (!actor || actor == player || !base || !base->IsUnique()) return;  // named people, as Begin keeps
            // People keys people by their reference, so the line goes there rather than under speakerBase.
            const auto key = helpers.key ? helpers.key(actor) : std::string{};
            const auto name = Name(m->speaker && *m->speaker ? m->speaker : PersonName(actor));
            const std::string kind = m->topicKind ? m->topicKind : "";
            if (key.empty() || name.empty() || !KnownKind(kind)) return;
            const std::string quest = kind == "quest" && m->ownerQuest && *m->ownerQuest ? OurKey(m->ownerQuest) : std::string{};
            const std::string place = m->place ? Name(m->place) : std::string{};
            const std::lock_guard lock{ mutex };
            store.Add(key, name, m->gameDays, helpers.date ? helpers.date() : std::string{}, place, Clip(m->text, kMaxText), kind, quest);
        }

        class Sink final : public RE::BSTEventSink<RE::TESTopicInfoEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* e, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
            {
                if (e && e->speakerRef && ready.load()) {
                    const auto speaker = e->speakerRef->GetFormID();
                    const auto info = e->topicInfoFormID;
                    const bool begin = e->type.get() == RE::TESTopicInfoEvent::TopicInfoEventType::kTopicBegin;
                    const auto boundary = epoch.load();
                    DovahHub::GameThread::Defer([speaker, info, begin, boundary]() {
                        if (!ready.load() || boundary != epoch.load()) return;
                        if (begin) {
                            Begin(speaker, info);
                        } else {
                            std::uint64_t token = 0;
                            {
                                const std::lock_guard lock{ speakingMutex };
                                if (const auto it = speaking.find(speaker); it != speaking.end() && it->second.info == info) token = it->second.token;
                            }
                            if (token) {
                                Poll(speaker, token);
                                Commit(speaker, token);
                            }
                        }
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        } sink;
    }

    void Configure(Helpers value)
    {
        helpers = std::move(value);
        if (const auto* chat = CHRONICLE_API::RequestApi()) {
            CHRONICLE_API::SubscribeDesc desc{};
            desc.size = sizeof(desc);
            desc.channels = "npc";
            desc.onMessage = &OnChronicleLine;
            const auto result = chat->Subscribe(&desc, &chronicle);
            if (result == CHRONICLE_API::Result::Ok) {
                logger::info("DovahHub: What they told you takes its lines from Chronicle {}", chat->hostVersion ? chat->hostVersion : "");
                return;
            }
            logger::warn("DovahHub: Chronicle refused the subscription ({}); reading the subtitles instead", static_cast<int>(result));
        }
        if (auto* source = RE::ScriptEventSourceHolder::GetSingleton()) {
            source->AddEventSink<RE::TESTopicInfoEvent>(&sink);
            StartFollower();
            logger::info("DovahHub: What they told you listening (reading the subtitles itself)");
        }
    }

    void SetReady(bool value) { ready = value; }

    Json Snapshot(const std::string& key)
    {
        if (!ready.load()) return { { "available", false }, { "key", key } };
        const std::lock_guard lock{ mutex };
        return { { "available", true }, { "key", key }, { "person", store.View(key) } };
    }

    Json Quote(const std::string& quest, double days)
    {
        if (!ready.load()) return nullptr;
        const std::lock_guard lock{ mutex };
        return store.Quote(quest, days);
    }

    void Save(SKSE::SerializationInterface* intfc)
    {
        std::string text;
        try {
            const std::lock_guard lock{ mutex };
            text = store.Encode();
        } catch (const std::exception& e) {
            logger::error("DovahHub: What they told you co-save encode failed: {}", e.what());
            return;
        }
        if (text.size() > kMaxBytes || !intfc->OpenRecord(kRecord, kVersion) ||
            !intfc->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size()))) {
            logger::error("DovahHub: What they told you co-save write failed ({} bytes)", text.size());
        }
    }

    void Load(SKSE::SerializationInterface* intfc, std::uint32_t version, std::uint32_t length)
    {
        if (version != kVersion || length > kMaxBytes) return;
        std::string text(length, '\0');
        if (intfc->ReadRecordData(text.data(), length) != length) return;
        const std::lock_guard lock{ mutex };
        if (loadedRecord || !store.Decode(text)) {
            logger::warn("DovahHub: What they told you co-save record ignored");
            return;
        }
        loadedRecord = true;
        logger::info("DovahHub: What they told you loaded ({} people)", store.people.size());
    }

    void Revert()
    {
        ready = false;
        ++epoch;
        {
            const std::lock_guard lock{ speakingMutex };
            speaking.clear();
            following = 0;
        }
        const std::lock_guard lock{ mutex };
        store.Clear();
        loadedRecord = false;
    }
}
