// DHR-21: the API (any thread) answers for the family's spouses and children, as the Herald tab and the impaled view
// show them, from what the game thread kept under g_marriedLock, never from the game or the game-thread family. A change
// to the player's arms is told for each child who bears them with their mark.
//   node --test tests/page/api-family.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const PLUGIN = path.resolve(__dirname, '../../../src/features/heraldry');
const code = (name) => fs.readFileSync(path.join(PLUGIN, name), 'utf8').replace(/\/\/[^\n]*/g, '');

test('the API gives every spouse and each child arms, read under the lock the game thread fills', () => {
  const api = code('Api.cpp');
  const body = api.slice(api.indexOf('std::optional<Arms> ApiArms'), api.indexOf('const DOVAHHERALDRY_API::DovahHeraldryApi1* Table()'));
  assert.ok(/std::lock_guard lock\(g_marriedLock\)/.test(body), 'under g_marriedLock');
  assert.ok(/g_married->key == a_actor\) return g_married->arms/.test(body), 'the spouse: the arms kept for the impalement');
  assert.ok(/for \(const auto& s : g_spouses\)/.test(body) && /s\.key == a_actor\) return s\.arms/.test(body), 'every other spouse too');
  assert.ok(/g_children/.test(body) && /ChildArms\(\*mine, \*order\)/.test(body), 'a child: the family arms with their birth mark');
  assert.ok(!/g_family\b/.test(body) && !/RE::/.test(body), 'never the game-thread family or the game');
  const family = code('Family.cpp');
  assert.ok(/g_children = std::move\(children\)/.test(family) && /g_spouses = std::move\(spouses\)/.test(family), 'the game thread keeps the children and every spouse');
});

test('a change to the player\'s arms is told for each child who bears them with their mark', () => {
  const herald = code('Herald.cpp');
  const changed = herald.slice(herald.indexOf('if (a_actor == "player") {'), herald.indexOf('RefreshTexture();'));
  assert.ok(/for \(const auto& child : g_family\.children\)/.test(changed), 'each child');
  assert.ok(/!Store\(\)\.Get\(child\.key\) && Store\(\)\.DifferenceOf\(child\.key\) == Difference::None/.test(changed), 'only those whose arms are derived');
  assert.ok(/Dispatch\(DOVAHHERALDRY_API::kMsgArmsChanged, [^;]*child\.key/.test(changed), 'kMsgArmsChanged for them');
  // DHR-23's slice: and each follower who bears the player's arms with a difference
  assert.ok(/for \(const auto& key : Store\(\)\.Differenced\(\)\) Dispatch\(DOVAHHERALDRY_API::kMsgArmsChanged/.test(changed), 'kMsgArmsChanged for followers with a difference');
});

test('a family read that changes the family announces everyone who joined, left or moved in it', () => {
  const family = code('Family.cpp');
  const read = family.slice(family.indexOf('void ReadFamily()'));
  assert.ok(/const bool changed = !\(family == g_family\)/.test(read), 'only when it changed');
  assert.ok(/&g_family\.spouses, &g_family\.children, &family\.spouses, &family\.children/.test(read), 'the old family and the new');
  assert.ok(/for \(const auto& key : members\) Context\(\)\.changed\(key\)/.test(read), 'each one announced as the arms-changed path does (kMsgArmsChanged)');
});
