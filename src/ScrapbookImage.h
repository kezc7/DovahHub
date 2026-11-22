#pragma once
// Shrinks a copied game frame and saves it as a JPEG with Windows' own encoder (WIC).
// No game types, so tests/scrapbook-image.cpp can use it directly.
#include <Windows.h>
#include <wincodec.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace DovahHub::Scrapbook
{
    // The frame's pixels, top row first, 4 bytes each in the order given.
    struct Frame
    {
        std::vector<std::uint8_t> pixels;
        std::uint32_t width = 0, height = 0, pitch = 0;
        enum class Order { RGBA, BGRA, RGB10A2 } order = Order::RGBA;
    };

    // Box-filtered to at most a_maxWidth wide, keeping its shape. Returns
    // 24-bit BGR rows, as WIC's 24bppBGR wants them.
    inline std::vector<std::uint8_t> Shrink(const Frame& a_frame, std::uint32_t a_maxWidth, std::uint32_t& a_width, std::uint32_t& a_height)
    {
        // DHUB-179: a frame whose rows don't fit its pitch, or whose pixels don't hold its rows, gives nothing.
        const auto rowBytes = static_cast<std::uint64_t>(a_frame.width) * 4;
        const bool fits = a_frame.width && a_frame.height && a_frame.pitch >= rowBytes &&
                          a_frame.pixels.size() >= static_cast<std::uint64_t>(a_frame.pitch) * (a_frame.height - 1) + rowBytes;
        if (!fits) {
            a_width = a_height = 0;
            return {};
        }
        a_width = (std::min)(a_frame.width, a_maxWidth);
        a_height = a_frame.width ? static_cast<std::uint32_t>(static_cast<std::uint64_t>(a_frame.height) * a_width / a_frame.width) : 0;
        std::vector<std::uint8_t> out(static_cast<std::size_t>(a_width) * a_height * 3);
        if (!a_width || !a_height) return out;
        for (std::uint32_t y = 0; y < a_height; ++y) {
            const std::uint32_t y0 = static_cast<std::uint32_t>(static_cast<std::uint64_t>(y) * a_frame.height / a_height);
            const std::uint32_t y1 = (std::max)(y0 + 1, static_cast<std::uint32_t>(static_cast<std::uint64_t>(y + 1) * a_frame.height / a_height));
            for (std::uint32_t x = 0; x < a_width; ++x) {
                const std::uint32_t x0 = static_cast<std::uint32_t>(static_cast<std::uint64_t>(x) * a_frame.width / a_width);
                const std::uint32_t x1 = (std::max)(x0 + 1, static_cast<std::uint32_t>(static_cast<std::uint64_t>(x + 1) * a_frame.width / a_width));
                std::uint32_t r = 0, g = 0, b = 0, n = 0;
                for (std::uint32_t sy = y0; sy < y1 && sy < a_frame.height; ++sy) {
                    const auto* row = a_frame.pixels.data() + static_cast<std::size_t>(sy) * a_frame.pitch;
                    for (std::uint32_t sx = x0; sx < x1 && sx < a_frame.width; ++sx) {
                        const auto* p = row + static_cast<std::size_t>(sx) * 4;
                        if (a_frame.order == Frame::Order::RGB10A2) {
                            const std::uint32_t v = p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
                            r += (v & 0x3FF) >> 2; g += ((v >> 10) & 0x3FF) >> 2; b += ((v >> 20) & 0x3FF) >> 2;
                        } else if (a_frame.order == Frame::Order::RGBA) {
                            r += p[0]; g += p[1]; b += p[2];
                        } else {
                            b += p[0]; g += p[1]; r += p[2];
                        }
                        ++n;
                    }
                }
                auto* o = out.data() + (static_cast<std::size_t>(y) * a_width + x) * 3;
                o[0] = static_cast<std::uint8_t>(b / n); o[1] = static_cast<std::uint8_t>(g / n); o[2] = static_cast<std::uint8_t>(r / n);
            }
        }
        return out;
    }

    // Writes 24-bit BGR rows as a JPEG. Call off the game's threads.
    inline bool WriteJpeg(const std::filesystem::path& a_path, const std::vector<std::uint8_t>& a_bgr, std::uint32_t a_width, std::uint32_t a_height, float a_quality = 0.88f)
    {
        // DHUB-179: the size in 64 bits; WIC takes it as one 32-bit count.
        const auto bytes = static_cast<std::uint64_t>(a_width) * a_height * 3;
        if (!a_width || !a_height || bytes > 0xFFFFFFFFull || a_bgr.size() < bytes) return false;
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool ok = false;
        IWICImagingFactory* factory = nullptr;
        IWICStream* stream = nullptr;
        IWICBitmapEncoder* encoder = nullptr;
        IWICBitmapFrameEncode* frame = nullptr;
        IPropertyBag2* options = nullptr;
        do {
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) break;
            if (FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(a_path.c_str(), GENERIC_WRITE))) break;
            if (FAILED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder)) || FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache))) break;
            if (FAILED(encoder->CreateNewFrame(&frame, &options)) || !frame || !options) break;  // DHUB-179
            PROPBAG2 quality{};
            quality.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
            VARIANT value;
            VariantInit(&value);
            value.vt = VT_R4;
            value.fltVal = a_quality;
            options->Write(1, &quality, &value);
            if (FAILED(frame->Initialize(options)) || FAILED(frame->SetSize(a_width, a_height))) break;
            WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
            if (FAILED(frame->SetPixelFormat(&format)) || format != GUID_WICPixelFormat24bppBGR) break;
            if (FAILED(frame->WritePixels(a_height, a_width * 3, static_cast<UINT>(bytes), const_cast<BYTE*>(a_bgr.data())))) break;
            ok = SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
        } while (false);
        if (options) options->Release();
        if (frame) frame->Release();
        if (encoder) encoder->Release();
        if (stream) stream->Release();
        if (factory) factory->Release();
        if (SUCCEEDED(init)) CoUninitialize();
        if (!ok) {
            std::error_code error;
            std::filesystem::remove(a_path, error);
        }
        return ok;
    }
}
