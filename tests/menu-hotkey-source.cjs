// DHUB-64: the key-owner answer carries DovahMenu's own key from GetHotkey, behind the same version gate
// as FindKeyOwner (DovahMenu 0.2.3 appended both), and an empty chord asks for that key alone.
const fs = require('node:fs'), assert = require('node:assert/strict');
const host = fs.readFileSync('src/ModuleHost.cpp', 'utf8');
const ask = host.slice(host.indexOf('void OnKeyOwner('), host.indexOf('bool HasModule('));
assert(ask.includes('const bool available = menu && menu->hostVersionNumber >= 203 && menu->FindKeyOwner;'), 'gated on 203');
assert(ask.includes('const char* hubKey = available && menu->GetHotkey ? menu->GetHotkey() : nullptr;'), 'GetHotkey only when the table has it');
assert(ask.includes('available && !chord.empty() ? menu->FindKeyOwner(chord.c_str()) : nullptr'), 'no FindKeyOwner for an empty chord');
assert(ask.includes('{ "hubKey", hubKey ? std::string(hubKey, strnlen(hubKey, 40)) : std::string() }'), 'bounded copy of the key name');
console.log('PASS menu hotkey: GetHotkey behind the 203 gate, an empty chord asks only for DovahMenu\'s key');
