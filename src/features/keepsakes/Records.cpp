#include "pch.h"
#include "Plugin.h"

#include "Records.h"

#include "core/Forms.h"
#include "core/Localization.h"

namespace keepsakes::records
{
    namespace
    {
        bool g_ready = false;
    }

    RE::TESForm* Form(std::uint32_t a_local)
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        return data ? data->LookupForm(a_local, forms::kPlugin) : nullptr;
    }

    bool Check()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        const auto* file = data ? data->LookupModByName(forms::kPlugin) : nullptr;
        if (!file) {
            logger::warn("Plugin: {} is not loaded; posters, trophies and letters need it. Enable it in the load order.", forms::kPlugin);
            return g_ready = false;
        }
        const auto* version = Form(forms::kEspVersion);
        const auto* global = version ? version->As<RE::TESGlobal>() : nullptr;
        const auto  value = global ? static_cast<std::uint32_t>(global->value) : 0u;
        if (value != forms::kExpectedEspVersion) {
            logger::warn("Plugin: {} has version {}, this DLL expects {}; install the plugin from the same release as the DLL",
                forms::kPlugin, value, forms::kExpectedEspVersion);
            return g_ready = false;
        }
        std::uint32_t letters = 0, posters = 0, sealed = 0;
        for (std::uint32_t i = 0; i < forms::kLetterCount; ++i) letters += Form(forms::kLetterFirst + i) ? 1 : 0;
        for (std::uint32_t i = 0; i < forms::kSealedCount; ++i) sealed += Form(forms::kSealedFirst + i) ? 1 : 0;
        for (std::uint32_t i = 0; i < forms::kPosterKeepsakeCount; ++i) posters += Form(forms::kPosterKeepsakeFirst + i) ? 1 : 0;
        std::uint32_t families = 0;
        for (const auto& family : forms::kTrophyFamilies) {
            if (data->LookupForm(family.form.local, family.form.plugin)) ++families;
            else logger::warn("Plugin: trophy family {} has no form ({} {:06X}); it shows on a plain plaque", family.key, family.form.plugin, family.form.local);
        }
        logger::info("Plugin: {} version {} (light: {}); {} letters, {} sealed letters, {} poster keepsakes, old mailbox form {}, guests' quest {}, {} of {} trophy families",
            forms::kPlugin, value, file->IsLight() ? "yes" : "no", letters, sealed, posters, Form(forms::kMailbox) ? "found" : "missing",
            Form(forms::kGuestQuest) ? "found" : "missing", families, forms::kTrophyFamilies.size());
        return g_ready = letters == forms::kLetterCount && posters == forms::kPosterKeepsakeCount && sealed == forms::kSealedCount;
    }

    bool Ready() { return g_ready; }

    void ApplyNames(std::string_view a_language)
    {
        std::uint32_t named = 0;
        const auto    name = [&](std::uint32_t a_local, std::string_view a_key) {
            auto* full = Form(a_local) ? Form(a_local)->As<RE::TESFullName>() : nullptr;
            if (!full) return;
            full->SetFullName(std::string(Translate(a_key, a_language)).c_str());
            ++named;
        };
        name(forms::kTrophyPlaque, "Trophy");
        name(forms::kPoster, "Wanted poster");
        name(forms::kPosterTorn, "Torn poster");
        name(forms::kPictureFrame, "Portrait");
        name(forms::kCharterFrame, "Charter");
        name(forms::kWritingBox, "Writing box");
        for (std::uint32_t i = 0; i < forms::kSealedCount; ++i) name(forms::kSealedFirst + i, "Your letter#book");
        for (std::uint32_t i = 0; i < forms::kLetterCount; ++i) name(forms::kLetterFirst + i, "Sealed letter");
        for (std::uint32_t i = 0; i < forms::kPosterKeepsakeCount; ++i) name(forms::kPosterKeepsakeFirst + i, "Wanted poster");
        logger::info("Plugin: {} names set in {}", named, a_language);
    }
}
