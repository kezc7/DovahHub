// DHUB-80: main.cpp is the plugin's entry point and lifecycle; its sections live in src/hub/*.inc, each included once,
// in order, inside main.cpp, so they still compile as one translation unit exactly as before the split. Nothing in
// src/hub is a .cpp (xmake would build it on its own), and every test reads main.cpp with the sections in place
// (tests/lib/source.cjs).
const fs = require('node:fs'), assert = require('node:assert/strict');
const { readSource } = require('./lib/source.cjs');
const main = fs.readFileSync('src/main.cpp', 'utf8');
const included = [...main.matchAll(/^#include "hub\/([A-Za-z0-9_-]+\.inc)"\r?$/gm)].map(m => m[1]);
const files = fs.readdirSync('src/hub').sort();
assert(included.length >= 30, 'main.cpp includes its sections');
assert.deepEqual([...included].sort(), files, 'every file in src/hub is included, and nothing else is there');
assert.equal(new Set(included).size, included.length, 'each section once');
assert(!files.some(f => !f.endsWith('.inc')), 'no source file in src/hub that xmake would build on its own');
for (const f of files) assert(!/^#include "hub\//m.test(fs.readFileSync('src/hub/' + f, 'utf8')), f + ' includes no other section');
// What's left in main.cpp: the includes, the plugin's lifecycle and the SKSE entry points.
assert(main.split('\n').length < 800, 'main.cpp is little more than the entry point (' + main.split('\n').length + ' lines)');
for (const kept of ['SKSEPlugin_Load(', 'SKSEPlugin_Query(', 'void SKSEMessageHandler(', 'void OnDataLoaded()']) assert(main.includes(kept), kept + ' stays in main.cpp');
// Tests read it whole.
const whole = readSource('src/main.cpp');
assert(whole.length > main.length * 20 && !/^#include "hub\//m.test(whole), 'readSource puts every section back');
console.log('PASS main.cpp split: ' + files.length + ' sections in src/hub, each included once in order; main.cpp ' + main.split('\n').length + ' lines');
