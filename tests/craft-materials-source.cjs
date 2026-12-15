// DHUB-265: a recipe that lists one material twice needs both counts (it showed as makeable, then failed with "Couldn't
// make"), in the Crafting list, the craft itself and the improve list; a recipe with materials but no list to read is
// skipped in the lists and refused in the craft. A made count of 0 is left as the game has it (read as 1). Never
// Skyrim proof.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const alchemy = read('src/hub/Alchemy.inc'), smithing = read('src/hub/Smithing.inc');
const sums = (alchemy.match(/\(totalNeeded\[entry->obj->GetFormID\(\)\] \+= /g) || []).length;
assert(sums === 2, 'the list and the craft add a material\'s counts (' + sums + ')');
assert(!/CraftMaterialCount\(player, entry->obj\) < std::abs\(entry->count\)/.test(alchemy) && !/if \(have < needed\)/.test(alchemy), 'no material is checked on its own count alone');
assert(alchemy.includes('const auto materialCount = recipe->requiredItems.containerObjects ? recipe->requiredItems.numContainerObjects : 0u;'), 'the list reads no missing array');
assert(/if \(recipe->requiredItems\.numContainerObjects && !recipe->requiredItems\.containerObjects\) \{\s*return \{ false, Ui\("Couldn't make \{0\}\.", name\) \};/.test(alchemy), 'the craft refuses a missing array');
assert(smithing.includes('if (auto* cobj = recipe.constructibleObject; cobj && cobj->requiredItems.containerObjects) {') &&
  smithing.includes('if (have < (totalNeeded[entry->obj->GetFormID()] += needed)) {'), 'the improve list adds them too');
assert(alchemy.includes('std::max<std::uint16_t>(recipe->data.numConstructed, 1)'), 'a made count of 0 stays as the game reads it');
console.log('PASS craft materials: a material listed twice needs both counts; no list is never read');
