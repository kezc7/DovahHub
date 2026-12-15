// DHUB-278: DovahHub's own event sinks copy the event's plain fields and do their game reads in GameThread::Run: now on
// the game thread (where these events come from, so the timing is today's), else at the next frame. Not Defer: a frame
// late would misfile a sale as the barter menu closes, break Loot's activate-then-pickup pairing and read a victim
// after it is gone. Never Skyrim proof.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
// The sink's own code before its GameThread::Run, which must touch nothing of the game's.
const beforeRun = (src, start) => {
  const body = src.slice(src.indexOf(start));
  const run = body.indexOf('GameThread::Run(');
  assert(run > 0, start + ': no GameThread::Run');
  return body.slice(0, run);
};
const noGame = (text, what) => assert(!/RE::\w+::GetSingleton|LookupByID|LookupReferenceByHandle|->As<|IsPlayerRef|GetHandle|GetName\(|Calendar|MenuFlags\(\)/.test(text), what + ' reads the game outside GameThread::Run');

{  // F7: the Ledger's container sink
  const ledger = read('src/LedgerImpl.cpp');
  const head = beforeRun(ledger, 'RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event');
  noGame(head, 'the Ledger container sink');
  assert(head.includes('const auto tick = GetTickCount64();'), 'the tick is the event\'s');
  console.log('PASS event sinks: the Ledger reads the game in GameThread::Run');
}
