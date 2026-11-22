// Game text as a JavaScript string literal (JsEscape.h): always plain ASCII, so no plugin's name can
// make a page script invalid UTF-8. Windows-1252 bytes are read as Windows-1252; valid UTF-8 as UTF-8.
#include "JsEscape.h"

#include <iostream>
#include <stdexcept>
#include <string>

using DovahHub::JsEscape::EscapeJavaScriptString;

namespace
{
    int g_checks = 0;
    void Check(bool a_ok, const char* a_label)
    {
        if (!a_ok) {
            throw std::runtime_error(a_label);
        }
        ++g_checks;
    }
    bool Ascii(const std::string& a_text)
    {
        for (const char c : a_text) {
            if (static_cast<unsigned char>(c) >= 0x80) {
                return false;
            }
        }
        return true;
    }
}

int main()
{
    try {
        Check(EscapeJavaScriptString("Iron Sword") == "\"Iron Sword\"", "plain text");
        Check(EscapeJavaScriptString("Say \"hi\"\\") == "\"Say \\\"hi\\\"\\\\\"", "quotes and backslashes");
        Check(EscapeJavaScriptString("a\nb\tc") == "\"a\\nb\\tc\"", "control characters");
        Check(EscapeJavaScriptString(std::string("x\x01y", 3)) == "\"x\\u0001y\"", "other control characters");
        // UTF-8: escaped, not passed through.
        Check(EscapeJavaScriptString("Caf\xC3\xA9") == "\"Caf\\u00e9\"", "UTF-8 e-acute");
        Check(EscapeJavaScriptString("\xE2\x80\x94") == "\"\\u2014\"", "UTF-8 em dash");
        Check(EscapeJavaScriptString("\xE2\x80\xA8") == "\"\\u2028\"", "line separator escaped");
        Check(EscapeJavaScriptString("\xF0\x9F\x90\x89") == "\"\\ud83d\\udc09\"", "above U+FFFF as a surrogate pair");
        Check(EscapeJavaScriptString("\xE9\xBE\x8D") == "\"\\u9f8d\"", "CJK");
        // Windows-1252, as many plugins store their names: one byte per letter.
        Check(EscapeJavaScriptString("Caf\xE9") == "\"Caf\\u00e9\"", "Windows-1252 e-acute");
        Check(EscapeJavaScriptString("\x93Quoted\x94") == "\"\\u201cQuoted\\u201d\"", "Windows-1252 curly quotes");
        Check(EscapeJavaScriptString("\x80 5") == "\"\\u20ac 5\"", "Windows-1252 euro");
        Check(EscapeJavaScriptString("Dag\xF8th") == "\"Dag\\u00f8th\"", "Windows-1252 o-slash next to ASCII");
        // Broken or overlong UTF-8 is never passed on.
        Check(Ascii(EscapeJavaScriptString("\xC3")) && Ascii(EscapeJavaScriptString("\xE2\x80")) && Ascii(EscapeJavaScriptString("\xC0\xAF")) &&
              Ascii(EscapeJavaScriptString("\xED\xA0\x80")) && Ascii(EscapeJavaScriptString("\xF4\x90\x80\x80")), "broken sequences come out ASCII");
        Check(EscapeJavaScriptString("\xC0\xAF") == "\"\\u00c0\\u00af\"", "an overlong sequence is read as Windows-1252");
        // DHUB-151: 0xF5..0xFF never start UTF-8. Followed by two bytes in 0x80..0xBF (Windows-1252 quotes, dashes,
        // the ellipsis, a no-break space) they are three Windows-1252 letters, not one wrong character.
        Check(EscapeJavaScriptString("\xF8\x93\x94") == "\"\\u00f8\\u201c\\u201d\"", "o-slash then curly quotes");
        Check(EscapeJavaScriptString("\xFC\x85\xA0") == "\"\\u00fc\\u2026\\u00a0\"", "u-umlaut, ellipsis, no-break space");
        Check(EscapeJavaScriptString("\xFF\x96\x97") == "\"\\u00ff\\u2013\\u2014\"", "y-umlaut, en and em dash");
        Check(EscapeJavaScriptString("\xF5\xAB\xBB") == "\"\\u00f5\\u00ab\\u00bb\"", "o-tilde, guillemets");
        Check(EscapeJavaScriptString("\xEF\xBF\xBD") == "\"\\ufffd\"", "0xEF still starts three bytes");
        std::string every;
        for (int byte = 1; byte < 256; ++byte) {
            every.push_back(static_cast<char>(byte));
        }
        Check(Ascii(EscapeJavaScriptString(every)), "every byte value comes out ASCII");
    } catch (const std::exception& error) {
        std::cerr << "FAIL js escape: " << error.what() << '\n';
        return 1;
    }
    std::cout << "PASS js escape: " << g_checks << " checks (ASCII out; UTF-8 and Windows-1252 in)\n";
    return 0;
}
