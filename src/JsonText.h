#pragma once
// DHUB-195: one field from a small, flat JSON payload the page sends (src/JsonText.cpp). Any thread.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace DovahHub::JsonText
{
    // Where a field's value starts: just past the colon after the key, or npos. Never inside a string value.
    std::size_t FindJsonFieldValue(const std::string& text, std::string_view field);
    // A string field, unescaped (\uXXXX included); "" when missing or not a string.
    std::string ExtractJsonStringField(const char* payload, std::string_view field);
    // A number field; nullopt when missing, null, not a number, or not finite.
    std::optional<double> ExtractJsonNumberField(const char* payload, std::string_view field);
    // A boolean field; a_default unless it is literally true or false.
    bool ExtractJsonBoolField(const char* payload, std::string_view field, bool a_default);
}
