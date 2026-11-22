// Character card: wiring and safety checks on the real sources.
const fs=require('node:fs'),assert=require('node:assert/strict');
const main=require('./lib/source.cjs').readSource('src/main.cpp'),page=fs.readFileSync('web/card.js','utf8'),html=fs.readFileSync('web/index.html','utf8'),pack=fs.readFileSync('scripts/package.ps1','utf8');
// The card picture never becomes anyone's portrait.
assert(main.includes('bool card = false;')&&main.includes('if (request.card) {')&&main.includes('ReplyPortrait('));
const cardBranch=main.slice(main.indexOf('if (request.card) {'),main.indexOf('g_autoPortraits.insert(name);',main.indexOf('if (request.card) {')));
assert(cardBranch.includes('return;')&&!cardBranch.includes('BackUpPortraitFile'));
// Request and reply have different names (a listener and a page function can't share one).
assert(main.includes('{ "dovahhubCardPicture", OnWebCardPicture }')&&main.includes('window.dovahhubCardPictureSaved'));
assert(page.includes('window.dovahhubCardPictureSaved = function')&&!page.includes('window.dovahhubCardPicture = function'));
// Upload: bounded pieces in order; PNG checked or raw pixels sized exactly; written off the game thread.
assert(main.includes('total > 64')&&main.includes('g_cardUpload.next != index')&&main.includes("bytes[1] == 'P'")&&main.includes('upload.width) * upload.height * 4'));
assert(main.includes('DovahHub::PostDiskWork([upload = std::move(upload), path, generation]()'));  // DHUB-193
// The file name only has letters, digits and dashes.
assert(main.includes("(c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')"));
assert(html.includes('id="character-card-open"')&&html.includes('id="card-canvas"')&&html.includes('<script src="card.js"></script>')&&pack.includes('card.js')&&pack.includes('card.css'));
console.log('PASS card source: picture kept out of portraits, distinct request/reply names, bounded ordered upload, PNG/RGBA checks, off-thread write, safe file name, page wiring, packaged');
