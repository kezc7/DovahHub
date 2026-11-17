// Themed select lists, plus player wardrobe availability.
const fs=require('node:fs'),assert=require('node:assert/strict');
const js=fs.readFileSync('web/dropdowns.js','utf8'),css=fs.readFileSync('web/dropdowns.css','utf8'),html=fs.readFileSync('web/index.html','utf8'),pack=fs.readFileSync('scripts/package.ps1','utf8');
// The system pop-up is replaced on press; the <select> keeps its value and change events.
assert(js.includes("document.addEventListener('mousedown'")&&js.includes('event.preventDefault();')&&js.includes("new Event('change', { bubbles: true })"));
// Escape closes the list before DovahHub's own Escape (window capture runs first).
assert(js.includes("window.addEventListener('keydown'")&&js.includes('event.stopImmediatePropagation();')&&js.includes("event.key === 'Escape'"));
assert(!/innerHTML|insertAdjacentHTML/.test(js)&&js.includes('DovahHubI18n.setText(element, text);')&&js.includes('setText(option, String(choice.label'));
// DHUB-134: one list for every choice. A on a <select> opens it (controller.js), never the D-pad edit; the person ranks use it
// too (no private copy in index.html); it's public for add-on pages; a closed <select> takes no arrow key or letter.
const pad=fs.readFileSync('web/controller.js','utf8');
assert(/if \(selected\.matches\('select'\) && global\.DovahHubChoices && global\.DovahHubChoices\.openSelect\(selected\)\) return;/.test(pad));
assert(pad.indexOf('DovahHubChoices.openSelect(selected)')<pad.indexOf("if (isText(selected) || selected.matches('input[type=range],select'))"));
assert(!/openRankList|closeRankList|let rankList/.test(html)&&html.includes("window.DovahHubChoices.open(select, choices.map("));
assert(!/focused\.matches\('select/.test(html),'a dropdown is never in the page\'s D-pad edit');
assert(js.includes('window.DovahHubChoices = Object.freeze({')&&js.includes('openSelect: openSelect')&&js.includes('button: choiceButton'));
assert(js.includes('window.MeridianInput.attachNavigation({ root: menu, initialFocus: start, onBack:'));
assert(css.includes('.wf-select-menu')&&css.includes('.wf-select-option.is-selected::before'));
assert(html.includes('<script src="dropdowns.js"></script>')&&html.includes('href="dropdowns.css"')&&pack.includes('dropdowns.js')&&pack.includes('dropdowns.css'));
// Player outfits: saving needs only you loaded and the inventory free; equipping waits for combat.
const outfits=fs.readFileSync('src/PlayerOutfits.cpp','utf8');
assert(outfits.includes('RE::PlayerCharacter* Reader(BusyCheck busy)')&&outfits.includes('if(action=="equip" && player->IsInCombat())')&&outfits.includes('player outfits unavailable (loaded {}'));
assert(html.includes("if (peopleSurfaceOwner === 'wardrobe' && wardrobeTryLiveRefId) stopLivePortrait();"));
// The player wardrobe is read on every open, not only when its tab is entered.
{ const main=require('./lib/source.cjs').readSource('src/main.cpp'), at=main.indexOf('LogPlayerExtraLock("RefreshSettings");'); assert(at>0 && main.slice(at, at+400).includes('SendPlayerOutfitState();')); }
console.log('PASS dropdowns source: themed list on press, change events kept, Escape closes the list first, text only, packaged; one list for every choice (A on a select opens it, the ranks use it, public for add-on pages); player outfits saving vs equipping; mode switch stops the old 3D');
