// DHUB-95/96: the Map's layers and the trail, native side. A sample every 3 seconds outdoors only, on the game thread
// (the wardrobe poll), never while paused or loading; each load is a new session; at save the open session is
// simplified and capped first; the record is loaded and reverted; layers are pinned at their places' map markers in the
// map's root worldspace. The page draws only while the map is settled. tests/atlas-state.cpp covers the rules.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const main = read('src/main.cpp'), inc = read('src/AtlasImpl.cpp')  /* DHUB-195 */, js = read('web/atlas.js'), page = require('./lib/source.cjs').readPage().replace(/\r\n/g, '\n');  // DHUB-195

assert(/if \(\+\+ticks < kSampleTicks\) return;/.test(inc) && /constexpr int kSampleTicks = 10;/.test(inc) && main.includes('AtlasImpl::Tick();'), 'a sample every tenth wardrobe poll (3 seconds)');
assert(/GameIsPaused\(\) \|\| ui->IsMenuOpen\(RE::LoadingMenu::MENU_NAME\)/.test(inc), 'not while paused or loading');
assert(/if \(!cell \|\| !cell->IsExteriorCell\(\) \|\| !world\) return;/.test(inc), 'outdoors only: an interior counts as its door');
assert(!/AddTask|AddUITask/.test(inc), 'never AddTask');
assert(/void Save\([\s\S]{0,200}Settle\(state\);\s*Cap\(state\);\s*const auto text = Encode\(state\);/.test(inc), 'simplified and capped at save');
assert(main.includes('AtlasImpl::Save(a_intfc);') && main.includes('AtlasImpl::Load(a_intfc, version, length);') && main.includes('AtlasImpl::Revert();'), 'saved, loaded and reverted');
assert(/void AfterLoad\(\)[\s\S]{0,200}BeginSession\(state/.test(inc) && main.includes('AtlasImpl::AfterLoad();'), 'a session per load');
assert(/worldLocMarker\.get\(\)[\s\S]{0,300}RootWorldKey\(world\)/.test(inc), 'places are pinned at their map marker, in its root worldspace');
assert(inc.includes('DovahHub::Biography::Located(400)') && inc.includes('DovahHub::Homes::Snapshot()'), 'Your Story and Homes are the first layers');
// The page: only while settled; under the place pins; Journey > Sessions.
assert(/if \(b\.moving\(\)\) \{ pending = true; return; \}/.test(js) && /window\.dovahhubAtlasSettled = function \(\) \{ if \(pending\) draw\(\); \};/.test(js), 'layers change only while the map is settled');
assert(page.indexOf('<g id="location-map-layers"></g>') < page.indexOf('<g id="location-map-pins"></g>'), 'drawn under the place pins');
assert(page.includes("if (window.dovahhubAtlasSettled) window.dovahhubAtlasSettled();") && page.includes("if (window.dovahhubAtlasRescale) window.dovahhubAtlasRescale(k);"), 'the map tells the layers when it settles and when it rescales');
assert(page.includes('data-kind="sessions"') && page.includes("activeJourneyKind === 'sessions' && window.dovahhubRenderJourneySessions"), 'Journey > Sessions');
// DHUB-98: where you fight (the Kill Log's kills, by place) and the parchment style.
assert(/\+\+it->kills;[\s\S]{0,900}\n        \}\s*AtlasImpl::NoteKill\(victim\);/.test(read('src/hub/Bestiary.inc')), 'each kill the Kill Log counts is placed on the map (DHUB-276: after its lock)');
assert(/void NoteKill\(RE::Actor\* a_victim\)[\s\S]{0,200}if \(!world\) return;/.test(inc), 'interiors have no map: no kill placed');
assert(inc.includes('out["kills"] = KillsJson(state, a_world);') && /"id", "kills" \}[\s\S]{0,80}"default", true/.test(inc) && /"id", "parchment" \}[\s\S]{0,80}"default", false/.test(inc), 'the kills layer on by default, parchment off');
assert(/function jitter\(/.test(js) && /const ink = on\('parchment'\);/.test(js), 'parchment lines drawn by hand');
console.log('PASS atlas: a sample every 3 seconds outdoors, a session per load, simplified and capped at save, pins at map markers, drawn only while settled');
