#include <cstdint>
#include <filesystem>
#include <format>
#include <string>

#include "Harness.h"
#include "core/ArmsStore.h"
#include "core/CoSaveLimits.h"
#include "core/PathText.h"
#include "core/heraldry/Drawn.h"
#include "core/heraldry/Generator.h"

using namespace dovah;
using namespace dovah::heraldry;

// DHR-73: a co-save record longer than any this mod writes is damaged and skipped, never read into memory
TEST("co-save: a record's length is refused only past the limit, which no real record comes near")
{
    CHECK(cosave::Fits(0) && cosave::Fits(4096) && cosave::Fits(cosave::kMaxRecordBytes));
    CHECK(!cosave::Fits(cosave::kMaxRecordBytes + 1) && !cosave::Fits(0xFFFFFFFFu));
    // the largest record there is: the arms of 4096 actors, every one a fully painted shield (the biggest arms)
    Arms painted;
    painted.shape = Shape::Heater;
    painted.tinctures = { Tincture::Azure };
    painted.paint.resize(kPaintBytes);
    for (int i = 0; i < kDrawnSide * kDrawnSide; ++i) SetPaintCell(painted.paint, i, 1 + i % 7);
    Normalise(painted);
    ArmsStore store;
    store.Set("player", painted);
    for (std::uint32_t i = 0; i < 4096; ++i) store.Set(std::format("Skyrim.esm|0x{:X}", 0x10000 + i), painted);
    const auto bytes = store.Write();
    CHECK(store.Size() == 4097);
    CHECK(bytes.size() * 4 < cosave::kMaxRecordBytes);  // a quarter of the limit, at the very most
}

// DHR-74: paths in another script than the system's code page are logged as UTF-8, never through path::string()
TEST("paths: a game or Documents folder in another script is written as UTF-8 and never throws")
{
    // a game folder named Igry in Cyrillic (escaped, so this file stays ASCII); DHR-76: no drive, no machine's path
    const std::filesystem::path cyrillic(L"\u0418\u0433\u0440\u044b\\Skyrim\\Data");
    CHECK(PathText(cyrillic) == "\xD0\x98\xD0\xB3\xD1\x80\xD1\x8B\\Skyrim\\Data");
    // a user name in Japanese, with its Documents folder
    const std::filesystem::path japanese(L"\u5c71\u7530\\Documents\\My Games");
    CHECK(PathText(japanese) == "\xE5\xB1\xB1\xE7\x94\xB0\\Documents\\My Games");
    CHECK(PathText(std::filesystem::path("Data/SKSE/Plugins")) == "Data/SKSE/Plugins");
    // even a path no text can hold (a lone UTF-16 surrogate) gives text, not an exception
    std::wstring broken = L"Data\\";
    broken += static_cast<wchar_t>(0xD800);
    broken += L"\\Skyrim";
    CHECK(PathText(std::filesystem::path(broken)) == "Data\\?\\Skyrim");
}
