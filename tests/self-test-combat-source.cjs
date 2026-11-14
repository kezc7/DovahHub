// DHUB-115: before each turn the self-test waits, up to 10 s, while the player or a follower is in combat (one module's
// test can start a fight that's still on when its turn ends), and says which module's turn left it. If the fight
// doesn't end, the turn starts anyway, so the module's own reason shows. The gate is driven in tests/self-test.cpp;
// this pins the host's wiring.
const fs = require('node:fs'), assert = require('node:assert/strict');
const host = fs.readFileSync('src/SelfTestHost.cpp', 'utf8'), runner = fs.readFileSync('src/SelfTest.h', 'utf8');

// Each tick: time-outs, the menu check, the combat wait, and only then the next module.
const tick = host.slice(host.indexOf('void Tick()'), host.indexOf('void StartTicker()'));
const menus = tick.indexOf('if (!CheckMenus(now)) return;'), combat = tick.indexOf('if (!CombatClear(now)) return;');
assert(menus > 0 && combat > menus && combat < tick.indexOf('g_runner.Next(now)'), 'the wait comes after the menu check, before the next turn');

// The wait asks the game who is fighting (the player, and each living follower by the teammate flag), names the module
// that left it, and writes its lines to the run's file and DovahHub.log; a new run forgets an old wait.
const clear = host.slice(host.indexOf('bool CombatClear('), host.indexOf('std::string RunJson('));
assert(clear.includes('const auto upcoming = g_runner.Upcoming();') && clear.includes('if (!upcoming) return true;'), 'only when a module is still to come');
assert(clear.includes('g_combat.Clear(Fighting(), g_runner.LastTurn(), *upcoming, ui && ui->GameIsPaused(), a_now, lines)'));
assert(clear.includes('logger::warn("DovahHub: self-test: {}", line);') && clear.includes('g_file << "# " << line'), 'logged, and a note in the run file');
const fighting = host.slice(host.indexOf('std::vector<std::string> Fighting()'), host.indexOf('bool CombatClear('));
assert(fighting.includes('player->IsInCombat()') && fighting.includes('a_actor->IsPlayerTeammate()') && fighting.includes('a_actor->IsDead()') &&
       fighting.includes('!a_actor->IsInCombat()'), 'the player and living followers');
assert(!/AddTask|AddUITask/.test(host), 'game work through the pump only');
const start = host.slice(host.indexOf('std::string Start()'), host.indexOf('std::string PageJson()'));
assert(start.includes('g_combat.Reset();'), 'a new run starts with no wait');

// The gate's limit and its lines, in the brief's words.
assert(runner.includes('inline constexpr std::int64_t kCombatWaitMs = 10 * 1000;'));
assert(runner.includes('"waiting for combat to end ("') && runner.includes('"left by module "'));
assert(runner.includes('"; starting module " + std::string(a_next) + " anyway"'));
console.log('PASS self-test combat: before each turn, a wait of up to 10 s while the player or a follower fights, naming the module that left it');
