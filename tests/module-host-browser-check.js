// Module host page check: headless Edge, simulated native, never Skyrim proof.
//   node tests/module-host-browser-check.js [screenshot.png]
//   node tests/module-host-browser-check.js --check tests/<name>-browser-check.js [screenshot.png]
// A check is either module.exports = async function () { ... } (run in the page) or, DHUB-136, async page => { ... }
// (run here against tests/lib/cdp-page.cjs, Playwright's page API over this connection), after the setup files and tab
// its "// setup:" line names.
// Serves web/ with the sample module (tests/fixtures/modules/sample) at modules/sample/, stubs
// dovahhubModuleCall / dovahhubModuleFiles the way native answers them, and checks the tab, its
// group, the relay, a push, the tab events, LB/RB order, module settings and the Dovah suite table.
// DHUB-237: another mod's page and its native side can be checked here too (DovahPad's page):
//   --module <id>=<folder>     serves that folder's index.html, *.css and *.js as the module's page, in name order,
//                              as native reads a pageDir
//   --native <id>=<program>    answers that module's calls from a program speaking JSON lines: it reads
//                              {"type":"request","request":...,"json":"<payload as JSON text>","token":...} and writes
//                              {"type":"reply","token":...,"reply":<JSON or null>} or {"type":"push","json":<JSON>}
//   --native-arg <arg>         an argument for the last --native program (repeatable)
// A snippet check gets a second argument, harness: restartNative(id) stops the program and starts it again (a game
// restart, as far as the module's files go); page.reload() keeps the simulated native.
const { spawn, spawnSync } = require('child_process');
const fs = require('fs');
const http = require('http');
const os = require('os');
const path = require('path');
const { makePage, readSnippet, isSnippet } = require('./lib/cdp-page.cjs');

// DHUB-237: --module, --native and --native-arg come out of the arguments first, so the rest read as before.
const OUTSIDE = new Map();  // id -> folder
const NATIVE = new Map();   // id -> { program, args, child }
{
  const rest = [];
  let lastNative = null;
  for (let i = 2; i < process.argv.length; i++) {
    const arg = process.argv[i];
    const pair = (value) => { const at = String(value || '').indexOf('='); if (at < 1) throw new Error(arg + ' needs <id>=<path>'); return [value.slice(0, at).toLowerCase(), value.slice(at + 1)]; };
    if (arg === '--module') { const [id, dir] = pair(process.argv[++i]); OUTSIDE.set(id, path.resolve(dir)); }
    else if (arg === '--native') { const [id, program] = pair(process.argv[++i]); lastNative = { program: path.resolve(program), args: [], child: null }; NATIVE.set(id, lastNative); }
    else if (arg === '--native-arg') { if (!lastNative) throw new Error('--native-arg before --native'); lastNative.args.push(process.argv[++i]); }
    else rest.push(arg);
  }
  process.argv.splice(2, process.argv.length - 2, ...rest);
}
// What native's module file read gives for a pageDir: index.html, then *.css and *.js in name order (no subfolders).
function moduleFiles(dir) {
  const names = fs.readdirSync(dir).filter((n) => fs.statSync(path.join(dir, n)).isFile()).sort();
  const read = (n) => fs.readFileSync(path.join(dir, n), 'utf8');
  return {
    html: names.includes('index.html') ? read('index.html') : '',
    css: names.filter((n) => n.toLowerCase().endsWith('.css')).map((n) => ({ name: n, text: read(n) })),
    js: names.filter((n) => n.toLowerCase().endsWith('.js')).map((n) => ({ name: n, text: read(n) }))
  };
}

const ROOT = path.join(__dirname, '..');
const WEB = path.join(ROOT, 'web');
const SAMPLE = path.join(__dirname, 'fixtures', 'modules', 'sample');
const PORT = 5191;
const DEBUG_PORT = 9335;
// Edge: DOVAH_EDGE names msedge.exe; otherwise Edge's usual install folders, from Windows' own folder variables.
const EDGE = (() => {
  const candidates = [process.env.DOVAH_EDGE].concat(['ProgramFiles(x86)', 'ProgramFiles', 'LOCALAPPDATA']
    .map(name => process.env[name] && path.join(process.env[name], 'Microsoft', 'Edge', 'Application', 'msedge.exe')));
  const found = candidates.find(file => file && fs.existsSync(file));
  if (!found) {
    console.error('Microsoft Edge not found: set DOVAH_EDGE to the full path of msedge.exe');
    process.exit(2);
  }
  return found;
})();
const TYPES = { '.html': 'text/html', '.css': 'text/css', '.js': 'application/javascript', '.svg': 'image/svg+xml', '.png': 'image/png', '.json': 'application/json', '.woff2': 'font/woff2', '.ttf': 'font/ttf' };
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

const server = http.createServer((req, res) => {
  const url = decodeURIComponent(req.url.split('?')[0]);
  const outside = /^\/modules\/([a-z0-9_-]+)\/(.*)$/.exec(url);
  if (outside && OUTSIDE.has(outside[1])) {
    const dir = OUTSIDE.get(outside[1]);
    if (outside[2] === '__files.json') {
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
      res.end(JSON.stringify(moduleFiles(dir)));
      return;
    }
    const file = path.join(dir, outside[2]);
    if (!file.startsWith(dir)) { res.writeHead(404); res.end(); return; }
    fs.readFile(file, (error, data) => {
      if (error) { res.writeHead(404); res.end(); return; }
      res.writeHead(200, { 'Content-Type': TYPES[path.extname(file)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
      res.end(data);
    });
    return;
  }
  const file = url.startsWith('/modules/sample/') ? path.join(SAMPLE, url.slice('/modules/sample/'.length)) : path.join(WEB, url === '/' ? 'index.html' : url);
  fs.readFile(file, (error, data) => {
    if (error) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': TYPES[path.extname(file)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    res.end(data);
  });
});

// Runs in the page: native's side of the relay, as ModuleHost.cpp answers.
const STUB = `
  window.__moduleTest = { calls: [], files: 0 };
  window.dovahhubModuleFiles = function (raw) {
    const module = JSON.parse(raw).module;
    __moduleTest.files += 1;
    if (module !== 'sample') { setTimeout(function () { window.dovahhubModuleFilesLoaded(module, { html: '<p>' + module + '</p>', css: [], js: [] }); }, 10); return; }
    Promise.all(['index.html', 'sample.css', 'sample.js'].map(function (f) { return fetch('/modules/sample/' + f).then(function (r) { return r.text(); }); }))
      .then(function (t) { window.dovahhubModuleFilesLoaded(module, { html: t[0], css: [{ name: 'sample.css', text: t[1] }], js: [{ name: 'sample.js', text: t[2] }] }); });
  };
  window.dovahhubModuleCall = function (raw) {
    const call = JSON.parse(raw);
    __moduleTest.calls.push(call);
    setTimeout(function () {
      let reply;
      if (call.module === 'extras') {
        reply = call.request === 'action' ? { message: 'Rebuilt.' } : call.request === 'settings' ? { summon: { device: 'keyboard', code: 34, name: 'G' } } : { ok: true };
        window.dovahhubModuleReply(call.token, reply);
        return;
      }
      if (call.module !== 'sample') reply = { error: 'no such module' };
      else if (call.request === 'ping') reply = { pong: true, module: 'sample', gameDays: 12.5 };
      else if (call.request === 'push') { reply = { queued: true }; setTimeout(function () { window.dovahhubModulePush('sample', { pushed: true, from: 'the test' }); }, 50); }
      else if (call.request === 'settings') reply = { size: 150, clock: false, style: 'gilded', title: 'From the module' };
      else if (call.request === 'setting') reply = { ok: true };
      else reply = { error: 'unknown request' };
      window.dovahhubModuleReply('someone-else-1', { wrong: true });  // another page's reply
      window.dovahhubModuleReply(call.token, reply);
    }, 10);
  };
`;
// DHUB-237: modules served with --module read their files from the folder, and those with --native ask the program.
const OUTSIDE_STUB = () => `
  window.__moduleTest.outside = ${JSON.stringify(Array.from(OUTSIDE.keys()))};
  window.__moduleTest.native = ${JSON.stringify(Array.from(NATIVE.keys()))};
  (function () {
    const files = window.dovahhubModuleFiles, call = window.dovahhubModuleCall;
    window.dovahhubModuleFiles = function (raw) {
      const module = JSON.parse(raw).module;
      if (__moduleTest.outside.indexOf(module) < 0) return files(raw);
      __moduleTest.files += 1;
      fetch('/modules/' + module + '/__files.json').then(function (r) { return r.json(); }).then(function (f) { window.dovahhubModuleFilesLoaded(module, f); });
    };
    window.dovahhubModuleCall = function (raw) {
      const parsed = JSON.parse(raw);
      if (__moduleTest.native.indexOf(parsed.module) < 0) return call(raw);
      __moduleTest.calls.push(parsed);
      window.dovahhubTestNative(raw);
    };
  })();
`;

const CHECKS = `
  const checks = [];
  const check = (ok, name) => { if (!ok) throw new Error('FAILED: ' + name); checks.push(name); };
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  const until = async (fn, ms) => { for (let t = 0; t < (ms || 3000); t += 50) { if (fn()) return true; await wait(50); } return false; };
  const manifest = await (await fetch('/modules/sample/module.json')).json();
  const groupButton = document.querySelector('.wf-nav-group[data-group="integrations"]');
  check(groupButton && groupButton.hidden, 'Integrations is hidden with no module tab');
  const info = { id: 'sample', tab: manifest.tab, pageDir: 'modules/sample/', version: manifest.version,
                 registered: true, pageOnly: true, settings: manifest.settings };
  window.dovahhubSetModules(['sample'], [info]);
  window.dovahhubShowSuite([
    { name: 'DovahMenu', dll: 'DovahMenu.dll', suite: true, version: '0.1.0', state: 'connected', status: 'Connected' },
    { name: 'DovahStable', dll: 'DovahStable.dll', suite: true, version: '0.0.6', state: 'installed', status: 'Installed' },
    { name: 'Chronicle', dll: 'Chronicle.dll', suite: true, version: '1.2.37', state: 'installed', status: 'Installed' },
    { name: 'Dovah Follower Control', dll: 'DovahFollowerControl.dll', suite: true, version: '', state: 'absent', status: 'Not installed' },
    { name: 'FSMP', dll: 'hdtSMP64.dll', suite: false, version: '', state: 'installed', status: 'Installed' },
    { name: 'Sample', dll: '', suite: true, module: true, version: '1.0.0', state: 'connected', status: 'Connected' }]);

  const groups = Array.from(document.querySelectorAll('.wf-nav-group')).map((b) => b.dataset.group);
  check(groups.indexOf('integrations') === groups.indexOf('settings') - 1 && groups.indexOf('collections') === groups.indexOf('integrations') - 1, 'Integrations is between Collections and Settings');
  check(!groupButton.hidden, 'Integrations shows once a module has a tab');
  const tab = document.querySelector('.hearth-route-tab[data-route="module-sample"]');
  check(tab && tab.dataset.group === 'integrations' && tab.textContent === 'Sample', 'the tab is under Integrations');
  check(navTabs.includes(tab), 'the tab is in the LB/RB order');
  const order = navTabs.map((t) => t.dataset.route);
  check(order.indexOf('module-sample') > order.indexOf('loot') && order.indexOf('module-sample') < order.indexOf('settings'), 'LB/RB reaches it between Collections and Settings');
  check(__moduleTest.files === 1, 'the module files are asked for once');
  check(!tab.classList.contains('wf-module-off'), 'a registered module counts as installed');
  check(document.querySelector('.hearth-route-tab[data-route="inventory"]').classList.contains('wf-module-off'), 'marker gating still applies to the optional core tabs');

  groupButton.click();
  check(tab.classList.contains('is-active'), 'the group button opens the tab');
  const panel = document.querySelector('[data-route-panel="module-sample"]');
  check(!panel.hidden && document.querySelector('[data-route-panel="people"]').hidden, 'only the module panel shows');
  check(await until(() => panel.querySelector('#sample-ping')), 'the module index.html is in the panel');
  check(getComputedStyle(panel.querySelector('.sample-module')).display === 'flex', 'the module css applies');
  check(await until(() => panel.querySelector('#sample-events').textContent.includes('tabShown')), 'the module hears tabShown (its tab was on screen as its files arrived)');
  check(window.dovahhubModule('sample') && window.dovahhubModule('SAMPLE') === window.dovahhubModule('sample'), 'dovahhubModule finds the module in any case');
  check(window.dovahhubModule('nobody') === null, 'an unknown module gets null');

  panel.querySelector('#sample-ping').click();
  check(await until(() => panel.querySelector('#sample-reply').textContent.includes('"pong":true')), 'the button gets its reply through the relay');
  const ping = __moduleTest.calls.find((c) => c.request === 'ping');
  check(ping.module === 'sample' && ping.payload.from === 'the sample page' && /^[a-z0-9]+-\\d+$/.test(ping.token), 'the call carries module, request, payload and this page\\'s token');
  panel.querySelector('#sample-push').click();
  check(await until(() => panel.querySelector('#sample-pushed').textContent.includes('"pushed":true')), 'a pushed JSON updates the page');
  const unknown = await window.dovahhubModule('sample').call('nothing', {});
  check(unknown.error === 'unknown request', 'an unknown request gets its error');

  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  check(panel.hidden, 'leaving hides the panel');
  check(panel.querySelector('#sample-events').textContent.includes('tabHidden'), 'the module hears tabHidden');
  // A module with a tab keeps its settings on its own tab, behind the cog; the Settings tab stays short.
  check(!Array.from(document.querySelectorAll('#module-settings .hearth-detail-kicker')).some((k) => k.textContent === 'Sample module'), 'Settings no longer lists a module that has its own tab');
  tab.click();
  const cog = panel.querySelector('.wf-module-cog');
  const section = panel.querySelector('.wf-module-settings');
  const page = panel.querySelector('.wf-module-body');
  check(cog && !cog.hidden && section.hidden && !page.hidden, 'the module tab has a cog and shows its page');
  cog.click();
  check(!section.hidden && page.hidden && cog.getAttribute('aria-pressed') === 'true' && cog.textContent.includes('Back'), 'the cog shows its settings in place of its page');
  check(panel.querySelector('#sample-events').textContent.includes('tabHidden'), 'the page hears tabHidden while its settings show');
  check(section.querySelector('.hearth-detail-kicker').textContent === 'Sample module' && section.querySelectorAll('.hearth-setting-row').length === 4, 'its settings are the module section with its four settings');
  check(await until(() => section.querySelector('input.wf-module-text').value === 'From the module'), 'the settings show the values the module sent');
  const [size, style] = section.querySelectorAll('[data-choice].hearth-select');
  const toggle = section.querySelector('.wf-check');
  check(size.options[size.selectedIndex].textContent === '150 %' && style.options[style.selectedIndex].textContent === 'Gilded', 'range and choice drop-downs show the module values');
  check(toggle.getAttribute('aria-checked') === 'false', 'the toggle shows the module value');
  window.dovahhubSetModules(['sample'], [info]);
  check(section.querySelector('input.wf-module-text').value === 'From the module' && section.querySelector('.wf-check') === toggle, 'another settings send keeps the module values');
  toggle.click();
  check(await until(() => __moduleTest.calls.some((c) => c.request === 'setting' && c.payload.key === 'clock' && c.payload.value === true)), 'changing a toggle sends {key, value}');
  size.selectedIndex = 3; size.dispatchEvent(new Event('change', { bubbles: true }));
  check(await until(() => __moduleTest.calls.some((c) => c.request === 'setting' && c.payload.key === 'size' && c.payload.value === 80)), 'choosing a range step sends its number');
  cog.click();
  check(section.hidden && !page.hidden && cog.textContent.includes('Settings'), 'Back shows its page again');
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  const suite = Array.from(document.querySelectorAll('#suite-rows tr'));
  check(suite.length === 6 && suite[0].querySelector('th').textContent === 'DovahMenu' && suite[0].className.includes('is-present'), 'the Dovah suite table lists every row');
  check(suite[2].className.includes('is-present') && suite[3].className.includes('is-absent') && suite[4].className.includes('is-other'), 'suite rows are marked by state');
  check(suite.map((r) => r.querySelectorAll('td')[1].textContent).join() === 'Connected,Installed,Installed,Not installed,Installed,Connected', 'each row has one plain state');

  window.dovahhubShowTab('module-sample');
  check(tab.classList.contains('is-active'), 'OpenTab switches to the module tab');
  window.dovahhubShowTab('module-nope');
  check(tab.classList.contains('is-active'), 'an unknown route changes nothing');

  // Two more tabs, listed out of order: the tabs go in title order, whatever order they come in.
  const extra = (id, title) => ({ id: id, tab: title, pageDir: 'modules/' + id + '/', version: '1.0.0', registered: true, pageOnly: true, settings: null });
  window.dovahhubSetModules(['sample', 'zz', 'aa'], [extra('zz', 'Zebra'), info, extra('aa', 'Anvil')]);
  const titles = navTabs.filter((t) => t.dataset.group === 'integrations' && !t.hidden).map((t) => t.textContent);
  check(titles.join(',') === 'Anvil,Sample,Zebra', 'Integrations tabs are in title order');
  check(navTabs.indexOf(document.querySelector('[data-route="module-zz"]')) === navTabs.indexOf(document.querySelector('[data-route="settings"]')) - 1, 'the last one is just before Settings');

  window.dovahhubSetModules([], []);
  check(!document.querySelector('[data-route="module-sample"]') && !document.querySelector('[data-route-panel="module-sample"]'), 'an unregistered module loses its tab and panel');
  check(document.querySelector('.hearth-route-tab[data-route="people"]').classList.contains('is-active'), 'its active tab falls back to People');
  check(!navTabs.some((t) => t.dataset.route === 'module-sample') && !document.querySelector('style[data-module-files="sample"]'), 'nothing of it is left');
  check(groupButton.hidden, 'its empty group hides');

  window.dovahhubPendingModuleRoute('module-sample');
  window.dovahhubSetModules(['sample'], [info]);
  check(await until(() => document.querySelector('.hearth-route-tab[data-route="module-sample"]').classList.contains('is-active')), 'a restored module tab opens once it is back');

  // 0.95: button, status and binding settings; AddSection blocks; a module's title for Your Story.
  window.__keyAsks = [];
  window.dovahhubKeyOwner = function (raw) {
    const ask = JSON.parse(raw); __keyAsks.push(ask.chord);
    const owner = ask.chord === 'Shift+H' ? 'OStimNG' : ask.chord === 'N' ? 'DovahHub' : ask.chord === 'K' ? 'TrueHUD' : '';
    setTimeout(function () { window.dovahhubKeyOwnerReply(ask.token, { available: true, owner: owner }); }, 10);
  };
  window.__sectionAsks = [];
  window.dovahhubModuleSections = function (raw) { __sectionAsks.push(JSON.parse(raw)); };
  const extras = { id: 'extras', tab: '', pageDir: '', version: '0.1.0', registered: true, pageOnly: false,
    sections: { companions: 'Pet' }, statuses: { forge: 'Starting' },
    settings: { title: 'Extras', settings: [
      { key: 'rebuild', label: 'Rebuild the list', type: 'button', text: 'Rebuild' },
      { key: 'forge', label: 'Forges', type: 'status', value: '...' },
      { key: 'summon', label: 'Call your pet', type: 'binding' }] } };
  window.dovahhubSetModules(['sample', 'extras'], [info, extras]);
  // DHUB-12: a settings-only module gets an Integrations tab named after its settings, whose page
  // is the cog; DovahHub's own Settings page lists no module.
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  const settingsPage = document.querySelector('[data-route-panel="settings"]');
  check(!document.getElementById('module-settings') && !Array.from(settingsPage.querySelectorAll('.hearth-detail-kicker')).some((k) => k.textContent === 'Extras'), 'DovahHub Settings lists no module settings');
  // No empty stack of dividers where sections hide (no crafting or containers module here).
  const shown = Array.from(settingsPage.querySelector('.hearth-settings-body').children).filter((node) => node.offsetParent !== null || node.getClientRects().length);
  check(!shown.some((node, i) => i > 0 && node.classList.contains('hearth-rule') && shown[i - 1].classList.contains('hearth-rule')), 'no two dividers in a row on Settings');
  const extrasTab = document.querySelector('.hearth-route-tab[data-route="module-extras"]');
  check(extrasTab && extrasTab.dataset.group === 'integrations' && extrasTab.textContent.trim() === 'Extras', 'a settings-only module gets its own Integrations tab');
  // DovahWheel ("wheel"): its Settings button sits on DovahHub's own Wheels tab; no second tab.
  const wheel = { id: 'wheel', tab: '', pageDir: '', version: '0.6.0', registered: true, pageOnly: false,
    settings: { title: 'DovahWheel', settings: [{ key: 'size', label: 'Wheel size', type: 'status', value: 'Large' }] } };
  window.dovahhubSetModules(['sample', 'extras', 'wheel'], [info, extras, wheel]);
  const wheelsPanel = document.querySelector('[data-route-panel="wheels"]');
  const wheelCog = wheelsPanel.querySelector('.wf-module-hosted .wf-module-cog');
  check(!document.querySelector('.hearth-route-tab[data-route="module-wheel"]') && wheelCog && !wheelCog.hidden, 'DovahWheel gets the Settings button on the Wheels tab, not a tab of its own');
  wheelCog.click();
  check(wheelsPanel.querySelector('.hearth-workspace--wheels').hidden && /Wheel size/.test(wheelsPanel.querySelector('.wf-module-settings').textContent) && !wheelsPanel.querySelector('.wf-module-settings').hidden,
    "the button shows DovahWheel's settings in place of the wheels");
  wheelCog.click();
  check(!wheelsPanel.querySelector('.hearth-workspace--wheels').hidden && wheelsPanel.querySelector('.wf-module-settings').closest('.hearth-workspace').hidden, 'and back to the wheels');
  window.dovahhubSetModules(['sample', 'extras'], [info, extras]);
  check(!wheelsPanel.querySelector('.wf-module-hosted'), 'the button goes when DovahWheel does');
  extrasTab.click();
  const extrasPanel = document.querySelector('[data-route-panel="module-extras"]');
  const extrasCog = extrasPanel.querySelector('.wf-module-cog');
  // Nothing but settings: they are the page straight away, with no lone button.
  check(extrasCog.hidden && extrasPanel.querySelector('.wf-module-body').hidden && !extrasPanel.querySelector('.wf-module-settings').hidden, 'a settings-only tab shows its settings straight away');
  const extrasKicker = Array.from(extrasPanel.querySelectorAll('.wf-module-settings .hearth-detail-kicker')).find((k) => k.textContent === 'Extras');
  check(!!extrasKicker, 'its settings are there under its title');
  const rows = [];
  for (let node = extrasKicker.nextElementSibling; node && node.classList.contains('hearth-setting-row'); node = node.nextElementSibling) rows.push(node);
  check(rows.length === 3, 'button, status and binding rows');
  const status = rows[1].querySelector('.wf-module-status');
  check(status && status.textContent === 'Starting', 'a status shows the text the module last set');
  window.dovahhubModuleStatus('extras', 'forge', '2 forges running');
  check(status.textContent === '2 forges running', 'SetSettingStatus changes it on screen');
  const before = __moduleTest.calls.length;
  rows[0].querySelector('button').click();
  check(await until(() => rows[0].querySelector('small').textContent === 'Rebuilt.'), 'a button sends "action" and shows the reply');
  check(__moduleTest.calls.slice(before).some((c) => c.module === 'extras' && c.request === 'action' && c.payload.key === 'rebuild'), 'the action carries the key');
  const bind = rows[2].querySelector('.wf-module-binding > button');
  check(await until(() => bind.textContent === 'G'), 'a binding shows the one the module reports');
  bind.click();
  check(rows[2].querySelector('.wf-module-binding').classList.contains('is-capturing'), 'clicking it waits for a key');
  document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyH', key: 'H', shiftKey: true, bubbles: true }));
  const sent = __moduleTest.calls.filter((c) => c.module === 'extras' && c.request === 'setting').pop();
  check(sent && sent.payload.key === 'summon' && sent.payload.value.device === 'keyboard' && sent.payload.value.code === 0x23 && sent.payload.value.shift === true && sent.payload.value.name === 'Shift + H', 'Shift+H is sent as scan code 0x23 with Shift');
  check(bind.textContent === 'Shift + H' && !rows[2].querySelector('.wf-module-binding').classList.contains('is-capturing'), 'the capture ends on the key');
  const bindOwner = rows[2].querySelector('.wf-key-owner');
  check(__keyAsks.pop() === 'Shift+H' && await until(() => !bindOwner.hidden) && bindOwner.textContent === 'Also opens OStimNG (DovahMenu).', 'DovahMenu says who else opens with the key');
  check(!('codeName' in sent.payload.value), 'the module is sent the binding only');
  bind.click();
  document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', key: 'Escape', bubbles: true }));
  check(bind.textContent === 'Shift + H', 'Escape cancels a capture and keeps the binding');
  rows[2].querySelector('.wf-module-binding > button + button').click();
  check(__moduleTest.calls.filter((c) => c.module === 'extras' && c.request === 'setting').pop().payload.value === null && bind.textContent === 'Not set', 'Clear sends null');

  const companionBlocks = document.querySelector('[data-module-sections="companions"]');
  window.dovahhubModuleSectionsFor('companions', { refId: 0x1A694 });
  const ask = __sectionAsks.pop();
  check(ask && ask.tab === 'companions' && ask.refId === 0x1A694 && ask.token, 'a companion shown asks native for the blocks');
  window.dovahhubModuleSectionsReply('someone-else-s1', 'companions', [{ module: 'extras', title: 'Wrong', rows: [{ label: 'x', value: 'y' }] }]);
  check(companionBlocks.hidden && !companionBlocks.children.length, 'another page’s reply is ignored');
  window.dovahhubModuleSectionsReply(ask.token, 'companions', [{ module: 'extras', title: 'Pet', rows: [{ label: 'Fed', value: '2 hours ago' }, { label: 'Mood', value: '' }] }]);
  check(!companionBlocks.hidden && companionBlocks.querySelector('.hearth-detail-kicker').textContent === 'Pet' &&
    Array.from(companionBlocks.querySelectorAll('dt')).map((d) => d.textContent).join() === 'Fed,Mood' && companionBlocks.querySelectorAll('dd')[1].textContent === '—', 'the block is drawn under its title');
  window.dovahhubModuleSectionsFor('bestiary', { name: 'Frost Troll', race: 'Troll' });
  check(!__sectionAsks.length && document.querySelector('[data-module-sections="bestiary"]').hidden, 'a tab with no blocks asks nothing');
  window.dovahhubModuleSectionsFor('companions', null);
  check(companionBlocks.hidden && !companionBlocks.children.length, 'nobody shown clears the blocks');
  const openKey = document.getElementById('setting-open-key');
  const openOwner = document.getElementById('setting-open-key-owner');
  openKey.value = String(0x25); openKey.dispatchEvent(new Event('change'));
  check(await until(() => !openOwner.hidden) && openOwner.textContent === 'K also opens TrueHUD (DovahMenu).', 'the open key picker shows the mod that holds the key');
  openKey.value = String(0x31); openKey.dispatchEvent(new Event('change'));
  await wait(150);
  check(openOwner.hidden && __keyAsks.pop() === 'N', 'DovahHub’s own entry is not a clash');
  // mod.confirm: DovahHub's question box, starting on Cancel; Yes, Cancel, B, and a newer one replacing it.
  const mod = window.dovahhubModule('extras');
  let asked = mod.confirm({ text: 'Let Frost go?', yes: 'Let go', danger: true });
  let box = document.querySelector('.wf-module-confirm');
  check(box && box.querySelector('p').textContent === 'Let Frost go?' && box.querySelector('.hearth-proof-button--danger').textContent === 'Let go' && document.activeElement.textContent === 'Cancel', 'a confirm shows its question and starts on Cancel');
  box.querySelector('.hearth-proof-button--danger').click();
  check(await asked === true && !document.querySelector('.wf-module-confirm'), 'Yes answers true and closes it');
  asked = mod.confirm('Release all?');
  document.querySelector('.wf-module-confirm .hearth-proof-button:not(.hearth-proof-button--danger) + .hearth-proof-button').click();
  check(await asked === false, 'Cancel answers false');
  asked = mod.confirm('First?');
  const second = mod.confirm('Second?');
  check(await asked === false && document.querySelectorAll('.wf-module-confirm').length === 1, 'a newer confirm takes the place of an older one');
  document.querySelector('.wf-module-confirm .hearth-proof-button').click();
  check(await second === true, 'the newer one still answers');
  // Reopening with the controller chord (RB + A): the pad's first reading after the open can be from
  // before the close, so the chord must not read as a fresh RB ("next tab") or A.
  {
    const buttons = Array.from({ length: 17 }, () => ({ pressed: false, value: 0 }));
    const pad = { connected: true, buttons: buttons, axes: [0, 0, 0, 0], id: 'test pad', index: 0 };
    navigator.getGamepads = function () { return [pad]; };
    const hold = function (index, on) { buttons[index] = { pressed: on, value: on ? 1 : 0 }; };
    const stable = document.querySelector('[data-route="module-sample"]');
    stable.click();
    window.dovahhubClosed();
    await wait(100);
    window.dovahhubOpening('');
    await wait(50);
    hold(5, true); hold(0, true);  // RB and A, a moment after the open
    await wait(500);
    check(document.querySelector('.hearth-route-tab.is-active') === stable, 'the open chord does not move to the next tab');
    hold(5, false); hold(0, false);
    await wait(100);
    hold(5, true); await wait(100); hold(5, false); await wait(150);
    check(document.querySelector('.hearth-route-tab.is-active') !== stable, 'a real RB press afterwards still moves to the next tab');
    window.dovahhubClosed();
  }
  check(window.dovahhubModuleTitle('extras') === 'Extras' && window.dovahhubModuleTitle('sample') === manifest.tab, 'Your Story labels a module moment with the module');
  // Late registration must not override a newer explicit navigation choice.
  window.dovahhubPendingModuleRoute('module-late');
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  window.dovahhubSetModules(['sample', 'extras', 'late'], [info, extras, extra('late', 'Late')]);
  await wait(100);
  check(document.querySelector('.hearth-route-tab.is-active').dataset.route === 'settings', 'a core-tab click cancels a delayed restored module');
  window.dovahhubPendingModuleRoute('module-later');
  document.querySelector('.wf-nav-group[data-group="settings"]').click();
  window.dovahhubSetModules(['sample', 'extras', 'late', 'later'], [info, extras, extra('late', 'Late'), extra('later', 'Later')]);
  await wait(100);
  check(document.querySelector('.hearth-route-tab.is-active').dataset.route === 'settings', 'clicking the current group cancels a delayed restored module');
  window.dovahhubPendingModuleRoute('module-final');
  window.dovahhubSetModules(['sample', 'extras', 'late', 'later', 'final'], [info, extras, extra('late', 'Late'), extra('later', 'Later'), extra('final', 'Final')]);
  check(await until(() => document.querySelector('.hearth-route-tab.is-active').dataset.route === 'module-final'), 'restoration still opens a late module without intervening navigation');
  window.dovahhubPendingModuleRoute('module-afterfallback');
  window.dovahhubSetModules(['sample', 'extras'], [info, extras]);
  check(document.querySelector('.hearth-route-tab.is-active').dataset.route === 'people', 'removing the active module uses the automatic fallback');
  window.dovahhubSetModules(['sample', 'extras', 'afterfallback'], [info, extras, extra('afterfallback', 'After fallback')]);
  check(await until(() => document.querySelector('.hearth-route-tab.is-active').dataset.route === 'module-afterfallback'), 'automatic fallback preserves a pending restored module');
  window.dovahhubShowTab('settings');
  window.dovahhubPendingModuleRoute('module-afteropen');
  window.dovahhubShowTab('settings');
  window.dovahhubSetModules(['sample', 'extras', 'afteropen'], [info, extras, extra('afteropen', 'After open')]);
  await wait(100);
  check(document.querySelector('.hearth-route-tab.is-active').dataset.route === 'settings', 'OpenTab on the current core tab cancels a pending restored module');
  return checks;
`;

async function main() {
  await new Promise((resolve) => server.listen(PORT, resolve));
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'dovahhub-check-'));
  // While the desktop is locked or the display is off, Windows reports the headless window as occluded (the page turns
  // hidden) and stops vsync (animation frames drop to 1 or 2 a second): checks that wait on frames, such as the Map and
  // the self-test's timed pan, then fail or time out. So no occlusion, no background throttling, no vsync.
  const edge = spawn(EDGE, ['--headless=new', '--remote-debugging-port=' + DEBUG_PORT, '--user-data-dir=' + profile, '--window-size=2560,1440', '--hide-scrollbars',
    '--disable-backgrounding-occluded-windows', '--disable-renderer-backgrounding', '--disable-background-timer-throttling', '--disable-features=CalculateNativeWinOcclusion', '--disable-gpu-vsync', '--disable-frame-rate-limit', 'about:blank'], { stdio: 'ignore' });
  // On Windows the process spawned here hands over to a browser that runs as a tree of its own, so killing it left
  // about ten Edge processes behind every run. End every Edge using this run's profile, then remove the profile.
  const done = (code) => {
    NATIVE.forEach((native) => { if (native.child) { try { native.child.kill(); } catch (e) { /* gone */ } } });
    try { edge.kill(); } catch (e) { /* gone */ }
    if (process.platform === 'win32') {
      const mine = "Get-CimInstance Win32_Process -Filter \"Name='msedge.exe'\" | Where-Object { $_.CommandLine -like '*" + profile.replace(/'/g, "''") +
        "*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }";
      try { spawnSync('powershell', ['-NoProfile', '-NonInteractive', '-Command', mine], { stdio: 'ignore', timeout: 20000 }); } catch (e) { /* best effort */ }
    }
    try { fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 }); } catch (e) { /* still locked: the temp folder keeps it */ }
    server.close();
    process.exitCode = code;
  };
  try {
    let target;
    for (let i = 0; i < 60 && !target; i++) {
      await sleep(250);
      try { target = (await (await fetch('http://127.0.0.1:' + DEBUG_PORT + '/json')).json()).find((t) => t.type === 'page'); } catch (e) { /* not up yet */ }
    }
    if (!target) throw new Error('Edge did not start');
    const ws = new WebSocket(target.webSocketDebuggerUrl);
    await new Promise((resolve) => ws.addEventListener('open', resolve));
    let id = 0;
    const waiting = new Map();
    const errors = [];
    // DHUB-139: only the page's own scripts fail a check. Edge's built-in extensions run in worlds of their own in the
    // page, and around a reload one can throw "Could not establish connection. Receiving end does not exist."; that's
    // reported, not counted. A context not yet seen counts as the page's.
    const elsewhere = new Set();
    const ignored = [];
    const listeners = new Set();
    const onEvent = (fn) => { listeners.add(fn); return () => listeners.delete(fn); };
    ws.addEventListener('message', (m) => {
      const d = JSON.parse(m.data);
      if (d.id && waiting.has(d.id)) { waiting.get(d.id)(d); waiting.delete(d.id); }
      if (d.method) listeners.forEach((fn) => fn(d));
      if (d.method === 'Runtime.executionContextCreated' && d.params.context.auxData && d.params.context.auxData.isDefault === false) elsewhere.add(d.params.context.id);
      if (d.method === 'Runtime.exceptionThrown') {
        const details = d.params.exceptionDetails;
        const text = details.exception ? details.exception.description : details.text;
        const frame = details.stackTrace && details.stackTrace.callFrames && details.stackTrace.callFrames[0];
        const url = String(details.url || (frame && frame.url) || '');
        (elsewhere.has(details.executionContextId) || /^(chrome-)?extension:\/\//.test(url) ? ignored : errors).push(text);
      }
    });
    const send = (method, params = {}) => new Promise((resolve) => { const n = ++id; waiting.set(n, resolve); ws.send(JSON.stringify({ id: n, method, params })); });
    // DHUB-237: the --native programs. A page call goes to the program by a binding; its replies and pushes go back
    // into the page as native's would.
    const nativeLog = [];
    const startNative = (moduleId) => {
      const native = NATIVE.get(moduleId);
      const child = spawn(native.program, native.args, { stdio: ['pipe', 'pipe', 'pipe'] });
      native.child = child;
      let buffer = '';
      child.stdout.setEncoding('utf8');
      child.stdout.on('data', (chunk) => {
        buffer += chunk;
        let at;
        while ((at = buffer.indexOf('\n')) >= 0) {
          const line = buffer.slice(0, at).trim();
          buffer = buffer.slice(at + 1);
          if (!line) continue;
          let message;
          try { message = JSON.parse(line); } catch (e) { nativeLog.push(moduleId + ' wrote: ' + line); continue; }
          if (message.type === 'reply') {
            const reply = message.reply === null || message.reply === undefined ? { error: 'unknown request' } : message.reply;
            send('Runtime.evaluate', { expression: 'window.dovahhubModuleReply(' + JSON.stringify(String(message.token)) + ', ' + JSON.stringify(reply) + ')' });
          } else if (message.type === 'push') {
            send('Runtime.evaluate', { expression: 'window.dovahhubModulePush(' + JSON.stringify(moduleId) + ', ' + JSON.stringify(message.json) + ')' });
          }
        }
      });
      child.stderr.setEncoding('utf8');
      child.stderr.on('data', (chunk) => nativeLog.push(moduleId + ': ' + chunk.trim()));
      child.on('exit', (code) => { if (native.child === child) { native.child = null; nativeLog.push(moduleId + ' exited (' + code + ')'); } });
    };
    const stopNative = (moduleId) => new Promise((resolve) => {
      const native = NATIVE.get(moduleId);
      const child = native && native.child;
      if (!child) { resolve(); return; }
      native.child = null;
      child.once('exit', () => resolve());
      child.stdin.end();
      setTimeout(() => { try { child.kill(); } catch (e) { /* gone */ } }, 3000);
    });
    onEvent((d) => {
      if (d.method !== 'Runtime.bindingCalled' || d.params.name !== 'dovahhubTestNative') return;
      const call = JSON.parse(d.params.payload);
      const native = NATIVE.get(String(call.module));
      if (!native || !native.child) {
        send('Runtime.evaluate', { expression: 'window.dovahhubModuleReply(' + JSON.stringify(String(call.token)) + ', {"error":"no such module"})' });
        return;
      }
      native.child.stdin.write(JSON.stringify({ type: 'request', request: String(call.request), json: JSON.stringify(call.payload === undefined ? {} : call.payload), token: String(call.token) }) + '\n');
    });
    for (const moduleId of NATIVE.keys()) startNative(moduleId);
    const harness = {
      restartNative: async (moduleId) => { await stopNative(moduleId); startNative(moduleId); },
      nativeLog: () => nativeLog.slice()
    };
    const run = async (body) => {
      const r = await send('Runtime.evaluate', { expression: '(async () => {' + body + '})()', awaitPromise: true, returnByValue: true });
      if (r.result.exceptionDetails) throw new Error(r.result.exceptionDetails.exception ? r.result.exceptionDetails.exception.description : JSON.stringify(r.result.exceptionDetails));
      return r.result.result && r.result.result.value;
    };
    await send('Emulation.setDeviceMetricsOverride', { width: Number(process.env.DHUB_TEST_WIDTH) || 2560, height: Number(process.env.DHUB_TEST_HEIGHT) || 1440, deviceScaleFactor: 1, mobile: false });
    await send('Runtime.enable');
    await send('Page.enable');
    if (NATIVE.size) await send('Runtime.addBinding', { name: 'dovahhubTestNative' });
    // Kept in front and focused, so the page stays visible and animation frames keep coming however long a check runs,
    // even while the desktop is locked (Windows reports the headless window as occluded then).
    await send('Emulation.setFocusEmulationEnabled', { enabled: true });
    await send('Page.bringToFront');
    await send('Page.navigate', { url: 'http://localhost:' + PORT + '/index.html' });
    await sleep(2500);
    await run(STUB);
    await run(OUTSIDE_STUB());
    if (process.env.DHUB_TEST_LANGUAGE) await run('await DovahHubI18n.setLanguage(' + JSON.stringify(process.env.DHUB_TEST_LANGUAGE) + ', false);');
    const checkFile = process.argv[2] === '--check' ? process.argv[3] : '';
    const shotPath = checkFile ? process.argv[4] : process.argv[2];
    let checks;
    if (checkFile && isSnippet(checkFile)) {
      // DHUB-237: a reload puts the simulated native back, as the game's host does for a reloaded page.
      const { page } = makePage({ send, onEvent, root: ROOT, afterReload: async () => { await run(STUB); await run(OUTSIDE_STUB()); } });
      const snippet = readSnippet(path.resolve(checkFile));
      for (const setup of snippet.setups) await readSnippet(setup).fn(page, harness);
      if (snippet.tab) await run('document.querySelector(\'.hearth-route-tab[data-route="' + snippet.tab + '"]\').click(); await new Promise((r) => setTimeout(r, 300));');
      const result = await snippet.fn(page, harness);
      checks = Array.isArray(result) ? result : result && Array.isArray(result.checks) ? result.checks : [String(result)];
    } else {
      checks = await run(checkFile ? 'return await (' + require(path.resolve(checkFile)).toString() + ')();' : CHECKS);
    }
    checks.forEach((name) => console.log('ok   ' + name));
    if (shotPath) {
      if (!checkFile) await run(`document.querySelector('.hearth-route-tab[data-route="module-sample"]').click(); document.querySelector('#sample-ping').click(); await new Promise((r) => setTimeout(r, 300));`);
      const shot = await send('Page.captureScreenshot', { format: 'png' });
      fs.writeFileSync(shotPath, Buffer.from(shot.result.data, 'base64'));
    }
    for (const moduleId of NATIVE.keys()) await stopNative(moduleId);
    if (nativeLog.length) console.log('native: ' + nativeLog.join(' | '));
    if (ignored.length) console.log('note: not from the page itself, not counted: ' + ignored.join(' | '));
    if (errors.length) throw new Error('page errors: ' + errors.join(' | '));
    console.log('PASS ' + (checkFile ? path.basename(checkFile) : 'module host page') + ': ' + checks.length + ' checks (simulated native)');
    ws.close();
    done(0);
  } catch (error) {
    console.error(error.message || error);
    done(1);
  }
}
main();
