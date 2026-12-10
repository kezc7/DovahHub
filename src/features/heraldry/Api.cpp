#include "pch.h"
#include "Plugin.h"

#include "HeraldParts.h"

#include "Textures.h"
#include "Worn.h"
#include "core/ArmsStore.h"
#include "core/heraldry/Render.h"

namespace dovah::Herald::detail
{
    thread_local std::string g_apiReply;  // API replies: valid until the next call on this thread
    std::string              g_version;

    // ---- DovahHeraldry_API.h ---------------------------------------------------------------------------------------------

    // ---- DHR-42: the API's barding calls --------------------------------------------------------------------------
    std::string g_horseReply;  // game thread

    const char* ApiBardingForm() { return "DovahHeraldry.esp|0x80B"; }

    bool ApiSetHorseArms(std::uint32_t a_horse, const char* a_key) { return SetHorseArms(a_horse, a_key ? a_key : ""); }

    const char* ApiGetHorseArms(std::uint32_t a_horse)
    {
        g_horseReply = GetHorseArms(a_horse);
        return g_horseReply.c_str();
    }

    // the API's arms for an actor: the player's, or a follower's once the player gave them some (stored or
    // differenced); generated arms aren't anyone's until then. DHR-85: any thread, so from the store and what the game
    // thread kept only, never the game (a follower's own character is read for generated arms alone)
    std::optional<Arms> ApiArms(const std::string& a_actor)
    {
        if (a_actor == "player") return Store().Get("player");
        if (const auto d = Store().DifferenceOf(a_actor); d != Difference::None)
            if (const auto mine = Store().Get("player")) return Differenced(*mine, d);
        if (auto own = Store().Get(a_actor)) return own;
        // DHR-21: the family's spouse and children, as the Herald tab and the impaled view show them (DovahHub's Family
        // page asks): the spouse's arms kept for the impalement, a child's the family arms with their birth mark.
        // Read from what the game thread kept, never from the game.
        std::optional<int> order;
        {
            std::lock_guard lock(g_marriedLock);
            if (g_married && g_married->key == a_actor) return g_married->arms;
            for (const auto& s : g_spouses)  // every spouse in DovahHub's family, as the Herald tab shows them
                if (s.key == a_actor) return s.arms;
            for (const auto& [key, birth] : g_children)
                if (key == a_actor) order = birth;
        }
        if (!order) return std::nullopt;
        const auto mine = Store().Get("player");
        if (!mine) return std::nullopt;
        return ChildArms(*mine, *order);
    }

    const DOVAHHERALDRY_API::DovahHeraldryApi1* Table()
    {
        static DOVAHHERALDRY_API::DovahHeraldryApi1 api{};
        static std::once_flag                       built;
        std::call_once(built, [] {
            g_version = std::format("{}.{}.{}", DOVAH_HERALDRY_VERSION_MAJOR, DOVAH_HERALDRY_VERSION_MINOR, DOVAH_HERALDRY_VERSION_PATCH);
            api.apiVersion = DOVAHHERALDRY_API::kApiVersion1;
            api.hostVersion = g_version.c_str();
            api.hostVersionNumber = DOVAHHERALDRY_API::PackVersion(DOVAH_HERALDRY_VERSION_MAJOR, DOVAH_HERALDRY_VERSION_MINOR, DOVAH_HERALDRY_VERSION_PATCH);
            // copied out under the store's lock, drawn outside it
            api.GetArmsSvg = [](const char* a_actor, const char* a_view) -> const char* {
                const std::string actor = a_actor && *a_actor ? a_actor : "player";
                // DHR-21: "impaled", for the player or their spouse: the couple's arms, the player's on the left
                if (a_view && std::string_view(a_view) == "impaled") {
                    std::optional<Married> married;
                    {
                        std::lock_guard lock(g_marriedLock);
                        married = g_married;
                    }
                    const auto mine = Store().Get("player");
                    if (!married || !married->arms || !mine || (actor != "player" && actor != married->key)) return nullptr;
                    g_apiReply = RenderImpaled(*mine, *married->arms, { "dhr-api-", 0, g_apiFinish.load(), false });
                    return g_apiReply.c_str();
                }
                // DHR-50: "achievement", the shield with its helm, crest, mantling, supporters and the motto's scroll (the
            // motto's words are the caller's to write: GetArmsJson's "achievement" has them)
            const bool achievement = a_view && std::string_view(a_view) == "achievement";
            if (a_view && *a_view && std::string_view(a_view) != "shield" && !achievement) return nullptr;
            if (achievement) {
                const auto arms = ApiArms(actor);
                if (!arms) return nullptr;
                g_apiReply = RenderAchievement(*arms, { "dhr-api-", 0, g_apiFinish.load(), false });
                return g_apiReply.c_str();
            }
                if (Banners().Shown(actor)) {
                    if (const auto banner = Banners().Get(actor)) {
                        g_apiReply = RenderBanner(*banner, { "dhr-api-", 0, g_apiFinish.load(), false });
                        return g_apiReply.c_str();
                    }
                }
                const auto arms = ApiArms(actor);
                if (!arms) return nullptr;
                // the player's finish, without the grain: another mod may show it at any size
                g_apiReply = RenderSvg(*arms, { "dhr-api-", 0, g_apiFinish.load(), false });
                return g_apiReply.c_str();
            };
            api.GetArmsJson = [](const char* a_actor) -> const char* {
                const std::string actor = a_actor && *a_actor ? a_actor : "player";
                if (Banners().Shown(actor)) {
                    if (const auto banner = Banners().Get(actor)) {
                        g_apiReply = BannerJson(*banner);
                        return g_apiReply.c_str();
                    }
                }
                const auto arms = ApiArms(actor);
                if (!arms) return nullptr;
                g_apiReply = ArmsJson(*arms);
                return g_apiReply.c_str();
            };
            // the textures: "cloth" (DHR-29) and, from 0.4.0, "painted" (the shield's face, DHR-35) and "cape" (DHR-36);
            // from 0.4.3 a follower's too, once something of ours shows them (DHR-41); from 0.4.4 "barding" (DHR-42); from
            // 0.4.28 "tabard" (DHR-23)
            api.GetArmsTexture = [](const char* a_actor, const char* a_finish) -> const char* {
                const std::string_view actor = a_actor && *a_actor ? a_actor : "player";
                const std::string_view finish = a_finish && *a_finish ? a_finish : "cloth";
                if (finish != "cloth" && finish != "painted" && finish != "cape" && finish != "barding" && finish != "tabard") return nullptr;
                const auto kind = finish == "painted"   ? Textures::Kind::Painted
                                  : finish == "cape"    ? Textures::Kind::Cape
                                  : finish == "barding" ? Textures::Kind::Barding
                                  : finish == "tabard"  ? Textures::Kind::Tabard
                                                        : Textures::Kind::Cloth;
                const auto path = Textures::Current(actor, kind);
                if (!path) return nullptr;
                g_apiReply = *path;
                return g_apiReply.c_str();
            };
        });
        return &api;
    }

    // version 2 (DHR-42): version 1's calls, then the barding's
    const DOVAHHERALDRY_API::DovahHeraldryApi2* Table2()
    {
        static DOVAHHERALDRY_API::DovahHeraldryApi2 api{};
        static std::once_flag                       built;
        std::call_once(built, [] {
            const auto* one = Table();
            api.apiVersion = DOVAHHERALDRY_API::kApiVersion2;
            api.hostVersion = one->hostVersion;
            api.hostVersionNumber = one->hostVersionNumber;
            api.GetArmsSvg = one->GetArmsSvg;
            api.GetArmsJson = one->GetArmsJson;
            api.GetArmsTexture = one->GetArmsTexture;
            api.GetBardingForm = &ApiBardingForm;
            api.SetHorseArms = &ApiSetHorseArms;
            api.GetHorseArms = &ApiGetHorseArms;
        });
        return &api;
    }
}

// DHUB-215: the export itself is in Feature.cpp, which answers nothing while Heraldry is off
const void* dovah::Herald::detail::RequestApi(std::uint32_t a_version)
{
    if (a_version == DOVAHHERALDRY_API::kApiVersion1) return Table();
    if (a_version == DOVAHHERALDRY_API::kApiVersion2) return Table2();
    return nullptr;
}
