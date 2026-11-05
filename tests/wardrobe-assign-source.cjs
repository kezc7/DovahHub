// A companion's situational outfits and wig & hair are chosen on the Wardrobe tab.
const fs=require('node:fs'),assert=require('node:assert/strict');
const html=fs.readFileSync('web/index.html','utf8');
const companions=html.slice(html.indexOf('data-route-panel="companions"'),html.indexOf('data-route-panel="companions"')+60000).split('data-route-panel="wardrobe"')[0];
const wardrobe=html.slice(html.indexOf('data-route-panel="wardrobe"'),html.indexOf('data-route-panel="relationships"'));
// Companions keeps only what they wear now, and the way to the Wardrobe.
assert(companions.includes('id="companion-wardrobe-wearing"')&&companions.includes('>Change in Wardrobe</span></button>'));
assert(!companions.includes('id="companion-wardrobe-slots"')&&!companions.includes('id="wardrobe-editor"'));
// The Wardrobe tab has both, in its middle column.
const middle=wardrobe.slice(wardrobe.indexOf('wf-wardrobe-tab__edit'),wardrobe.indexOf('wf-wardrobe-tab__try'));
assert(middle.includes('id="wardrobe-when"')&&middle.includes('id="companion-wardrobe-slots"')&&middle.includes('id="wardrobe-editor"')&&middle.includes('id="wardrobe-hair-open"'));
// The button opens Wardrobe on that companion; making an outfit for a slot no longer leaves the tab.
assert(html.includes("wardrobeTryOnId = companion.id;\n      wardrobeTryLiveRefId = 0;\n      document.querySelector('.hearth-route-tab[data-route=\"wardrobe\"]').click();".replace(/\n/g,html.includes('\r\n')?'\r\n':'\n')));
assert(!html.includes('backToCompanion')&&!html.includes('wardrobeCopy'));
// One status line on the tab; leaving it closes Wig & hair.
assert(html.includes('[wardrobeTabStatus].forEach')&&!html.includes('id="companion-wardrobe-status"')&&!html.includes('id="wardrobe-status"'));
assert(html.includes("if (route !== 'wardrobe' && wardrobeOpen)"));
console.log('PASS wardrobe assign source: Companions shows and links, Wardrobe chooses (slots and wig & hair in the middle), create stays on the tab, one status line');
