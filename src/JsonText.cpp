#include "pch.h"
#include "JsonText.h"
#include "JsonField.h"

#include <charconv>
#include <cmath>

// DHUB-195: moved from main.cpp's hub/Common.inc as they were: one field from a small, flat JSON payload the page
// sends, read without parsing the whole of it.
namespace DovahHub::JsonText
{
    // Where a field's value starts in a small, flat inbound JSON payload: just past the colon after the key, or npos.
    // DHUB-171: JsonField.h, which never takes text inside a string value for a key.
    std::size_t FindJsonFieldValue(const std::string& text, std::string_view field)
    {
        const auto at = DovahHub::JsonField::FindValue(text, field);
        return at == std::string_view::npos ? std::string::npos : at;
    }

    // One string field from a small, flat inbound JSON payload (e.g. {"id":"Inigo.esp|000B6D09"}).
    // Not a general parser, only the shapes our listeners send. Non-strings read as empty.
    std::string ExtractJsonStringField(const char* payload, std::string_view field)
    {
        if (!payload) {
            return {};
        }

        const std::string text(payload);
        auto pos = FindJsonFieldValue(text, field);
        if (pos == std::string::npos || pos >= text.size() || text[pos] != '"') {
            return {};
        }
        ++pos;

        const auto appendUtf8 = [](std::string& out, std::uint32_t cp) {
            if (cp < 0x80) {
                out.push_back(static_cast<char>(cp));
            } else if (cp < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        };
        const auto readHex4 = [&text](std::size_t at, std::uint32_t& out) {
            if (at + 4 > text.size()) {
                return false;
            }
            const auto result = std::from_chars(text.data() + at, text.data() + at + 4, out, 16);
            return result.ec == std::errc{} && result.ptr == text.data() + at + 4;
        };

        std::string result;
        while (pos < text.size() && text[pos] != '"') {
            if (text[pos] != '\\' || pos + 1 >= text.size()) {
                result.push_back(text[pos++]);
                continue;
            }
            const char escape = text[pos + 1];
            pos += 2;
            switch (escape) {
            case 'n': result.push_back('\n'); break;
            case 't': result.push_back('\t'); break;
            case 'r': result.push_back('\r'); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'u': {
                std::uint32_t cp = 0;
                if (!readHex4(pos, cp)) {
                    break;
                }
                pos += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= text.size() && text[pos] == '\\' && text[pos + 1] == 'u') {
                    std::uint32_t low = 0;
                    if (readHex4(pos + 2, low) && low >= 0xDC00 && low <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        pos += 6;
                    }
                }
                appendUtf8(result, cp);
                break;
            }
            default: result.push_back(escape); break; // \" \\ \/ and anything else literal
            }
        }
        return result;
    }

    // One numeric field from the same payload shape. nullopt if missing, null or unparseable;
    // callers treat that as "not provided".
    std::optional<double> ExtractJsonNumberField(const char* payload, std::string_view field)
    {
        if (!payload) {
            return std::nullopt;
        }

        const std::string text(payload);
        const auto pos = FindJsonFieldValue(text, field);
        if (pos == std::string::npos) {
            return std::nullopt;
        }

        double value = 0.0;
        const auto* begin = text.data() + pos;
        const auto* end = text.data() + text.size();
        const auto result = std::from_chars(begin, end, value);
        // DHUB-191: from_chars also reads "nan" and "inf", which aren't JSON; those are "not provided" too.
        if (result.ec != std::errc{} || !std::isfinite(value)) {
            return std::nullopt;
        }
        return value;
    }

    // Extracts one boolean field's value the same way. Returns a_default if
    // the field is missing or not literally `true`/`false`.
    bool ExtractJsonBoolField(const char* payload, std::string_view field, bool a_default)
    {
        if (!payload) {
            return a_default;
        }

        const std::string text(payload);
        const auto pos = FindJsonFieldValue(text, field);
        if (pos == std::string::npos) {
            return a_default;
        }

        if (text.compare(pos, 4, "true") == 0) {
            return true;
        }
        if (text.compare(pos, 5, "false") == 0) {
            return false;
        }
        return a_default;
    }
}
