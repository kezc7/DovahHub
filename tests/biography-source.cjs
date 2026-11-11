const fs = require('node:fs'), assert = require('node:assert/strict');
const read = path => require('./lib/source.cjs').readSource(path);
const native = read('src/Biography.cpp'), state = read('src/BiographyState.cpp'), narrative = read('src/BiographyNarrative.cpp'), main = read('src/main.cpp'), web = read('web/story.js');
for (const contract of ['pending.fetch_add(1)>=256', 'epoch.load()!=boundary', 'token.load()!=request',
  'installed.load() && ready.load() && enabled.load()', 'RemoveEventSink', 'AddEventSink',
  'quest->IsCompleted()', 'else if (failed)', 'item->hasLogEntry', 'item->owningStage->data.index==stage',
  'player->GetFormID()!=killer', 'base->IsUnique()', 'actor->IsDead()', 'length>kMaxBytes',
  'ReadRecordData(text.data(),length)!=length', 'loadedRecord', 'store.Clear(); book.Clear()',
  'ids.size()>32', '(display.size()+63)/64', 'entries.size()>5']) assert(native.includes(contract), contract);
for (const forbidden of ['ForAllActors', 'GetFormArray', 'EquipObject', 'SetRelationship', 'std::thread', 'sleep_for', 'finishedCallback']) assert(!native.includes(forbidden), forbidden);
for (const forbidden of ['localStorage', 'setInterval', 'setTimeout', 'MutationObserver', 'innerHTML', 'fetch(']) assert(!web.includes(forbidden), forbidden);
for (const contract of ['data.generation !== generation', 'epoch !== data.epoch', 'DovahHubI18n.setText(node, text)', 'dovahhubStoryClosed', 'pending']) assert(web.includes(contract), contract);
for (const contract of ['Biography::Save(a_intfc)', 'Biography::Load(a_intfc, version, length)', 'Biography::Revert()',
  'boundary!=DovahHub::Biography::Epoch()', '!ModuleOn(Module::Story)', 'g_storyUiRequest',
  'message->data != nullptr && message->dataLen == sizeof(bool)', 'a_event->menuName==RE::MainMenu::MENU_NAME']) assert(main.includes(contract), contract);
assert(!native.includes('totalPlayingTime'), 'unverified playtime units must not be guessed');
assert(!native.includes('QUEST_DATA::Type::kNone'), 'named mod quests must not require vanilla types');
for (const contract of ['QuestEvidence', 'quest->data.flags.any(RE::QuestFlag::kExcludeFromExport)', 'quest->startEventData', 'questClass']) assert(native.includes(contract), contract);
for (const contract of ['ClassifyQuest', 'QuestClass::PlayerFacing', 'QuestClass::Radiant', 'QuestClass::Background', 'QuestClass::Technical']) assert(state.includes(contract), contract);
for (const forbidden of ['Quest Alias NPC', 'Speak to male child', 'Animals attacking bandits', 'genericencounter']) assert(!state.includes(forbidden), forbidden);
for (const phrase of ['A gain in dragon souls was recorded', 'Its source was not reported', 'No reason was reported', 'The chronicle records:', 'The Path of', 'advanced to stage']) assert(!narrative.includes(phrase), phrase);
for (const contract of ['Another dragon soul was claimed', 'The road led on through', 'A passing encounter']) assert(narrative.includes(contract), contract);
assert(native.includes('CREATE_NEW'), 'exports never overwrite an existing file');
const html=read('web/index.html'), pack=read('scripts/package.ps1');
for(const asset of ['story.js','story.css']) assert(html.includes(asset) && pack.includes(asset),asset);
assert(pack.includes('story.module') && fs.existsSync('web/modules/story.module'));
assert(!/[#][0-9a-f]{3,8}\b|rgba?\(/i.test(read('web/story.css')), 'theme variables only');
console.log('PASS biography source: optional listeners, bounded event/query/load paths, lifecycle/request isolation, read-only engine use, shared themes and packaging');
