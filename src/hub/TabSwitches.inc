    // --- DHUB-195: The optional tabs (each on when its add-on's marker file is there) and the portrait store: its folders, backups and the carry-over from older versions. is in src/TabSwitches.cpp; the names stay as they were here. ---
    using DovahHub::TabSwitches::Module;
    using DovahHub::TabSwitches::kModuleNames;
    using DovahHub::TabSwitches::ModuleOn;
    using DovahHub::TabSwitches::DetectModules;
    using DovahHub::TabSwitches::ModuleListJson;
    using DovahHub::TabSwitches::GetPortraitStore;
    using DovahHub::TabSwitches::GetCharacterCardDirectory;
    using DovahHub::TabSwitches::FoldPerSaveFolders;
    using DovahHub::TabSwitches::BackUpPortraitFile;
    using DovahHub::TabSwitches::CarryOverFromWayframe;
    using DovahHub::TabSwitches::MigratePortraitFolder;
