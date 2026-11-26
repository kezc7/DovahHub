#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "ScriptChunks.h"
#include "third_party/nlohmann/json.hpp"
#include <string>
using namespace DovahHub::ScriptChunks;

namespace
{
    // The part's text, read back from its string literal (the escapes are JSON's too).
    std::string PartText(const std::string& a_part, std::uint64_t a_id, std::size_t a_index, std::size_t a_count)
    {
        const auto head = "window.dovahhubChunk&&window.dovahhubChunk(" + std::to_string(a_id) + "," + std::to_string(a_index) + "," + std::to_string(a_count) + ",";
        CHECK(a_part.starts_with(head) && a_part.ends_with(");"));
        const auto literal = a_part.substr(head.size(), a_part.size() - head.size() - 2);
        const auto parsed = nlohmann::json::parse(literal, nullptr, false);
        CHECK(parsed.is_string());
        return parsed.get<std::string>();
    }

    std::string Joined(const std::vector<std::string>& a_parts, std::uint64_t a_id)
    {
        std::string out;
        for (std::size_t i = 0; i < a_parts.size(); ++i) out += PartText(a_parts[i], a_id, i, a_parts.size());
        return out;
    }
}

int main()
{
    // Small scripts go as they are.
    const std::string small = "window.dovahhubSetPlayer({\"name\":\"Cerberus\"});";
    CHECK(Split(small, 1) == std::vector<std::string>{ small });

    // API review M2: a late-game People list (well over 64 KB) goes in parts, each far under the size Magelight dropped,
    // and the parts put back together are the script exactly.
    std::string people = "window.dovahhubSetPeople({\"people\":[";
    for (int i = 0; i < 900; ++i) {
        people += "{\"id\":\"p" + std::to_string(i) + "\",\"name\":\"Lydia \\\"the\\\" Housecarl\",\"race\":\"Nord\",\"location\":\"Breezehome\\\\Whiterun\",\"note\":\"line\\nbreak\"},";
    }
    people += "{}]});";
    CHECK(people.size() > 100 * 1024);
    const auto parts = Split(people, 42);
    CHECK(parts.size() > 1);
    for (const auto& part : parts) CHECK(part.size() <= kMaxPartScript);
    CHECK(Joined(parts, 42) == people);

    // Escaping can grow a slice several times (quotes, backslashes, control characters): parts still stay in bounds.
    std::string heavy(80 * 1024, '"');
    for (std::size_t i = 0; i < heavy.size(); i += 3) heavy[i] = '\x01';
    const auto heavyParts = Split(heavy, 7);
    for (const auto& part : heavyParts) CHECK(part.size() <= kMaxPartScript);
    CHECK(Joined(heavyParts, 7) == heavy);

    // UTF-8 is never cut inside a character; what arrives is the same text.
    std::string accents;
    while (accents.size() < 50 * 1024) accents += "Ysolda \xC3\xA9 \xE2\x80\x94 \xF0\x9F\x90\x89 ";
    const auto accentParts = Split(accents, 9);
    CHECK(accentParts.size() > 1 && Joined(accentParts, 9) == accents);
    for (const auto& part : accentParts) {
        for (const char c : part) CHECK(static_cast<unsigned char>(c) < 0x80);  // plain ASCII, as every page script is
    }
    std::cout << "PASS script chunks: small scripts as they are; big ones in parts under the limit, escaping included, never cutting a character, put back together exactly\n";
    return 0;
}
