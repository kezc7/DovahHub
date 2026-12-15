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

{  // F23: Loot's container and activate sinks
  const loot = read('src/hub/Loot.inc');
  noGame(beforeRun(loot, 'class LootSink final'), 'Loot\'s container sink');
  const activate = beforeRun(loot, 'class ActivateSink final');
  noGame(activate, 'Loot\'s activate sink');
  assert(!/GetBaseObject|PlayerCharacter/.test(activate), 'Loot\'s activate sink reads who acted and the base in GameThread::Run');
  const sink = loot.slice(loot.indexOf('class ActivateSink final'), loot.indexOf('static void NoteActivation('));
  assert(sink.includes('at = std::chrono::steady_clock::now()') && (loot.match(/const auto now = a_now;/g) || []).length === 2, 'the activation keeps the event\'s time for the pairing');
  console.log('PASS event sinks: Loot reads the game in GameThread::Run');
}

{  // F22: the Bestiary's death sink
  const bestiary = read('src/hub/Bestiary.inc');
  const head = beforeRun(bestiary, 'class DeathSink final');
  noGame(head, 'the Bestiary death sink');
  assert(!/PlayerCharacter|RecordKill/.test(head), 'who killed whom is read in GameThread::Run');
  console.log('PASS event sinks: the Bestiary reads the game in GameThread::Run');
}

{  // D9: the Wardrobe's cell-attach sink
  const head = beforeRun(read('src/hub/Wardrobe.inc'), 'class WardrobeCellSink final');
  noGame(head, 'the Wardrobe cell-attach sink');
  assert(!/QueueWardrobeReapply|g_wardrobeAssigned/.test(head), 'the re-dress is queued in GameThread::Run');
  console.log('PASS event sinks: the Wardrobe cell-attach sink reads the game in GameThread::Run');
}

{  // D14: the Wardrobe's trade and gift sink
  const calls = read('src/hub/WardrobeCalls.inc');
  const head = beforeRun(calls, 'class WardrobeTradeSink final');
  noGame(head, 'the Wardrobe trade sink');
  assert(!/GetTargetRefHandle|MenuTopicManager|_target/.test(head), 'who the menu is with is read in GameThread::Run');
  assert(calls.includes('std::atomic<RE::FormID> _target{ 0 };') && calls.includes('const auto id = _target.exchange(0);'), 'the target is atomic');
  console.log('PASS event sinks: the Wardrobe trade sink reads the game in GameThread::Run');
}
