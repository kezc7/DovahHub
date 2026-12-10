#include "pch.h"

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

    void LoadRecords(SKSE::SerializationInterface* a_intfc)
    {
        std::uint32_t type = 0, version = 0, length = 0;
        Banners().Clear();  // a save from before banners has no banner record
        g_provisionalRead = false;
        std::vector<std::uint8_t> provisional, differences, livery;
        std::uint32_t             provisionalVersion = 0, differencesVersion = 0, liveryVersion = 0;
        bool                      differencesRead = false, liveryRead = false;
        StandingBanners::ClearOwners();
        HomeBanners::ClearPackedStands();
        g_horseArms.clear();
        g_earned = {};  // a save from before DHR-20 has earned nothing yet (the load check looks at its souls)
        while (a_intfc->GetNextRecordInfo(type, version, length)) {
            // DHR-73: a length no record of ours has is a damaged co-save; SKSE moves past what isn't read
            if (!cosave::Fits(length)) {
                logger::warn("co-save: a record ({:08X}, version {}) says it is {} bytes, more than this mod ever writes; skipped as damaged", type, version, length);
                continue;
            }
            if (type == kEarnedRecord) {
                std::vector<std::uint8_t> bytes(length);
                if (a_intfc->ReadRecordData(bytes.data(), length) != length || !g_earned.Read(bytes, version))
                    logger::warn("co-save: the earned parts record (version {}) could not be read", version);
                continue;
            }
            if (type == kHorseRecord) {
                std::vector<std::uint8_t> bytes(length);
                std::size_t               at = 0;
                bool                      ok = a_intfc->ReadRecordData(bytes.data(), length) == length && version == kHorseVersion;
                const auto                u32 = [&]() -> std::uint32_t {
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
                    if (a_intfc->ResolveFormID(id, now)) g_horseArms[now] = std::move(key);  // a horse no longer there is dropped
                }
                if (!ok) logger::warn("co-save: the barded horses record (version {}) could not be read", version);
                else if (!g_horseArms.empty()) logger::info("co-save: {} barded horses", g_horseArms.size());
                continue;
            }
            if (type == kPackedStandsRecord) {
                if (length > homes::kMaxPackedStands * 4) {
                    logger::warn("co-save: the packed home stands record is too large");
                    continue;
                }
                std::vector<std::uint8_t> bytes(length);
                if (a_intfc->ReadRecordData(bytes.data(), length) != length || !HomeBanners::ReadPackedStands(bytes, version, a_intfc))
                    logger::warn("co-save: the packed home stands record (version {}) could not be read", version);
                continue;
            }
            if (type == kLiveryRecord) {  // DHR-100: applied once the arms are read, as the differences are
                livery.resize(length);
                liveryVersion = version;
                liveryRead = a_intfc->ReadRecordData(livery.data(), length) == length;
                continue;
            }
            if (type == kDifferenceRecord) {
                differences.resize(length);
                differencesVersion = version;
                differencesRead = a_intfc->ReadRecordData(differences.data(), length) == length;
                continue;
            }
            if (type == kOwnerRecord) {
                std::vector<std::uint8_t> bytes(length);
                if (a_intfc->ReadRecordData(bytes.data(), length) != length || !StandingBanners::ReadOwners(bytes, version, a_intfc))
                    logger::warn("co-save: the standing banners' owners record (version {}) could not be read", version);
                continue;
            }
            if (type == kProvisionalRecord) {
                // applied once the arms are read: a damaged arms record clears the whole store
                provisional.resize(length);
                provisionalVersion = version;
                g_provisionalRead = a_intfc->ReadRecordData(provisional.data(), length) == length;
                continue;
            }
            if (type == kBannerRecord) {
                std::vector<std::uint8_t> bytes(length);
                std::size_t               skipped = 0;
                if (a_intfc->ReadRecordData(bytes.data(), length) != length || !Banners().Read(bytes, version, &skipped))
                    logger::warn("co-save: the banner record (version {}) could not be read; this save starts without banners", version);
                else
                    logger::info("co-save: banners for {} actors{}", Banners().Size(), skipped ? std::format(", {} skipped as no longer valid", skipped) : std::string());
                continue;
            }
            if (type != kRecord) continue;
            std::vector<std::uint8_t> bytes(length);
            std::size_t               skipped = 0;
            if (a_intfc->ReadRecordData(bytes.data(), length) != length || !Store().Read(bytes, version, &skipped)) {
                logger::warn("co-save: the arms record (version {}) could not be read; this save starts without arms", version);
                continue;
            }
            logger::info("co-save: arms for {} actors{}", Store().Size(), skipped ? std::format(", {} skipped as no longer valid", skipped) : std::string());
        }
        Store().SetProvisional("player", false);
        if (g_provisionalRead) {
            if (!Store().ReadProvisional(provisional, provisionalVersion)) logger::warn("co-save: the provisional arms record (version {}) could not be read", provisionalVersion);
            else if (Store().Provisional("player")) logger::info("co-save: the player's arms are provisional (seeded before a standing stone)");
        }
        if (differencesRead) {
            if (!Store().ReadDifferences(differences, differencesVersion)) logger::warn("co-save: the followers' differences record (version {}) could not be read", differencesVersion);
            else if (!Store().Differenced().empty()) logger::info("co-save: {} followers bear your arms with a difference", Store().Differenced().size());
        }
        Store().SetLivery(Difference::None);  // DHR-100: off unless the save has one
        if (liveryRead) {
            if (!Store().ReadLivery(livery, liveryVersion)) logger::warn("co-save: the house livery record (version {}) could not be read; it is off", liveryVersion);
            else if (Store().Livery() != Difference::None) logger::info("co-save: house livery, your arms with a {}", Name(Store().Livery()));
        }
    }

    // DHR-73: nothing in a damaged co-save may end the game's load (an exception out of SKSE's callback would): the
    // save loads as one without this mod's records, as a damaged record does.
    void OnLoad(SKSE::SerializationInterface* a_intfc)
    {
        try {
            LoadRecords(a_intfc);
        } catch (const std::exception& e) {
            logger::error("co-save: could not be read ({}); this save starts without its arms, banners and barded horses", e.what());
            Store().Clear();
            g_provisionalRead = false;
            Banners().Clear();
            StandingBanners::ClearOwners();
            HomeBanners::ClearPackedStands();
            g_horseArms.clear();
            g_earned = {};
        }
    }

    void OnRevert(SKSE::SerializationInterface*)
    {
        GameThread::NewSave();  // DHR-95: the pump's delays from the save before are dropped
        SelfTest::Abandon();  // DHR-47: a run still going leaves the next save alone
        StandingBanners::Reset();
        HomeBanners::Reset();  // DHR-83
        HomeBanners::ClearPackedStands();
        ++g_game;  // the page's undo history and choices belong to the game before
        Store().Clear();
        g_provisionalRead = false;
        Banners().Clear();
        Textures::Clear();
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
