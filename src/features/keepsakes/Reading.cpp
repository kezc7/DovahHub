#include "pch.h"
#include "Plugin.h"

#include "Reading.h"
#include "GameThread.h"

#include "core/Forms.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <MinHook.h>
#include <map>

namespace keepsakes::reading
{
    namespace
    {
        struct Range
        {
            std::uint32_t                       first, count;
            std::function<void(std::uint32_t)> handler;
            bool                              note;
        };
        std::vector<Range> g_ranges;
        std::mutex g_textLock;
        std::map<RE::FormID, std::string> g_texts;
        Shown                             g_shown;  // under g_textLock
        std::atomic<bool> g_native{ false };
        decltype(&RE::BookMenu::OpenBookMenu) g_openBook = nullptr;

        // Substitute only our cached letters, before the engine lays out the note. The ordinary book-open function
        // still does all of its work, with the same model, extra data, reference and placement arguments.
        void OpenBook(const RE::BSString& a_description, const RE::ExtraDataList* a_extraList, RE::TESObjectREFR* a_ref,
            RE::TESObjectBOOK* a_book, const RE::NiPoint3& a_pos, const RE::NiMatrix3& a_rot, float a_scale, bool a_defaultPos)
        {
            RE::BSString replacement;
            const auto* description = &a_description;
            try {
                std::optional<std::string> text;
                if (a_book) {
                    std::scoped_lock lock(g_textLock);
                    if (const auto it = g_texts.find(a_book->GetFormID()); it != g_texts.end()) {
                        text = it->second;
                        g_shown = { a_book->GetFormID(), it->second };
                    }
                }
                if (text && text->size() < 0xFFFF) {  // BSString's length is a uint16
                    replacement = std::string_view(*text);
                    description = &replacement;
                    logger::info("Reading: note text for {:08X} ({} bytes)", a_book->GetFormID(), text->size());
                }
            } catch (...) {
                description = &a_description;  // a text failure never escapes into the engine
            }
            g_openBook(*description, a_extraList, a_ref, a_book, a_pos, a_rot, a_scale, a_defaultPos);
        }

        void InstallNoteHook()
        {
            const auto init = MH_Initialize();
            if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
                logger::error("Reading: MinHook init failed ({}); letters keep the DovahHub reader", MH_StatusToString(init));
                return;
            }
            // BookMenu::OpenBookMenu, as declared and relocated in CommonLibSSE-NG's src/RE/B/BookMenu.cpp.
            // MinHook decodes and relocates the prologue, including an existing jump installed by another mod.
            const REL::Relocation<std::uintptr_t> address{ RELOCATION_ID(50122, 51053) };
            auto* target = reinterpret_cast<void*>(address.address());
            const auto create = MH_CreateHook(target, reinterpret_cast<void*>(&OpenBook), reinterpret_cast<void**>(&g_openBook));
            if (create != MH_OK) {
                logger::error("Reading: book-open hook refused ({}); letters keep the DovahHub reader", MH_StatusToString(create));
                return;
            }
            const auto enable = MH_EnableHook(target);
            if (enable != MH_OK) {
                MH_RemoveHook(target);
                logger::error("Reading: book-open hook could not start ({}); letters keep the DovahHub reader", MH_StatusToString(enable));
                return;
            }
            g_native = true;
            logger::info("Reading: native note reader installed; other books pass through unchanged");
        }

        struct Sink final : RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (!a_event || !a_event->opening || a_event->menuName != RE::BookMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
                const auto* book = RE::BookMenu::GetTargetForm();
                const auto* file = book ? book->GetFile(0) : nullptr;
                if (!file || file->GetFilename() != forms::kPlugin) return RE::BSEventNotifyControl::kContinue;
                const auto local = book->GetFormID() & 0xFFF;
                for (const auto& range : g_ranges) {
                    if (local < range.first || local >= range.first + range.count) continue;
                    const bool note = range.note && NativeNotes();
                    logger::info("Reading: {} ({:03X}): {}", book->GetName(), local, note ? "read on Skyrim's note paper" : "shown in the Keepsakes tab");
                    if (!note)
                        if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                    gamethread::Run("book opened", [handler = range.handler, index = local - range.first] { handler(index); });
                    break;
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        InstallNoteHook();
        static Sink sink;
        if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
    }

    void OnOpen(std::uint32_t a_first, std::uint32_t a_count, std::function<void(std::uint32_t)> a_handler, bool a_note)
    {
        g_ranges.push_back({ a_first, a_count, std::move(a_handler), a_note });
    }

    void SetText(std::uint32_t a_form, std::string a_text)
    {
        std::scoped_lock lock(g_textLock);
        g_texts[a_form] = std::move(a_text);
    }

    std::optional<std::string> Text(std::uint32_t a_form)
    {
        std::scoped_lock lock(g_textLock);
        const auto       it = g_texts.find(a_form);
        return it == g_texts.end() ? std::nullopt : std::optional(it->second);
    }

    void ClearTexts()
    {
        std::scoped_lock lock(g_textLock);
        g_texts.clear();
        g_shown = {};
    }

    bool NativeNotes() { return g_native.load(); }

    Shown LastShown()
    {
        std::scoped_lock lock(g_textLock);
        return g_shown;
    }
}
