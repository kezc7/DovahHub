// Scrapbook: frame shrink and JPEG writer, on a made-up frame.
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "ScrapbookImage.h"
#include <cstdio>
#include <iostream>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
using namespace DovahHub::Scrapbook;

int main(int argc, char** argv)
{
    // 3440x1440 BGRA, left half red and right half blue, 16 bytes of row padding.
    Frame frame;
    frame.width = 3440; frame.height = 1440; frame.pitch = 3440 * 4 + 16; frame.order = Frame::Order::BGRA;
    frame.pixels.assign(static_cast<std::size_t>(frame.pitch) * frame.height, 0);
    for (std::uint32_t y = 0; y < frame.height; ++y)
        for (std::uint32_t x = 0; x < frame.width; ++x) {
            auto* p = frame.pixels.data() + static_cast<std::size_t>(y) * frame.pitch + x * 4;
            if (x < frame.width / 2) { p[2] = 200; } else { p[0] = 200; }
            p[3] = 255;
        }
    std::uint32_t w = 0, h = 0;
    const auto bgr = Shrink(frame, 1280, w, h);
    CHECK(w == 1280 && h == 535 && bgr.size() == static_cast<std::size_t>(w) * h * 3);
    const auto* left = bgr.data() + (100 * w + 100) * 3;   // red: B G R = 0 0 200
    const auto* right = bgr.data() + (100 * w + 1200) * 3; // blue: 200 0 0
    CHECK(left[0] == 0 && left[2] == 200 && right[0] == 200 && right[2] == 0);
    // A smaller frame is kept at its own size.
    Frame little; little.width = 640; little.height = 360; little.pitch = 640 * 4; little.pixels.assign(640 * 4 * 360, 128);
    Shrink(little, 1280, w, h);
    CHECK(w == 640 && h == 360);  // "small" is a macro in the Windows headers
    // DHUB-179: a frame that doesn't hold its rows gives nothing, never a read past its pixels.
    {
        Frame bad;
        bad.width = 100;
        bad.height = 10;
        bad.pitch = 100 * 4 - 1;  // narrower than a row
        bad.pixels.resize(static_cast<std::size_t>(bad.pitch) * bad.height);
        CHECK(Shrink(bad, 1280, w, h).empty() && w == 0 && h == 0);
        bad.pitch = 100 * 4;
        bad.pixels.resize(static_cast<std::size_t>(bad.pitch) * bad.height - 1);  // one byte short
        CHECK(Shrink(bad, 1280, w, h).empty() && w == 0 && h == 0);
        bad.pixels.resize(static_cast<std::size_t>(bad.pitch) * bad.height);
        CHECK(!Shrink(bad, 1280, w, h).empty() && w == 100 && h == 10);
        // A size WIC can't count in 32 bits is refused before anything is written.
        CHECK(!WriteJpeg("build/never-written.jpg", {}, 40000, 40000));
    }

    const std::filesystem::path path = argc > 1 ? argv[1] : "scrapbook-test.jpg";
    std::uint32_t sw = 0, sh = 0;
    const auto shrunk = Shrink(frame, 1280, sw, sh);
    CHECK(WriteJpeg(path, shrunk, sw, sh));
    FILE* file = nullptr;
    fopen_s(&file, path.string().c_str(), "rb");
    CHECK(file);
    unsigned char head[3]{};
    fread(head, 1, 3, file);
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    fclose(file);
    CHECK(head[0] == 0xFF && head[1] == 0xD8 && head[2] == 0xFF);  // a JPEG
    CHECK(size > 1000 && size < 400000);
    // Bad input writes nothing.
    CHECK(!WriteJpeg(path.parent_path() / "never.jpg", {}, 10, 10) && !std::filesystem::exists(path.parent_path() / "never.jpg"));
    std::cout << "PASS scrapbook image: 3440x1440 shrunk to 1280x535 with colours kept, small frames untouched, JPEG written (" << size << " bytes), bad input refused\n";
}
