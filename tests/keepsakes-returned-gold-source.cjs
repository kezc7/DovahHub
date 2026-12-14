// DHUB-246: a letter that comes back while Letters is off can't come back as a letter (Queue refuses every letter
// then), so the gold sent with it goes straight back to the player: after the letter is settled, before anything is
// queued. With Letters on, the courier's letter brings it, and core/Mail.cpp keeps that letter until a book is free
// (tests/keepsakes/core/MailTests.cpp).
const fs=require('node:fs'),assert=require('node:assert/strict');
const writing=fs.readFileSync('src/features/keepsakes/LettersWriting.cpp','utf8'),store=fs.readFileSync('src/features/keepsakes/LettersStore.cpp','utf8');
assert(store.includes('if (!hub::Current().letters) {')&&store.includes('not queued (letters are off)'),'Queue refuses every letter with Letters off');
const from=writing.indexOf('if (const auto why = CannotWrite(o->to); !why.empty()) {');
assert(from>0,'DeliverOne has its returned branch');
const branch=writing.slice(from,writing.indexOf('g_outbox.Settle(o->id, mail::Outgoing::State::Delivered',from));
const settled=branch.indexOf('mail::Outgoing::State::Returned'),off=branch.indexOf('if (!hub::Current().letters) {');
const refund=branch.indexOf('player->AddObjectToContainer(coins, nullptr, o->gold, nullptr);'),queued=branch.indexOf('Queue(std::move(l));');
assert(settled>=0&&off>settled&&refund>off&&queued>refund,'settled, then with Letters off the gold straight back, then (Letters on) the letter queued');
assert(/if \(!hub::Current\(\)\.letters\) \{[^]*?\n\s*return;\r?\n\s*\}/.test(branch.slice(off,queued)),'with Letters off it returns before queuing');
console.log('PASS keepsakes returned gold: with Letters off a returned gift comes straight back to the player, never lost with a letter that is not queued');
