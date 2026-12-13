set_xmakever('3.0.1')
includes('lib/commonlibsse-ng')

set_project('DovahHub')
set_version('0.99.46-beta')
set_license('GPL-3.0-or-later')

set_languages('c++23')
set_warnings('allextra')
set_policy('package.requires_lock', true)
set_toolset('msvc', 'ninja')

-- DHUB-215: the Heraldry feature draws arms into in-world textures with lunasvg (MIT; plutovg comes with it, MIT with
-- FreeType's code under the FTL). THIRD_PARTY_NOTICES.txt names both. Pinned in xmake-requires.lock, as DovahHeraldry
-- pinned them.
add_requires('lunasvg v2.4.0')
-- DHUB-217: Keepsakes' one hook, on the game's book menu (Reading.cpp), is MinHook's (BSD-2-Clause; THIRD_PARTY_NOTICES.txt
-- has its licence), linked in, as DovahHub Keepsakes built it.
add_requires('minhook v1.3.4', { configs = { shared = false } })

add_rules('mode.debug', 'mode.releasedbg', 'mode.release')

-- DHUB-213: the Damage feature (src/features/damage, DovahDamage 161c5a4). Its API reports this version as its own,
-- as DovahDamage's did (DovahDamage_API.h hostVersion), so consumers can tell the built-in feature from 0.4.x.
local damage_version = { major = 0, minor = 5, patch = 0 }

-- DHUB-214: the list of mod menus (src/features/menu, DovahMenu 9c65377). Its API, the suite's row and its self-test
-- report this version as DovahMenu's own (DovahMenu.dll was 0.5.21), so consumers can tell the built-in list apart.
local menu_version = { major = 0, minor = 6, patch = 0 }
-- DHUB-215: Heraldry (src/features/heraldry, DovahHeraldry 6066d3a). Its API reports this version as its own
-- (DovahHeraldry.dll was 0.4.62; consumers gate on 0.4.x versions, so it must stay above them).
local heraldry_version = { major = 0, minor = 5, patch = 0 }
local heraldry_defines = { 'DOVAH_HERALDRY_VERSION_MAJOR=' .. heraldry_version.major, 'DOVAH_HERALDRY_VERSION_MINOR=' .. heraldry_version.minor,
                           'DOVAH_HERALDRY_VERSION_PATCH=' .. heraldry_version.patch }
-- DHUB-217: Keepsakes (src/features/keepsakes, DovahHub Keepsakes 35d1ccb). Its API reports this version as its own
-- (DovahHubKeepsakes.dll was 0.1.32), so consumers can tell the built-in feature apart.
local keepsakes_version = { major = 0, minor = 2, patch = 0 }
local keepsakes_defines = { 'DOVAH_KEEPSAKES_VERSION_MAJOR=' .. keepsakes_version.major, 'DOVAH_KEEPSAKES_VERSION_MINOR=' .. keepsakes_version.minor,
                            'DOVAH_KEEPSAKES_VERSION_PATCH=' .. keepsakes_version.patch }

local menu_defines = { 'DOVAHMENU_VERSION_MAJOR=' .. menu_version.major, 'DOVAHMENU_VERSION_MINOR=' .. menu_version.minor,
                       'DOVAHMENU_VERSION_PATCH=' .. menu_version.patch,
                       'DOVAHMENU_VERSION_STRING="' .. menu_version.major .. '.' .. menu_version.minor .. '.' .. menu_version.patch .. '"' }

-- DHUB-213: the Damage feature's generated headers, in build/generated/damage: its ten languages (locales/*.json) as
-- Catalogue.h, and its default settings file as DefaultIni.h (written on the first start when there's no old
-- DovahDamage.ini to copy). As DovahDamage's own xmake.lua made them.
rule('dovahhub.damage.generated')
    before_build(function(target)
        local root = path.join(os.projectdir(), 'src', 'features', 'damage')
        local out = path.join(os.projectdir(), 'build', 'generated', 'damage')
        local function write(name, content)
            local file = path.join(out, name)
            if not os.isfile(file) or io.readfile(file) ~= content then
                io.writefile(file, content)
            end
        end
        local languages = { 'en', 'fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko' }
        local nl = string.char(10)
        local parts = { '#pragma once', nl, '#include <array>', nl, '#include <string_view>', nl, '#include <utility>', nl,
                        'namespace dovah::core { inline constexpr std::array<std::pair<std::string_view, std::string_view>, ',
                        tostring(#languages), '> kCatalogueSources{ {', nl }
        for _, code in ipairs(languages) do
            local text = io.readfile(path.join(root, 'locales', code .. '.json'))
            if text:find(')json"', 1, true) then raise('src/features/damage/locales/' .. code .. '.json has )json" in it') end
            -- MSVC takes string literals of up to 16 KB each; adjacent ones are joined
            table.insert(parts, '    { "' .. code .. '", ')
            local rest = text
            while #rest > 0 do
                local cut = #rest
                if cut > 8000 then
                    cut = rest:sub(1, 8000):match('.*()' .. nl) or 8000
                end
                table.insert(parts, 'R"json(' .. rest:sub(1, cut) .. ')json" ')
                rest = rest:sub(cut + 1)
            end
            table.insert(parts, '},' .. nl)
        end
        table.insert(parts, '} }; }' .. nl)
        write('Catalogue.h', table.concat(parts))
        local ini = io.readfile(path.join(root, 'DovahHub-Damage.ini'))
        write('DefaultIni.h', '#pragma once' .. nl .. '#include <string_view>' .. nl ..
              'namespace dovah { inline constexpr std::string_view kDefaultIni = R"ini(' .. ini .. ')ini"; }' .. nl)
    end)
rule_end()

-- DHUB-217: the suite's BC3 encoder and mip chain (src/features/shared/texture), one copy for Heraldry and Keepsakes,
-- which each had their own. Named as "shared/texture/...".
target('texture-shared')
    set_kind('static')
    add_files('src/features/shared/texture/*.cpp')
    add_includedirs('src/features', { public = true })
    add_cxxflags('/utf-8', { tools = 'cl', public = true })

-- DHUB-215: Heraldry's game-independent core (the arms, the co-save formats, the renderer and the textures), as
-- DovahHeraldry's dovahheraldry-core: no CommonLib, so its tests run without Skyrim. Its sources name each other as
-- "core/...", so it has its own include folder, apart from Damage's core.
target('heraldry-core')
    set_kind('static')
    add_deps('texture-shared')
    add_files('src/features/heraldry/core/**.cpp')
    add_includedirs('src/features/heraldry', { public = true })
    add_cxxflags('/utf-8', { tools = 'cl', public = true })
    add_packages('lunasvg', { public = true })

-- DHUB-217: Keepsakes' game-independent core (the posters, trophies, letters and their co-save formats, the parchment
-- and its text), as DovahHub Keepsakes' keepsakes-core: no CommonLib, so its tests run without Skyrim. Its own include
-- folder, as Heraldry's; stb's single headers (src/third_party/stb) draw the text.
target('keepsakes-core')
    set_kind('static')
    add_deps('texture-shared')
    add_files('src/features/keepsakes/core/**.cpp')
    add_includedirs('src/features/keepsakes', 'src/third_party/stb', { public = true })
    add_cxxflags('/utf-8', { tools = 'cl', public = true })

-- SE/AE only; VR isn't supported.
target('DovahHub')
    add_deps('commonlibsse-ng')
    add_deps('heraldry-core')
    add_deps('keepsakes-core', 'texture-shared')
    add_packages('minhook')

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

    add_files('src/**.cpp|WebAccess.cpp|features/damage/core/Localization.cpp|features/heraldry/core/**.cpp|features/keepsakes/core/**.cpp|features/shared/**.cpp')
    -- DHUB-213: the Damage feature. Its language table (build/generated/damage/Catalogue.h) is UTF-8 text in ten
    -- languages, so the one file that includes it is compiled as UTF-8, on its own, as DovahDamage built it.
    add_files('src/features/damage/core/Localization.cpp', {cxxflags = {'/Y-', '/utf-8'}})
    add_rules('dovahhub.damage.generated')
    add_includedirs('src/features/damage', '$(projectdir)/build/generated/damage')
    add_defines('DOVAH_DAMAGE_VERSION_MAJOR=' .. damage_version.major, 'DOVAH_DAMAGE_VERSION_MINOR=' .. damage_version.minor,
                'DOVAH_DAMAGE_VERSION_PATCH=' .. damage_version.patch)
    -- DHUB-214: the list of mod menus (src/features/menu), with its version
    add_defines(table.unpack(menu_defines))
    -- DHUB-215: Heraldry (src/features/heraldry), with its version; its core is heraldry-core
    add_defines(table.unpack(heraldry_defines))
    -- DHUB-217: Keepsakes (src/features/keepsakes), with its version; its core is keepsakes-core
    add_defines(table.unpack(keepsakes_defines))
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

-- DHUB-213: DovahDamage's core tests (tests/damage-core.cpp, its tests/core_tests.cpp at 161c5a4), over the feature's
-- core (src/features/damage/core): no game needed. Built with DovahHub and run after every build: a failed check fails
-- the build.
target('dhub-damage-tests')
    set_kind('binary')
    set_encodings('utf-8')
    add_rules('dovahhub.damage.generated')
    add_files('tests/damage-core.cpp')
    add_files('src/features/damage/core/**.cpp')
    add_includedirs('src/features/damage', 'src', '$(projectdir)/build/generated/damage')
    add_defines('NOMINMAX', 'WIN32_LEAN_AND_MEAN')
    add_undefines('NDEBUG')
    after_build(function(target)
        os.execv(target:targetfile(), {}, { curdir = os.projectdir() })
        -- the settings page's options as the DLL answers them, for tests/damage-settings-browser-check.js
        os.mkdir(path.join(os.projectdir(), 'build', 'damage-options'))
        os.execv(target:targetfile(), { '--dump-options', 'build/damage-options' }, { curdir = os.projectdir() })
    end)

-- DHUB-215: DovahHeraldry's core tests (tests/heraldry/core, its tests/core at 6066d3a): no game needed. Run from the
-- project folder after every build: a failed check fails the build.
target('dhub-heraldry-tests')
    set_kind('binary')
    add_deps('heraldry-core')
    add_files('tests/heraldry/core/**.cpp')
    add_defines('DOVAH_GOLDEN_DIR="' .. path.unix(path.join(os.projectdir(), 'tests/heraldry/core/golden')) .. '"')
    set_rundir('$(projectdir)')
    after_build(function(target)
        os.execv(target:targetfile(), {}, { curdir = os.projectdir() })
    end)

-- DHUB-217: DovahHub Keepsakes' core tests (tests/keepsakes/core, its tests/core at 35d1ccb): no game needed. Its poster
-- text is drawn with the fonts Keepsakes ships (src/features/keepsakes/data/fonts). Run from the project folder after
-- every build: a failed check fails the build.
target('dhub-keepsakes-tests')
    set_kind('binary')
    add_deps('keepsakes-core')
    add_files('tests/keepsakes/core/**.cpp')
    add_defines('KEEPSAKES_FONT_DIR="' .. path.unix(path.join(os.projectdir(), 'src/features/keepsakes/data/fonts')) .. '"')
    set_rundir('$(projectdir)')
    after_build(function(target)
        os.execv(target:targetfile(), {}, { curdir = os.projectdir() })
    end)

-- DHUB-217: Keepsakes' texture preview (tools/keepsakes/texture/preview.cpp), a developer's tool: a poster, a plaque or
-- a letter drawn to a PNG outside the game. Built so it keeps building; not shipped.
target('keepsakes-preview')
    set_kind('binary')
    add_deps('keepsakes-core')
    add_files('tools/keepsakes/texture/preview.cpp')
    set_rundir('$(projectdir)')

-- DHUB-215: the Herald page's requests answered outside the game, for its page tests (tests/heraldry/page), which
-- release.ps1 runs: built with DovahHub so those tests never skip.
target('heraldry-relay')
    set_kind('binary')
    add_deps('heraldry-core')
    add_files('tools/heraldry/relay/*.cpp')
    set_rundir('$(projectdir)')

-- DHUB-215: an in-world texture (DDS) from an SVG, for the plain cloths release.ps1 draws for Heraldry's meshes.
target('heraldry-texture')
    set_kind('binary')
    add_deps('heraldry-core')
    add_files('tools/heraldry/texture/*.cpp')
    set_rundir('$(projectdir)')

-- DHUB-214: DovahMenu's tests (tests/menu, its tests/ at 9c65377) over the list's game-independent core
-- (src/features/menu/core) and its launcher against a stand-in game: no game needed. Run from the project folder (the
-- fixtures are tests/menu/fixtures) after every build: a failed check fails the build.
target('dhub-menu-tests')
    set_kind('binary')
    add_files('tests/menu/*.cpp')
    add_files('src/features/menu/core/**.cpp')
    add_includedirs('src')
    add_defines('UNICODE', '_UNICODE')
    add_defines(table.unpack(menu_defines))
    set_rundir('$(projectdir)')
    after_build(function(target)
        os.execv(target:targetfile(), {}, { curdir = os.projectdir() })
    end)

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
    { 'features', {}, {}, nil, nil, { 'build/features-test' } },  -- DHUB-213: Settings > Features, [Features], the settings file's copy
    { 'cosave-file' },  -- DHUB-213: a pre-merge save's DovahDamage chunk, read from its .skse file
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
    { 'magelight-route' },
    { 'native-text' },
    { 'now-sections' },
    { 'page-loads' },
    { 'post-load-game', {}, {}, 'post-load-game-source.cjs' },
    { 'runtime-gate' },
    { 'people-roles' },
    { 'companion-hud-model' },  -- DHUB-223: the upgraded Companion HUD's rules (src/CompanionHudModel.h)
    { 'person-place' },
    { 'picture-move', { 'src/PictureMove.cpp' }, {}, nil, nil, { 'build/picture-move-test' } },  -- DHUB-239: the pictures' one-time move
    { 'picture-paths', {}, {}, nil, nil, { 'build/picture-paths-test' } },  -- DHUB-239: the picture request reads the new folder
    { 'pump-hook-site' },
    { 'preview-lifetime' },
    { 'preview-views' },  -- DHUB-225, DHUB-227: own person views (src/PreviewViews.h)
    { 'preview-idle' },  -- DHUB-231: the idle a preview plays while a page pauses the game (src/PreviewIdle.h)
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
