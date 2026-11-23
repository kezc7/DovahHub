// DHUB-60: native records a Journey entry as what it is about and the page words it in its language;
// only quests the journal shows count, and ones recorded before that rule are dropped after a load.
const fs = require('node:fs'), assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp'), page = require('./lib/source.cjs').readPage();  // DHUB-195
// No English sentence is stored any more.
for (const old of ['Ui("Slew {0}"', 'Ui("Reached level {0}"', '"Discovered ") + name', '" reached " + level', '"Completed " + ResolveQuestText', '"Absorbed a dragon soul"']) {
  assert(!main.includes(old), 'native no longer builds ' + old);
}
assert(main.includes('AddJourneyEntry("location", name, "", std::string("location:") + name);'));
assert(main.includes('AddJourneyEntry("quest", ResolveQuestText(quest, name),'));
// Entries saved before are read as their subject, and the page gets name and value.
assert(main.includes('entry.title = DovahHub::Journey::SubjectOf(entry.kind, entry.title, entry.key).name;'));
assert(/script \+= ",\\"name\\":" \+ EscapeJavaScriptString\(subject\.name\);\s*script \+= ",\\"value\\":" \+ EscapeJavaScriptString\(subject\.value\);/.test(main));
// The real-quests rule, as in Together and Your Story.
assert(/IsCompleted\(\) \|\| quest->GetType\(\) == RE::QUEST_DATA::Type::kNone \|\|\s*!DovahHub::Biography::JournalVisible\(quest\)/.test(main), 'only journal quests are recorded');
assert(/void DropBackgroundJourneyQuests\(\)[\s\S]{0,900}!DovahHub::Biography::JournalVisible\(asQuest\)/.test(main));
assert(main.includes('logger::info("DovahHub: journey checked {} finished quests: {} never in the journal, {} entries dropped"'));
assert(/add\("Journey", "background quests dropped", Phase::PostLoad, \d+, \[\]\(\) \{\s*if \(g_saveReady\.load\(\)\) DovahHub::GameThread::Defer\(\[\]\(\) \{ DovahHub::GameThread::Note\("Journey's load check"\); DropBackgroundJourneyQuests\(\); \}\)/.test(require('./lib/source.cjs').savePhase('PostLoad')), 'checked after every load');
// The page words it, and its dates follow the language.
assert(page.includes("case 'quest': return P('Completed {0}', [entry.name]);") && page.includes("default: return P('{0} reached {1}', [DovahHubI18n.ui(entry.name), entry.value]);"));
assert(page.includes('DovahHubI18n.setText(title, journeyText(entry));'));
assert(page.includes('return day ? N(day) : DovahHubI18n.message("s_0e08213ed268");'));
assert(page.includes("typeof player.date === 'string' ? N(player.date) : ''"), 'the bottom bar date');
console.log('PASS journey: entries keep their subject and are worded by the page; journal quests only, older scripted scenes dropped; dates translated');
