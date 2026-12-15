// DHUB-254: the pad combos (DovahHub's open chord, LB + A by default, and the list of mod menus' LB + X) are read from
// XInput as well as from the game's events, because a mod can keep a button from the game (a DovahPad profile that keeps
// LB, since DovahPad's DPAD-29). The rules are tested natively (tests/menu/press.cpp, the DHUB-254 cases in
// tests/menu/pad.cpp); this pins the poll and the wiring around them, which run only in the game.
'use strict';
const fs = require('node:fs');
const assert = require('node:assert/strict');
const read = file => fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n');

// The poll: a thread of its own, 50 ms, empty slots every 2 s, only with the game in front; presses go through the pump.
const poll = read('src/PadChords.cpp');
assert(poll.includes('constexpr auto kStep = std::chrono::milliseconds(50);') && poll.includes('constexpr auto kScan = std::chrono::milliseconds(2000);'),
  'the pad is read every 50 ms and empty slots every 2 s');
assert(/if \(!connected && now >= nextScan\) \{\s*nextScan = now \+ kScan;/.test(poll), 'the slots are looked at only on the scan beat');
assert(/const bool live = connected && GameInFront\(\);\s*const std::uint16_t buttons = live \? state\.Gamepad\.wButtons : 0;/.test(poll),
  'nothing counts unless the game is the window in front');
assert(/GetWindowThreadProcessId\(GetForegroundWindow\(\), &pid\);\s*return pid == GetCurrentProcessId\(\);/.test(poll), 'in front: a window of the game\'s process');
assert(/DovahHub::GameThread::Defer\(\[pressed, a_seenMs\]\(\) \{ pressed\(a_seenMs\); \}\);/.test(poll), 'a press goes to the game thread through the pump');
assert(!/AddTask|AddUITask|GetTaskInterface/.test(poll), 'never through SKSE\'s queues');
assert(/if \(g_started\.exchange\(true\)\) \{\s*return;/.test(poll), 'one poll for the session, whoever starts it first');
assert(/hub\.Step\(live, buttons, static_cast<std::uint16_t>\(chord >> 16\), static_cast<std::uint16_t>\(chord & 0xFFFF\)\)/.test(poll),
  'DovahHub\'s chord is the one its settings armed');
assert(/menu\.Step\(live, buttons, lbX \? 0x0100 : 0, lbX \? 0x4000 : 0\)/.test(poll), 'the list\'s is LB + X, only while it opens on LB+X');
assert(!/XInputSetState/.test(poll), 'it only reads the pad');

// DovahHub: its chord for the poll, a press from either reader through one Once, and XInput's first control counting.
const settings = read('src/hub/Settings.inc');
assert(/DovahHub::PadChords::g_hubChord = g_openComboArmed \?\s*\(GamepadCodeFor\(g_settings\.openModifier\) << 16 \| GamepadCodeFor\(g_settings\.openButton\)\) : 0u;/.test(settings),
  'the armed chord is published as XInput bits, 0 when off');
const gifts = read('src/hub/Gifts.inc');
assert(/DovahHub::PadChords::XInput::Watch\(DovahHub::PadChords::XInput::Chord::Hub, &OpenChordReadFromPad\);\s*DovahHub::PadChords::XInput::Start\(\);/.test(gifts),
  'DovahHub hears its chord from the poll');
const fromPad = gifts.slice(gifts.indexOf('void OpenChordReadFromPad('), gifts.indexOf('void StartGamepadFeed('));
assert(/now - a_seenMs > DovahHub::PadPress::kStaleMs/.test(fromPad), 'a press that waited out a stall is dropped');
assert(/if \(!g_openComboArmed \|\| g_isOpen\) \{\s*return;\s*\}\s*if \(auto\* ui = RE::UI::GetSingleton\(\); ui && \(ui->GameIsPaused\(\) \|\| ui->IsMenuOpen\(RE::DialogueMenu::MENU_NAME\)\)\) \{\s*return;/.test(fromPad),
  'with the open key\'s rules');
assert(/g_openChordOnce\.Fire\(DovahHub::PadPress::Reader::XInput, now\)[\s\S]{0,300}OpenView\(\);/.test(fromPad), 'once per press, then it opens');
assert(/const bool modifierHeld = _modifierHeld \|\|\s*\(DovahHub::PadChords::XInput::Held\(\) & GamepadCodeFor\(g_settings\.openModifier\)\) != 0;/.test(gifts),
  'the game\'s sighting counts XInput\'s first control too');
assert(/g_openChordOnce\.Fire\(DovahHub::PadPress::Reader::Game, DovahHub::PadChords::XInput::NowMs\(\)\)[\s\S]{0,200}logger::info\("DovahHub: controller open combo pressed"\);\s*OpenView\(\);/.test(gifts),
  'and goes through the same Once');

// The list of mod menus: XInput's LB into the gate (so X is still kept), one Once for both readers, the same eligibility.
const input = read('src/features/menu/Input.cpp');
assert(/const bool firstOnPad = first == Core::Pad::kLB && \(DovahHub::PadChords::XInput::Held\(\) & Core::Pad::kLB\) != 0;\s*g_pad\.Begin\(eligible, first, second, firstDown, firstOnPad\);/.test(input),
  'XInput\'s LB reaches the gate each frame');
assert(/acted = g_once\.Fire\(DovahHub::PadPress::Reader::Game, DovahHub::PadChords::XInput::NowMs\(\)\);\s*if \(acted\) \{\s*ToggleHub\(combo, ""\);/.test(input),
  'the game\'s sighting toggles only once per press');
const menuPad = input.slice(input.indexOf('void ComboReadFromPad('), input.indexOf('void DispatchInput('));
assert(/combo != "LB\+X" \|\| !ComboEligible\(combo\) \|\| !g_once\.Fire\(DovahHub::PadPress::Reader::XInput, now\)/.test(menuPad),
  'XInput\'s sighting: LB+X only, eligible as the game\'s, once per press');
assert(/now - a_seenMs > DovahHub::PadPress::kStaleMs/.test(menuPad), 'and dropped after a stall');
assert(/const bool eligible = ComboEligible\(combo\);/.test(input), 'both readers share one eligibility');
assert(/g_controllerAvailable = true;\s*\/\/ DHUB-254[^\n]*\n\s*DovahHub::PadChords::XInput::Watch\(DovahHub::PadChords::XInput::Chord::Menu, &ComboReadFromPad\);\s*DovahHub::PadChords::XInput::Start\(\);/.test(input),
  'the list hears LB + X from the poll only when its input hook is in');
assert(/g_pad\.Reset\(\);\s*g_once\.Reset\(\);/.test(input), 'a load forgets the last press');

console.log('PASS pad XInput: both combos read from XInput too (50 ms, empty slots every 2 s, game in front only), through the pump, once per press with the game\'s events');
