#include "pch.h"
#include "ItemIcons.h"
#include "GameThread.h"
#include "JsonRead.h"
#include "JsEscape.h"
#include "ModuleHost.h"
#include "ItemCategories.h"
#include "FormKeys.h"

// DHUB-195: moved from main.cpp's hub/ItemIcons.inc as it was, into a translation unit of its own. An add-on page's item icons: each form key answered with its category and finer kind.
namespace DovahHub::ItemIcons
{
    // The names this section used in main.cpp.
    using DovahHub::JsEscape::EscapeJavaScriptString;
    using DovahHub::FormKeys::ResolveFormRef;
    using DovahHub::ItemCategories::InventoryCategoryLabel;
    using DovahHub::ItemCategories::InventoryCategoryRank;
    using DovahHub::ItemCategories::ItemSubtype;

    // ---- DHUB-81: item icons for module pages (mod.itemIcon in modules.js). A batch of form keys, each answered with
    // what DovahHub's own lists pick an icon by: the item's Inventory category and its subtype ("sword", "ring"...).
    // A read only: nothing in the game changes. Answered on the game thread, at most 200 keys a call. ----
    void OnWebItemIcon(const char* a_payload)
    {
        const auto root = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (root.is_discarded() || !root.is_object()) return;
        const auto token = DovahHub::JsonRead::Value(root, "token", std::string{});
        const auto list = root.find("keys");
        if (token.empty() || token.size() > 80 || list == root.end() || !list->is_array()) return;
        std::vector<std::string> keys;
        for (const auto& key : *list) {
            if (keys.size() >= 200) break;
            if (key.is_string() && key.get_ref<const std::string&>().size() <= 120) keys.push_back(key.get<std::string>());
        }
        DovahHub::GameThread::Defer([token, keys]() {
            nlohmann::json reply = nlohmann::json::array();
            for (const auto& key : keys) {
                const auto id = ResolveFormRef(nlohmann::json(key));
                auto* form = id ? RE::TESForm::LookupByID(id) : nullptr;
                auto* object = form ? form->As<RE::TESBoundObject>() : nullptr;
                if (!object) {
                    reply.push_back({ { "key", key }, { "found", false } });
                    continue;
                }
                reply.push_back({ { "key", key }, { "found", true }, { "category", InventoryCategoryLabel(InventoryCategoryRank(object)) },
                                  { "subtype", ItemSubtype(object) } });
            }
            DovahHub::Core::RunScript("window.dovahhubItemIconReply && window.dovahhubItemIconReply(" + EscapeJavaScriptString(token) + "," +
                                      reply.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");");
        });
    }
}
