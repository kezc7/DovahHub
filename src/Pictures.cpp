#include "pch.h"
#include "Pictures.h"
#include "GameThread.h"
#include "WorkQueue.h"
#include "JsEscape.h"
#include "HubView.h"
#include "JsonText.h"
#include "PageFolders.h"
#include "SaveLifecycle.h"

// DHUB-195: moved from main.cpp's hub/Pictures.inc as it was, into a translation unit of its own. A picture the page asks for (a portrait or a map), read on the shared workers and sent to the page as a data URL.
namespace DovahHub::Pictures
{
    // The names this section used in main.cpp.
    using DovahHub::JsEscape::EscapeJavaScriptString;
    using DovahHub::JsonText::ExtractJsonStringField;
    using DovahHub::HubView::g_view;
    using DovahHub::HubView::g_viewApi;
    using DovahHub::PageFolders::GetPortraitDirectory;
    using DovahHub::PageFolders::GetWritableWebDirectory;
    std::atomic<std::uint64_t>& g_characterGeneration = DovahHub::SaveLifecycle::Lifecycle().Epoch();

    // --- Pictures made while the game runs. Under MO2, Meridian finds mod:// files through the
    // file list built at start-up, so a map or portrait made this session 404s until restart.
    // The page asks for it here and gets a data: URL. Only maps/<name> and portraits/<name> with
    // a plain file name and a .png/.jpg/.jpeg extension are served, and only from our folder. ---
    std::string Base64(const std::vector<unsigned char>& data)
    {
        static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        out.reserve((data.size() + 2) / 3 * 4);
        std::size_t i = 0;
        for (; i + 2 < data.size(); i += 3) {
            const std::uint32_t n = (static_cast<std::uint32_t>(data[i]) << 16) | (static_cast<std::uint32_t>(data[i + 1]) << 8) | data[i + 2];
            out.push_back(kAlphabet[(n >> 18) & 63]);
            out.push_back(kAlphabet[(n >> 12) & 63]);
            out.push_back(kAlphabet[(n >> 6) & 63]);
            out.push_back(kAlphabet[n & 63]);
        }
        if (i < data.size()) {
            const bool two = i + 1 < data.size();
            const std::uint32_t n = (static_cast<std::uint32_t>(data[i]) << 16) | (two ? static_cast<std::uint32_t>(data[i + 1]) << 8 : 0u);
            out.push_back(kAlphabet[(n >> 18) & 63]);
            out.push_back(kAlphabet[(n >> 12) & 63]);
            out.push_back(two ? kAlphabet[(n >> 6) & 63] : '=');
            out.push_back('=');
        }
        return out;
    }

    void RequestImage(const char* a_payload, std::function<void(const char*)> a_reply)
    {
        const std::string path = ExtractJsonStringField(a_payload, "path");
        const auto slash = path.find('/');
        const std::string folder = slash == std::string::npos ? std::string() : path.substr(0, slash);
        const std::string name = slash == std::string::npos ? std::string() : path.substr(slash + 1);
        const bool plainName = !name.empty() && name.size() <= 200 && name.front() != '.' &&
                               name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == std::string::npos;
        std::string extension = plainName && name.rfind('.') != std::string::npos ? name.substr(name.rfind('.')) : std::string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const char* mime = extension == ".png" ? "image/png" : (extension == ".jpg" || extension == ".jpeg") ? "image/jpeg" : nullptr;
        if ((folder != "maps" && folder != "portraits") || !plainName || !mime) {
            logger::warn("DovahHub: picture request rejected ({})", path.substr(0, 120));
            return;
        }

        // Read and encode off the CEF thread; hand the script to the game
        // thread, where every other ExecuteJavaScript call runs.
        // DHUB-184: on two shared workers, not a thread per picture; a page (or phone) asking for hundreds at once waits
        // its turn, and past 64 waiting the rest are answered "not found" straight away so the page never hangs on them.
        const auto generation = g_characterGeneration.load();
        const auto directory = folder == "portraits" ? GetPortraitDirectory() : GetWritableWebDirectory() / folder;
        struct PictureReads {};
        const bool queued = DovahHub::WorkQueue::Shared<2, 64, PictureReads>().Post([path, folder, name, mime = std::string(mime), directory, generation, reply = a_reply]() {
            constexpr std::uintmax_t kMaxBytes = 16u << 20;
            std::string dataUrl;
            std::error_code error;
            const auto file = directory / name;
            const auto size = std::filesystem::file_size(file, error);
            if (!error && size > 0 && size <= kMaxBytes) {
                std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
                std::ifstream in(file, std::ios::binary);
                if (in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
                    dataUrl = "data:" + mime + ";base64," + Base64(bytes);
                }
            }
            logger::info("DovahHub: picture {} sent to the page directly ({})", path,
                dataUrl.empty() ? "not found" : std::to_string(size) + " bytes");
            std::string script = "window.dovahhubImageData({\"path\":" + EscapeJavaScriptString(path) + ",\"dataUrl\":";
            script += dataUrl.empty() ? std::string("null") : "\"" + dataUrl + "\"";
            script += "});";
            if (SKSE::GetTaskInterface()) {
                DovahHub::GameThread::Defer([script = std::move(script), generation, reply]() {
                    if (generation == g_characterGeneration.load()) reply(script.c_str());
                });
            }
        });
        if (!queued) {
            logger::warn("DovahHub: picture {} not read: too many pictures are waiting", path);
            std::string script = "window.dovahhubImageData({\"path\":" + EscapeJavaScriptString(path) + ",\"dataUrl\":null});";
            DovahHub::GameThread::Defer([script = std::move(script), generation, reply = std::move(a_reply)]() {
                if (generation == g_characterGeneration.load()) reply(script.c_str());
            });
        }
    }

    void OnWebGetImage(const char* a_payload)
    {
        RequestImage(a_payload, [](const char* script) {
            if (g_viewApi && g_viewApi->IsValid(g_view)) {
                g_viewApi->ExecuteJavaScript(g_view, script);
            }
        });
    }
}
