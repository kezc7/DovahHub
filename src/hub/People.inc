    // --- People. "People you've met" = every unique, named NPC reference for which the game's
    // GetTalkedToPC dialogue condition is true. DHUB-195: the helpers that read what the game knows about a person are
    // in src/PeopleFacts.cpp; the names stay as they were here. ---
    using DovahHub::PeopleFacts::IsRetiredLivingPerson;
    using DovahHub::PeopleFacts::HasTalkedToPlayer;
    using DovahHub::PeopleFacts::RelationshipName;
    using DovahHub::PeopleFacts::FactionRankTitle;
    using DovahHub::PeopleFacts::HoldOf;
