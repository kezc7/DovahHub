// DHUB-57: the surfaces DHUB-56 left in English. The pairing page and the HUD lines read the page's
// catalogue natively (NativeText.h), the Markdown export is written by the page in its language, "The
// Dragonborn" after a preposition has sentences of its own, and the game's clock reads as 24-hour outside English.
const fs = require('node:fs'), assert = require('node:assert/strict');
const web = fs.readFileSync('src/WebAccess.cpp', 'utf8'), main = require('./lib/source.cjs').readSource('src/main.cpp');
const bio = fs.readFileSync('src/Biography.cpp', 'utf8'), narr = fs.readFileSync('src/BiographyNarrative.cpp', 'utf8');
const story = fs.readFileSync('web/story.js', 'utf8'), i18n = fs.readFileSync('web/i18n.js', 'utf8');
const en = new Set(Object.values(JSON.parse(fs.readFileSync('web/locales/en.json', 'utf8'))));
// Pairing page.
assert(web.includes('const auto line = [](const char* a_english) { return HtmlText(NativeText::Phrase(a_english)); };') && web.includes('put("%LANG%", NativeText::Language());'));
for (const text of ["Enter the access code shown in DovahHub's Settings in the game.", 'Connect', 'Too many tries. Wait a minute.', "That code isn't right."]) assert(en.has(text), 'catalogue has ' + text);
// HUD lines and the served-folder message box.
assert(main.includes('RE::SendHUDMessage::ShowHUDMessage(DovahHub::NativeText::Text(message).c_str());'));
assert(main.includes('RE::BSString message(DovahHub::NativeText::Text(g_servedFolderWarning).c_str());'));
assert(bio.includes('RE::SendHUDMessage::ShowHUDMessage(NativeText::Phrase("Your Story: a new event was recorded.").c_str());'));
assert(/DovahHub::NativeText::Configure\(\{ GetWritableWebDirectory, \[\]\(\) \{ return std::string\(DovahHub::Core::LanguageCode\(\)\); \} \}\);/.test(main));
// Markdown export.
assert(bio.includes('const UiText::Capture capture{built}; fresh.Sync(store,name);'), 'a fresh book, every line caught');
assert(main.includes('else if(op=="book") {') && main.includes('window.dovahhubStoryBook && window.dovahhubStoryBook('));
assert(story.includes("byId('export-markdown').addEventListener('click', function () { exportText = ''; request({ op: 'book' }); });"));
assert(story.includes("request({ op: 'export', format: 'markdown', text: text });"));
// German case and the clock.
assert(narr.includes('Ui("{0} began travelling with the Dragonborn.",subject)') && narr.includes(`Ui("{0} became the Dragonborn's home.",subject)`));
assert(i18n.includes('const clockPattern = /^(\\d{1,2}):(\\d{2}) (AM|PM)$/;') && i18n.includes("if (message.clock) return language === 'en' ? message.clock.text"));
console.log('PASS translation surfaces: pairing page, HUD lines, Markdown export, the Dragonborn after a preposition, 24-hour clock');
