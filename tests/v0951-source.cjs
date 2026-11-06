// 0.95.1: Your Story only takes journal quests; one plain row per suite mod; Family's player card is
// backed; Homes hides houses the player hasn't found; the module style guide exists.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const bio = fs.readFileSync('src/Biography.cpp', 'utf8');
const state = fs.readFileSync('src/BiographyState.cpp', 'utf8');
const host = fs.readFileSync('src/ModuleHost.cpp', 'utf8');
const homes = fs.readFileSync('src/Homes.cpp', 'utf8');
const page = fs.readFileSync('web/index.html', 'utf8');
const modules = fs.readFileSync('web/modules.js', 'utf8');

// Journal only: a type alone no longer counts; a start waits for the journal; old unseen lines hide.
const classify = state.slice(state.indexOf('QuestClass ClassifyQuest('), state.indexOf('std::string QuestClassName('));
assert(classify.includes('if (evidence.journalVisible) return QuestClass::PlayerFacing;') && !classify.includes('questType > 0'));
const quest = bio.slice(bio.indexOf('void Quest(RE::FormID id'), bio.indexOf('class Sink final'));
assert(quest.indexOf('if (!journalVisible) {') < quest.indexOf('Record(std::move(event));') && quest.includes('pendingStarts.insert(id)'));
assert(quest.includes('if (started!=1 && pendingStarts.erase(id))'));
assert(bio.includes('state!=RE::QUEST_OBJECTIVE_STATE::kDormant') && bio.includes('if(available) HideUnseenQuests();'));
assert(bio.includes('if ((type==0 || type==6) && !JournalVisible(quest)) { e.questClass="background"; changed=true; }'));

// Suite: one row per mod, its module merged in by id, three plain states.
assert(host.includes('{ "Dovah Follower Control", L"DovahFollowerControl.dll", nullptr, nullptr, true, "dfc" }'));
assert(host.includes('row["status"] = registered ? "Connected" : "Installed";') && host.includes('row["status"] = "Not installed";'));
assert(!host.includes('tab added') && !host.includes('"answered"') && !host.includes('registered (page only)'));
assert(modules.includes("tr.className = row.state === 'absent' ? 'is-absent' : 'is-present';"));

// Family's player card asks for the backdrop; other person views keep the world behind them.
assert(page.includes("backdrop: peopleSurfaceOwner === 'family',"));

// Homes require acquisition evidence; visits and default mod-cell ownership are not proof.
assert(homes.includes('Storage::IsOfficialPlugin(origin->fileName)') && homes.includes('evidence.playerOwnsRoom = rooms.yours;') && homes.includes('rooms.official = rooms.official || (origin && Storage::IsOfficialPlugin(origin->fileName));'));
assert(homes.includes('confirmed.contains(key)') && !homes.includes('owned[house] = "possible"'));

assert(fs.existsSync('src/api/MODULE-STYLE.md') && fs.readFileSync('src/api/MODULE-STYLE.md', 'utf8').includes('DovahDamage'));
console.log('PASS 0.95.1: journal quests only, plain suite rows, backed family card, no unfound homes, module style guide');
// mod.confirm, documented in the header and the guide.
{
  const modules = fs.readFileSync('web/modules.js', 'utf8');
  const guide = fs.readFileSync('src/api/MODULE-STYLE.md', 'utf8');
  assert(modules.includes('confirm: confirmBox') && modules.includes('initialFocus: no, onBack: function () { done(false); return true; }'));
  assert(fs.readFileSync('src/api/DovahHub_API.h', 'utf8').includes('mod.confirm({text, yes, no, danger})'));
  for (const text of ['## Must not', '## Supported names', '## Sub-tabs inside a module', '## Bars', '## Confirming a destructive action', '## Controller', 'data-meridian-focused']) assert(guide.includes(text), text);
  console.log('PASS mod.confirm and the module style guide sections');
}
// DHUB-11 Exclude on the view row; DHUB-12 module settings behind a cog; DHUB-13 the open chord isn't a press.
{
  const page = fs.readFileSync('web/index.html', 'utf8');
  const sw = page.slice(page.indexOf('<div class="hearth-companion-filters wf-talk-switch"'), page.indexOf('<section class="wf-talk" id="person-talk"'));
  assert(sw.includes('id="person-choices"') && (page.match(/id="person-choices"/g) || []).length === 1);
  assert(fs.readFileSync('web/talk.css', 'utf8').includes('.wf-talk-switch > .wf-person-choices { margin-left: auto; }'));
  const modules = fs.readFileSync('web/modules.js', 'utf8');
  assert(modules.includes('hearth-proof-button wf-module-cog') && modules.includes('fillSettings(entry, entry.settingsBox);') && !modules.includes("getElementById('module-settings')") && modules.includes('if (!entry.settingsBox.hidden) askSettingValues(entry);'));
  const controller = fs.readFileSync('web/controller.js', 'utf8');
  assert(controller.includes('if (!held || now < settleUntil) { held = current; return; }') && controller.includes('settleUntil = (global.performance'));
  console.log('PASS DHUB-11, 12, 13: Exclude on the view row, settings behind a cog, the open chord settles');
}
