// Player outfits that change by situation, as companions' do.
const fs=require('node:fs'),assert=require('node:assert/strict');
const native=fs.readFileSync('src/PlayerOutfits.cpp','utf8'),main=fs.readFileSync('src/main.cpp','utf8'),page=fs.readFileSync('web/player-outfits.js','utf8'),html=fs.readFileSync('web/index.html','utf8');
// Off until you turn it on; only gear you carry; never in combat (Player()), with a weapon out, paused or with DovahHub open.
assert(native.includes('if(!state.automatic.enabled){automaticProgress.Disable();return;}')&&native.includes('!player->IsInCombat()')&&native.includes('IsWeaponDrawn()'));
assert(main.includes('if (!sleepMenu && ui->GameIsPaused()) return;')&&main.includes('g_isOpen || g_closePending'));
// Bed: as the sleep menu opens while you lie in bed.
assert(main.includes('RE::SleepWaitMenu::MENU_NAME')&&main.includes('state == RE::SIT_SLEEP_STATE::kWaitingForSleepAnim) PlayerAutoOutfitTick(true)')&&main.includes('sleepMenu ? static_cast<int>(kWardrobeSleep)'));
// What you had on is remembered before the first change, without quest or scripted pieces (which stay on).
assert(native.includes('if(piece.worn && !piece.blocked && !piece.protectedPiece)worn.push_back(piece);')&&native.includes('MakePlan(wanted,inventory.pieces,true)'));
// A missing piece is reported once per situation, not retried every tick; one change at a time.
assert(native.includes('AutomaticProgress')&&native.includes('automaticProgress.Verify()')&&native.includes('automaticProgress.Succeed()'));
assert(!native.includes('autoSituation=situation;autoApplied=autoSettings;')&&!native.includes('state.automatic.wearing=situational;'));
assert(native.includes('kAutomaticRetryLimit')&&native.includes('automaticProgress.BeginAttempt()')&&native.includes('automaticProgress.CanRetry(kAutomaticRetryLimit)'));
assert(native.includes('op->settings!=autoSettings.load()')&&native.includes('automaticProgress.Cancel()'));
// Deleting an outfit clears its slots.
assert(native.includes('for(auto& slot:state.automatic.slots)if(slot==id)slot=0;'));
// The page: the four rows, the switch, and the note that outfits have to be made first.
assert(html.includes('id="player-outfit-auto"')&&html.includes('id="player-outfit-auto-on"')&&html.includes('id="player-outfit-auto-need"')&&html.includes('First make your outfits on the left'));
assert(page.includes("{ label: 'Everyday', none: 'What you had on' }")&&page.includes("action: 'auto'")&&!/innerHTML/.test(page.slice(page.indexOf('function renderAuto'),page.indexOf('function render()'))));
console.log('PASS player automatic outfits source: off by default, carried gear, safe moments, bed via the sleep menu, what you had on, no retry spam, page and note');
