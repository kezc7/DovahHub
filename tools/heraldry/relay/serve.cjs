// The Herald page outside the game: serves the page inside a stand-in for DovahHub's module host on 127.0.0.1, and
// answers its mod.call requests through dovahheraldry-relay (the same C++ the DLL runs). For checking the page by
// eye or with a headless browser; nothing here ships.
//   node tools/relay/serve.cjs [port]       then open http://127.0.0.1:<port>/?lang=de&steps=field,1,charges,3
// lang sets DovahHeraldry's Language setting (the relay's --language), finish its Finish setting (enamelPaint, enamel,
// quiet, flat); steps clicks layers by id and options by index, in order
// ("roll" and "undo" press those buttons; mode-banner, ban-<action>, pick-<n> and layer-<n> drive the banner editor).
const http = require('http');
const fs = require('fs');
const path = require('path');
const { spawn } = require('child_process');
const readline = require('readline');

// DHUB-215: inside DovahHub
const ROOT = path.resolve(__dirname, '../../..');
const PAGE = path.join(ROOT, 'web/modules/heraldry');
const RELAY = path.join(ROOT, 'build/windows/x64/release/heraldry-relay.exe');
const port = Number(process.argv[2]) || 8731;

const relay = spawn(RELAY, ['--name', 'Ysolda', '--race', 'nord', '--stone', 'steed'], { stdio: ['pipe', 'pipe', 'inherit'] });
let language = null;
let finish = null;
const queue = [];
readline.createInterface({ input: relay.stdout }).on('line', (line) => { const done = queue.shift(); if (done) done(line); });
const ask = (request, payload) => new Promise((resolve) => { queue.push(resolve); relay.stdin.write(JSON.stringify({ request, payload }) + '\n'); });

function page() {
  const files = fs.readdirSync(PAGE);
  const css = files.filter((f) => f.endsWith('.css')).sort().map((f) => fs.readFileSync(path.join(PAGE, f), 'utf8')).join('\n');
  const js = files.filter((f) => f.endsWith('.js')).sort().map((f) => `<script>\n${fs.readFileSync(path.join(PAGE, f), 'utf8')}\n</script>`).join('\n');
  return `<!doctype html><html><head><meta charset="utf-8"><title>Herald (relay)</title><style>
:root{--ink:#e8e2d4;--ink-soft:#cfc6b3;--muted:#a59b88;--dim:#857c6b;--accent:#c9a45c;--accent-bright:#e6c27a;--line:#3b362e;--line-strong:#6a5f4d;--font-display:Georgia,serif}
body{margin:0;padding:20px;background:#1c1a17;color:var(--ink);font:14px/1.4 Georgia,serif}
.hearth-proof-button,.hearth-filter-chip{background:transparent;color:var(--ink);border:1px solid var(--line);padding:4px 10px;font:inherit}
.hearth-filter-chip.is-selected{border-color:var(--accent)}.wf-check{background:transparent;color:var(--ink-soft);border:1px solid var(--line);padding:3px 8px;font:inherit}
.wf-check[aria-checked="true"]{border-color:var(--accent);color:var(--ink)}.hearth-detail-kicker{text-transform:uppercase;letter-spacing:.1em;font-size:12px;color:var(--muted);margin:.4em 0 0}
.hearth-detail-note{color:var(--dim);font-size:13px;margin:0}.hearth-detail-label{color:var(--muted)}.hearth-rule{border:0;border-top:1px solid var(--line);width:100%}
${css}</style></head><body><div id="panel">${fs.readFileSync(path.join(PAGE, 'index.html'), 'utf8')}</div>
<script>
(function () {
  const params = new URLSearchParams(location.search);
  const panel = document.getElementById('panel');
  const api = {
    id: 'heraldry', root: panel,
    call: (request, payload) => fetch('/call', { method: 'POST', body: JSON.stringify({ request, payload: payload || {} }) }).then((r) => r.json()),
    onPush() {}, onEvent() {}, confirm: () => Promise.resolve(true),
  };
  window.dovahhubModule = (id) => (id === 'heraldry' ? api : null);
  // scripted steps: a layer id clicks that layer; a number clicks that option in the grid
  const steps = (params.get('steps') || '').split(',').filter(Boolean);
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  async function run() {
    await wait(800);
    for (const step of steps) {
      if (step === 'roll' || step === 'undo') panel.querySelector('[data-dher-act="' + step + '"]').click();
      else if (/^\\d+$/.test(step)) panel.querySelectorAll('.dher__option')[Number(step)].click();
      else if (step === 'keep') panel.querySelector('[data-dher="keep"]').click();
      // the banner editor: mode-banner, ban-<action>, pick-<n> (in the open picker), layer-<n>
      else if (step.indexOf('mode-') === 0) panel.querySelector('[data-dher-mode="' + step.slice(5) + '"]').click();
      else if (step.indexOf('ban-') === 0) panel.querySelector('[data-ban-act="' + step.slice(4) + '"]').click();
      else if (step.indexOf('pick-') === 0) panel.querySelectorAll('[data-dher="ban-grid"] .dher__option')[Number(step.slice(5))].click();
      else if (step.indexOf('layer-') === 0) panel.querySelector('[data-ban-layer="' + step.slice(6) + '"]').click();
      else {
        const button = panel.querySelector('.dher__layers [data-layer="' + step + '"]');
        if (button) button.click();
      }
      await wait(700);
    }
    document.title = 'done';
  }
  run();
})();
</script>
${js}</body></html>`;
}

http.createServer(async (req, res) => {
  // ?lang=de: the player picked German in DovahHeraldry's Language setting
  const lang = new URL(req.url, 'http://x').searchParams.get('lang');
  if (req.method === 'GET' && lang && lang !== language) {
    language = lang;
    await ask('setting', { key: 'language', value: lang });
  }
  // ?finish=quiet: the player picked a finish in DovahHeraldry's settings
  const look = new URL(req.url, 'http://x').searchParams.get('finish');
  if (req.method === 'GET' && look && look !== finish) {
    finish = look;
    await ask('setting', { key: 'finish', value: look });
  }
  if (req.method === 'POST' && req.url === '/call') {
    let body = '';
    req.on('data', (c) => (body += c));
    req.on('end', async () => {
      const { request, payload } = JSON.parse(body);
      const reply = await ask(request, payload);
      res.writeHead(200, { 'content-type': 'application/json' });
      res.end(reply);
    });
    return;
  }
  res.writeHead(200, { 'content-type': 'text/html; charset=utf-8' });
  res.end(page());
}).listen(port, '127.0.0.1', () => console.log(`Herald page on http://127.0.0.1:${port}/ (relay ${RELAY})`));
