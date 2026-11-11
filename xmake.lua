set_xmakever('3.0.1')
includes('lib/commonlibsse-ng')

set_project('DovahHub')
set_version('0.98.1-beta')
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

    add_files('src/**.cpp|WebAccess.cpp')
    -- Web access uses Winsock 2, which clashes with the windows.h the precompiled header brings in,
    -- so it's compiled on its own with the lean Windows headers.
    add_files('src/WebAccess.cpp', {cxxflags = '/Y-', defines = {'WIN32_LEAN_AND_MEAN', 'NOMINMAX'}})
    add_headerfiles('src/**.h')
    -- main.cpp exceeds COFF's default section limit.
    add_cxxflags('/bigobj', {tools = 'cl'})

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

target('dhub-wardrobe-tests')
    set_default(false)
    set_kind('binary')
    add_files('tests/player-outfit-state.cpp', 'src/PlayerOutfitState.cpp')
    add_includedirs('src')
    add_defines('DOVAHHUB_PLAYER_OUTFIT_TEST')
    add_undefines('NDEBUG')

target('dhub-wardrobe-context-tests')
    set_default(false)
    set_kind('binary')
    add_files('tests/player-auto-context.cpp')

target('dhub-wardrobe-sleep-tests')
    set_default(false)
    set_kind('binary')
    add_files('tests/wardrobe-sleep.cpp')
    add_undefines('NDEBUG')
