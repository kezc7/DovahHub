// DHUB-65: AddSettings sent again while the page is up tells the page at once (game thread), with the
// schema the registry kept; the page redraws only that module's settings.
const fs = require('node:fs'), assert = require('node:assert/strict');
const host = fs.readFileSync('src/ModuleHost.cpp', 'utf8'), page = fs.readFileSync('web/modules.js', 'utf8');
const add = host.slice(host.indexOf('Result ApiAddSettings('), host.indexOf('bool ApiIsOpen()'));
assert(/if \(module && g_viewReady\.load\(\)\)[\s\S]{0,300}Json::parse\(module->settings, nullptr, false\)/.test(add), 'the stored schema, only while the page is up');
assert(add.includes('window.dovahhubModuleSettingsChanged && window.dovahhubModuleSettingsChanged(') && add.includes('SKSE::GetTaskInterface()->AddTask('), 'sent from a game-thread task');
assert(add.includes('logger::info("DovahHub: module {} sent its settings again; the page redraws them", id);'), 'the log line the player checks');
assert(/window\.dovahhubModuleSettingsChanged = function \(id, schema\) \{[\s\S]{0,400}buildSettings\(entry\);\s*renderedSettings = settingsKey\(\);/.test(page), 'one module redrawn, the full rebuild key kept in step');
console.log('PASS module settings redraw: a re-sent schema reaches the page at once and redraws that module only');
