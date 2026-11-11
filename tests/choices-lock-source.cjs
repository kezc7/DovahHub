// DHUB-41: the per-save choice strings are shared by game-thread work and the co-save callbacks
// (which run on the thread the game saves or loads on), so every access holds g_saveChoicesMutex.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const lines = require('./lib/source.cjs').readSource('src/main.cpp').split(/\r?\n/);
const shared = /\b(g_saveWardrobe|g_saveRanks|g_lastGoodChoices)\b/;
const lock = 'const std::lock_guard lock{ g_saveChoicesMutex };';
let uses = 0;
lines.forEach((line, i) => {
  if (!shared.test(line) || /^\s*std::string g_/.test(line)) return;
  uses++;
  // The lock is taken in the same small block, a few lines above at most.
  const above = lines.slice(Math.max(0, i - 4), i).join('\n');
  assert(above.includes(lock), `line ${i + 1} touches a choice string without the lock: ${line.trim()}`);
});
assert(uses >= 12, 'expected the choice strings to be found (' + uses + ')');
const main = lines.join('\n');
assert(main.includes('std::istringstream file(SaveChoices().ranks);'), 'ranks read through the locked copy');
assert(main.includes('const std::string text = SaveChoices().wardrobe;'), 'wardrobe read through the locked copy');
assert(main.includes('MergeLegacy(SaveChoices(), {'), 'the import merges a locked copy');
assert(main.includes('character choices saved under the choices lock ({} bytes, on the game thread: {})'));
console.log(`PASS DHUB-41: all ${uses} uses of the per-save choice strings hold g_saveChoicesMutex`);
