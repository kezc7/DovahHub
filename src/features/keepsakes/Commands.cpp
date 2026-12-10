#include "pch.h"
#include "Plugin.h"

#include "Commands.h"

#include <charconv>

#include "Bounties.h"
#include "Letters.h"
#include "api/Chronicle_API.h"
#include "PosterWalls.h"
#include "SelfTest.h"
#include "Trophies.h"

namespace keepsakes::commands
{
    namespace
    {
        const CHRONICLE_API::ChronicleApi1* g_chat = nullptr;

        void Reply(const std::string& a_text)
        {
            logger::info("Command: {}", a_text);
            if (g_chat) g_chat->Send(CHRONICLE_API::Kind::Mod, "keepsakes", nullptr, a_text.c_str());
        }

        std::string_view Trim(std::string_view a_text)
        {
            while (!a_text.empty() && a_text.front() == ' ') a_text.remove_prefix(1);
            while (!a_text.empty() && a_text.back() == ' ') a_text.remove_suffix(1);
            return a_text;
        }

        bool OnMark(const char*, const char* a_args, void*)
        {
            const auto m = posterwalls::Mark(Trim(a_args ? a_args : ""));
            if (m.ok) Reply(std::format("Marked a poster spot for {} at ({:.0f}, {:.0f}, {:.0f}), facing {:.0f}. Saved in {}.", m.hold, m.x, m.y, m.z, m.heading, m.path));
            else if (m.why == "hold") Reply("Not marked: name the hold (Whiterun, Rift, Haafingar, Eastmarch, Reach, Falkreath, Hjaalmarch, Pale, Winterhold).");
            else Reply("Not marked: " + m.why + ". Look at a wall.");
            return true;
        }

        bool OnKeepsakes(const char*, const char* a_args, void*)
        {
            const auto args = Trim(a_args ? a_args : "");
            const auto space = args.find(' ');
            const auto verb = args.substr(0, space);
            const auto rest = space == std::string_view::npos ? std::string_view{} : Trim(args.substr(space + 1));
            if (verb == "posters") {
                const auto  lines = posterwalls::Report();
                std::string text = std::format("{} spots.", lines.size());
                for (const auto& l : lines)
                    text += std::format(" | {} {}: {}{}{}{}", l.hold, l.kind, l.tier, l.up ? ", poster up" : "", l.torn ? ", torn" : "", l.unusable ? ", no wall found" : "");
                Reply(text);
            } else if (verb == "update") {
                posterwalls::Update("a command");
                Reply("Posters brought up to date.");
            } else if (verb == "bounty") {
                std::int32_t gold = 0;
                std::from_chars(rest.data(), rest.data() + rest.size(), gold);
                const auto  hold = bounties::PlayerHold();
                const auto* info = bounties::Info(hold);
                auto*       data = RE::TESDataHandler::GetSingleton();
                auto*       faction = info && data ? data->LookupForm<RE::TESFaction>(info->faction, "Skyrim.esm") : nullptr;
                if (!faction || gold <= 0) {
                    Reply("Usage: /keepsakes bounty <gold>, standing in one of the nine holds.");
                    return true;
                }
                faction->ModCrimeGold(gold, false);
                bounties::Poll("a command");
                Reply(std::format("Added {} gold of bounty in {}.", gold, bounties::HoldName(hold)));
            } else if (verb == "trophies") {
                Reply(trophies::Report());
            } else if (verb == "letters") {
                Reply(letters::Report());
            } else if (verb == "selftest") {
                std::string why;
                if (selftest::Start("Chronicle's /keepsakes selftest", why, [](const std::string& a_done) { Reply(a_done + " (the steps are in DovahHubKeepsakes.log)"); }))
                    Reply("Self-test started: it changes this save, so use one you can throw away. Close the console and wait for DONE.");
                else Reply("Self-test not started: " + why + ".");
            } else {
                Reply("Usage: /keepsakes posters | update | bounty <gold> | trophies | letters | selftest, and /keepsakes.poster.mark [hold]");
            }
            return true;
        }
    }

    void Install()
    {
        g_chat = CHRONICLE_API::RequestApi();
        if (!g_chat) {
            logger::info("Chronicle not found: no /keepsakes commands (poster spots can still be added by hand to PosterSpots-marked.json)");
            return;
        }
        CHRONICLE_API::CommandId id = 0;
        CHRONICLE_API::CommandDesc mark{};
        mark.size = sizeof(mark);
        mark.prefix = "keepsakes.poster.mark";
        mark.help = "keepsakes.poster.mark [hold]: the wall you look at becomes a poster spot";
        mark.onCommand = &OnMark;
        const auto a = g_chat->RegisterCommand(&mark, &id);
        CHRONICLE_API::CommandDesc main{};
        main.size = sizeof(main);
        main.prefix = "keepsakes";
        main.help = "keepsakes posters | update | bounty <gold> | trophies | letters | selftest";
        main.onCommand = &OnKeepsakes;
        const auto b = g_chat->RegisterCommand(&main, &id);
        logger::info("Chronicle {}: /keepsakes.poster.mark {}, /keepsakes {}", g_chat->hostVersion, static_cast<int>(a), static_cast<int>(b));
    }
}
