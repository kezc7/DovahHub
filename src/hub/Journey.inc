    // --- The Journey log. DHUB-195: in src/JourneyLog.cpp; the names stay as they were here. ---
    using DovahHub::JourneyLog::JourneyEntry;
    using DovahHub::JourneyLog::kMaxJourneyEntries;
    using DovahHub::JourneyLog::g_journeyMutex;
    using DovahHub::JourneyLog::g_journey;
    using DovahHub::JourneyLog::g_journeyDropped;
    using DovahHub::JourneyLog::AddJourneyEntry;
    using DovahHub::JourneyLog::SkillName;
    using DovahHub::JourneyLog::JourneySink;
    using DovahHub::JourneyLog::RefreshJourney;
