#include "pch.h"
#include "Plugin.h"

#include "HeraldParts.h"

#include "Textures.h"
#include "core/heraldry/Render.h"

namespace dovah::Herald::detail
{
    std::vector<std::string> g_texActors;
    bool                     g_bardingInUse = false;

    // the design the player shows, drawn on cloth for the in-world texture (DHR-29), in their finish
    std::optional<std::string> PlayerClothSvg()
    {
        RenderOptions options{ "dhr-tex-", 0, g_settings.finish, false };
        options.cloth = true;
        if (Banners().Shown("player"))
            if (const auto banner = Banners().Get("player")) return RenderBanner(*banner, options);
        if (const auto arms = Store().Get("player")) return RenderSvg(*arms, options);
        return std::nullopt;
    }

    // the player's arms painted for the shield's face in the world (DHR-35), in their finish; a banner design is
    // never on the shield
    std::optional<std::string> PlayerShieldSvg()
    {
        RenderOptions options{ "dhr-sh-", 0, g_settings.finish, false };
        options.shield = true;
        if (const auto arms = Store().Get("player")) return RenderSvg(*arms, options);
        return std::nullopt;
    }

    // the cape's cloth (DHR-36): the player's field colour with their arms on the upper back
    std::optional<std::string> PlayerCapeSvg()
    {
        RenderOptions options{ "dhr-cp-", 0, g_settings.finish, false };
        options.cape = true;
        if (const auto arms = Store().Get("player")) return RenderSvg(*arms, options);
        return std::nullopt;
    }

    // a horse's barding in the player's arms (DHR-42)
    std::optional<std::string> PlayerBardingSvg()
    {
        RenderOptions options{ "dhr-bd-", 0, g_settings.finish, false };
        options.barding = true;
        if (const auto arms = Store().Get("player")) return RenderSvg(*arms, options);
        return std::nullopt;
    }

    // the tabard's two panels (DHR-23): the player's arms as a banner of arms on each, trimmed in their metal
    std::optional<std::string> PlayerTabardSvg()
    {
        RenderOptions options{ "dhr-tb-", 0, g_settings.finish, false };
        options.tabard = true;
        if (const auto arms = Store().Get("player")) return RenderSvg(*arms, options);
        return std::nullopt;
    }

    void RefreshTexture()
    {
        Textures::Refresh(Textures::Kind::Cloth, PlayerClothSvg());
        Textures::Refresh(Textures::Kind::Painted, PlayerShieldSvg());
        Textures::Refresh(Textures::Kind::Cape, PlayerCapeSvg());
        Textures::Refresh(Textures::Kind::Tabard, PlayerTabardSvg());
        if (g_bardingInUse) Textures::Refresh(Textures::Kind::Barding, PlayerBardingSvg());
    }

    std::optional<Arms> FollowerArms(const std::string& a_key)
    {
        return MemberArms(Context(), a_key);  // DHR-49: a child of the family bears the family arms with their mark
    }

    // a follower's textures: their arms on cloth, on a shield, a cape, a barding and a tabard, in the player's finish
    void RefreshFollower(const std::string& a_key)
    {
        const auto arms = FollowerArms(a_key);
        const auto draw = [&](auto a_set) -> std::optional<std::string> {
            if (!arms) return std::nullopt;
            RenderOptions options{ "dhr-f-", 0, g_settings.finish, false };
            a_set(options);
            return RenderSvg(*arms, options);
        };
        Textures::Refresh(a_key, Textures::Kind::Cloth, draw([](RenderOptions& o) { o.cloth = true; }));
        Textures::Refresh(a_key, Textures::Kind::Painted, draw([](RenderOptions& o) { o.shield = true; }));
        Textures::Refresh(a_key, Textures::Kind::Cape, draw([](RenderOptions& o) { o.cape = true; }));
        Textures::Refresh(a_key, Textures::Kind::Barding, draw([](RenderOptions& o) { o.barding = true; }));
        Textures::Refresh(a_key, Textures::Kind::Tabard, draw([](RenderOptions& o) { o.tabard = true; }));
    }
}

namespace dovah::Herald
{
    using namespace detail;

    void UseTextures(const std::string& a_key)
    {
        if (a_key.empty()) return;
        if (a_key == "player") {
            // only the barding is drawn on demand for the player; the rest always is
            if (!g_bardingInUse) {
                g_bardingInUse = true;
                Textures::Refresh(Textures::Kind::Barding, PlayerBardingSvg());
            }
            return;
        }
        if (std::ranges::find(g_texActors, a_key) == g_texActors.end()) {
            g_texActors.push_back(a_key);
            logger::info("textures: drawing {}'s arms for what of ours they show", a_key);
        }
        RefreshFollower(a_key);
    }
}
