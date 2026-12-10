set_xmakever('3.0.1')
includes('lib/commonlibsse-ng')

set_project('DovahHub')
set_version('0.99.35-beta')
set_license('GPL-3.0-or-later')

set_languages('c++23')
set_warnings('allextra')
set_policy('package.requires_lock', true)
set_toolset('msvc', 'ninja')

add_rules('mode.debug', 'mode.releasedbg', 'mode.release')

-- SE/AE only; VR isn't supported.
target('DovahHub')
    add_deps('commonlibsse-ng')

    add_rules('commonlib.plugin')
    on_load(function(target)
        target:data_set('commonlib.plugin.config', {
            name        = 'DovahHub',
            author      = 'KezC7',
            description = 'DovahHub: Skyrim menus as a web page, on Magelight UI or PrismaUI.'
        })
        -- The version as set_version has it ("0.94.0-beta"), for the page's corner.
        target:add('defines', 'DOVAHHUB_VERSION_TEXT="' .. (target:version() or '') .. '"')
    end)
    -- DHUB-132: the version resource's FileVersion text is numbers only (0.94.0.0), like the FILEVERSION numbers.
    -- CommonLibSSE-NG's rule writes set_version's text with ".0" after it ("0.94.0-beta.0"); a target's on_config runs
    -- after its rules', so this replaces that one value and leaves the submodule as it is.
    on_config(function(target)
        import('core.base.semver')
        local version = semver.new(target:version() or '0.0.0')
        target:set('configvar', 'COMMONLIB_PLUGIN_VERSION', format('%d.%d.%d', version:major(), version:minor(), version:patch()))
    end)

    add_files('src/**.cpp|WebAccess.cpp|features/**.cpp')
    -- Web access uses Winsock 2, which clashes with the windows.h the precompiled header brings in,
    -- so it's compiled on its own with the lean Windows headers.
    add_files('src/WebAccess.cpp', {cxxflags = '/Y-', defines = {'WIN32_LEAN_AND_MEAN', 'NOMINMAX'}})
    add_headerfiles('src/**.h')
    -- main.cpp exceeds COFF's default section limit.
    add_cxxflags('/bigobj', {tools = 'cl'})
    -- DHUB-131: a debug file for every build, the release's too (it ships beside the DLL). xmake makes it /Zi with
    -- /DEBUG; release mode's strip still links with /OPT:REF and /OPT:ICF, which /DEBUG would otherwise turn off,
    -- and its optimisation is unchanged.
    set_symbols('debug')

    -- Vendored miniz (MIT) inflates compressed plugin records and writes PNGs.
    -- No zip APIs, and the zlib-style names stay out of the global namespace.
    add_files('src/third_party/miniz/miniz.c')
    add_defines('MINIZ_NO_ARCHIVE_APIS', 'MINIZ_NO_ZLIB_COMPATIBLE_NAMES')
    add_includedirs('src', '$(projectdir)')
    set_pcxxheader('src/pch.h')

    -- IFileOpenDialog's CLSID_FileOpenDialog/IID_IFileOpenDialog GUIDs are
    -- defined in uuid.lib; ole32/shell32 are already linked transitively via
    -- commonlibsse-ng's own public syslinks.
    add_syslinks('uuid')
    -- Scrapbook JPEGs (Windows Imaging Component).
    add_syslinks('windowscodecs', 'ole32', 'oleaut32')

    after_install(function(target)
        local modsPath = os.getenv('XSE_TES5_MODS_PATH')
        if modsPath then
            local viewDst = path.join(modsPath, 'DovahHub', 'MeridianUI', 'dovahhub')
            os.mkdir(viewDst)
            local webRoot = path.join(os.projectdir(), 'web')
            os.cp(path.join(webRoot, '**'), viewDst, {rootdir = webRoot})
            print('copied Meridian web assets to ' .. viewDst)
        end
    end)

-- PrismaUI probe: opens a copy of the page in PrismaUI and logs what breaks. Dev tool, not shipped.
target('DovahHubPrismaProbe')
    add_deps('commonlibsse-ng')
    add_rules('commonlib.plugin')
    on_load(function(target)
        target:data_set('commonlib.plugin.config', {
            name        = 'DovahHubPrismaProbe',
            author      = 'KezC7',
            description = 'Feasibility probe: DovahHub page in PrismaUI.'
        })
    end)
    add_files('tools/DovahHubPrismaProbe/src/**.cpp')
    add_includedirs('tools/DovahHubPrismaProbe/src')
    set_pcxxheader('tools/DovahHubPrismaProbe/src/pch.h')

-- The game-thread pump's queue (src/api/DovahGameThread.h). Built with DovahHub and run after every build: a
-- failed check fails the build.
target('dhub-pump-tests')
    set_kind('binary')
    add_files('tests/game-thread-pump.cpp')
    add_includedirs('src')
    after_build(function(target)
        os.execv(target:targetfile())
    end)

-- Save-isolation regression, independent of the game runtime. dhub-choice, dhub-homes and dhub-preview run after every
-- build too (DHUB-73): a failed check fails the build.
target('dhub-choice-tests')
    set_kind('binary')
    add_files('tests/character-choices.cpp')
    add_includedirs('src')
    add_undefines('NDEBUG')
    after_build(function(target)
        os.execv(target:targetfile())
    end)

target('dhub-homes-tests')
    set_kind('binary')
    add_files('tests/homes-state.cpp', 'src/HomesState.cpp')
    add_includedirs('src')
    add_undefines('NDEBUG')
    after_build(function(target)
        os.execv(target:targetfile())
    end)

-- DHUB-51: the module creature previews' rules (src/ModulePreviews.h). Built with DovahHub and run after every
-- build: a failed check fails the build.
target('dhub-module-preview-tests')
    set_kind('binary')
    add_files('tests/module-previews.cpp')
    add_includedirs('src')
    add_undefines('NDEBUG')
    after_build(function(target)
        os.execv(target:targetfile())
    end)

-- DHUB-74: the suite self-test's run (src/SelfTest.h): order, turns, time-out, lines. Built with DovahHub and run after
-- every build: a failed check fails the build.
target('dhub-self-test-tests')
    set_kind('binary')
    add_files('tests/self-test.cpp')
    add_includedirs('src')
    add_undefines('NDEBUG')
    after_build(function(target)
        os.execv(target:targetfile())
    end)

-- DHUB-76: DovahHub.ini's [Debug] section (src/DebugSettings.h): read anywhere, written back under [Debug].
target('dhub-debug-settings-tests')
    set_kind('binary')
    add_files('tests/debug-settings.cpp')
    add_includedirs('src')
    add_undefines('NDEBUG')
    after_build(function(target)
        os.execv(target:targetfile())
    end)

target('dhub-preview-tests')
    set_kind('binary')
    add_files('tests/preview-appearance.cpp')
    add_includedirs('src')
    add_undefines('NDEBUG')
    after_build(function(target)
        os.execv(target:targetfile())
    end)

-- DHUB-78: the wardrobe tests, off by default before, are built and run with everything else.
target('dhub-wardrobe-tests')
    set_kind('binary')
    add_files('tests/player-outfit-state.cpp', 'src/PlayerOutfitState.cpp')
    add_includedirs('src')
    add_defines('DOVAHHUB_PLAYER_OUTFIT_TEST')
    add_undefines('NDEBUG')
    after_build(function(target)
        os.execv(target:targetfile())
    end)

target('dhub-wardrobe-context-tests')
    set_kind('binary')
    add_files('tests/player-auto-context.cpp')
    before_build(function(target)
        os.execv('node', { 'tests/player-auto-outfit-source.cjs' }, { curdir = os.projectdir() })
    end)
    after_build(function(target)
        os.execv(target:targetfile())
    end)

target('dhub-wardrobe-sleep-tests')
    set_kind('binary')
    add_files('tests/wardrobe-sleep.cpp')
    add_includedirs('src')
    add_undefines('NDEBUG')
    before_build(function(target)
        os.execv('node', { 'tests/wardrobe-sleep-source.cjs' }, { curdir = os.projectdir() })
    end)
    after_build(function(target)
        os.execv(target:targetfile())
    end)

-- DHUB-78: every other native test, built with DovahHub and run after every build (and so by release.ps1): a failed
-- check fails the build. { file in tests/, extra sources, defines, the source test that writes its production code to
-- build/*.inc first, system libraries, arguments }. Each runs from the project folder (web-access serves web/ from there).
local native_tests = {
    { 'api-key', { 'src/HomesState.cpp' } },
    { 'atlas-state', { 'src/AtlasState.cpp' }, { 'DOVAHHUB_ATLAS_TEST' } },
    { 'bestiary-races' },
    { 'biography', { 'src/BiographyState.cpp', 'src/BiographyNarrative.cpp' }, { 'DOVAHHUB_BIOGRAPHY_TEST' } },
    { 'body-armor' },
    { 'body-fade-regression', {}, {}, 'body-fade-source.cjs' },
    { 'face-tint-regression', {}, {}, 'face-tint-source.cjs' },
    { 'family-facing-regression', {}, {}, 'family-facing-source.cjs' },
    { 'family-state', { 'src/FamilyState.cpp' }, { 'DOVAHHUB_FAMILY_TEST' } },
    { 'head-attachment-regression', {}, {}, 'head-attachment-source.cjs' },
    { 'icon-key' },
    { 'journey-text' },
    { 'js-escape' },
    { 'json-field' },
    { 'work-queue' },
    { 'json-read' },
    { 'page-bridge' },
    { 'safe-number' },
    { 'boundary' },
    { 'save-lifecycle' },
    { 'timer' },
    { 'track-record' },
    { 'ledger-state', { 'src/LedgerState.cpp' }, { 'DOVAHHUB_LEDGER_TEST' } },
    { 'library-book-return' },
    { 'loadout-state', { 'src/LoadoutState.cpp', 'src/PlayerOutfitState.cpp' }, { 'DOVAHHUB_LOADOUT_TEST', 'DOVAHHUB_PLAYER_OUTFIT_TEST' } },
    { 'milestone-table' },
    { 'missing-model-regression', {}, {}, 'missing-model-source.cjs' },
    { 'module-registry', { 'src/ModuleRegistry.cpp' }, { 'DOVAHHUB_MODULE_TEST' } },
    { 'native-text' },
    { 'now-sections' },
    { 'page-loads' },
    { 'post-load-game', {}, {}, 'post-load-game-source.cjs' },
    { 'runtime-gate' },
    { 'people-roles' },
    { 'person-place' },
    { 'pump-hook-site' },
    { 'preview-lifetime' },
    { 'preview-light' },
    { 'scrapbook-image', {}, {}, nil, { 'windowscodecs', 'ole32' }, { 'build/scrapbook-test.jpg' } },
    { 'script-chunks' },
    { 'settings-log' },
    { 'talk-state' },
    { 'together-state' },
    { 'ui-text' },
    { 'vanilla-stats' },
    { 'wardrobe-rules' },
    { 'web-access', { 'src/WebAccess.cpp' }, { 'DOVAHHUB_WEB_TEST', 'WIN32_LEAN_AND_MEAN', 'NOMINMAX' }, nil, { 'ws2_32' } },
    { 'web-pairing', {}, { 'WIN32_LEAN_AND_MEAN', 'NOMINMAX' }, nil, { 'ws2_32', 'bcrypt' } },
}
for _, t in ipairs(native_tests) do
    target('dhub-test-' .. t[1])
        set_kind('binary')
        add_files('tests/' .. t[1] .. '.cpp')
        for _, file in ipairs(t[2] or {}) do
            add_files(file)
        end
        add_includedirs('src', 'build')
        add_defines(table.unpack(t[3] or {}))
        add_undefines('NDEBUG')
        if t[5] then
            add_syslinks(table.unpack(t[5]))
        end
        if t[4] then
            local generator = t[4]
            before_build(function(target)
                os.execv('node', { 'tests/' .. generator }, { curdir = os.projectdir() })
            end)
        end
        -- A test that writes a file is given a path under build/, so the tree stays clean.
        local arguments = t[6] or {}
        after_build(function(target)
            os.execv(target:targetfile(), arguments, { curdir = os.projectdir() })
        end)
end
