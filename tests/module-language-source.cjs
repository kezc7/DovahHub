// DHUB-58: DovahHub tells modules its language. Native adds "language" to the "settings" and "section"
// requests (read on the game thread, after a change the page sent first), the API appends GetLanguage at
// the end of the table behind a version check, and the module docs list getLanguage().
const fs = require('node:fs'), assert = require('node:assert/strict');
const host = fs.readFileSync('src/ModuleHost.cpp', 'utf8'), hostH = fs.readFileSync('src/ModuleHost.h', 'utf8');
const main = require('./lib/source.cjs').readSource('src/main.cpp'), api = fs.readFileSync('src/api/DovahHub_API.h', 'utf8');
const style = fs.readFileSync('src/api/MODULE-STYLE.md', 'utf8'), page = fs.readFileSync('web/modules.js', 'utf8');
// Settings: inside the game-thread task, so a language change queued before it is already applied.
assert(/Later\(DovahHub::SaveLifecycle::Lifecycle\(\)\.ForSaveOr\(\[token, module, request, sent\]\(\) \{[\s\S]{0,400}if \(request == "settings" \|\| request == "sectionAction"\) \{[\s\S]{0,200}values\["language"\] = Core::LanguageCode\(\);/.test(host), 'settings carry the language');
assert(host.includes('Json ask{ { "tab", tab }, { "language", Core::LanguageCode() } };'), 'sections carry the language');
assert(host.includes('logger::info("DovahHub: module {} asked for its settings, in language {}"'), 'the log line the playtest checks');
// One list of codes; the index is atomic so GetLanguage works from any thread.
assert(main.includes('constexpr const char* kLanguageCodes[]{"en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko"};'));
assert(main.includes('std::atomic<std::size_t> g_languageIndex{ 0 };') && (main.match(/NoteLanguage\((?:g_settings\.language|language)\);/g) || []).length === 2, 'set on load and on change');
assert(hostH.includes('const char* LanguageCode();'));
// The API: appended last, so a module built before keeps its table; gated by HasLanguage.
// Appended after SetSettingStatus; 0.97.0's reads come after it, in order.
assert(/Result \(\*SetSettingStatus\)\(ModuleId module, const char\* key, const char\* text\);[\s\S]*?const char\* \(\*GetLanguage\)\(\);[\s\S]*?const char\* \(\*GetBestiaryJson\)/.test(api), 'GetLanguage follows SetSettingStatus, before the 0.97.0 reads');
assert(api.includes('kHostWithLanguage = 9517') && /inline bool HasLanguage\(const DovahHubApi1\* api\)\s*\{\s*return api && api->hostVersionNumber >= kHostWithLanguage;/.test(api));
assert(host.includes('g_api.GetLanguage = &Guarded<&ApiGetLanguage>::Call;'));
// Page: both asked again on a real change only.
assert(page.includes("window.addEventListener('dovahhubLanguageChanged'") && page.includes('if (language === askedLanguage) return;'));
assert(style.includes('`DovahHubI18n.getLanguage()`') && style.includes('Follow DovahHub') && style.includes('HasLanguage(hub)'));
console.log('PASS module language: settings and section requests carry DovahHub\'s language, asked again on a change; GetLanguage appended and gated; documented');
