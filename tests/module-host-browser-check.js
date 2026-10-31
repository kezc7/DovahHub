// Module host page check: headless Edge, simulated native, never Skyrim proof.
//   node tests/module-host-browser-check.js [screenshot.png]
// Serves web/ with the sample module (tests/fixtures/modules/sample) at modules/sample/, stubs
// dovahhubModuleCall / dovahhubModuleFiles the way native answers them, and checks the tab, its
// group, the relay, a push, the tab events, LB/RB order, module settings and the Dovah suite table.
const { spawn } = require('child_process');
const fs = require('fs');
const http = require('http');
const os = require('os');
const path = require('path');

const ROOT = path.join(__dirname, '..');
const WEB = path.join(ROOT, 'web');
const SAMPLE = path.join(__dirname, 'fixtures', 'modules', 'sample');
const PORT = 5191;
const DEBUG_PORT = 9335;
const EDGE = 'msedge.exe';
const TYPES = { '.html': 'text/html', '.css': 'text/css', '.js': 'application/javascript', '.svg': 'image/svg+xml', '.png': 'image/png', '.json': 'application/json', '.woff2': 'font/woff2', '.ttf': 'font/ttf' };
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

const server = http.createServer((req, res) => {
  const url = decodeURIComponent(req.url.split('?')[0]);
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
    { name: 'DovahMenu', dll: 'DovahMenu.dll', suite: true, version: '0.1.0', status: 'answered' },
    { name: 'DovahStable', dll: 'DovahStable.dll', suite: true, version: '0.0.6', status: 'installed' },
    { name: 'Chronicle', dll: 'Chronicle.dll', suite: true, version: '1.2.37', status: 'no API in this version' },
    { name: 'DFC', dll: 'DovahFollowerControl.dll', suite: true, version: '', status: 'not installed' },
    { name: 'FSMP', dll: 'hdtSMP64.dll', suite: false, version: '', status: 'installed' },
    { name: 'Sample (sample)', dll: '', suite: true, module: true, version: '1.0.0', status: 'registered (page only)' }]);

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
  const section = document.getElementById('module-settings');
  check(section.querySelector('.hearth-detail-kicker').textContent === 'Sample module' && section.querySelectorAll('.hearth-setting-row').length === 4, 'Settings has the module section with its four settings');
  check(await until(() => section.querySelector('input.wf-module-text').value === 'From the module'), 'Settings shows the values the module sent');
  const [size, style] = section.querySelectorAll('select.hearth-select');
  const toggle = section.querySelector('.wf-check');
  check(size.options[size.selectedIndex].textContent === '150 %' && style.options[style.selectedIndex].textContent === 'Gilded', 'range and choice drop-downs show the module values');
  check(toggle.getAttribute('aria-checked') === 'false', 'the toggle shows the module value');
  window.dovahhubSetModules(['sample'], [info]);
  check(section.querySelector('input.wf-module-text').value === 'From the module' && section.querySelector('.wf-check') === toggle, 'another settings send keeps the module values');
  toggle.click();
  check(await until(() => __moduleTest.calls.some((c) => c.request === 'setting' && c.payload.key === 'clock' && c.payload.value === true)), 'changing a toggle sends {key, value}');
  size.selectedIndex = 3; size.dispatchEvent(new Event('change', { bubbles: true }));
  check(await until(() => __moduleTest.calls.some((c) => c.request === 'setting' && c.payload.key === 'size' && c.payload.value === 80)), 'choosing a range step sends its number');
  const suite = Array.from(document.querySelectorAll('#suite-rows tr'));
  check(suite.length === 6 && suite[0].querySelector('th').textContent === 'DovahMenu' && suite[0].className.includes('is-present'), 'the Dovah suite table lists every row');
  check(suite[2].className.includes('is-warning') && suite[3].className.includes('is-absent') && suite[4].className.includes('is-other'), 'suite rows are marked by status');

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
  return checks;
`;

async function main() {
  await new Promise((resolve) => server.listen(PORT, resolve));
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'dovahhub-check-'));
  const edge = spawn(EDGE, ['--headless=new', '--remote-debugging-port=' + DEBUG_PORT, '--user-data-dir=' + profile, '--window-size=2560,1440', '--hide-scrollbars', 'about:blank'], { stdio: 'ignore' });
  const done = (code) => { try { edge.kill(); } catch (e) { /* gone */ } server.close(); process.exitCode = code; };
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
    ws.addEventListener('message', (m) => {
      const d = JSON.parse(m.data);
      if (d.id && waiting.has(d.id)) { waiting.get(d.id)(d); waiting.delete(d.id); }
      if (d.method === 'Runtime.exceptionThrown') errors.push(d.params.exceptionDetails.exception ? d.params.exceptionDetails.exception.description : d.params.exceptionDetails.text);
    });
    const send = (method, params = {}) => new Promise((resolve) => { const n = ++id; waiting.set(n, resolve); ws.send(JSON.stringify({ id: n, method, params })); });
    const run = async (body) => {
      const r = await send('Runtime.evaluate', { expression: '(async () => {' + body + '})()', awaitPromise: true, returnByValue: true });
      if (r.result.exceptionDetails) throw new Error(r.result.exceptionDetails.exception ? r.result.exceptionDetails.exception.description : JSON.stringify(r.result.exceptionDetails));
      return r.result.result && r.result.result.value;
    };
    await send('Emulation.setDeviceMetricsOverride', { width: 2560, height: 1440, deviceScaleFactor: 1, mobile: false });
    await send('Runtime.enable');
    await send('Page.enable');
    await send('Page.navigate', { url: 'http://localhost:' + PORT + '/index.html' });
    await sleep(2500);
    await run(STUB);
    const checks = await run(CHECKS);
    checks.forEach((name) => console.log('ok   ' + name));
    if (process.argv[2]) {
      await run(`document.querySelector('.hearth-route-tab[data-route="module-sample"]').click(); document.querySelector('#sample-ping').click(); await new Promise((r) => setTimeout(r, 300));`);
      const shot = await send('Page.captureScreenshot', { format: 'png' });
      fs.writeFileSync(process.argv[2], Buffer.from(shot.result.data, 'base64'));
    }
    if (errors.length) throw new Error('page errors: ' + errors.join(' | '));
    console.log('PASS module host page: ' + checks.length + ' checks (simulated native)');
    ws.close();
    done(0);
  } catch (error) {
    console.error(error.message || error);
    done(1);
  }
}
main();
