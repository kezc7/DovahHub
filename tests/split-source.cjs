// DHUB-195: main.cpp's included sections move into translation units of their own, a slice at a time, each as it was.
// This test pins every slice that has moved, so none drifts back into the single unit or changes on the way.
const assert = require('node:assert');
const fs = require('node:fs');
const read = file => fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n');
const main = read('src/main.cpp');

// Slice 1: what the game knows about a person (hub/People.inc -> PeopleFacts.cpp).
{
  const names = ['IsRetiredLivingPerson', 'HasTalkedToPlayer', 'RelationshipName', 'FactionRankTitle', 'HoldOf'];
  const header = read('src/PeopleFacts.h'), unit = read('src/PeopleFacts.cpp'), inc = read('src/hub/People.inc');
  assert(main.includes('#include "PeopleFacts.h"'), 'main.cpp includes the header');
  assert(unit.startsWith('#include "pch.h"\n#include "PeopleFacts.h"\n') && unit.includes('namespace DovahHub::PeopleFacts\n{'), 'a unit of its own');
  for (const name of names) {
    assert(new RegExp('\\b' + name + '\\(').test(header), name + ' is declared');
    assert(new RegExp('^    (?:bool|const char\\*|std::string) ' + name + '\\(', 'm').test(unit), name + ' is defined in PeopleFacts.cpp');
    assert(inc.includes('using DovahHub::PeopleFacts::' + name + ';'), name + ' keeps its name in main.cpp');
  }
  assert(!/\{/.test(inc), 'hub/People.inc has no code of its own left');
  assert(/condition\.data\.functionData\.function = RE::FUNCTION_DATA::FunctionID::kGetTalkedToPC;/.test(unit) &&
         unit.includes('if (current->HasKeywordByEditorID("LocTypeHold")) {'), 'the bodies moved as they were');
}

// Slice 2: the page's folders (hub/Portraits.inc -> PageFolders.cpp) and the inventory rules (hub/InventoryRules.inc ->
// InventoryRules.cpp), the same way.
for (const [inc, unit, names, body] of [
  ['Portraits.inc', 'PageFolders', ['GetDovahHubModuleDirectory', 'GetServedWebDirectory', 'CheckServedWebDirectory', 'ShowServedFolderWarning', 'GetWritableWebDirectory', 'GetPortraitDirectory'],
   'reinterpret_cast<LPCWSTR>(&GetDovahHubModuleDirectory),'],
  ['InventoryRules.inc', 'InventoryRules', ['ItemKind', 'ItemInstances', 'IsBodyArmor', 'ClassifyItem', 'IsEquippable', 'InspectInstances', 'FindRealInventoryEntry', 'g_leftHandSlot', 'g_rightHandSlot', 'AllowedItemActions'],
   'RE::BGSEquipSlot* g_leftHandSlot = nullptr;'],
]) {
  const header = read('src/' + unit + '.h'), code = read('src/' + unit + '.cpp'), left = read('src/hub/' + inc);
  assert(main.includes('#include "' + unit + '.h"'), 'main.cpp includes ' + unit + '.h');
  assert(code.startsWith('#include "pch.h"\n#include "' + unit + '.h"\n') && code.includes('namespace DovahHub::' + unit + '\n{'), unit + ' is a unit of its own');
  for (const name of names) {
    assert(new RegExp('\\b' + name + '\\b').test(header), unit + '.h declares ' + name);
    assert(left.includes('using DovahHub::' + unit + '::' + name + ';'), name + ' keeps its name in main.cpp');
  }
  assert(!/\{/.test(left), 'hub/' + inc + ' has no code of its own left');
  assert(code.includes(body), unit + ': the bodies moved as they were');
}

// Page slice: the Journey log, Stats and Skills tabs, each a factory index.html calls where the section was.
const page = read('web/index.html');
for (const [file, factory, needs, gives] of [
  ['journey.js', 'DovahHubPageJourney', 'icon, P, N, emptyState', 'renderJourney'],
  ['stats.js', 'DovahHubPageStats', 'P, N', 'renderStats'],
  ['skills.js', 'DovahHubPageSkills', 'P, N, emptyState, activeRoute', 'skillList, renderSkillList, stepSkill'],
]) {
  const script = read('web/' + file);
  assert(page.includes('<script src="' + file + '"></script>\n  <script>\n    // Interface text by its English wording') || page.indexOf('<script src="' + file + '"></script>') < page.indexOf('const P = DovahHubI18n.phrase'), file + ' loads before the page script');
  assert(page.includes('    const { ' + gives + ' } = window.' + factory + '({ ' + needs + ' });'), 'index.html calls ' + factory + ' where the section was');
  assert(script.includes('window.' + factory + ' = function (page) {') && script.includes('    return { ' + gives + ' };\n};'), file + ' gives back what the page uses');
  assert(read('scripts/package.ps1').includes("'..\\web\\" + file + "'"), file + ' is packaged');
}

// Slice 3: the shared pieces the next sections need, then two whole sections and one more tab.
{
  const folders = read('src/PageFolders.cpp'), settings = read('src/hub/Settings.inc');
  assert(/std::filesystem::path GetSettingsPath\(\)\s*\{\s*return GetDovahHubModuleDirectory\(\) \/ "DovahHub\.ini";/.test(folders), 'the settings path is with the other folders');
  assert(!/std::filesystem::path GetSettingsPath\(\)\s*\{/.test(settings) && read('src/hub/Portraits.inc').includes('using DovahHub::PageFolders::GetSettingsPath;'), 'and keeps its name');
  const common = read('src/hub/Common.inc'), view = read('src/HubView.cpp'), viewH = read('src/HubView.h');
  for (const name of ['g_viewApi', 'g_view', 'g_isOpen', 'g_saveReady']) {
    assert(common.includes('using DovahHub::HubView::' + name + ';') && new RegExp('extern [^;]* ' + name + ';').test(viewH), name + ' is in HubView, its name kept');
  }
  assert(view.includes('Host::View::IViewAPI* g_viewApi = nullptr;') && view.includes('std::atomic<bool> g_saveReady{ false };'), 'the view state moved as it was');
  const json = read('src/JsonText.cpp');
  for (const name of ['FindJsonFieldValue', 'ExtractJsonStringField', 'ExtractJsonNumberField', 'ExtractJsonBoolField']) {
    assert(common.includes('using DovahHub::JsonText::' + name + ';') && json.includes(' ' + name + '('), name + ' is in JsonText, its name kept');
  }
  assert(json.includes('if (result.ec != std::errc{} || !std::isfinite(value)) {'), 'the JSON helpers moved as they were');
  for (const [inc, unit, names] of [
    ['TabSwitches.inc', 'TabSwitches', ['Module', 'kModuleNames', 'ModuleOn', 'DetectModules', 'ModuleListJson', 'GetPortraitStore', 'GetCharacterCardDirectory', 'FoldPerSaveFolders', 'BackUpPortraitFile', 'CarryOverFromWayframe', 'MigratePortraitFolder']],
    ['Pictures.inc', 'Pictures', ['OnWebGetImage']],
  ]) {
    const code = read('src/' + unit + '.cpp'), left = read('src/hub/' + inc);
    assert(main.includes('#include "' + unit + '.h"') && code.includes('namespace DovahHub::' + unit + '\n{'), unit + ' is a unit of its own');
    for (const name of names) assert(left.includes('using DovahHub::' + unit + '::' + name + ';'), name + ' keeps its name in main.cpp');
    assert(!/\{/.test(left), 'hub/' + inc + ' has no code of its own left');
  }
  assert(read('src/Pictures.cpp').includes('DovahHub::WorkQueue::Shared<2, 64, PictureReads>().Post('), 'pictures still read on their shared workers');
  const loot = read('web/loot.js');
  assert(page.includes('    const { lootCell, lootCountCell, renderLootList, renderLootSummary } = window.DovahHubPageLoot({ P, N, icon, ITEM_ICONS, museumMark, emptyState, formatCompareValue, museumState });'), 'index.html calls the Loot tab where it was');
  assert(loot.includes('window.DovahHubPageLoot = function (page) {') && page.indexOf('<script src="loot.js"></script>') < page.indexOf('const P = DovahHubI18n.phrase'), 'loot.js loads first');
  assert(read('scripts/package.ps1').includes("'..\\web\\loot.js'"), 'loot.js is packaged');
}

// Slice 4: the helpers Now and ItemIcons need, then both sections, and the Bestiary tab.
{
  const common = read('src/hub/Common.inc'), museum = read('src/hub/Museum.inc'), skills = read('src/hub/Skills.inc');
  for (const [names, unit, from] of [
    [['FormatGameClock', 'GameSettingString', 'FormatGameDate', 'FormatGameDateOfDays', 'FormatGameDateFields'], 'GameClock', common],
    [['InventoryCategoryRank', 'InventoryCategoryLabel'], 'ItemCategories', common],
    [['ItemSubtype'], 'ItemCategories', museum],
    [['HexFormId', 'FormKey'], 'FormKeys', museum],
    [['LookupPluginForm', 'ResolveFormRef'], 'FormKeys', skills],
    [['ResolvePlayerName'], 'PeopleFacts', common],
  ]) {
    const code = read('src/' + unit + '.cpp');
    for (const name of names) {
      assert(from.includes('using DovahHub::' + unit + '::' + name + ';'), name + ' keeps its name in main.cpp');
      assert(new RegExp('^    [^\\n]*\\b' + name + '\\(', 'm').test(code), name + ' is defined in ' + unit + '.cpp');
      assert(main.includes('#include "' + unit + '.h"'), 'main.cpp includes ' + unit + '.h');
    }
  }
  assert(read('src/GameClock.cpp').includes('std::snprintf(buffer, sizeof(buffer), "%d:%02d %s", hours12, minutes, hours24 < 12 ? "AM" : "PM");'), 'the clock moved as it was');
  assert(read('src/FormKeys.cpp').includes('return plugin + "|" + HexFormId(form->GetLocalFormID());'), 'form keys moved as they were');
  // Now keeps its namespace's name; main.cpp names it through an alias.
  assert(common.includes('    namespace NowImpl = DovahHub::NowImpl;') && read('src/NowImpl.cpp').includes('    namespace NowImpl\n    {'), 'Now is its own unit');
  assert(!/\{/.test(read('src/hub/Now.inc')), 'hub/Now.inc has no code of its own left');
  assert(read('src/ItemIcons.cpp').includes('void OnWebItemIcon(const char* a_payload)') && read('src/hub/ItemIcons.inc').includes('using DovahHub::ItemIcons::OnWebItemIcon;'), 'ItemIcons is its own unit');
  const bestiary = read('web/bestiary.js');
  assert(page.includes('= window.DovahHubPageBestiary({ P, N, icon, emptyState, lootCell, lootCountCell });'), 'index.html calls the Bestiary tab where it was');
  assert(page.includes('bestiary: text(bestiarySelection.get()),') && page.includes("if (value('bestiary')) bestiarySelection.set(value('bestiary'));"), 'the page reads and restores the Bestiary selection through its accessor');
  assert(!/selectedBestiaryKey/.test(page) && /set: function \(key\) \{ selectedBestiaryKey = key; \}/.test(bestiary), 'the selection lives in bestiary.js');
  assert(read('scripts/package.ps1').includes("'..\\web\\bestiary.js'"), 'bestiary.js is packaged');
}

// Slice 5: quest and location text, record values and the player's location, then the Journey log, and the Quests tab.
{
  const magic = read('src/hub/Magic.inc'), quest = read('src/QuestText.cpp');
  for (const name of ['LocationCategory', 'QuestCategory', 'EqualsIgnoreCase', 'HumanizeAliasName', 'ResolveAliasToken', 'ResolveQuestText']) {
    assert(magic.includes('using DovahHub::QuestText::' + name + ';') && new RegExp('^    [^\\n]*\\b' + name + '\\(', 'm').test(quest), name + ' is in QuestText, its name kept');
  }
  assert(magic.includes('struct QuestRow') && !quest.includes('struct QuestRow'), 'the quest rows stay with RefreshQuests');
  assert(read('src/hub/Museum.inc').includes('using DovahHub::SafeNumber::FormatRecordValue;'), 'FormatRecordValue keeps its name');
  assert(read('src/hub/Bestiary.inc').includes('using DovahHub::PeopleFacts::PlayerLocationName;') && read('src/PeopleFacts.cpp').includes('std::string PlayerLocationName()'), 'the player\'s location is in PeopleFacts');
  const journal = read('src/JourneyLog.cpp'), journalH = read('src/JourneyLog.h'), left = read('src/hub/Journey.inc');
  for (const name of ['JourneyEntry', 'kMaxJourneyEntries', 'g_journeyMutex', 'g_journey', 'g_journeyDropped', 'AddJourneyEntry', 'SkillName', 'JourneySink', 'RefreshJourney']) {
    assert(left.includes('using DovahHub::JourneyLog::' + name + ';'), name + ' keeps its name in main.cpp');
  }
  assert(!/\{/.test(left) && main.includes('#include "JourneyLog.h"'), 'hub/Journey.inc has no code of its own left');
  assert(journalH.includes('class JourneySink final :') && (journal.match(/RE::BSEventNotifyControl JourneySink::ProcessEvent\(/g) || []).length === 5, 'the sink is declared in the header, its five handlers defined in the unit');
  assert(journal.includes('if (g_journey.size() > kMaxJourneyEntries) {'), 'the log moved as it was');
  const quests = read('web/quests.js');
  assert(page.includes('    const { renderQuestList, questSelection } = window.DovahHubPageQuests({ P, N, noteBox, emptyState, icon, noteMark });'), 'index.html calls the Quests tab where it was');
  assert(page.includes('quests: text(questSelection.get()),') && page.includes("if (value('quests')) questSelection.set(value('quests'));") && !/selectedQuestId/.test(page), 'the page reads and restores the Quests selection through its accessor');
  assert(/set: function \(id\) \{ selectedQuestId = id; \}/.test(quests) && read('scripts/package.ps1').includes("'..\\web\\quests.js'"), 'quests.js keeps the selection and is packaged');
}

// Slice 6: the Library, Museum and Character tabs.
{
  const library = read('web/library.js'), museum = read('web/museum.js'), character = read('web/character.js');
  assert(page.includes('= window.DovahHubPageLibrary({ P, N, sendViewState, emptyState, icon, isFollowingHighlight: function () { return followingHighlight; }, museumState, setBestiaryFact, lootCell });') &&
         page.includes('= window.DovahHubPageMuseum({ P, N, museumChip, emptyState, icon, activeRoute, libraryTexts, plainBookText, librarySelection, showLibraryText, selectedLibraryBook, setBestiaryFact });') &&
         page.indexOf('window.DovahHubPageLibrary(') < page.indexOf('window.DovahHubPageMuseum('), 'index.html calls the Library, then the Museum, where they were');
  assert(!/selectedLibraryKey/.test(page) && !/selectedLibraryKey/.test(museum) && /set: function \(key\) \{ selectedLibraryKey = key; \}/.test(library), 'the Library selection lives in library.js');
  assert(page.includes('library: text(librarySelection.get())') && page.includes("if (value('library')) librarySelection.set(value('library'));") && museum.includes('payload.formId === librarySelection.get()'), 'the page and the Museum reach it through its accessor');
  assert(page.includes('window.DovahHubPageCharacter({ P, N, icon, showCharacterModel, setCharacterModelRefId: function (id) { characterModelRefId = id; } });'), 'index.html calls the Character sheet where it was, with a setter for the model');
  assert(character.includes('setCharacterModelRefId(Number.isInteger(data.refId) && data.refId > 0 ? data.refId : 0);') && !/characterModelRefId =/.test(character), 'the Character sheet sets the model only through it');
  for (const file of ['library.js', 'museum.js', 'character.js']) {
    assert(page.indexOf('<script src="' + file + '"></script>') > 0 && page.indexOf('<script src="' + file + '"></script>') < page.indexOf('const P = DovahHubI18n.phrase') && read('scripts/package.ps1').includes("'..\\web\\" + file + "'"), file + ' loads first and is packaged');
  }
}

// Slice 6, native: the helpers Atlas needs, then Atlas.
{
  assert(read('src/hub/Map.inc').includes('using DovahHub::Worlds::RootWorld;') && read('src/Worlds.cpp').includes('RE::TESWorldSpace* RootWorld(RE::TESWorldSpace* world)'), 'RootWorld is its own unit');
  assert(read('src/hub/Wardrobe.inc').includes('using DovahHub::FormKeys::FormFromKey;') && read('src/hub/CoSave.inc').includes('using DovahHub::FormKeys::FormFromKey;') &&
         read('src/FormKeys.cpp').includes('RE::TESForm* FormFromKey(std::string_view a_key)'), 'FormFromKey is with FormKey');
  assert(read('src/hub/Common.inc').includes('using DovahHub::HubView::PageShowing;') && read('src/HubView.cpp').includes('bool PageShowing() { return g_isOpen || DovahHub::Web::Clients() > 0; }'), 'PageShowing is with the view state');
  const atlas = read('src/AtlasImpl.cpp'), left = read('src/hub/Atlas.inc');
  assert(read('src/hub/Common.inc').includes('    namespace AtlasImpl = DovahHub::AtlasImpl;') && atlas.includes('    namespace AtlasImpl\n    {'), 'Atlas is its own unit, under its name');
  assert(left.includes('using DovahHub::OnWebAtlasGet;') && left.includes('using DovahHub::OnWebAtlasChange;') && !/\{/.test(left), 'the page\'s two calls keep their names; hub/Atlas.inc has no code left');
  assert(atlas.includes('constexpr std::uint32_t kRecord = 0x41544C53;  // ATLS'), 'Atlas moved as it was');
}

// Slice 7, native: the freeze probes, the game's "$Key" text, the Mods tab and the Ledger.
{
  assert(read('src/JsEscape.h').includes('    inline void AppendStringArray(std::string& script, const std::vector<std::string>& values)') &&
         read('src/Character.cpp').includes('using DovahHub::JsEscape::AppendStringArray;'), 'AppendStringArray is with the escaper');  // slice 8 moved the sheet
  const probes = read('src/FreezeProbes.h');
  assert(probes.includes('    void LogPlayerExtraLock(const char* a_step, bool a_onlyIfHeld = false);') && probes.includes('    struct ExtraLockState') &&
         read('src/FreezeProbes.cpp').includes('    void LogPlayerExtraLock(const char* a_step, bool a_onlyIfHeld)'), 'the freeze probes are their own unit, the default in the header');
  assert(read('src/GameText.cpp').includes('    std::string TranslateUiText(const std::string& text)') && read('src/hub/Skills.inc').includes('using DovahHub::GameText::TranslateUiText;') &&
         read('src/Mcm.cpp').includes('using DovahHub::GameText::TranslateUiText;'), 'the game\'s text is its own unit, for the Skills and Mods tabs');
  const mcmLeft = read('src/hub/Mcm.inc');
  assert(read('src/Mcm.h').includes('    void CloseMcmMod(const char* reason);') && mcmLeft.includes('using DovahHub::Mcm::OnWebModAction;') && !/\{/.test(mcmLeft), 'the Mods tab is its own unit; hub/Mcm.inc has no code left');
  const ledgerLeft = read('src/hub/Ledger.inc');
  assert(read('src/hub/Common.inc').includes('    namespace LedgerImpl = DovahHub::LedgerImpl;') && read('src/LedgerImpl.cpp').includes('    namespace LedgerImpl\n    {') &&
         ledgerLeft.includes('using DovahHub::OnWebLedgerChange;') && !/\{/.test(ledgerLeft), 'the Ledger is its own unit, under its name');
}

// Slice 7: the Alchemy tab.
{
  const alchemy = read('web/alchemy.js');
  assert(page.includes('    const { alchemyRail, ALCHEMY_MODES, renderAlchemy, alchemySelection } = window.DovahHubPageAlchemy({ P, N, icon, emptyState, lootCell, lootCountCell });'), 'index.html calls the Alchemy tab where it was');
  assert(!/selectedAlchemyKey|\balchemyMode\b(?!:)/.test(page.replace(/alchemyMode: text|value\('alchemyMode'\)/g, '')), 'the page reaches the Alchemy mode and selection only through its accessor');
  assert(/setMode: function \(mode\) \{ alchemyMode = mode; \}/.test(alchemy) && read('scripts/package.ps1').includes("'..\\web\\alchemy.js'"), 'alchemy.js keeps them and is packaged');
}

// Slice 8, native: the shared inventory read, the Character sheet and the Museum.
{
  const common = read('src/hub/Common.inc');
  assert(read('src/Inventory.h').includes('    inline const InventoryMap& InventoryOf(RE::PlayerCharacter* player, const InventoryMap* shared, std::optional<InventoryMap>& own)') &&
         common.includes('using DovahHub::Inventory::InventoryOf;') && common.includes('using DovahHub::Character::JsonNumber;') && !/std::string JsonNumber\(float value\);/.test(common), 'the inventory read has a header; JsonNumber is with the sheet');
  const sheetLeft = read('src/hub/Character.inc');
  assert(read('src/Character.h').includes('    void RefreshCharacter(Host::View::ViewHandle view, const Inventory::InventoryMap* sharedInventory = nullptr);') &&
         read('src/Character.cpp').includes('    void RefreshCharacter(Host::View::ViewHandle view, const InventoryMap* sharedInventory)  // its default is in the header') &&
         sheetLeft.includes('using DovahHub::Character::RefreshCharacter;') && !/\{/.test(sheetLeft), 'the Character sheet is its own unit; hub/Character.inc has no code left');
  const museum = read('src/Museum.cpp'), museumLeft = read('src/hub/Museum.inc');
  assert(museum.includes('    void FindMuseumLists()') && museum.includes('    void OnWebMuseumPage(const char* a_payload)') && read('src/Museum.h').includes('    extern bool g_museumMarkers;'), 'the Museum is its own unit');
  assert(museumLeft.includes('using DovahHub::Museum::BuildMuseumStates;') && !museumLeft.includes('void SendMuseum('), 'hub/Museum.inc keeps the Museum names');
}

// Slice 9, native: the Inventory tab's refresh and the Magic tab (the rest of hub/Museum.inc and the spells in hub/Magic.inc).
{
  const inventory = read('src/Inventory.cpp'), museumLeft = read('src/hub/Museum.inc');
  assert(main.includes('#include "Magic.h"') && inventory.includes('namespace DovahHub::Inventory\n{') && inventory.includes('    struct InventoryRow') &&
         inventory.includes('    const char* CompareSlotOf(RE::TESBoundObject* object)') &&
         inventory.includes('    void RefreshInventory(Host::View::ViewHandle view, const InventoryMap* sharedInventory)  // its default is in the header') &&
         read('src/Inventory.h').includes('    void RefreshInventory(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr);'), 'the Inventory refresh is its own unit');
  assert(museumLeft.includes('using DovahHub::Inventory::RefreshInventory;') && museumLeft.includes('using DovahHub::FormKeys::HexFormId;') && !/\{/.test(museumLeft), 'hub/Museum.inc keeps names only');
  const magic = read('src/Magic.cpp'), magicLeft = read('src/hub/Magic.inc');
  for (const name of ['StripNumberTags', 'DescriptionOf', 'ClearDescriptionCache', 'RefreshSpells']) {
    assert(new RegExp('\\b' + name + '\\(').test(read('src/Magic.h')) && magicLeft.includes('using DovahHub::Magic::' + name + ';'), name + ' is declared and keeps its name in main.cpp');
  }
  assert(magic.includes('namespace DovahHub::Magic\n{') && magic.includes('    const char* SchoolCategory(RE::ActorValue skill)') && magic.includes('    struct SpellRow') &&
         magic.includes('    class SpellVisitor final : public RE::Actor::ForEachSpellVisitor') && magic.includes('    std::unordered_map<RE::FormID, std::string> g_descriptionCache;'), 'the Magic tab is its own unit, as it was');
  assert(magicLeft.includes('    void RefreshQuests(Host::View::ViewHandle view)') && !magicLeft.includes('SpellVisitor'), 'hub/Magic.inc keeps the quests');
}

// Slice 9: the Mods tab, one page script for its two sections, which share their state.
{
  const mods = read('web/mods.js');
  assert(page.includes('= window.DovahHubPageMods({ P, N, controlLabel, icon, moveHighlight, isFollowingHighlight: function () { return followingHighlight; }, emptyState, activeRoute, renderPrompts });'), 'index.html calls the Mods tab where it was, with a getter for the flag');
  assert(mods.includes("    // --- Mods. Native runs SkyUI's own MCM functions") && mods.includes("    // --- Changing options. A (or a click) does what the game's menu does") &&
         mods.includes('    let modDialogState = null;') && !/\bfollowingHighlight\b/.test(mods.replace(/isFollowingHighlight/g, '')), 'mods.js has both sections and reads the flag only through the getter');
  assert(page.includes("if (event.phase === 'press' && modsState.dialog() && modsState.dialog().kind === 'key'") && !/\bmodDialogState\b/.test(page), 'the page reads the open dialog through modsState');
  assert(!page.includes('window.dovahhubSetModPage = ') && page.indexOf('<script src="mods.js"></script>') > 0 && page.indexOf('<script src="mods.js"></script>') < page.indexOf('const P = DovahHubI18n.phrase') &&
         read('scripts/package.ps1').includes("'..\\web\\mods.js'"), 'mods.js loads first and is packaged');
}

// Slice 8: the Crafting tab, its page flags read through getters.
{
  const crafting = read('web/crafting.js');
  assert(page.includes('= window.DovahHubPageCrafting({ icon, P, N, SUBTYPES, isNativeItem3D: function () { return nativeItem3D; }, updateNative3DHole, museumChip, emptyState, museumMark, isFollowingHighlight: function () { return followingHighlight; }, moveHighlight, pageLog, activeRoute, museumState, renderPrompts });'), 'index.html calls the Crafting tab where it was, with getters for the two flags');
  assert(!/\bnativeItem3D\b|\bfollowingHighlight\b/.test(crafting.replace(/isNativeItem3D|isFollowingHighlight/g, '')), 'crafting.js reads the flags only through them');
  assert(page.includes('if (craftingState.detailFor() && craftingState.detailFor().formId === detail.formId) {') && page.includes("if (!craftingState.station() && document.documentElement.classList.contains('is-station')) {") &&
         !/\bcraftStation\b|\bcraftDetailFor\b/.test(page), 'the page reads the station and the detail through craftingState');
  assert(page.indexOf('<script src="crafting.js"></script>') > 0 && page.indexOf('<script src="crafting.js"></script>') < page.indexOf('const P = DovahHubI18n.phrase') && read('scripts/package.ps1').includes("'..\\web\\crafting.js'"), 'crafting.js loads first and is packaged');
}

// DHUB-202: a let handed to a page script, or handed back by one, is a copy that never changes again. Page state
// crosses as a getter or an accessor instead.
{
  const lets = text => new Set([...text.matchAll(/^    let ([^=;]+)/gm)].flatMap(m => m[1].split(',').map(s => s.trim().split(/\s/)[0])));
  const pageLets = lets(page);
  for (const call of page.matchAll(/window\.(DovahHubPage[A-Za-z]+)\(\{([^}]*)\}\)/g)) {
    for (const passed of call[2].split(',').map(s => s.trim()).filter(s => /^[A-Za-z_$][\w$]*$/.test(s))) {
      assert(!pageLets.has(passed), call[1] + ' is handed the page\'s let ' + passed + ' as a value; pass a getter');
    }
  }
  for (const file of require('./lib/source.cjs').MOVED_PAGE) {
    const script = read(file), returned = (script.match(/^    return \{([^}]*)\};/gm) || []).pop() || '';
    for (const name of returned.replace(/^    return \{|\};$/g, '').split(',').map(s => s.trim())) {
      assert(!lets(script).has(name), file + ' hands back its let ' + name + ' as a value; return an accessor');
    }
  }
  assert(read('web/library.js').includes('if (!isFollowingHighlight()) readSelectedLibraryBook();'), 'the Library reads the highlight flag when a row is clicked');
}

console.log('PASS split: each moved slice is a unit or page script of its own, its names unchanged');
