// DHUB-81: mod.itemIcon's native half. dovahhubItemIcon is a page listener a browser may call (it only reads), answered on
// the game thread, at most 200 keys a call, with the category and kind DovahHub's own lists pick icons by; documented
// in MODULE-STYLE.md. tests/item-icon-browser-check.js covers the page half.
const fs = require('node:fs'), assert = require('node:assert/strict');
const { readSource } = require('./lib/source.cjs');
const main = readSource('src/main.cpp').replace(/\r\n/g, '\n');
const icons = fs.readFileSync('src/ItemIcons.cpp', 'utf8')  /* DHUB-195 */.replace(/\r\n/g, '\n');
const style = fs.readFileSync('src/api/MODULE-STYLE.md', 'utf8'), css = fs.readFileSync('web/hearth-shell.css', 'utf8');
const modules = fs.readFileSync('web/modules.js', 'utf8'), page = fs.readFileSync('web/index.html', 'utf8');

assert(main.includes('{ "dovahhubItemIcon", OnWebItemIcon },'), 'a page listener');
assert(icons.includes('if (keys.size() >= 200) break;') && icons.includes('DovahHub::GameThread::Defer([token, keys]() {'), 'at most 200 keys, on the game thread');
assert(icons.includes('{ "category", InventoryCategoryLabel(InventoryCategoryRank(object)) }') && icons.includes('{ "subtype", ItemSubtype(object) }'), 'the Inventory\'s own category and kind');
assert(!/Equip|RemoveItem|AddObjectToContainer|SetValue|->Set[A-Z]/.test(icons), 'it only reads');
assert(modules.includes('itemIcon: function (element, formKey, className) {') && page.includes('window.dovahhubItemIconSvg = function (info, className) {'));
assert(style.includes('## Item icons') && style.includes("mod.itemIcon(cell, 'Skyrim.esm|0x12EB7', 'my-icon')"), 'MODULE-STYLE.md shows how');
const rules = css.slice(css.indexOf('/* DHUB-81'), css.indexOf('/* DHUB-74'));
assert(rules.includes('.wf-item-icon--none') && !/#[0-9a-f]{3,6}\b|rgba?\(\d/i.test(rules) && !/--dv-/.test(rules), 'theme colours only');
console.log('PASS item icons: a read-only listener on the game thread, 200 keys a call, the Inventory\'s own icons, documented, themed');
