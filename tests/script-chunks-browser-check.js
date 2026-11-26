// node tests/module-host-browser-check.js --check tests/script-chunks-browser-check.js
// API review M2: a big script from native in parts (src/ScriptChunks.h, window.dovahhubChunk in index.html). The parts
// of a set put back together run once, when the last is in; a set that never finishes never runs, and is dropped; a
// part repeated or out of range is ignored; one set's failure is logged and doesn't stop the next. Simulated native;
// the parts' scripts are built here the way ScriptChunks.h builds them. Never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  verify(typeof window.dovahhubChunk === 'function', 'the page has the part receiver before any native script');
  const ran = [];
  window.__chunkCheck = value => ran.push(value);
  const payload = 'window.__chunkCheck(' + JSON.stringify({ people: Array.from({ length: 400 }, (_, i) => ({ id: 'p' + i, name: 'Lydia é "' + i + '"\\' })) }) + ');';
  const split = (text, size) => { const out = []; for (let at = 0; at < text.length; at += size) out.push(text.slice(at, at + size)); return out; };
  const parts = split(payload, 4096);
  verify(parts.length > 3, 'the script is big enough to need parts');
  parts.forEach((part, i) => {
    window.dovahhubChunk(5, i, parts.length, part);
    if (i < parts.length - 1) verify(ran.length === 0, 'nothing runs before the last part');
  });
  verify(ran.length === 1 && ran[0].people.length === 400 && ran[0].people[399].name === 'Lydia é "399"\\', 'the parts put back together run once, exactly as sent');
  // A set whose last part never comes never runs; a later set still does.
  const lost = split('window.__chunkCheck("lost");', 8);
  lost.slice(0, -1).forEach((part, i) => window.dovahhubChunk(6, i, lost.length, part));
  const next = split('window.__chunkCheck("next");', 8);
  next.forEach((part, i) => window.dovahhubChunk(7, i, next.length, part));
  window.dovahhubChunk(6, lost.length - 1, lost.length, lost[lost.length - 1]);
  verify(ran.length === 2 && ran[1] === 'next', 'a set that never finished never runs, and is dropped once a later one runs');
  // A repeated part, or one out of range, is ignored.
  const twice = split('window.__chunkCheck("once");', 6);
  window.dovahhubChunk(8, 0, twice.length, twice[0]);
  window.dovahhubChunk(8, 0, twice.length, 'BROKEN');
  window.dovahhubChunk(8, twice.length + 3, twice.length, 'BROKEN');
  window.dovahhubChunk(8, -1, twice.length, 'BROKEN');
  twice.slice(1).forEach((part, i) => window.dovahhubChunk(8, i + 1, twice.length, part));
  verify(ran.length === 3 && ran[2] === 'once', 'a repeated or out-of-range part is ignored');
  // A broken script is logged, and the next set still runs.
  const logged = [];
  const trace = window.wfTrace;
  window.wfTrace = line => logged.push(line);
  try {
    window.dovahhubChunk(9, 0, 2, 'window.__chunkCheck(');
    window.dovahhubChunk(9, 1, 2, '{');
  } finally { window.wfTrace = trace; }
  verify(logged.length === 1 && /2 parts failed/.test(logged[0]), 'a set whose script fails is logged');
  window.dovahhubChunk(10, 0, 1, 'window.__chunkCheck("after");');
  verify(ran.length === 4 && ran[3] === 'after', 'and the next set still runs');
  delete window.__chunkCheck;
  return checks;
};
