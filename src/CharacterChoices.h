#pragma once
#include "third_party/nlohmann/json.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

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
    State parsed{wardrobe.dump(), data["ranks"].get<std::string>()};
    if (parsed.ranks.find('\0') != std::string::npos) return false;
    output = std::move(parsed);
    return true;
}
inline std::optional<std::string> Encode(const State& state) {
    const auto wardrobe = nlohmann::json::parse(state.wardrobe, nullptr, false);
    if (!wardrobe.is_object()) return std::nullopt;
    auto text = nlohmann::json{{"wardrobe", wardrobe}, {"ranks", state.ranks}}.dump();
    State checked;
    if (!Decode(text, 1, checked)) return std::nullopt;
    return text;
}
}
