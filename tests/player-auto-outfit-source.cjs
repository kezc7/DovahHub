// Player outfits that change by situation, as companions' do.
const fs=require('node:fs'),assert=require('node:assert/strict');
const native=fs.readFileSync('src/PlayerOutfits.cpp','utf8'),main=require('./lib/source.cjs').readSource('src/main.cpp').replace(/\r\n/g,'\n'),page=fs.readFileSync('web/player-outfits.js','utf8'),html=fs.readFileSync('web/index.html','utf8');
// Off until you turn it on; only gear you carry; never in combat (Player()), with a weapon out, paused or with DovahHub open.
assert(native.includes('if(!state.automatic.enabled){automaticProgress.Disable();return;}')&&native.includes('!player->IsInCombat()')&&native.includes('IsWeaponDrawn()'));
assert(main.includes('if (!bedMenu && ui->GameIsPaused()) return;')&&main.includes('g_isOpen || g_closePending'));
// Bed: as the sleep menu opens while you lie in bed.
assert(main.includes('RE::SleepWaitMenu::MENU_NAME')&&main.includes('state == RE::SIT_SLEEP_STATE::kWaitingForSleepAnim) PlayerAutoOutfitTick(true)')&&main.includes('bedMenu ? static_cast<int>(kWardrobeSleep)'));
const tick=main.slice(main.indexOf('    void PlayerAutoOutfitTick(bool sleepMenu)\n'),main.indexOf('    void StartWardrobePoll()'));
assert(tick.includes('ui->IsMenuOpen(RE::SleepWaitMenu::MENU_NAME)') && tick.includes('g_saveReady.load()'));
// DHUB-116: Castle is Town and Cold is Everyday for the player's own outfits.
assert(tick.includes(': PlayerSituationOf(player)') && main.includes('return a_situation == kWardrobeCastle ? kWardrobeTown : a_situation >= kWardrobeSlots || a_situation == kWardrobeCold'));
fs.writeFileSync('build/player-auto-context-production.inc',tick);
// What you had on is remembered before the first change, without quest or scripted pieces (which stay on).
assert(native.includes('if(piece.worn && !piece.blocked && !piece.protectedPiece)worn.push_back(piece);')&&native.includes('MakePlan(wanted,inventory.pieces,true)'));
// A missing piece is reported once per situation, not retried every tick; one change at a time.
assert(native.includes('AutomaticProgress')&&native.includes('automaticProgress.Verify()')&&native.includes('automaticProgress.Succeed()'));
assert(!native.includes('autoSituation=situation;autoApplied=autoSettings;')&&!native.includes('state.automatic.wearing=situational;'));
assert(native.includes('kAutomaticRetryLimit')&&native.includes('automaticProgress.BeginAttempt()')&&native.includes('automaticProgress.CanRetry(kAutomaticRetryLimit)'));
assert(native.includes('op->settings!=autoSettings.load()')&&native.includes('automaticProgress.Cancel()'));
// A timer from the previous save cannot cancel the new outfit or its automatic progress.
const step=native.slice(native.indexOf('void Step('),native.indexOf('void Tick('));
assert(/void Step[^\(]*\([^\n]*\)\s*\{\s*if\(op->epoch!=epoch\.load\(\) \|\| activeOperation!=op\) return;/.test(step));
assert(/if\(operationEpoch!=current\)\{\s*operationEpoch=current;\s*activeOperation\.reset\(\);/.test(native));
assert(native.includes('{"working",activeOperation!=nullptr}'));
// Deleting an outfit clears its slots.
assert(native.includes('for(auto& slot:state.automatic.slots)if(slot==id)slot=0;'));
// The page: the four rows, the switch, and the note that outfits have to be made first.
assert(html.includes('id="player-outfit-auto"')&&html.includes('id="player-outfit-auto-on"')&&html.includes('id="player-outfit-auto-need"')&&html.includes('First make your outfits on the left'));
assert(page.includes('s_bdcc12ca78f9') && page.includes('s_d223d9681acd')&&page.includes("action: 'auto'")&&!/innerHTML/.test(page.slice(page.indexOf('function renderAuto'),page.indexOf('function render()'))));
console.log('PASS player automatic outfits source: off by default, carried gear, safe moments, bed via the sleep menu, what you had on, no retry spam, page and note');
