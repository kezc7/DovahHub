#pragma once
// DHUB-97: a sibling's answer to onRequest("mapLayer", ...), checked before the page sees it: pins with world positions,
// a title, an icon from DovahHub's fixed set and an optional tab to open; lines of points with a style. Anything out of
// shape is left out, and the counts are capped. Pure, so tests/atlas-state.cpp checks it with a fake provider's answers.
#include "third_party/nlohmann/json.hpp"
#include "JsonRead.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>

namespace DovahHub::MapLayers
{
    inline constexpr std::size_t kMaxPins = 500, kMaxLines = 100, kMaxPoints = 500;
    inline constexpr std::array<std::string_view, 9> kIcons = { "horse", "chest", "home", "camp", "flag", "person", "trophy", "star", "dot" };

    inline bool Finite(const nlohmann::json& a_value)
    {
        return a_value.is_number() && std::isfinite(a_value.get<double>()) && std::abs(a_value.get<double>()) < 1e7;
    }

    inline bool IsTabId(std::string_view a_text)
    {
        return !a_text.empty() && a_text.size() <= 40 &&
               std::all_of(a_text.begin(), a_text.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
    }

    // {"pins":[{x,y,title,icon,open?}],"lines":[{points:[[x,y]...],style}]}, or empty arrays for a reply that isn't one.
    inline nlohmann::json Clean(const nlohmann::json& a_reply)
    {
        nlohmann::json pins = nlohmann::json::array(), lines = nlohmann::json::array();
        if (a_reply.is_object()) {
            for (const auto& pin : DovahHub::JsonRead::Value(a_reply, "pins", nlohmann::json::array())) {
                if (pins.size() >= kMaxPins) break;
                if (!pin.is_object() || !pin.contains("x") || !pin.contains("y") || !Finite(pin["x"]) || !Finite(pin["y"])) continue;
                auto title = DovahHub::JsonRead::Value(pin, "title", std::string());
                if (title.size() > 80) title.resize(80);
                auto icon = DovahHub::JsonRead::Value(pin, "icon", std::string("dot"));
                if (std::find(kIcons.begin(), kIcons.end(), icon) == kIcons.end()) icon = "dot";
                nlohmann::json out{ { "x", pin["x"].get<double>() }, { "y", pin["y"].get<double>() }, { "title", title }, { "icon", icon } };
                const auto open = DovahHub::JsonRead::Value(pin, "open", std::string());
                if (IsTabId(open)) out["open"] = open;
                pins.push_back(std::move(out));
            }
            for (const auto& line : DovahHub::JsonRead::Value(a_reply, "lines", nlohmann::json::array())) {
                if (lines.size() >= kMaxLines) break;
                if (!line.is_object() || !line.contains("points") || !line["points"].is_array()) continue;
                nlohmann::json points = nlohmann::json::array();
                for (const auto& point : line["points"]) {
                    if (points.size() >= kMaxPoints) break;
                    if (point.is_array() && point.size() == 2 && Finite(point[0]) && Finite(point[1])) points.push_back({ point[0].get<double>(), point[1].get<double>() });
                }
                if (points.size() < 2) continue;
                lines.push_back({ { "points", std::move(points) }, { "style", DovahHub::JsonRead::Value(line, "style", std::string()) == "route" ? "route" : "link" } });
            }
        }
        return { { "pins", std::move(pins) }, { "lines", std::move(lines) } };
    }
}
