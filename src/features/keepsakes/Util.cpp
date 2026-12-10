#include "pch.h"
#include "Plugin.h"

#include "Util.h"

#include <algorithm>
#include <charconv>
#include <limits>

#include "Hub.h"
#include "core/Localization.h"

namespace keepsakes::util
{
    std::string FormKey(const RE::TESForm* a_form)
    {
        if (!a_form) return {};
        if (a_form->IsPlayerRef() || a_form->GetFormID() == 0x14) return "player";
        const auto* file = a_form->GetFile(0);
        const auto  id = a_form->GetFormID();
        if (!file) return std::format("|0x{:X}", id);
        const auto local = file->IsLight() ? (id & 0xFFF) : (id & 0xFFFFFF);
        return std::format("{}|0x{:X}", file->GetFilename(), local);
    }

    RE::TESForm* FromKey(std::string_view a_key)
    {
        if (a_key == "player") return RE::PlayerCharacter::GetSingleton();
        const auto bar = a_key.find('|');
        if (bar == std::string_view::npos) return nullptr;
        auto digits = a_key.substr(bar + 1);
        if (digits.starts_with("0x") || digits.starts_with("0X")) digits.remove_prefix(2);
        std::uint32_t id = 0;
        const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), id, 16);
        if (ec != std::errc{} || end != digits.data() + digits.size()) return nullptr;
        const auto plugin = a_key.substr(0, bar);
        if (plugin.empty()) return RE::TESForm::LookupByID(id);
        auto* data = RE::TESDataHandler::GetSingleton();
        return data ? data->LookupForm(id, plugin) : nullptr;
    }

    std::string Language() { return hub::Current().Effective(); }

    void Notify(std::string_view a_key, std::initializer_list<std::string_view> a_args)
    {
        const auto text = Format(a_key, Language(), a_args);
        port::DebugNotification(text.c_str());  // DHUB-217
    }

    double Now()
    {
        auto* calendar = RE::Calendar::GetSingleton();
        return calendar ? calendar->GetDaysPassed() : 0.0;
    }

    std::int32_t Gold(RE::Actor* a_actor)
    {
        if (!a_actor) return 0;
        std::int64_t total = 0;
        for (const auto& [object, entry] : a_actor->GetInventory([](RE::TESBoundObject& a_object) { return a_object.IsGold(); }))
            if (object && entry.first > 0) total += entry.first;
        return static_cast<std::int32_t>(std::min<std::int64_t>(total, std::numeric_limits<std::int32_t>::max()));
    }
}
