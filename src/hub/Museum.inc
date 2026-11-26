    // --- DHUB-195: Legacy of the Dragonborn's museum markers and the Museum tab are in src/Museum.cpp; the names stay as they
    // were here. ---
    using DovahHub::Museum::g_museumMarkers;
    using DovahHub::Museum::MuseumLookup;
    using DovahHub::Museum::g_museumLookup;
    using DovahHub::Museum::MuseumStates;
    using DovahHub::Museum::ResetMuseumLists;
    using DovahHub::Museum::FindMuseumLists;
    using DovahHub::Museum::BuildMuseumStates;
    using DovahHub::Museum::MuseumStateJson;
    using DovahHub::Museum::OnWebGetMuseum;
    using DovahHub::Museum::OnWebMuseumPage;

    using DovahHub::ItemCategories::ItemSubtype;  // DHUB-195: src/ItemCategories.cpp

    // DHUB-195: form keys are in src/FormKeys.cpp.
    using DovahHub::FormKeys::HexFormId;
    using DovahHub::FormKeys::FormKey;

    using DovahHub::SafeNumber::FormatRecordValue;  // DHUB-195: src/SafeNumber.h

    // DHUB-195: the Inventory tab's refresh is in src/Inventory.cpp.
    using DovahHub::Inventory::RefreshInventory;
