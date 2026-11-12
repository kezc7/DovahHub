// The family gallery hook (DHR-FAMILY-GALLERY-HOOK.md): AddSection takes "family", asked with the person's API key
// and their role; a row may carry an action slug, which the page sends back as "sectionAction" through the module
// relay with DovahHub's language. Appended to DovahHub_API.h only. tests/family-sections-browser-check.js covers the page.
const fs = require('node:fs'), assert = require('node:assert/strict');
const registry = fs.readFileSync('src/ModuleRegistry.h', 'utf8');
const host = fs.readFileSync('src/ModuleHost.cpp', 'utf8').replace(/\r\n/g, '\n');
const api = fs.readFileSync('src/api/DovahHub_API.h', 'utf8').replace(/\r\n/g, '\n');
const family = fs.readFileSync('web/family.js', 'utf8'), modules = fs.readFileSync('web/modules.js', 'utf8');

// Re-pinned for 0.99.0 (DHUB-103): "now" comes after "family"; the order of the ones before it is unchanged.
assert(/kSectionTabs\[\] = \{ "companions", "character", "bestiary", "people", "family", "now", "ledger", "familyGallery" \};/.test(registry), '"family" appended to the section tabs (then "now", "ledger" and "familyGallery" in 0.99.0)');
assert(host.includes('if (role != "spouse" && role != "child" && role != "parent") role.clear();'), 'only the three roles');
assert(host.includes('} else if (tab == "people" || tab == "family") {') && host.includes('ask["actor"] = key.empty() ? key : ApiKey(key);') &&
       host.includes('if (tab == "family") ask["role"] = role.empty() ? std::string("parent") : role;'), 'the API key, as GetFamilyJson gives it, and the role');
assert(host.includes('const auto action = field(row, "action", 33);') && host.includes("(c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'") &&
       host.includes('action.size() <= 32'), 'an action is a slug of at most 32 characters, or dropped');
assert(host.includes('{ "actor", ask["actor"] }, { "rows", std::move(rows) }'), 'each block says whom it is about');
assert(host.includes('if (request == "settings" || request == "sectionAction") {'), 'sectionAction carries the language');
// Appended: the new constant comes after every older one, and no older line changed.
const at = api.indexOf('inline constexpr std::uint32_t kHostWithFamilySection = 9807;');
assert(at > api.indexOf('kHostWithFamily = 9803;') && api.indexOf('kHostWithFamily = 9803;') > 0, 'kHostWithFamilySection after kHostWithFamily');
assert(api.slice(api.indexOf('kHostWithFamily = 9803;'), at).includes('onRequest("sectionAction"'), 'documented with the constant');
assert(family.includes("moduleSections(member.actor, member.role);") && family.includes("moduleSections(parent.actor, parent.spouse ? 'spouse' : 'parent');") &&
       family.includes("if (!actor) return;"), 'the Family details ask for the person shown, never for a record with no NPC');
assert(modules.includes("entry.api.call('sectionAction', { tab: String(tab), actor: block.actor, action: String(row.action) })"), 'through the module relay');
console.log('PASS family section: AddSection "family" by API key and role, action rows sent back as sectionAction with the language, appended to the header');
