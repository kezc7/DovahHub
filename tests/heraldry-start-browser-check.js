// node tests/module-host-browser-check.js --check tests/heraldry-start-browser-check.js
// DHUB-243: DovahHub's own Heraldry page (web/modules/heraldry) starts against the real module object web/modules.js
// gives it, which is frozen. 0.99.48's saveGuarded set call on a child of that object: strict mode threw at every start,
// the page never started, and on Magelight 1.11 the error report crashed the game during a new game. The page's files
// go in as native reads a pageDir (index.html, then *.css and *.js in name order), through the chunked script path
// (window.dovahhubChunk, as src/ScriptChunks.h splits a big script). Any error the page throws fails this check (the
// harness counts every page error). Simulated native; never Skyrim proof.
const fs = require('fs');
const path = require('path');
const DIR = path.join(__dirname, '..', 'web', 'modules', 'heraldry');
const names = fs.readdirSync(DIR).filter(n => fs.statSync(path.join(DIR, n)).isFile()).sort();
const read = n => fs.readFileSync(path.join(DIR, n), 'utf8');
const files = { html: read('index.html'), css: names.filter(n => n.endsWith('.css')).map(name => ({ name, text: read(name) })),
  js: names.filter(n => n.endsWith('.js')).map(name => ({ name, text: read(name) })) };
module.exports = new Function('return async function () { const files = ' + JSON.stringify(files) + '; return await (' + check.toString() + ')(files); }')();

async function check(files) {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 150; ++i) { if (predicate()) return; await wait(30); } throw new Error('FAILED: timed out waiting for ' + what); };
  const errors = [];
  const onError = event => errors.push(String(event.message || event.error));
  window.addEventListener('error', onError);
  const calls = [];
  window.dovahhubModuleCall = raw => {
    const call = JSON.parse(raw);
    calls.push(call.module + ':' + call.request);
    setTimeout(() => window.dovahhubModuleReply(call.token, call.request === 'party' ? { party: [] } : { error: 'not in this check' }), 5);
  };
  // Native's chunked delivery: the parts' scripts run one after another, as Magelight's InvokeJS runs them.
  window.dovahhubModuleFiles = raw => {
    const module = JSON.parse(raw).module;
    setTimeout(() => {
      const script = 'window.dovahhubModuleFilesLoaded && window.dovahhubModuleFilesLoaded(' + JSON.stringify(module) + ',' + JSON.stringify(module === 'heraldry' ? files : { html: '', css: [], js: [] }) + ');';
      const size = 16384, count = Math.ceil(script.length / size);
      for (let i = 0; i < count; ++i) (0, eval)('window.dovahhubChunk(243,' + i + ',' + count + ',' + JSON.stringify(script.slice(i * size, (i + 1) * size)) + ');');
    }, 5);
  };
  verify(files.js.some(f => f.name === 'herald.js') && files.html.includes('data-dher="grid"'), 'the page folder has herald.js and the grid start() waits for');
  window.dovahhubSetModules(['heraldry'], [{ id: 'heraldry', tab: 'Herald', pageDir: 'modules/heraldry/', version: '1', registered: true, pageOnly: false }]);
  const mod = window.dovahhubModule('heraldry');
  const call = Object.getOwnPropertyDescriptor(mod, 'call');
  verify(Object.isFrozen(mod) && call && !call.writable, 'the module object DovahHub hands a page is frozen, call included (the contract herald.js must live with)');
  await until(() => document.querySelector('[data-route-panel="module-heraldry"] [data-dher="grid"]') && document.querySelector('script[data-module-files="heraldry"]'), 'the page and its scripts');
  await wait(400);  // boot runs from a timer once herald.js is in
  verify(!errors.length, 'Heraldry starts without throwing (' + (errors.join(' | ') || 'no errors') + ')');
  window.dovahhubOpening('');
  document.querySelector('.hearth-route-tab[data-route="module-heraldry"]').click();
  await until(() => calls.includes('heraldry:party'), 'heraldry:party once its tab shows');
  verify(true, 'start() got past saveGuarded: Heraldry hears tabShown and asks for its party (' + calls.join(', ') + ')');
  verify(Object.isFrozen(mod) && mod.call === call.value, 'the module object is left as DovahHub made it');
  window.dovahhubClosed();
  window.removeEventListener('error', onError);
  verify(!errors.length, 'no page error at all (' + (errors.join(' | ') || 'none') + ')');
  return checks;
}
