#include "pch.h"
#include "Plugin.h"

#include "HeraldParts.h"

#include "Textures.h"
#include "core/ArmsStore.h"
#include "core/Localization.h"
#include "core/SelfTest.h"

namespace dovah::Herald::detail
{

}

namespace dovah::Herald
{
    using namespace detail;

    // ---- DHR-47: what the self-test drives ---------------------------------------------------------------------------
    namespace Testing
    {
        void SetTestActor(RE::FormID a_actor) { g_testActor = a_actor; }

        const DOVAHHUB_API::DovahHubApi1* Hub() { return g_hub; }
        DOVAHHUB_API::ModuleId            Module() { return g_module; }
        bool                              HubNoticeShown() { return g_hubNoticeShown; }

        std::string Request(std::string_view a_request, std::string_view a_json) { return HandleRequest(a_request, a_json, Context()).value_or(std::string()); }

        std::uint32_t StateRequests() { return g_stateRequests; }

        void Changed(std::string_view a_actor) { Context().changed(a_actor); }

        std::optional<std::string> PlayerSvg(int a_kind)
        {
            switch (static_cast<Textures::Kind>(a_kind)) {
            case Textures::Kind::Cloth: return PlayerClothSvg();
            case Textures::Kind::Painted: return PlayerShieldSvg();
            case Textures::Kind::Cape: return PlayerCapeSvg();
            case Textures::Kind::Barding: return PlayerBardingSvg();
            case Textures::Kind::Tabard: return PlayerTabardSvg();
            default: return std::nullopt;
            }
        }

        bool BardingInUse() { return g_bardingInUse; }

        void SetBardingInUse(bool a_inUse)
        {
            if (a_inUse) {
                UseTextures("player");
                return;
            }
            g_bardingInUse = false;
            Textures::Refresh(Textures::Kind::Barding, std::nullopt);
        }

        void ForgetActor(const std::string& a_key)
        {
            std::erase(g_texActors, a_key);
            for (int kind = 0; kind < static_cast<int>(Textures::Kind::kCount); ++kind) Textures::Refresh(a_key, static_cast<Textures::Kind>(kind), std::nullopt);
            Store().Erase(a_key);
        }

        void NameItems(std::string_view a_language) { NameItemsIn(a_language); }

        std::string CheckNames(std::string_view a_language)
        {
            auto*       data = RE::TESDataHandler::GetSingleton();
            std::string out;
            for (const auto& [id, english] : ItemNames()) {
                auto*             form = data ? data->LookupForm(id, "DovahHeraldry.esp") : nullptr;
                auto*             name = form ? form->As<RE::TESFullName>() : nullptr;
                const std::string want(Translate(english, a_language));
                const std::string has = name ? std::string(name->fullName.c_str()) : std::string("(no form)");
                if (has != want) out += std::format("{}{}: wanted \"{}\", has \"{}\"", out.empty() ? "" : "; ", english, want, has);
            }
            return out;
        }

        std::optional<std::string> LookUpSpouse()
        {
            ReadFamily();
            const auto spouse = Spouse();
            return spouse ? std::optional<std::string>(spouse->name) : std::nullopt;
        }

        void UseFamily(const std::optional<heraldry::Family>& a_family)
        {
            if (a_family) {
                g_familyTest = true;
                g_family = *a_family;
                Spouse();
                return;
            }
            g_familyTest = false;
            ReadFamily();
        }

        std::string FamilySummary()
        {
            if (!DOVAHHUB_API::HasFamily(g_hub)) return {};
            return std::format("DovahHub lists {} spouse(s) and {} child(ren)", g_family.spouses.size(), g_family.children.size());
        }

        std::optional<heraldry::Arms> ArmsOf(std::string_view a_key) { return MemberArms(Context(), a_key); }

        void SetSpouse(const std::string& a_key, const std::string& a_name)
        {
            Married married{ a_key, a_name, ArmsFor(Store(), a_key, [&] { return FollowerCharacter(a_key); }) };
            std::lock_guard lock(g_marriedLock);
            g_married = std::move(married);
        }

        heraldry::Earned EarnedNow() { return g_earned; }
        void             SetEarned(const heraldry::Earned& a_earned) { g_earned = a_earned; }
        void             QuietStory(bool a_quiet) { g_quietStory = a_quiet; }

        std::string ReadThaneRecord(std::vector<heraldry::Hold>& a_thane)
        {
            const auto read = detail::ReadThanes();
            a_thane = read.thane;
            if (!read.script) return read.why;
            if (!read.missing.empty()) return "FavorJarlsMakeFriendsScript has no " + read.missing.front();
            return {};
        }

        void CheckThanes() { detail::CheckThanes(); }

        std::vector<heraldry::Grant> ReadOffices() { return detail::ReadOffices(); }
        void                         CheckOffices() { detail::CheckOffices(); }

        std::string ReadDeeds()
        {
            const auto r = detail::ReadDeeds();
            return std::format("{}; {}", r.stable ? (r.foal ? "DovahStable: a foal born" : "DovahStable: no foal yet") : "no DovahStable",
                               r.works ? (r.reclamator ? "DovahWorks: a Reclamator built" : "DovahWorks: no Reclamator yet") : "no DovahWorks");
        }

        void FeedSouls(float a_souls)
        {
            detail::FeedSouls(a_souls);
        }

        void SelfTestFlagOff()
        {
            g_settings.selfTest = false;
            std::string text;
            {
                std::ifstream file(IniPath(), std::ios::binary);
                if (!file) return;
                text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            }
            const auto off = selftest::FlagOff(text);
            if (off == text) return;
            std::ofstream file(IniPath(), std::ios::binary | std::ios::trunc);
            if (!file || !(file << off)) logger::warn("self-test: could not set bSelfTest back to 0 in {}", PathText(IniPath()));
            else logger::info("self-test: bSelfTest set back to 0, so it runs once");
        }

        std::string RoundTrip(std::string& a_summary)
        {
            std::vector<std::string_view> bad;
            ArmsStore                     arms;
            const auto                    armsBytes = Store().Write();
            if (!arms.Read(armsBytes, ArmsStore::kFormatVersion) || arms.Write() != armsBytes || !(arms.Get("player") == Store().Get("player"))) bad.push_back("arms");
            const auto provisional = Store().WriteProvisional();
            if (!arms.ReadProvisional(provisional, ArmsStore::kProvisionalVersion) || arms.WriteProvisional() != provisional ||
                arms.Provisional("player") != Store().Provisional("player"))
                bad.push_back("provisional");
            const auto differences = Store().WriteDifferences();
            if (!arms.ReadDifferences(differences, ArmsStore::kDifferenceVersion) || arms.WriteDifferences() != differences) bad.push_back("differences");
            BannerStore banners;
            const auto  bannerBytes = Banners().Write();
            if (!banners.Read(bannerBytes, BannerStore::kFormatVersion) || banners.Write() != bannerBytes) bad.push_back("banners");
            Earned     earned;
            const auto earnedBytes = g_earned.Write();
            if (!earned.Read(earnedBytes, Earned::kFormatVersion) || !(earned == g_earned)) bad.push_back("earned");
            a_summary = std::format("arms for {} ({} bytes), provisional, differences, banners for {}, earned", Store().Size(), armsBytes.size(), Banners().Size());
            std::string out;
            for (const auto b : bad) out += (out.empty() ? "" : ", ") + std::string(b);
            return out;
        }
    }
}
