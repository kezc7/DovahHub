#include "History.h"

#include "third_party/nlohmann/json.hpp"

#include <algorithm>
#include <cmath>

namespace dovah::core
{
    namespace
    {
        using json = nlohmann::json;

        constexpr int kFormat = 1;

        [[nodiscard]] float Seconds(TimePoint from, TimePoint to)
        {
            return to > from ? std::chrono::duration<float>(to - from).count() : 0.0F;
        }

        [[nodiscard]] json FoeJson(const FoeTotal& foe)
        {
            return { { "formId", foe.formId }, { "name", foe.name }, { "taken", foe.taken }, { "killed", foe.killed } };
        }

        [[nodiscard]] json FightJson(const Fight& fight)
        {
            json foes = json::array();
            for (const auto& foe : fight.foes) foes.push_back(FoeJson(foe));
            return { { "startDays", fight.startDays },
                     { "date", fight.date },
                     { "place", fight.place },
                     { "seconds", fight.seconds },
                     { "active", fight.active },
                     { "dps", std::round(FightDps(fight) * 10.0) / 10.0 },
                     { "dealt", fight.dealt },
                     { "taken", fight.taken },
                     { "followerDealt", fight.followerDealt },
                     { "hits", fight.hits },
                     { "hitsTaken", fight.hitsTaken },
                     { "kills", fight.kills },
                     { "biggestHit", fight.biggestHit },
                     { "biggestHitTarget", fight.biggestHitTarget },
                     { "biggestHitSource", fight.biggestHitSource },
                     { "foes", std::move(foes) } };
        }

        [[nodiscard]] json DayJson(const DayTotals& day)
        {
            return { { "day", day.day },     { "date", day.date }, { "dealt", day.dealt },  { "taken", day.taken },
                     { "hits", day.hits }, { "kills", day.kills }, { "fights", day.fights } };
        }

        [[nodiscard]] json BestJson(const BestOf& best)
        {
            return { { "value", best.value }, { "what", best.what }, { "source", best.source }, { "date", best.date } };
        }

        [[nodiscard]] json FollowerJson(const FollowerTotals& follower)
        {
            return { { "formId", follower.formId },
                     { "name", follower.name },
                     { "dealt", follower.dealt },
                     { "taken", follower.taken },
                     { "hits", follower.hits },
                     { "biggestHit", follower.biggestHit },
                     { "biggestHitTarget", follower.biggestHitTarget },
                     { "lastSeenDays", follower.lastSeenDays } };
        }

        [[nodiscard]] json RaceJson(const RaceTotals& race)
        {
            return { { "formId", race.formId },
                     { "name", race.name },
                     { "kills", race.kills },
                     { "dealt", race.dealt },
                     { "taken", race.taken },
                     { "hits", race.hits },
                     { "biggestHit", race.biggestHit },
                     { "firstKillDate", race.firstKillDate },
                     { "lastSeenDays", race.lastSeenDays } };
        }

        [[nodiscard]] json ArmsJson(const ArmsTotals& arms)
        {
            return { { "formId", arms.formId }, { "name", arms.name }, { "dealt", arms.dealt },
                     { "hits", arms.hits },     { "kills", arms.kills }, { "biggestHit", arms.biggestHit } };
        }

        [[nodiscard]] json RecordsJson(const Records& records)
        {
            return { { "biggestHit", BestJson(records.biggestHit) },
                     { "mostDamageFight", BestJson(records.mostDamageFight) },
                     { "mostKillsFight", BestJson(records.mostKillsFight) },
                     { "longestFight", BestJson(records.longestFight) },
                     { "highestDps", BestJson(records.highestDps) } };
        }

        [[nodiscard]] json LifetimeJson(const Lifetime& lifetime)
        {
            return { { "dealt", lifetime.dealt }, { "taken", lifetime.taken }, { "hits", lifetime.hits }, { "kills", lifetime.kills } };
        }

        [[nodiscard]] std::string Text(const json& j, const char* key)
        {
            const auto it = j.find(key);
            return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
        }

        template <class T>
        [[nodiscard]] T Number(const json& j, const char* key)
        {
            const auto it = j.find(key);
            return it != j.end() && it->is_number() ? it->get<T>() : T{};
        }

        [[nodiscard]] bool Flag(const json& j, const char* key)
        {
            const auto it = j.find(key);
            return it != j.end() && it->is_boolean() && it->get<bool>();
        }

        [[nodiscard]] BestOf ReadBest(const json& j)
        {
            if (!j.is_object()) return {};
            return { Number<double>(j, "value"), Text(j, "what"), Text(j, "source"), Text(j, "date") };
        }
    }

    double FightDps(const Fight& fight) noexcept
    {
        const float seconds = fight.active > 0.0F ? fight.active : fight.seconds;
        return fight.dealt / static_cast<double>((std::max)(seconds, kMinDpsSeconds));
    }

    void History::Record(const StatHit& hit, const GameMoment& at)
    {
        if (!(hit.amount > 0.0F) || !std::isfinite(hit.amount)) return;
        const bool dealtByPlayer = hit.attackerIsPlayer && !hit.targetIsPlayer;
        const bool takenByPlayer = hit.targetIsPlayer;
        const bool dealtByFollower = hit.attackerIsFollower && !hit.targetIsPlayer;

        if (dealtByPlayer) {
            _lifetime.dealt += hit.amount;
            ++_lifetime.hits;
            if (hit.kill) ++_lifetime.kills;
            auto& day = Day(at);
            day.dealt += hit.amount;
            ++day.hits;
            if (hit.kill) ++day.kills;
            if (hit.amount > _records.biggestHit.value) _records.biggestHit = { hit.amount, hit.targetName, hit.sourceName, at.date };
        }
        if (takenByPlayer) {
            _lifetime.taken += hit.amount;
            Day(at).taken += hit.amount;
        }
        if (dealtByFollower) {
            auto& follower = Follower(hit.attacker, hit.attackerName, at);
            follower.dealt += hit.amount;
            ++follower.hits;
            if (hit.amount > follower.biggestHit) {
                follower.biggestHit = hit.amount;
                follower.biggestHitTarget = hit.targetName;
            }
        }
        if (hit.targetIsFollower && hit.target) Follower(hit.target, hit.targetName, at).taken += hit.amount;
        // the Bestiary: the player against each race
        if (dealtByPlayer && hit.targetRace) {
            auto& race = Race(hit.targetRace, hit.targetRaceName, at);
            race.dealt += hit.amount;
            ++race.hits;
            race.biggestHit = (std::max)(race.biggestHit, hit.amount);
            if (hit.kill) {
                ++race.kills;
                if (race.firstKillDate.empty()) race.firstKillDate = at.date;
            }
        }
        if (takenByPlayer && hit.attackerRace && !hit.attackerIsPlayer) Race(hit.attackerRace, hit.attackerRaceName, at).taken += hit.amount;
        // DDA-46: the Arsenal, the player's own hits with a known weapon or spell; a hit with none isn't put under a guess
        if (dealtByPlayer && hit.source) {
            auto& arms = Arms(hit.source, hit.sourceName);
            arms.dealt += hit.amount;
            ++arms.hits;
            if (hit.kill) ++arms.kills;
            arms.biggestHit = (std::max)(arms.biggestHit, hit.amount);
        }

        // only the player's own hits start a fight, a follower's add to one
        if (!_open && (dealtByPlayer || takenByPlayer)) {
            _open = Fight{ .startDays = at.days, .date = at.date, .place = at.place };
            _openStart = at.now;
            _openActive = _activeAtLast = 0.0F;
        }
        if (!_open) return;
        auto& fight = *_open;
        if (dealtByPlayer || takenByPlayer) {
            _lastActive = at.now;
            _activeAtLast = _openActive;
        }
        if (dealtByFollower) fight.followerDealt += hit.amount;
        if (takenByPlayer) {
            fight.taken += hit.amount;
            ++fight.hitsTaken;
        }
        if (!dealtByPlayer) return;
        fight.dealt += hit.amount;
        ++fight.hits;
        if (hit.kill) ++fight.kills;
        if (hit.amount > fight.biggestHit) {
            fight.biggestHit = hit.amount;
            fight.biggestHitTarget = hit.targetName;
            fight.biggestHitSource = hit.sourceName;
        }
        auto foe = std::ranges::find(fight.foes, hit.target, &FoeTotal::formId);
        if (foe == fight.foes.end()) {
            if (fight.foes.size() >= kOpenFoes) {
                // the foe that's taken least makes room
                auto least = std::ranges::min_element(fight.foes, {}, &FoeTotal::taken);
                if (least->taken >= hit.amount) return;
                fight.foes.erase(least);
            }
            fight.foes.push_back({ hit.target, hit.targetName, 0.0, false });
            foe = std::prev(fight.foes.end());
        }
        foe->taken += hit.amount;
        foe->killed = foe->killed || hit.kill;
    }

    void History::Update(bool playerInCombat, const GameMoment& at, bool paused)
    {
        // DDA-45: the frame's time counts towards the open fight unless the game is paused. A long gap (a load, a stall)
        // counts as a quarter of a second at most.
        if (_open && !paused && _lastUpdate != TimePoint{} && at.now > _lastUpdate) {
            _openActive += (std::min)(std::chrono::duration<float>(at.now - _lastUpdate).count(), 0.25F);
        }
        _lastUpdate = at.now;
        if (playerInCombat) {
            if (!_open) {
                _open = Fight{ .startDays = at.days, .date = at.date, .place = at.place };
                _openStart = at.now;
                _openActive = _activeAtLast = 0.0F;
            }
            _lastActive = at.now;
            _activeAtLast = _openActive;
            return;
        }
        if (_open && at.now - _lastActive > kFightEnd) Close();
    }

    void History::Close()
    {
        auto fight = std::move(*_open);
        _open.reset();
        // combat that never came to blows
        if (!(fight.dealt > 0.0) && !(fight.taken > 0.0)) return;
        fight.seconds = Seconds(_openStart, _lastActive);
        fight.active = (std::min)(_activeAtLast, fight.seconds);
        std::ranges::sort(fight.foes, std::ranges::greater{}, &FoeTotal::taken);
        if (fight.foes.size() > kFightFoes) fight.foes.resize(kFightFoes);

        // DDA-36: a day's entry comes from its hits, and combat can begin before midnight with its first hit after.
        // The fight counts on its start day if that has an entry, or else on the first later day that does.
        const auto day = static_cast<std::int32_t>(std::floor(fight.startDays));
        auto counted = _days.end();
        for (auto it = _days.begin(); it != _days.end(); ++it) {
            if (it->day >= day && (counted == _days.end() || it->day < counted->day)) counted = it;
        }
        if (counted != _days.end()) ++counted->fights;
        if (fight.dealt > _records.mostDamageFight.value) _records.mostDamageFight = { fight.dealt, fight.place, {}, fight.date };
        if (fight.kills > _records.mostKillsFight.value) _records.mostKillsFight = { static_cast<double>(fight.kills), fight.place, {}, fight.date };
        if (fight.seconds > _records.longestFight.value) _records.longestFight = { fight.seconds, fight.place, {}, fight.date };
        if (const double dps = FightDps(fight); dps > _records.highestDps.value) _records.highestDps = { dps, fight.place, {}, fight.date };

        _fights.push_front(std::move(fight));
        while (_fights.size() > kMaxFights) _fights.pop_back();
        ++_closed;
    }

    DayTotals& History::Day(const GameMoment& at)
    {
        const auto index = static_cast<std::int32_t>(std::floor(at.days));
        if (auto it = std::ranges::find(_days, index, &DayTotals::day); it != _days.end()) return *it;
        // game time only goes forward within a save, so a new day is the newest
        _days.push_front(DayTotals{ .day = index, .date = at.date });
        while (_days.size() > kMaxDays) _days.pop_back();
        return _days.front();
    }

    FollowerTotals& History::Follower(std::uint32_t formId, const std::string& name, const GameMoment& at)
    {
        auto it = std::ranges::find(_followers, formId, &FollowerTotals::formId);
        if (it == _followers.end()) {
            if (_followers.size() >= kMaxFollowers) {
                _followers.erase(std::ranges::min_element(_followers, {}, &FollowerTotals::lastSeenDays));
            }
            _followers.push_back({ .formId = formId });
            it = std::prev(_followers.end());
        }
        if (!name.empty()) it->name = name;
        it->lastSeenDays = at.days;
        return *it;
    }

    RaceTotals& History::Race(std::uint32_t formId, const std::string& name, const GameMoment& at)
    {
        auto it = std::ranges::find(_races, formId, &RaceTotals::formId);
        if (it == _races.end()) {
            if (_races.size() >= kMaxRaces) {
                // the one fought longest ago makes room
                _races.erase(std::ranges::min_element(_races, {}, &RaceTotals::lastSeenDays));
            }
            _races.push_back({ .formId = formId });
            it = std::prev(_races.end());
        }
        if (!name.empty()) it->name = name;
        it->lastSeenDays = at.days;
        return *it;
    }

    ArmsTotals& History::Arms(std::uint32_t formId, const std::string& name)
    {
        auto it = std::ranges::find(_arsenal, formId, &ArmsTotals::formId);
        if (it == _arsenal.end()) {
            // full: the one that has done least makes room
            if (_arsenal.size() >= kMaxArms) _arsenal.erase(std::ranges::min_element(_arsenal, {}, &ArmsTotals::dealt));
            _arsenal.push_back({ .formId = formId });
            it = std::prev(_arsenal.end());
        }
        if (!name.empty()) it->name = name;
        return *it;
    }

    std::string History::LatestFightJson() const
    {
        return _fights.empty() ? std::string("null") : FightJson(_fights.front()).dump(-1, ' ', false, json::error_handler_t::replace);
    }

    std::string History::RacesJson(std::size_t limit) const
    {
        auto races = _races;
        std::ranges::sort(races, [](const RaceTotals& a, const RaceTotals& b) { return a.kills != b.kills ? a.kills > b.kills : a.dealt > b.dealt; });
        if (races.size() > limit) races.resize(limit);
        json rows = json::array();
        for (const auto& race : races) rows.push_back(RaceJson(race));
        return rows.dump(-1, ' ', false, json::error_handler_t::replace);
    }

    std::string History::Encode() const
    {
        json fights = json::array();
        for (const auto& fight : _fights) fights.push_back(FightJson(fight));
        json days = json::array();
        for (const auto& day : _days) days.push_back(DayJson(day));
        json followers = json::array();
        for (const auto& follower : _followers) followers.push_back(FollowerJson(follower));
        json races = json::array();
        for (const auto& race : _races) races.push_back(RaceJson(race));
        json arsenal = json::array();
        for (const auto& arms : _arsenal) arsenal.push_back(ArmsJson(arms));
        // "races" is new in 0.4.5, "arsenal", a fight's "active" and "highestDps" in 0.4.22; older builds skip them and
        // older saves load without them
        return json{ { "format", kFormat },
                     { "fights", std::move(fights) },
                     { "days", std::move(days) },
                     { "records", RecordsJson(_records) },
                     { "followers", std::move(followers) },
                     { "races", std::move(races) },
                     { "arsenal", std::move(arsenal) },
                     { "lifetime", LifetimeJson(_lifetime) } }
            .dump(-1, ' ', false, json::error_handler_t::replace);
    }

    bool History::Decode(std::string_view data)
    {
        Clear();
        const auto root = json::parse(data, nullptr, false);
        if (!root.is_object() || Number<int>(root, "format") != kFormat) return false;

        if (const auto it = root.find("fights"); it != root.end() && it->is_array()) {
            for (const auto& j : *it) {
                if (!j.is_object() || _fights.size() >= kMaxFights) continue;
                Fight fight{ .startDays = Number<double>(j, "startDays"),
                             .date = Text(j, "date"),
                             .place = Text(j, "place"),
                             .seconds = Number<float>(j, "seconds"),
                             .active = Number<float>(j, "active"),
                             .dealt = Number<double>(j, "dealt"),
                             .taken = Number<double>(j, "taken"),
                             .followerDealt = Number<double>(j, "followerDealt"),
                             .hits = Number<std::uint32_t>(j, "hits"),
                             .hitsTaken = Number<std::uint32_t>(j, "hitsTaken"),
                             .kills = Number<std::uint32_t>(j, "kills"),
                             .biggestHit = Number<float>(j, "biggestHit"),
                             .biggestHitTarget = Text(j, "biggestHitTarget"),
                             .biggestHitSource = Text(j, "biggestHitSource") };
                if (const auto foes = j.find("foes"); foes != j.end() && foes->is_array()) {
                    for (const auto& foe : *foes) {
                        if (foe.is_object() && fight.foes.size() < kFightFoes) {
                            fight.foes.push_back({ Number<std::uint32_t>(foe, "formId"), Text(foe, "name"), Number<double>(foe, "taken"), Flag(foe, "killed") });
                        }
                    }
                }
                _fights.push_back(std::move(fight));
            }
        }
        if (const auto it = root.find("days"); it != root.end() && it->is_array()) {
            for (const auto& j : *it) {
                if (!j.is_object() || _days.size() >= kMaxDays) continue;
                _days.push_back({ Number<std::int32_t>(j, "day"), Text(j, "date"), Number<double>(j, "dealt"), Number<double>(j, "taken"),
                                  Number<std::uint32_t>(j, "hits"), Number<std::uint32_t>(j, "kills"), Number<std::uint32_t>(j, "fights") });
            }
        }
        if (const auto it = root.find("records"); it != root.end() && it->is_object()) {
            _records = { ReadBest(it->value("biggestHit", json())), ReadBest(it->value("mostDamageFight", json())),
                         ReadBest(it->value("mostKillsFight", json())), ReadBest(it->value("longestFight", json())),
                         ReadBest(it->value("highestDps", json())) };
        }
        if (const auto it = root.find("followers"); it != root.end() && it->is_array()) {
            for (const auto& j : *it) {
                if (!j.is_object() || _followers.size() >= kMaxFollowers || !Number<std::uint32_t>(j, "formId")) continue;
                _followers.push_back({ Number<std::uint32_t>(j, "formId"), Text(j, "name"), Number<double>(j, "dealt"), Number<double>(j, "taken"),
                                       Number<std::uint32_t>(j, "hits"), Number<float>(j, "biggestHit"), Text(j, "biggestHitTarget"),
                                       Number<double>(j, "lastSeenDays") });
            }
        }
        if (const auto it = root.find("races"); it != root.end() && it->is_array()) {
            for (const auto& j : *it) {
                if (!j.is_object() || _races.size() >= kMaxRaces || !Number<std::uint32_t>(j, "formId")) continue;
                _races.push_back({ Number<std::uint32_t>(j, "formId"), Text(j, "name"), Number<std::uint32_t>(j, "kills"), Number<double>(j, "dealt"),
                                   Number<double>(j, "taken"), Number<std::uint32_t>(j, "hits"), Number<float>(j, "biggestHit"),
                                   Text(j, "firstKillDate"), Number<double>(j, "lastSeenDays") });
            }
        }
        if (const auto it = root.find("arsenal"); it != root.end() && it->is_array()) {
            for (const auto& j : *it) {
                if (!j.is_object() || _arsenal.size() >= kMaxArms || !Number<std::uint32_t>(j, "formId")) continue;
                _arsenal.push_back({ Number<std::uint32_t>(j, "formId"), Text(j, "name"), Number<double>(j, "dealt"), Number<std::uint32_t>(j, "hits"),
                                     Number<std::uint32_t>(j, "kills"), Number<float>(j, "biggestHit") });
            }
        }
        if (const auto it = root.find("lifetime"); it != root.end() && it->is_object()) {
            _lifetime = { Number<double>(*it, "dealt"), Number<double>(*it, "taken"), Number<std::uint64_t>(*it, "hits"),
                          Number<std::uint64_t>(*it, "kills") };
        }
        return true;
    }

    std::string History::SnapshotJson(const StatTotals& session, TimePoint now) const
    {
        json open = nullptr;
        if (_open) {
            auto fight = *_open;
            fight.seconds = Seconds(_openStart, now);
            fight.active = (std::min)(_openActive, fight.seconds);
            std::ranges::sort(fight.foes, std::ranges::greater{}, &FoeTotal::taken);
            if (fight.foes.size() > kFightFoes) fight.foes.resize(kFightFoes);
            open = FightJson(fight);
        }
        json fights = json::array();
        for (const auto& fight : _fights) fights.push_back(FightJson(fight));
        json days = json::array();
        for (const auto& day : _days) days.push_back(DayJson(day));
        auto followers = _followers;
        std::ranges::sort(followers, std::ranges::greater{}, &FollowerTotals::dealt);
        json followerRows = json::array();
        for (const auto& follower : followers) followerRows.push_back(FollowerJson(follower));
        // DDA-43: the Foes page, most kills first; the first kill's date as "date", so it's written in the tab's language
        auto races = _races;
        std::ranges::sort(races, [](const RaceTotals& a, const RaceTotals& b) { return a.kills != b.kills ? a.kills > b.kills : a.dealt > b.dealt; });
        json raceRows = json::array();
        for (const auto& race : races) {
            raceRows.push_back({ { "name", race.name }, { "kills", race.kills }, { "dealt", race.dealt }, { "taken", race.taken },
                                 { "hits", race.hits }, { "biggestHit", race.biggestHit }, { "date", race.firstKillDate } });
        }
        // DDA-46: the Arsenal page, most damage first
        auto arsenal = _arsenal;
        std::ranges::sort(arsenal, std::ranges::greater{}, &ArmsTotals::dealt);
        json armsRows = json::array();
        for (const auto& arms : arsenal) armsRows.push_back(ArmsJson(arms));
        return json{ { "session",
                       { { "dealt", session.dealt },
                         { "taken", session.taken },
                         { "hits", session.hits },
                         { "hitsTaken", session.hitsTaken },
                         { "kills", session.kills },
                         { "biggestHit", session.biggestHit },
                         { "biggestHitTarget", session.biggestHitTarget },
                         { "biggestHitSource", session.biggestHitSource } } },
                     { "open", std::move(open) },
                     { "fights", std::move(fights) },
                     { "days", std::move(days) },
                     { "records", RecordsJson(_records) },
                     { "followers", std::move(followerRows) },
                     { "races", std::move(raceRows) },
                     { "arsenal", std::move(armsRows) },
                     { "lifetime", LifetimeJson(_lifetime) } }
            .dump(-1, ' ', false, json::error_handler_t::replace);
    }

    void History::Clear() noexcept
    {
        _open.reset();
        _fights.clear();
        _days.clear();
        _records = {};
        _followers.clear();
        _races.clear();
        _arsenal.clear();
        _lifetime = {};
        _openActive = _activeAtLast = 0.0F;
        _lastUpdate = {};
    }
}
