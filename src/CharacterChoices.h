#pragma once
#include "third_party/nlohmann/json.hpp"
#include "JsonRead.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::CharacterChoices {
inline constexpr std::size_t MaxBytes = 4 * 1024 * 1024;
struct State { std::string wardrobe = "{}"; std::string ranks; };
inline bool Decode(std::string_view text, std::uint32_t version, State& output) {
    if (version != 1 || text.size() > MaxBytes) return false;
    const auto data = nlohmann::json::parse(text, nullptr, false);
    if (!data.is_object() || !data.contains("wardrobe") || !data["wardrobe"].is_object() ||
        !data.contains("ranks") || !data["ranks"].is_string()) return false;
    const auto& wardrobe = data["wardrobe"];
    for (const auto* field : {"assignments", "situations", "wigs", "hair"})
        if (wardrobe.contains(field) && !wardrobe[field].is_object()) return false;
    if (wardrobe.contains("outfits") && !wardrobe["outfits"].is_array()) return false;
    State parsed{wardrobe.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), data["ranks"].get<std::string>()};
    if (parsed.ranks.find('\0') != std::string::npos) return false;
    output = std::move(parsed);
    return true;
}
// Older shared choices (wardrobe.json, ranks.txt) brought into a save that may already have its own.
// The save's own choices win: a person it already has an outfit, situation, wig, hair colour or rank
// for keeps them. A legacy outfit identical to one in the save (same name and items) is that outfit;
// any other gets a new id after the save's, and the people added are pointed at the new ids. So a
// second import adds nothing.
struct Merged { State state; int outfits = 0; int people = 0; int ranks = 0; };
inline Merged MergeLegacy(const State& save, const State& legacy) {
    using Json = nlohmann::json;
    Merged out;
    auto wardrobe = Json::parse(save.wardrobe, nullptr, false);
    if (!wardrobe.is_object()) wardrobe = Json::object();
    out.state = {wardrobe.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), save.ranks};
    const auto older = Json::parse(legacy.wardrobe, nullptr, false);
    std::set<std::string> added;
    if (older.is_object()) {
        if (!wardrobe.contains("outfits") || !wardrobe["outfits"].is_array()) wardrobe["outfits"] = Json::array();
        int next = DovahHub::JsonRead::Value(wardrobe, "nextId", 1);
        for (const auto& outfit : wardrobe["outfits"])
            if (outfit.is_object() && DovahHub::JsonRead::Value(outfit, "id", 0) >= next) next = DovahHub::JsonRead::Value(outfit, "id", 0) + 1;
        std::map<int, int> ids;  // legacy outfit id -> its id in the save
        for (const auto& outfit : DovahHub::JsonRead::Value(older, "outfits", Json::array())) {
            if (!outfit.is_object() || DovahHub::JsonRead::Value(outfit, "id", 0) <= 0) continue;
            const auto same = std::find_if(wardrobe["outfits"].begin(), wardrobe["outfits"].end(), [&](const Json& mine) {
                return mine.is_object() && DovahHub::JsonRead::Value(mine, "name", std::string()) == DovahHub::JsonRead::Value(outfit, "name", std::string()) &&
                       DovahHub::JsonRead::Value(mine, "items", Json::array()) == DovahHub::JsonRead::Value(outfit, "items", Json::array());
            });
            if (same != wardrobe["outfits"].end()) { ids[DovahHub::JsonRead::Value(outfit, "id", 0)] = same->value("id", 0); continue; }
            auto copy = outfit;
            copy["id"] = next;
            ids[DovahHub::JsonRead::Value(outfit, "id", 0)] = next++;
            wardrobe["outfits"].push_back(std::move(copy));
            ++out.outfits;
        }
        wardrobe["nextId"] = next;
        // Own outfit (0) and "their own" (-1) stay as they are; an unknown id becomes "their usual" (0).
        const auto mapped = [&](const Json& id) -> Json {
            if (!id.is_number_integer() || id.get<int>() <= 0) return id;
            const auto it = ids.find(id.get<int>());
            return it != ids.end() ? Json(it->second) : Json(0);
        };
        for (const char* field : {"assignments", "situations", "wigs", "hair"}) {
            const auto from = older.find(field);
            if (from == older.end() || !from->is_object()) continue;
            if (!wardrobe.contains(field) || !wardrobe[field].is_object()) wardrobe[field] = Json::object();
            for (const auto& [person, value] : from->items()) {
                if (wardrobe[field].contains(person)) continue;
                if (std::string_view(field) == "assignments") {
                    wardrobe[field][person] = mapped(value);
                } else if (std::string_view(field) == "situations") {
                    if (!value.is_object()) continue;
                    Json slots = Json::object();
                    for (const auto& [slot, id] : value.items()) slots[slot] = mapped(id);
                    wardrobe[field][person] = std::move(slots);
                } else {
                    wardrobe[field][person] = value;
                }
                added.insert(person);
            }
        }
    }
    // Ranks: custom ranks the save lacks are appended; a person keeps the save's line when it has one.
    const auto lines = [](const std::string& text) {
        std::vector<std::string> list;
        std::size_t start = 0;
        while (start < text.size()) {
            auto end = text.find('\n', start);
            if (end == std::string::npos) end = text.size();
            auto line = text.substr(start, end - start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) list.push_back(std::move(line));
            start = end + 1;
        }
        return list;
    };
    const auto keyOf = [](const std::string& line) {
        const auto tab = line.find('\t');
        const auto head = line.substr(0, tab);
        return head == "#rank" ? head + "\t" + line.substr(tab + 1, line.find('\t', tab + 1) - tab - 1) : head;
    };
    std::set<std::string> keys;
    for (const auto& line : lines(save.ranks)) keys.insert(keyOf(line));
    std::string ranks = save.ranks;
    if (!ranks.empty() && ranks.back() != '\n') ranks += '\n';
    for (const auto& line : lines(legacy.ranks)) {
        if (line.find('\t') == std::string::npos || !keys.insert(keyOf(line)).second) continue;
        ranks += line + '\n';
        if (line.starts_with("#rank\t")) ++out.ranks; else added.insert(line.substr(0, line.find('\t')));
    }
    out.people = static_cast<int>(added.size());
    out.state = {wardrobe.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), ranks};
    return out;
}

inline std::optional<std::string> Encode(const State& state) {
    const auto wardrobe = nlohmann::json::parse(state.wardrobe, nullptr, false);
    if (!wardrobe.is_object()) return std::nullopt;
    auto text = nlohmann::json{{"wardrobe", wardrobe}, {"ranks", state.ranks}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    State checked;
    if (!Decode(text, 1, checked)) return std::nullopt;
    return text;
}
// What a co-save writes: the current choices, or, when they can't be encoded, the last record that
// could be (read from this save or written by the last save), so one bad edit never drops them all.
struct Record { std::string bytes; bool fresh = false; };
inline std::optional<Record> RecordToWrite(const State& state, std::string& lastGood) {
    if (auto text = Encode(state)) { lastGood = *text; return Record{std::move(*text), true}; }
    if (lastGood.empty()) return std::nullopt;
    return Record{lastGood, false};
}
}
