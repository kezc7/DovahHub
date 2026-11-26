    // --- DHUB-195: the Mods tab (SkyUI's own MCM functions run on each mod's menu script, and the page's calls) is in src/Mcm.cpp; the names stay as they were here. ---
    using DovahHub::Mcm::ResetMcm;
    using DovahHub::Mcm::CloseMcmMod;
    using DovahHub::Mcm::OnWebGetMods;
    using DovahHub::Mcm::OnWebOpenMod;
    using DovahHub::Mcm::OnWebOpenModPage;
    using DovahHub::Mcm::OnWebHighlightModOption;
    using DovahHub::Mcm::OnWebCloseMod;
    using DovahHub::Mcm::OnWebModAction;
