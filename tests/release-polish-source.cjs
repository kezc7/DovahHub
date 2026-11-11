// What a player (and a public screenshot) sees: the real version in the corner, no test or old host
// text, the Skyrim theme on a fresh install, and OStim encounter counts that can be hidden.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const xmake = fs.readFileSync('xmake.lua', 'utf8');
const plugin = fs.readFileSync('src/plugin.h', 'utf8');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const page = fs.readFileSync('web/index.html', 'utf8');

// One version in three places, and native sends set_version's text to the corner.
const version = xmake.match(/set_version\('([^']+)'\)/)[1];
const [major, minor, patch] = version.match(/^(\d+)\.(\d+)\.(\d+)/).slice(1).map(Number);
assert(plugin.includes(`VERSION{ ${major}, ${minor}, ${patch}, 0 }`), 'plugin.h matches xmake.lua');
assert(page.includes(`<b id="topbar-version">DovahHub v${version}</b>`), 'the page matches xmake.lua');
assert(xmake.includes(`target:add('defines', 'DOVAHHUB_VERSION_TEXT="' .. (target:version() or '') .. '"')`));
assert(main.includes('EscapeJavaScriptString(std::string(Plugin::VERSION_TEXT))'));
assert(page.includes("DovahHubI18n.setText(document.getElementById('topbar-version'), 'DovahHub v' + payload.version)"));

// No test data or old host names where a player reads them.
for (const text of ['A Mod Town', 'A Mod Quest', 'Lorem', "Meridian's renderer", 'Prisma UI 1.5', 'TODO', 'FIXME']) {
  assert(!page.includes(text), text);
}
assert(!fs.readdirSync('web/modules').some((f) => f.endsWith('.json')), 'no test module ships in the page folder');

// The Skyrim theme on a fresh install: native's default, the page's own, and its fallback.
assert(main.includes('std::string theme = "skyrim";'));
assert(page.startsWith('<!DOCTYPE html>') || page.includes('<html lang="en" data-theme="skyrim">'));
assert(page.includes("|| 'skyrim'); } catch (error) { applyTheme('skyrim'); }"));

// OStim: counted as before, but the numbers can be hidden on Relationships; off by default.
assert(main.includes('bool hideEncounterCounts = false;') && main.includes('<< "HideCounts="') && main.includes('{ "dovahhubSetHideEncounterCounts", OnWebSetHideEncounterCounts }'));
assert(page.includes('id="setting-ostim-hide-counts"') && page.includes("applyHideEncounterCounts(payload.hideEncounterCounts === true);"));
assert.equal((page.match(/P\('Encounters \{0\}'/g) || []).length, 2, 'two places show a count');
assert(page.includes("if (person.encounters && !hideEncounterCounts) chips.push(") && page.includes("(p.encounters && !hideEncounterCounts ? (\" · \" + escapeHtml(String(P('Encounters {0}'"));
console.log('PASS release polish: version mark, no test text, Skyrim theme by default, OStim counts can be hidden');
