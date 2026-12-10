#include "pch.h"
#include "Plugin.h"

#include "HeraldParts.h"

#include "GameThread.h"
#include "HomeBanners.h"
#include "SelfTest.h"
#include "StandingBanners.h"
#include "Textures.h"
#include "core/CoSaveLimits.h"
#include "core/Homes.h"

namespace dovah::Herald::detail
{
    constexpr std::uint32_t kRecord = 'ARMS';
    constexpr std::uint32_t kBannerRecord = 'BANR';
    constexpr std::uint32_t kProvisionalRecord = 'PROV';  // DHR-38; saves from before 0.4.1 have none
    constexpr std::uint32_t kDifferenceRecord = 'DIFF';   // DHR-41: followers who bear the player's arms differenced
    constexpr std::uint32_t kOwnerRecord = 'SBOW';        // DHR-41: standing banners given to followers
    constexpr std::uint32_t kHorseRecord = 'HRSE';        // DHR-42: whose arms each barded horse shows
    constexpr std::uint32_t kHorseVersion = 1;
    constexpr std::uint32_t kEarnedRecord = 'ERND';       // DHR-20: what this save has earned
    constexpr std::uint32_t kLiveryRecord = 'LVRY';       // DHR-100: the house livery; saves from before 0.4.52 have none
    constexpr std::uint32_t kPackedStandsRecord = 'HBPK';  // cells whose automatic home stand was taken down
}

namespace dovah::Herald
{
    using namespace detail;

    void OnSave(SKSE::SerializationInterface* a_intfc)
    {
        const auto bytes = Store().Write();
        if (!a_intfc->OpenRecord(kRecord, ArmsStore::kFormatVersion) || !a_intfc->WriteRecordData(bytes.data(), static_cast<std::uint32_t>(bytes.size())))
            logger::error("co-save: could not write the arms record");
        const auto banners = Banners().Write();
        if (!a_intfc->OpenRecord(kBannerRecord, BannerStore::kFormatVersion) || !a_intfc->WriteRecordData(banners.data(), static_cast<std::uint32_t>(banners.size())))
            logger::error("co-save: could not write the banner record");
        const auto provisional = Store().WriteProvisional();
        if (!a_intfc->OpenRecord(kProvisionalRecord, ArmsStore::kProvisionalVersion) ||
            !a_intfc->WriteRecordData(provisional.data(), static_cast<std::uint32_t>(provisional.size())))
            logger::error("co-save: could not write the provisional arms record");
        const auto differences = Store().WriteDifferences();
        if (!a_intfc->OpenRecord(kDifferenceRecord, ArmsStore::kDifferenceVersion) ||
            !a_intfc->WriteRecordData(differences.data(), static_cast<std::uint32_t>(differences.size())))
            logger::error("co-save: could not write the followers' differences record");
        {
            // DHR-42: each horse's form ID and the key it shows
            std::vector<std::uint8_t> horses;
            const auto                u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) horses.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
            u32(static_cast<std::uint32_t>(g_horseArms.size()));
            for (const auto& [id, key] : g_horseArms) {
                u32(id);
                u32(static_cast<std::uint32_t>(key.size()));
                horses.insert(horses.end(), key.begin(), key.end());
            }
            if (!a_intfc->OpenRecord(kHorseRecord, kHorseVersion) || !a_intfc->WriteRecordData(horses.data(), static_cast<std::uint32_t>(horses.size())))
                logger::error("co-save: could not write the barded horses record");
        }
        const auto earned = g_earned.Write();  // DHR-20
        if (!a_intfc->OpenRecord(kEarnedRecord, Earned::kFormatVersion) || !a_intfc->WriteRecordData(earned.data(), static_cast<std::uint32_t>(earned.size())))
            logger::error("co-save: could not write the earned parts record");
        const auto owners = StandingBanners::WriteOwners();
        if (!a_intfc->OpenRecord(kOwnerRecord, StandingBanners::kOwnersVersion) || !a_intfc->WriteRecordData(owners.data(), static_cast<std::uint32_t>(owners.size())))
            logger::error("co-save: could not write the standing banners' owners record");
        const auto livery = Store().WriteLivery();  // DHR-100
        if (!a_intfc->OpenRecord(kLiveryRecord, ArmsStore::kLiveryVersion) || !a_intfc->WriteRecordData(livery.data(), static_cast<std::uint32_t>(livery.size())))
            logger::error("co-save: could not write the house livery record");
        const auto packedStands = HomeBanners::WritePackedStands();
        if (!packedStands.empty() && (!a_intfc->OpenRecord(kPackedStandsRecord, homes::kPackedStandsVersion) ||
            !a_intfc->WriteRecordData(packedStands.data(), static_cast<std::uint32_t>(packedStands.size()))))
            logger::error("co-save: could not write the packed home stands record");
    }

    namespace
    {
        // DHUB-215: the records that are applied once the arms are read (a damaged arms record clears the whole store),
        // kept from LoadRecord until FinishLoad
        struct Staged
        {
            std::vector<std::uint8_t> provisional, differences, livery;
            std::uint32_t             provisionalVersion = 0, differencesVersion = 0, liveryVersion = 0;
            bool                      differencesRead = false, liveryRead = false;
            bool                      any = false;  // a record of ours was read in this load
        };
        Staged g_staged;

        void ClearLoaded()
        {
            Store().Clear();
            g_provisionalRead = false;
            Banners().Clear();
            StandingBanners::ClearOwners();
            HomeBanners::ClearPackedStands();
            g_horseArms.clear();
            g_earned = {};
            g_staged = {};
        }

        void ReadRecord(std::uint32_t type, std::uint32_t version, const std::vector<std::uint8_t>& bytes, const SKSE::SerializationInterface* a_intfc)
        {
            const auto length = static_cast<std::uint32_t>(bytes.size());
            if (type == kEarnedRecord) {
                if (!g_earned.Read(bytes, version))
                    logger::warn("co-save: the earned parts record (version {}) could not be read", version);
                return;
            }
            if (type == kHorseRecord) {
                std::size_t at = 0;
                bool        ok = version == kHorseVersion;
                const auto  u32 = [&]() -> std::uint32_t {
                    if (at + 4 > bytes.size()) { ok = false; return 0; }
                    std::uint32_t v = 0;
                    for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(bytes[at + i]) << (8 * i);
                    at += 4;
                    return v;
                };
                const auto count = ok ? u32() : 0;
                for (std::uint32_t i = 0; ok && i < count && i < 4096; ++i) {
                    const RE::FormID id = u32();
                    const auto       size = u32();
                    if (!ok || size > 512 || at + size > bytes.size()) { ok = false; break; }
                    std::string key(bytes.begin() + static_cast<std::ptrdiff_t>(at), bytes.begin() + static_cast<std::ptrdiff_t>(at + size));
                    at += size;
                    RE::FormID now = 0;
                    if (a_intfc && a_intfc->ResolveFormID(id, now)) g_horseArms[now] = std::move(key);  // a horse no longer there is dropped
                }
                if (!ok) logger::warn("co-save: the barded horses record (version {}) could not be read", version);
                else if (!g_horseArms.empty()) logger::info("co-save: {} barded horses", g_horseArms.size());
                return;
            }
            if (type == kPackedStandsRecord) {
                if (length > homes::kMaxPackedStands * 4) {
                    logger::warn("co-save: the packed home stands record is too large");
                    return;
                }
                if (!HomeBanners::ReadPackedStands(bytes, version, a_intfc))
                    logger::warn("co-save: the packed home stands record (version {}) could not be read", version);
                return;
            }
            if (type == kLiveryRecord) {  // DHR-100: applied once the arms are read, as the differences are
                g_staged.livery = bytes;
                g_staged.liveryVersion = version;
                g_staged.liveryRead = true;
                return;
            }
            if (type == kDifferenceRecord) {
                g_staged.differences = bytes;
                g_staged.differencesVersion = version;
                g_staged.differencesRead = true;
                return;
            }
            if (type == kOwnerRecord) {
                if (!StandingBanners::ReadOwners(bytes, version, a_intfc))
                    logger::warn("co-save: the standing banners' owners record (version {}) could not be read", version);
                return;
            }
            if (type == kProvisionalRecord) {
                // applied once the arms are read: a damaged arms record clears the whole store
                g_staged.provisional = bytes;
                g_staged.provisionalVersion = version;
                g_provisionalRead = true;
                return;
            }
            if (type == kBannerRecord) {
                std::size_t skipped = 0;
                if (!Banners().Read(bytes, version, &skipped))
                    logger::warn("co-save: the banner record (version {}) could not be read; this save starts without banners", version);
                else
                    logger::info("co-save: banners for {} actors{}", Banners().Size(), skipped ? std::format(", {} skipped as no longer valid", skipped) : std::string());
                return;
            }
            if (type != kRecord) return;
            std::size_t skipped = 0;
            if (!Store().Read(bytes, version, &skipped)) {
                logger::warn("co-save: the arms record (version {}) could not be read; this save starts without arms", version);
                return;
            }
            logger::info("co-save: arms for {} actors{}", Store().Size(), skipped ? std::format(", {} skipped as no longer valid", skipped) : std::string());
        }
    }

    // DHUB-215: the records are DovahHeraldry's, with the same tags, versions and bytes, now in DovahHub's co-save (WYFR)
    bool OwnsRecord(std::uint32_t a_type)
    {
        switch (a_type) {
        case kRecord:
        case kBannerRecord:
        case kProvisionalRecord:
        case kDifferenceRecord:
        case kOwnerRecord:
        case kHorseRecord:
        case kEarnedRecord:
        case kLiveryRecord:
        case kPackedStandsRecord: return true;
        default: return false;
        }
    }

    // DHR-73: nothing in a damaged co-save may end the game's load (an exception out of SKSE's callback would): the
    // save loads as one without this mod's records, as a damaged record does.
    void LoadRecord(std::uint32_t a_type, std::uint32_t a_version, const std::vector<std::uint8_t>& a_bytes, const SKSE::SerializationInterface* a_intfc)
    {
        try {
            g_staged.any = true;
            ReadRecord(a_type, a_version, a_bytes, a_intfc);
        } catch (const std::exception& e) {
            logger::error("co-save: could not be read ({}); this save starts without its arms, banners and barded horses", e.what());
            ClearLoaded();
        }
    }

    // a record as DovahHub's co-save load meets it
    void LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version, std::uint32_t a_length)
    {
        // DHR-73: a length no record of ours has is a damaged co-save; SKSE moves past what isn't read
        if (!cosave::Fits(a_length)) {
            logger::warn("co-save: a record ({:08X}, version {}) says it is {} bytes, more than this mod ever writes; skipped as damaged", a_type, a_version, a_length);
            return;
        }
        std::vector<std::uint8_t> bytes(a_length);
        if (a_intfc->ReadRecordData(bytes.data(), a_length) != a_length) {
            logger::warn("co-save: a record ({:08X}, version {}) was cut short; skipped", a_type, a_version);
            return;
        }
        LoadRecord(a_type, a_version, bytes, a_intfc);
    }

    bool LoadedAny() { return g_staged.any; }

    // the records read are applied together: the provisional arms, the followers' differences and the livery
    void FinishLoad()
    {
        if (!g_staged.any) return;
        try {
            Store().SetProvisional("player", false);
            if (g_provisionalRead) {
                if (!Store().ReadProvisional(g_staged.provisional, g_staged.provisionalVersion))
                    logger::warn("co-save: the provisional arms record (version {}) could not be read", g_staged.provisionalVersion);
                else if (Store().Provisional("player")) logger::info("co-save: the player's arms are provisional (seeded before a standing stone)");
            }
            if (g_staged.differencesRead) {
                if (!Store().ReadDifferences(g_staged.differences, g_staged.differencesVersion))
                    logger::warn("co-save: the followers' differences record (version {}) could not be read", g_staged.differencesVersion);
                else if (!Store().Differenced().empty()) logger::info("co-save: {} followers bear your arms with a difference", Store().Differenced().size());
            }
            Store().SetLivery(Difference::None);  // DHR-100: off unless the save has one
            if (g_staged.liveryRead) {
                if (!Store().ReadLivery(g_staged.livery, g_staged.liveryVersion))
                    logger::warn("co-save: the house livery record (version {}) could not be read; it is off", g_staged.liveryVersion);
                else if (Store().Livery() != Difference::None) logger::info("co-save: house livery, your arms with a {}", Name(Store().Livery()));
            }
        } catch (const std::exception& e) {
            logger::error("co-save: could not be read ({}); this save starts without its arms, banners and barded horses", e.what());
            ClearLoaded();
        }
        g_staged = {};
    }

    // DHUB-215: the save's data, on or off; with the feature running, also what it set up in the world (a_world)
    void Revert(bool a_world)
    {
        GameThread::NewSave();  // DHR-95: the pump's delays from the save before are dropped
        if (a_world) {
            SelfTest::Abandon();  // DHR-47: a run still going leaves the next save alone
            StandingBanners::Reset();
            HomeBanners::Reset();  // DHR-83
            Textures::Clear();
        }
        g_staged = {};
        HomeBanners::ClearPackedStands();
        ++g_game;  // the page's undo history and choices belong to the game before
        Store().Clear();
        g_provisionalRead = false;
        Banners().Clear();
        g_texActors.clear();
        g_horseArms.clear();
        g_bardingInUse = false;
        StandingBanners::ClearOwners();
        {
            std::lock_guard lock(g_marriedLock);
            g_married.reset();
            g_children.clear();
            g_spouses.clear();
            g_family = {};
            g_familyTest = false;
        }
        g_earned = {};
    }
}
