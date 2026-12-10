#pragma once

#include <RE/G/GFxMovieView.h>
#include <RE/I/IMenu.h>

namespace dovah
{
    class DamageMenu final : public RE::IMenu
    {
    public:
        inline static constexpr std::string_view MENU_NAME = "DovahDamageOverlay";
        inline static constexpr std::string_view MOVIE_PATH = "DovahDamage";

        DamageMenu();
        ~DamageMenu() override = default;

        static RE::IMenu* Create();
        static void Register();
        static void Show();
        // game thread, from Renderer::Prepare: logs once when the overlay's updates arrive on another thread
        static void ReportThreads() noexcept;

        RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& message) override;
        void AdvanceMovie(float interval, std::uint32_t currentTime) override;
    };
}
