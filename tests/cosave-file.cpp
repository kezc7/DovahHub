// DHUB-213 (merge cut 1): a save made before the merge keeps DovahDamage's records in its own chunk of the .skse file,
// and DovahHub reads it out of the file (src/CosaveFile.h). Synthetic files only: a real save is never committed.
#include "CosaveFile.h"

#include <cstdio>
#include <cstdlib>
#include <string>

static int g_failed = 0;
static void Check(bool a_ok, const char* a_what)
{
    if (!a_ok) {
        std::printf("FAIL %s\n", a_what);
        ++g_failed;
    }
}

static void U32(std::string& a_out, std::uint32_t a_value)
{
    for (int i = 0; i < 4; ++i) a_out.push_back(static_cast<char>((a_value >> (8 * i)) & 0xFF));
}

struct Plugin
{
    std::uint32_t id;
    std::vector<DovahHub::CosaveFile::Chunk> chunks;
};

static std::string File(const std::vector<Plugin>& a_plugins, std::uint32_t a_format = 2)
{
    std::string out;
    U32(out, 'SKSE');
    U32(out, a_format);
    U32(out, 0x02020006);
    U32(out, 0x01064920);
    U32(out, static_cast<std::uint32_t>(a_plugins.size()));
    for (const auto& plugin : a_plugins) {
        std::string body;
        for (const auto& chunk : plugin.chunks) {
            U32(body, chunk.type);
            U32(body, chunk.version);
            U32(body, static_cast<std::uint32_t>(chunk.bytes.size()));
            body += chunk.bytes;
        }
        U32(out, plugin.id);
        U32(out, static_cast<std::uint32_t>(plugin.chunks.size()));
        U32(out, static_cast<std::uint32_t>(body.size()));
        out += body;
    }
    return out;
}

int main()
{
    using namespace DovahHub::CosaveFile;
    const std::string history = std::string("\x05\x00\x00\x00", 4) + "{\"a\"}";
    const auto save = File({ { 'WYFR', { { 'SETT', 3, "settings" }, { 'BOOK', 1, std::string("\0\1\2", 3) } } },
                             { 'DDMG', { { 'HIST', 1, history } } },
                             { 'OTHR', {} } });

    {
        const auto r = Chunks(save, 'DDMG');
        Check(r.status == Status::Found && r.plugins == 3, "DovahDamage's plugin is found among three");
        Check(r.chunks.size() == 1 && r.chunks[0].type == 'HIST' && r.chunks[0].version == 1 && r.chunks[0].bytes == history,
              "its HIST chunk comes back whole");
        Reader reader{ r.chunks[0].bytes };
        std::uint32_t size = 0;
        Check(reader.Read(&size, 4) == 4 && size == 5, "the Reader reads as ReadRecordData does");
        char text[16]{};
        Check(reader.Read(text, 16) == 5 && std::string(text) == "{\"a\"}" && reader.Read(text, 1) == 0, "and stops at the chunk's end");
    }
    Check(Chunks(save, 'WYFR').chunks.size() == 2, "another plugin's chunks are its own");
    {
        const auto r = Chunks(save, 'NONE');
        Check(r.status == Status::Absent && r.chunks.empty(), "a save without the plugin is Absent");
    }
    Check(Chunks(File({ { 'DDMG', {} } }), 'DDMG').status == Status::Found, "a plugin with no chunks is Found, empty");
    Check(Chunks(File({}, 1), 'DDMG').status == Status::Absent, "format 1 is read");

    // what doesn't add up is Malformed, never a crash or a half-read
    Check(Chunks("", 'DDMG').status == Status::Malformed, "an empty file");
    Check(Chunks(save.substr(0, 19), 'DDMG').status == Status::Malformed, "a cut-short header");
    {
        auto wrong = save;
        wrong[0] = 'X';
        Check(Chunks(wrong, 'DDMG').status == Status::Malformed, "a file that isn't a co-save");
    }
    Check(Chunks(File({}, 3), 'DDMG').status == Status::Malformed, "a format SKSE hasn't written");
    for (std::size_t cut = 20; cut < save.size(); cut += 3) {
        if (Chunks(save.substr(0, cut), 'DDMG').status != Status::Malformed) {
            Check(false, "a file cut anywhere is Malformed");
            break;
        }
    }
    Check(Chunks(save + "x", 'DDMG').status == Status::Malformed, "bytes after the last plugin");
    {
        auto wrong = save;
        wrong[16] = 4;  // four plugins said, three there
        Check(Chunks(wrong, 'DDMG').status == Status::Malformed, "a plugin count too high");
    }
    {
        // the first plugin's length is one short of its chunks
        auto wrong = save;
        wrong[28] = static_cast<char>(wrong[28] - 1);
        Check(Chunks(wrong, 'DDMG').status == Status::Malformed, "a plugin length that doesn't match its chunks");
    }
    Check(ReadFile("build/no-such-save.skse", 'DDMG').status == Status::Missing, "no file is Missing");

    // where the file is
    Check(SavePath("C:/My Games/Skyrim Special Edition", "Saves\\", "Save 12 - Ysolda.ess").filename() == "Save 12 - Ysolda.skse",
          "the .ess becomes .skse");
    Check(SavePath("G", "Saves\\", "quicksave").filename() == "quicksave.skse", "a name without .ess gets .skse");
    Check(SavePath("G", "Saves\\", "Q.ESS").filename() == "Q.skse", "the .ess is matched in any case");
    Check(SavePath("G", "", "q").parent_path().filename() == "Saves", "no sLocalSavePath means Saves");
    Check(SavePath("G", "Saves\\Profile1\\", "q").parent_path().filename() == "Profile1", "a profile folder is kept");
    Check(Name('DDMG') == "DDMG" && Name(0x41000001) == "A???", "IDs read as SKSE writes them");

    if (g_failed) {
        return EXIT_FAILURE;
    }
    std::printf("PASS cosave file: a pre-merge save's DovahDamage chunk found and read; short, long and wrong files are Malformed\n");
    return EXIT_SUCCESS;
}
