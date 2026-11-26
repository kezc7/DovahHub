    // --- DHUB-195: the freeze probes (the player's extra-data lock read raw and watched, and the lock tracer) is in src/FreezeProbes.cpp; the names stay as they were here. ---
    using DovahHub::FreezeProbes::ExtraLockState;
    using DovahHub::FreezeProbes::ReadPlayerExtraLock;
    using DovahHub::FreezeProbes::InstallLockTracer;
    using DovahHub::FreezeProbes::StartPlayerLockWatch;
    using DovahHub::FreezeProbes::LogPlayerExtraLock;
