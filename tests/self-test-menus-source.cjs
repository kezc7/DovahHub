// DHUB-114: between turns the self-test closes a game menu a module left open (the Journal Menu, or any menu that
// pauses the game and wasn't open when the run started) and counts it as a FAIL for that module, so it can't spoil
// the modules after it. The runner's side is driven in tests/self-test.cpp; this pins the host's wiring.
const fs = require('node:fs'), assert = require('node:assert/strict');
const host = fs.readFileSync('src/SelfTestHost.cpp', 'utf8'), runner = fs.readFileSync('src/SelfTest.h', 'utf8');

// The run takes its baseline at the start, with the check on, and logs it.
const start = host.slice(host.indexOf('std::string Start()'), host.indexOf('std::string PageJson()'));
assert(start.includes('g_runner.SetMenuCheck(true);') && start.indexOf('SetMenuCheck(true)') < start.indexOf('g_runner.Begin('), 'the check is on for every run');
assert(start.includes('for (const auto& menu : OpenMenus()) g_atStart.push_back(menu.name);'), 'the menus open at the start are the baseline');
assert(start.includes('menus open at the start, never counted as left open'), 'the baseline is logged');

// Each tick: time-outs, then the menu check, and only then the next module.
const tick = host.slice(host.indexOf('void Tick()'), host.indexOf('void StartTicker()'));
const checkAt = tick.indexOf('if (!CheckMenus(now)) return;');
assert(checkAt > tick.indexOf('g_runner.Tick(now)') && checkAt < tick.indexOf('g_runner.Next(now)'), 'the check comes before the next turn');

// The check closes each leftover with the game's own hide message, logs it in the brief's words, counts it, and holds
// the next turn until it's gone; one that won't close isn't blamed on the modules after.
const check = host.slice(host.indexOf('bool CheckMenus('), host.indexOf('std::string RunJson('));
assert(check.includes('SelfTest::LeftOpen(g_atStart, OpenMenus())'));
assert(check.includes('queue->AddMessage(RE::BSFixedString(menu), RE::UI_MESSAGE_TYPE::kHide, nullptr);'));
assert(check.includes('"DovahHub: self-test: module {} left {} open; closing it before the next module"'));
assert(check.includes('Emit(g_runner.CloseTurn(left));'));
assert(check.includes('g_closingUntil = a_now + kCloseWaitMs;') && check.includes('g_atStart.push_back(menu);'));

// Open menus come from the game's own menu map, with its pause flag.
assert(host.includes('entry.menu->PausesGame()') && host.includes('ui->IsMenuOpen(text)'));

// The runner's rule and its step.
assert(runner.includes('inline constexpr std::string_view kJournalMenu = "Journal Menu";'));
assert(runner.includes('if (!menu.pauses && menu.name != kJournalMenu) continue;'));
assert(runner.includes('"menu.left-open", Outcome::Fail'));
console.log('PASS self-test menus: the baseline at the start, a check between turns, leftovers closed and counted against their module');
