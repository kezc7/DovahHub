#include "Registry.h"
#include "Feature.h"

#include "GameThread.h"
#include "Hub.h"
#include "Settings.h"
#include "features/menu/core/Keys.h"
#include "MenuVersion.h"

namespace DovahMenu::Registry
{
    namespace
    {
        namespace API = DOVAHMENU_API;

        struct Registered
        {
            API::EntryId id;
            DovahMenu::Core::Entry entry;
            API::OpenFn onOpen;
            void* user;
        };

        std::mutex g_mutex;
        std::vector<Registered> g_entries;
        API::EntryId g_nextId = 1;

        std::string Copy(const char* a_text)
        {
            return a_text ? std::string(a_text) : std::string();
        }

        Registered* Find(API::EntryId a_id)
        {
            for (auto& r : g_entries) {
                if (r.id == a_id) {
                    return &r;
                }
            }
            return nullptr;
        }

        // DMN-44: called with g_mutex released. The refresh it may start reads the registry again (Snapshot), and a
        // caller on the game thread would otherwise lock g_mutex twice on one thread, which freezes the game.
        API::Result Changed(API::Result a_result)
        {
            if (a_result == API::Result::Ok) {
                Hub::CatalogChanged();
            }
            return a_result;
        }

        API::Result Register(const API::EntryDesc* a_desc, API::EntryId* a_out)
        {
            if (a_out) {
                *a_out = 0;
            }
            if (!a_desc || a_desc->size < sizeof(API::EntryDesc) || !a_desc->id || !a_desc->onOpen) {
                logger::warn("DovahMenu: Register refused: bad descriptor");
                return API::Result::InvalidArgument;
            }
            if (!DovahMenu::Core::IsSlug(a_desc->id)) {
                logger::warn("DovahMenu: Register refused: id \"{}\" is not a slug", a_desc->id);
                return API::Result::InvalidArgument;
            }
            const auto result = [&] {
                const std::lock_guard lock{ g_mutex };
                const std::string key = DovahMenu::Core::ToLower(a_desc->id);
                for (const auto& r : g_entries) {
                    if (DovahMenu::Core::ToLower(r.entry.id) == key) {
                        logger::warn("DovahMenu: Register refused: \"{}\" is already registered", a_desc->id);
                        return API::Result::Duplicate;
                    }
                }
                Registered r;
                r.id = g_nextId++;
                r.onOpen = a_desc->onOpen;
                r.user = a_desc->user;
                r.entry.id = a_desc->id;
                r.entry.name = Copy(a_desc->name);
                r.entry.hotkey = Copy(a_desc->hotkey);  // description, version and framework are not shown any more
                r.entry.source = DovahMenu::Core::Source::Registered;
                r.entry.method = DovahMenu::Core::OpenMethod::Callback;
                r.entry.callbackEntry = r.id;
                r.entry.enabled = true;
                logger::info("DovahMenu: registered \"{}\" ({}) as entry {}", r.entry.id, r.entry.name.empty() ? r.entry.id : r.entry.name, r.id);
                if (a_out) {
                    *a_out = r.id;
                }
                g_entries.push_back(std::move(r));
                return API::Result::Ok;
            }();
            return Changed(result);
        }

        API::Result Unregister(API::EntryId a_id)
        {
            const auto result = [&] {
                const std::lock_guard lock{ g_mutex };
                for (auto it = g_entries.begin(); it != g_entries.end(); ++it) {
                    if (it->id == a_id) {
                        logger::info("DovahMenu: unregistered \"{}\"", it->entry.id);
                        g_entries.erase(it);
                        return API::Result::Ok;
                    }
                }
                return API::Result::InvalidEntry;
            }();
            return Changed(result);
        }

        // One entry changed under the lock; the lock is released before Changed.
        template <class Fn>
        API::Result Edit(API::EntryId a_id, Fn a_change)
        {
            {
                const std::lock_guard lock{ g_mutex };
                auto* r = Find(a_id);
                if (!r) {
                    return API::Result::InvalidEntry;
                }
                a_change(*r);
            }
            return Changed(API::Result::Ok);
        }

        API::Result SetEnabled(API::EntryId a_id, bool a_enabled)
        {
            return Edit(a_id, [&](Registered& r) { r.entry.enabled = a_enabled; });
        }

        API::Result SetHotkey(API::EntryId a_id, const char* a_hotkey)
        {
            return Edit(a_id, [&](Registered& r) { r.entry.hotkey = Copy(a_hotkey); });
        }

        // The description and version are no longer shown: accepted and ignored.
        API::Result SetText(API::EntryId a_id, const char* a_name, const char*, const char*)
        {
            return Edit(a_id, [&](Registered& r) {
                if (a_name) {
                    r.entry.name = a_name;
                }
            });
        }

        bool IsOpen()
        {
            return Hub::IsOpen();
        }

        // Called from another plugin, maybe off the game thread: opening reads game state, so it is
        // queued to the game thread then and answers Ok (the request was accepted).
        API::Result Open()
        {
            if (GameThread::On()) { return Hub::Open(); }
            GameThread::Run("DovahMenuApi1::Open", [] { Hub::Open(); });
            return API::Result::Ok;
        }

        API::Result Close()
        {
            if (GameThread::On()) { return Hub::Close(); }
            GameThread::Run("DovahMenuApi1::Close", [] { Hub::Close(); });
            return API::Result::Ok;
        }

        const char* FindKeyOwner(const char* a_chord)
        {
            thread_local std::string reply;
            reply = Hub::KeyOwner(a_chord ? a_chord : "");
            return reply.c_str();
        }

        const char* GetHotkey()
        {
            thread_local std::string reply;
            reply = DovahMenu::Core::Keys::ToName(Settings::Get().hotkey);
            return reply.c_str();
        }

        const API::DovahMenuApi1 g_api1{
            API::kApiVersion1,
            Plugin::VERSION_STRING.data(),
            Plugin::VERSION_NUMBER,
            &Register,
            &Unregister,
            &SetEnabled,
            &SetHotkey,
            &SetText,
            &IsOpen,
            &Open,
            &Close,
            &FindKeyOwner,
            &GetHotkey,
        };
    }

    std::vector<DovahMenu::Core::Entry> Snapshot()
    {
        const std::lock_guard lock{ g_mutex };
        std::vector<DovahMenu::Core::Entry> out;
        out.reserve(g_entries.size());
        for (const auto& r : g_entries) {
            out.push_back(r.entry);
        }
        return out;
    }

    bool Invoke(API::EntryId a_entry)
    {
        API::OpenFn fn = nullptr;
        void* user = nullptr;
        std::string id;
        {
            const std::lock_guard lock{ g_mutex };
            const auto* r = Find(a_entry);
            if (!r || !r->entry.enabled) {
                return false;
            }
            fn = r->onOpen;
            user = r->user;
            id = r->entry.id;
        }
        logger::info("DovahMenu: opening \"{}\" through its registered callback", id);
        fn(user);
        return true;
    }

    const API::DovahMenuApi1* Api1()
    {
        return &g_api1;
    }
}

// DHUB-214: exported from DovahHub.dll. Once FeatureHost has decided (kPostLoad), it answers nullptr while the list is off
// this session, so other mods see "DovahMenu not installed", as they did without DovahMenu.dll.
extern "C" __declspec(dllexport) const void* DovahMenu_RequestApi(std::uint32_t a_version)
{
    if (DovahMenu::Feature::Decided() && !DovahMenu::Feature::On()) {
        return nullptr;
    }
    if (a_version == DOVAHMENU_API::kApiVersion1) {
        return DovahMenu::Registry::Api1();
    }
    logger::warn("DovahMenu: a plugin asked for API version {}, which this build does not serve", a_version);
    return nullptr;
}
