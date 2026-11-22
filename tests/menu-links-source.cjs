// DHUB-63: DovahHub's own tabs are children of its DovahMenu row (DovahHub.<route>), opened through
// OpenTab, only while the tab is available and no module has that id; the row's and children's text is
// re-sent with SetText in the page's language.
const fs = require('node:fs'), assert = require('node:assert/strict');
const host = fs.readFileSync('src/ModuleHost.cpp', 'utf8'), main = require('./lib/source.cjs').readSource('src/main.cpp');
const page = fs.readFileSync('web/modules.js', 'utf8');
const links = host.slice(host.indexOf('void SyncLinks()'), host.indexOf('void RetextMenu()'));
assert(links.includes('Core::CoreRouteAvailable(route) && !Modules::Modules().Find(route)'), 'available tabs only, a module keeps its own id');
assert(links.includes('const std::string entryId = "DovahHub." + route;') && links.includes('desc.onOpen = &OpenModuleFromMenu;'), 'DovahHub.<route>, opened as module children are');
assert(links.includes('g_menu.api->SetText(found->second.entry, name.c_str(), description.c_str(), nullptr);'), 'an existing child is renamed, not added twice');
assert(links.includes('g_menu.api->Unregister(it->second.entry);'), 'a tab that went away loses its child');
assert(/OpenModuleFromMenu[\s\S]{0,300}ApiOpenTab\(id->c_str\(\)\)/.test(host) && /Core::CoreRouteAvailable\(core\)\)\s*\{\s*route = core;/.test(host), 'OpenTab opens a core tab by its route');
assert(host.includes('logger::info("DovahHub: DovahMenu lists {} DovahHub tabs under DovahHub ({} new)"'));
assert(/void ConnectDovahMenu\(\)[\s\S]{0,1600}SyncMenu\(\);\s*SyncLinks\(\);/.test(host), 'also once DovahMenu answers after the page sent its tabs');
assert(host.includes('desc.description = g_menu.hubDescription.c_str();') && host.includes('UiText::Fill(g_menu.tabDescription, { module.tab })'), 'texts from the page, English until then');
assert(main.includes('{ "dovahhubMenuText", DovahHub::ModuleHost::OnMenuText }'));
assert(page.includes("window.addEventListener('dovahhubLanguageChanged', menuTextSoon);") && page.includes("attributeFilter: ['hidden', 'class']"));
console.log('PASS menu links: DovahHub.<tab> children for available tabs, renamed on a language change, dropped when a tab goes');
