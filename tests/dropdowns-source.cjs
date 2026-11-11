// Themed select lists, plus player wardrobe availability.
const fs=require('node:fs'),assert=require('node:assert/strict');
const js=fs.readFileSync('web/dropdowns.js','utf8'),css=fs.readFileSync('web/dropdowns.css','utf8'),html=fs.readFileSync('web/index.html','utf8'),pack=fs.readFileSync('scripts/package.ps1','utf8');
// The system pop-up is replaced on press; the <select> keeps its value and change events.
assert(js.includes("document.addEventListener('mousedown'")&&js.includes('event.preventDefault();')&&js.includes("new Event('change', { bubbles: true })"));
// Escape closes the list before DovahHub's own Escape (window capture runs first).
assert(js.includes("window.addEventListener('keydown'")&&js.includes('event.stopImmediatePropagation();')&&js.includes("event.key === 'Escape'"));
assert(!/innerHTML|insertAdjacentHTML/.test(js)&&js.includes('DovahHubI18n.setText(row, option.textContent);'));
assert(css.includes('.wf-select-menu')&&css.includes('.wf-select-option.is-selected::before'));
assert(html.includes('<script src="dropdowns.js"></script>')&&html.includes('href="dropdowns.css"')&&pack.includes('dropdowns.js')&&pack.includes('dropdowns.css'));
// Player outfits: saving needs only you loaded and the inventory free; equipping waits for combat.
const outfits=fs.readFileSync('src/PlayerOutfits.cpp','utf8');
assert(outfits.includes('RE::PlayerCharacter* Reader(BusyCheck busy)')&&outfits.includes('if(action=="equip" && player->IsInCombat())')&&outfits.includes('player outfits unavailable (loaded {}'));
assert(html.includes("if (peopleSurfaceOwner === 'wardrobe' && wardrobeTryLiveRefId) stopLivePortrait();"));
// The player wardrobe is read on every open, not only when its tab is entered.
{ const main=require('./lib/source.cjs').readSource('src/main.cpp'), at=main.indexOf('LogPlayerExtraLock("RefreshSettings");'); assert(at>0 && main.slice(at, at+400).includes('SendPlayerOutfitState();')); }
console.log('PASS dropdowns source: themed list on press, change events kept, Escape closes the list first, text only, packaged; player outfits saving vs equipping; mode switch stops the old 3D');
