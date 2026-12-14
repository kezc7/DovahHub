#include "pch.h"
#include "Pictures.h"
#include "GameThread.h"
#include "WorkQueue.h"
#include "JsEscape.h"
#include "HubView.h"
#include "JsonText.h"
#include "PageFolders.h"
#include "PicturePaths.h"
#include "SaveLifecycle.h"
#include <cmath>

// DHUB-195: moved from main.cpp's hub/Pictures.inc as it was, into a translation unit of its own. A picture the page asks for (a portrait or a map), read on the shared workers and sent to the page as a data URL.
// DHUB-239: every picture DovahHub makes is in SKSE/Plugins/DovahHub/pictures, outside the page folder, so this is the
// only way the page (and the phone, and the modules' pages) gets one: portraits, maps, story photos and kept posters.
namespace DovahHub::Pictures
{
    // The names this section used in main.cpp.
    using DovahHub::JsEscape::EscapeJavaScriptString;
    using DovahHub::JsonText::ExtractJsonNumberField;
    using DovahHub::JsonText::ExtractJsonStringField;
    using DovahHub::HubView::g_view;
    using DovahHub::HubView::g_viewApi;
    using DovahHub::PageFolders::GetPictureDirectory;
    std::atomic<std::uint64_t>& g_characterGeneration = DovahHub::SaveLifecycle::Lifecycle().Epoch();

    // --- Pictures made while the game runs. The page asks for one by <folder>/<name> and gets a data: URL. The rules
    // (which folders, names and types) are in src/PicturePaths.h. ---
    void RequestImage(const char* a_payload, std::function<void(const char*)> a_reply)
    {
        const std::string path = ExtractJsonStringField(a_payload, "path");
        // DHUB-249: the page's request id goes back with the reply, so a reply to an older read of the same path is
        // told apart from the one the page waits for now
        std::string idField;
        if (const auto id = ExtractJsonNumberField(a_payload, "id"); id && *id >= 1 && *id <= 9007199254740991.0 && std::floor(*id) == *id) {
            idField = ",\"id\":" + std::to_string(static_cast<std::uint64_t>(*id));
        }
        auto wanted = DovahHub::PicturePaths::Parse(path, GetPictureDirectory());
        if (!wanted) {
            logger::warn("DovahHub: picture request rejected ({})", path.substr(0, 120));
            // DHUB-248: answered (not found), so the page's read of it doesn't wait for good
            std::string script = "window.dovahhubImageData({\"path\":" + EscapeJavaScriptString(path) + ",\"dataUrl\":null" + idField + "});";
            DovahHub::GameThread::Defer([script = std::move(script), reply = std::move(a_reply)]() { reply(script.c_str()); });
            return;
        }

        // Read and encode off the CEF thread; hand the script to the game
        // thread, where every other ExecuteJavaScript call runs.
        // DHUB-184: on two shared workers, not a thread per picture; a page (or phone) asking for hundreds at once waits
        // its turn, and past 64 waiting the rest are answered "not found" straight away so the page never hangs on them.
        const auto generation = g_characterGeneration.load();
        struct PictureReads {};
        const bool queued = DovahHub::WorkQueue::Shared<2, 64, PictureReads>().Post([path, idField, wanted = std::move(wanted), generation, reply = a_reply]() {
            std::uintmax_t size = 0;
            const std::string dataUrl = DovahHub::PicturePaths::ReadDataUrl(wanted, &size);
            logger::info("DovahHub: picture {} sent to the page directly ({})", path,
                dataUrl.empty() ? "not found" : std::to_string(size) + " bytes");
            std::string script = "window.dovahhubImageData({\"path\":" + EscapeJavaScriptString(path) + ",\"dataUrl\":";
            script += dataUrl.empty() ? std::string("null") : "\"" + dataUrl + "\"";
            script += idField + "});";
            if (SKSE::GetTaskInterface()) {
                DovahHub::GameThread::Defer([script = std::move(script), generation, reply]() {
                    if (generation == g_characterGeneration.load()) reply(script.c_str());
                });
            }
        });
        if (!queued) {
            logger::warn("DovahHub: picture {} not read: too many pictures are waiting", path);
            std::string script = "window.dovahhubImageData({\"path\":" + EscapeJavaScriptString(path) + ",\"dataUrl\":null" + idField + "});";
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
