// DHUB-201 / DHUB-221: the party card (the Companion HUD, upgraded) in source: its own passive view on Magelight, the
// [People] switch and the [CompanionHUD] section, the game-thread beat, the guards that hide it, the patch it sends, the
// page's settings calls, DFC's messages, its key, and what ships. And the design's cost rule: while it's off, or
// hidden by a menu, the beat returns before a single actor is read.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const read = path => fs.readFileSync(path, 'utf8').replace(/\r\n/g, '\n');

const native = read('src/hub/CompanionHud.inc');
const host = read('src/host/MagelightView.cpp');
const view = read('src/host/HostView.h');
const settings = read('src/hub/Settings.inc');
const main = read('src/main.cpp');
const wardrobe = read('src/hub/Wardrobe.inc');
const life = read('src/hub/Lifecycle.inc');
const gifts = read('src/hub/Gifts.inc');
const access = read('src/WebAccess.cpp');
const pack = read('scripts/package.ps1');

assert.match(view, /SupportsHudView\(\) const \{ return false; \}/, 'host fallback has no passive view');
assert.match(host, /CreateHudView[^]*desc\.clickThrough = true;[^]*desc\.layer = ML::Layer::Hud;/,
  'Magelight creates a click-through HUD tier separate from the main view');
assert.match(host, /a_event->view == g_hudView\.load\(\)[^]*case ML::Event::ViewDomReady:[^]*g_hudDomReady\(a_event->view\)/,
  'the HUD gets its own DOM-ready callback');
assert(main.includes('{ "dovahhubSetCompanionHud", OnWebSetCompanionHud }'), 'the main page sends the switch to Settings');
assert(native.includes('host->ExecuteJavaScript(view, script.c_str())') && !/g_viewApi/.test(native),
  'HUD updates go directly to the native host, outside the browser relay');
assert.match(settings, /bool companionHud = false;/, 'older INIs default to Off');
assert.match(settings, /key == "CompanionHUD"[^]*loaded\.companionHud = value == "true" \|\| value == "1"/, 'the INI reloads the switch');
assert.match(settings, /"CompanionHUD=" << \(g_settings\.companionHud \? "true" : "false"\)/, 'the INI writes the switch');
assert.match(settings, /if \(!saved\) g_settings\.companionHud = before;/, 'a failed save restores the previous switch');
assert.match(wardrobe, /GameThread::Defer[^]*CompanionHud::Tick\(g_settings\.companionHud\)/, 'the beat runs through the game-thread pump');

// Off costs what it cost before: the beat's first test returns before the player, the roster or any actor is read.
const tick = native.slice(native.indexOf('void Tick(bool a_enabled)'), native.indexOf('std::string PageState()'));
const offReturn = tick.search(/if \(!a_enabled \|\| sessionHidden \|\| !Available\(\) \|\| !CanShow\(\)\) \{\s*Hide\(\);\s*return;\s*\}/);
assert(offReturn > 0, 'the beat tests the switch, the session key, the host and the menus first');
for (const read of ['PlayerCharacter::GetSingleton', 'ReadRoster(', 'Build(', 'ForAllActors', 'LookupByID', 'GetActorValue']) {
  const at = tick.indexOf(read);
  assert(at < 0 || at > offReturn, 'nothing is read before that test: ' + read);
}
const canShow = native.slice(native.indexOf('bool CanShow()'), native.indexOf('}', native.indexOf('return', native.indexOf('bool CanShow()')) + 1));
assert(!/ForAllActors|LookupByID|GetActorValue|ReadRoster/.test(canShow), 'the menu guards read no actor');
assert(/void OnDfcMessage[^]*rosterDue = true;/.test(native) && !/void OnDfcMessage[^}]*(ForAllActors|LookupByID)/.test(native),
  'a DFC message only marks the roster due');
for (const guard of ['g_saveReady.load()', 'g_isOpen', 'g_closePending', 'HasAnyFocus()', 'IsShowingMenus()', 'GameIsPaused()',
  'LoadingMenu::MENU_NAME', 'MainMenu::MENU_NAME', 'DialogueMenu::MENU_NAME', 'Console::MENU_NAME', 'UsesMenuContext()']) {
  assert(native.includes(guard), 'visibility guard: ' + guard);
}

// The beat: the roster every seventh beat or at once on a DFC message, a load or a cell change; calm, every third beat.
assert(/rosterDue\.exchange\(false\) \|\| beat % kRosterBeats == 0 \|\| player->GetParentCell\(\) != roster\.cell\) ReadRoster\(player\)/.test(tick),
  'the roster is walked every seventh beat, or at once when it is due or the cell changes');
assert(/if \(visible\.load\(\) && !lastBusy && !pageFresh\.load\(\) && beat % kCalmBeats != 0\) return;/.test(tick), 'calm, it skips two beats in three');
assert(/kRosterBeats = 7/.test(native) && /kCalmBeats = 3/.test(native), 'the beats are the design’s');
assert(/!actor->IsCommandedActor\(\) && InPlayerParty\(actor\)/.test(native), 'members follow the existing party rule, summons apart');
// The player's answers (11 Dec): off for a new install (above), their own row off, and a follower who dies stays, greyed,
// until the player changes cell.
assert(/bool showSelf = false;/.test(read('src/CompanionHudModel.h')), 'Show yourself is off by default');
assert(/if \(cell != roster\.cell\) \{\s*roster\.fallen\.clear\(\);/.test(native) && (native.match(/fallen\.(clear|erase)\(/g) || []).length === 1,
  'a fallen member leaves the card only when the player changes cell');
assert(/RegisterListener\("DovahFollowerControl", OnDfcMessage\)/.test(native) && main.includes('CompanionHud::ListenToDfc();'), 'DFC’s party messages are heard');
assert(/case DFC_API::kMsgJoined:[^]*case DFC_API::kMsgLeft:[^]*case DFC_API::kMsgOrderChanged:[^]*case DFC_API::kMsgRide:/.test(native), 'joins, leaves, order and riding');

// The patch, the look and the page's replies
assert(native.includes('window.dovahhubHudPatch && window.dovahhubHudPatch(') && native.includes('window.dovahhubHudSettings && window.dovahhubHudSettings('),
  'native sends a patch and the look');
assert(native.includes('host->RegisterListener(view, "dovahhubHudImage", OnImageRequest);') && native.includes('host->RegisterListener(view, "dovahhubHudDrawn", OnDrawn);'),
  'the page asks for pictures and says what it drew');
assert(native.includes('DovahHub::Pictures::RequestImage'), 'missing images use the existing bounded file reader');
assert(native.includes('CachedAutoPortraitNameFor(a_actor)') && !native.includes('GetInventory('), 'saved portraits, no inventory reads');
assert(/void OnDomReady\(Host::View::ViewHandle\)\s*\{\s*pageFresh = true;\s*DovahHub::GameThread::Defer\(\[\]\(\) \{ sentLook\.clear\(\); \}\);/.test(native),
  'a fresh page is sent everything again, the clear on the game thread');
assert(/g_characterGeneration\.load\(\)[^]*Hide\(\);[^]*LoadPortraitMetadata\(\)/.test(native), 'a new save refreshes portraits');

// The settings page's calls: in game only, every key through the model's reader, logged
assert(main.includes('{ "dovahhubSetPartyCard", OnWebSetPartyCard }') && main.includes('{ "dovahhubPartyCardState", OnWebPartyCardState }'), 'the page’s two calls');
assert(/kInGameOnly[^;]*"dovahhubSetPartyCard"[^;]*"dovahhubPartyCardState"|kInGameOnly[^;]*"dovahhubPartyCardState"[^;]*"dovahhubSetPartyCard"/.test(access), 'both are in game only');
assert(/CompanionHudModel::ReadSetting\(next, key, text, &bad\)/.test(settings) && /IsAllowedOpenScanCode\(static_cast<std::uint32_t>\(next\.key\)\)/.test(settings) &&
  /== g_settings\.openScanCode/.test(settings), 'each change is read by the model, and the key is never DovahHub’s own');
assert(settings.includes('window.dovahhubPartyCardNow && window.dovahhubPartyCardNow('), 'the state goes back under a name of its own');

// Its key: a press shows or hides it, a second's hold opens Move and size, and nothing while it's off or DovahHub is open
assert(/key == 0 \|\| a_button\.GetIDCode\(\) != static_cast<std::uint32_t>\(key\) \|\| g_isOpen \|\| !g_settings\.companionHud\) return false;/.test(gifts),
  'the key does nothing while the card is off or DovahHub is open');
assert(/HeldDuration\(\) >= 1\.0f[^]*OpenView\("party-card"\)[^]*IsUp\(\)[^]*CompanionHud::ToggleForSession\(\)/.test(gifts), 'hold: Move and size; press: hide or show');

// Loading and a new game
assert.match(life, /"Party card"[^\n]*Phase::PreLoad[\s\S]{0,300}GameThread::Defer\(CompanionHud::Hide\)/, 'loading hides the card');
assert(/CompanionHud::HideNow\(\);[^\n]*\n\s*DovahHub::GameThread::Defer\(CompanionHud::Hide\);/.test(life), 'before a load: at once, then the rest on the game thread');
assert(/void HideNow\(\)\s*\{\s*const auto shown = view\.load\(\);\s*if \(host && visible\.load\(\) && shown != Host::View::INVALID_VIEW_HANDLE\) host->Hide\(shown\);/.test(native), 'HideNow hides the view at once');
assert(/a_event->menuName == RE::LoadingMenu::MENU_NAME \|\| a_event->menuName == RE::FaderMenu::MENU_NAME\) HideNow\(\);/.test(native), 'a load or a fade hides it at once');
assert(native.includes('ui->IsMenuOpen(RE::FaderMenu::MENU_NAME)') && native.includes('player->IsDead()'), 'not over a fade or the death camera');
assert(native.includes('std::atomic<Host::View::ViewHandle> view{'), 'the view handle is read across threads');

// The page and what ships
const hudPage = read('web/companion-hud.html');
assert(hudPage.includes('href="theme/dovah-theme.css"') && hudPage.includes('src="companion-hud.js"') && hudPage.includes('src="i18n.js"'), 'the HUD page is on the suite’s kit, in the player’s language');
assert(hudPage.indexOf('window.dovahhubChunk = function') > 0 && hudPage.indexOf('window.dovahhubChunk = function') < hudPage.indexOf('window.DovahPartyCard.create('), 'the HUD page takes a script in parts');
assert(hudPage.includes('window.dovahhubHudUpdate = function') && hudPage.includes('window.dovahhubHudPatch = function') && hudPage.includes('window.dovahhubHudSettings = function'),
  'the page takes the patch, the look, and DHUB-201’s whole list');
assert(!/g_hudView\.load\(\)\) \{\s*g_api->InvokeJS/.test(host), 'the HUD view gets parts like any view');
for (const file of ['companion-hud.html', 'companion-hud.css', 'companion-hud.js', 'companion-hud-edit.css', 'companion-hud-edit.js']) {
  assert(pack.includes("'" + file + "'"), file + ' ships with the Hub');
}
console.log('PASS party card: passive view, [People] switch and [CompanionHUD] section, game-thread beat that reads nothing while off, patches, DFC messages, its key, its page calls and packaging');
