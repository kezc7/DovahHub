// DHUB-136: the part of Playwright's page API that DovahHub's browser checks written as "async page => { ... }" use,
// over the Chrome DevTools Protocol connection module-host-browser-check.js already has to headless Edge. No package is
// installed for it. Locators resolve in the page (CSS, role, text, label, hasText/has filters, nth); clicks, hovers and
// keys go through the browser's own input (Input.dispatchMouseEvent / dispatchKeyEvent), as Playwright's do. Actions
// wait for their element (attached, one match, visible and enabled for a click) up to the default timeout. selectOption
// works on a native <select> and on a DovahHubChoices button (DHUB-134), which it opens and picks from like a player.
const fs = require('fs');
const path = require('path');

// In the page: window.__pw resolves a locator's steps to elements.
const IN_PAGE = `(() => {
  if (window.__pw) return;
  const norm = s => String(s || '').replace(/\\s+/g, ' ').trim();
  const matches = (text, want, exact) => {
    text = norm(text);
    if (want && typeof want === 'object' && 're' in want) return new RegExp(want.re, want.flags).test(text);
    return exact ? text === norm(want) : text.toLowerCase().includes(norm(want).toLowerCase());
  };
  const hidden = el => {
    for (let e = el; e && e.nodeType === 1; e = e.parentElement) {
      if (e.hidden || e.getAttribute('aria-hidden') === 'true' || e.inert) return true;
      const cs = getComputedStyle(e);
      if (cs.display === 'none') return true;
    }
    return getComputedStyle(el).visibility === 'hidden';
  };
  const visible = el => { const r = el.getBoundingClientRect(); return r.width > 0 && r.height > 0 && getComputedStyle(el).visibility !== 'hidden'; };
  const role = el => {
    const explicit = el.getAttribute('role');
    if (explicit) return explicit.trim().split(/\\s+/)[0];
    const tag = el.tagName.toLowerCase();
    const type = (el.getAttribute('type') || '').toLowerCase();
    if (tag === 'button' || tag === 'summary') return 'button';
    if (tag === 'a' && el.hasAttribute('href')) return 'link';
    if (tag === 'input') {
      if (['button', 'submit', 'reset', 'image'].includes(type)) return 'button';
      if (type === 'checkbox') return 'checkbox';
      if (type === 'radio') return 'radio';
      if (type === 'range') return 'slider';
      if (type === 'number') return 'spinbutton';
      if (type === 'search') return 'searchbox';
      if (type === 'hidden') return '';
      return 'textbox';
    }
    if (tag === 'textarea') return 'textbox';
    if (tag === 'select') return el.multiple || el.size > 1 ? 'listbox' : 'combobox';
    if (tag === 'option') return 'option';
    if (tag === 'nav') return 'navigation';
    if (tag === 'main') return 'main';
    if (tag === 'dialog') return 'dialog';
    if (/^h[1-6]$/.test(tag)) return 'heading';
    if (tag === 'ul' || tag === 'ol') return 'list';
    if (tag === 'li') return 'listitem';
    if (tag === 'img') return 'img';
    if (tag === 'table') return 'table';
    if (tag === 'progress') return 'progressbar';
    if (tag === 'fieldset') return 'group';
    if (tag === 'section' && (el.hasAttribute('aria-label') || el.hasAttribute('aria-labelledby'))) return 'region';
    return '';
  };
  const labelText = el => {
    const parts = [];
    if (el.id) document.querySelectorAll('label[for="' + CSS.escape(el.id) + '"]').forEach(l => parts.push(l.textContent));
    const wrap = el.closest('label');
    if (wrap) parts.push(wrap.textContent);
    return norm(parts.join(' '));
  };
  const name = el => {
    const by = el.getAttribute('aria-labelledby');
    if (by) return norm(by.split(/\\s+/).map(id => { const t = document.getElementById(id); return t ? t.textContent : ''; }).join(' '));
    const aria = el.getAttribute('aria-label');
    if (aria && norm(aria)) return norm(aria);
    const tag = el.tagName.toLowerCase();
    if (['input', 'textarea', 'select'].includes(tag)) {
      const type = (el.getAttribute('type') || '').toLowerCase();
      if (tag === 'input' && ['button', 'submit', 'reset'].includes(type)) return norm(el.value);
      const label = labelText(el);
      if (label) return label;
      return norm(el.getAttribute('title') || el.getAttribute('placeholder') || '');
    }
    if (tag === 'img') return norm(el.getAttribute('alt') || el.getAttribute('title') || '');
    const text = norm(el.textContent);
    return text || norm(el.getAttribute('title') || '');
  };
  const unique = list => Array.from(new Set(list)).sort((a, b) => a === b ? 0 : (a.compareDocumentPosition(b) & Node.DOCUMENT_POSITION_FOLLOWING ? -1 : 1));
  const keep = (el, f) => {
    if (f.hasText !== undefined && !matches(el.textContent, f.hasText, false)) return false;
    if (f.has && !all(f.has, [el]).length) return false;
    return true;
  };
  function all(steps, roots) {
    let set = roots || [document];
    for (const step of steps) {
      let next = [];
      if (step.css !== undefined) set.forEach(r => next.push(...r.querySelectorAll(step.css)));
      else if (step.role !== undefined) set.forEach(r => r.querySelectorAll('*').forEach(el => {
        if (role(el) === step.role && !hidden(el) && (step.name === undefined || matches(name(el), step.name, step.exact))) next.push(el);
      }));
      else if (step.text !== undefined) set.forEach(r => r.querySelectorAll('*').forEach(el => {
        if (['SCRIPT', 'STYLE'].includes(el.tagName) || !matches(el.textContent, step.text, step.exact)) return;
        if (Array.from(el.children).some(c => matches(c.textContent, step.text, step.exact))) return;
        next.push(el);
      }));
      else if (step.label !== undefined) set.forEach(r => r.querySelectorAll('input,textarea,select,button,[role]').forEach(el => {
        const label = el.getAttribute('aria-label') || labelText(el);
        if (label && matches(label, step.label, step.exact)) next.push(el);
      }));
      else if (step.nth !== undefined) { set = set.length ? [step.nth < 0 ? set[set.length + step.nth] : set[step.nth]].filter(Boolean) : []; continue; }
      if (step.filter) next = next.filter(el => keep(el, step.filter));
      if (step.filterOnly) next = set.filter(el => keep(el, step.filterOnly));
      set = unique(next);
    }
    return set.filter(el => el !== document);
  }
  window.__pw = {
    all, visible, name, role,
    one(steps) { const list = all(steps); return list.length === 1 ? list[0] : null; },
    state(steps) {
      const list = all(steps);
      if (list.length !== 1) return { count: list.length };
      const el = list[0];
      return { count: 1, visible: visible(el), enabled: !(el.disabled || el.getAttribute('aria-disabled') === 'true' || el.closest('fieldset[disabled]')) };
    },
    point(steps) {
      const el = this.one(steps);
      if (!el) return null;
      el.scrollIntoView({ block: 'center', inline: 'center' });
      const r = el.getBoundingClientRect();
      return { x: r.left + r.width / 2, y: r.top + r.height / 2 };
    }
  };
})();`;

const KEYS = {
  Enter: { key: 'Enter', code: 'Enter', vk: 13, text: '\r' },
  Space: { key: ' ', code: 'Space', vk: 32, text: ' ' },
  ' ': { key: ' ', code: 'Space', vk: 32, text: ' ' },
  Tab: { key: 'Tab', code: 'Tab', vk: 9 },
  Escape: { key: 'Escape', code: 'Escape', vk: 27 },
  Backspace: { key: 'Backspace', code: 'Backspace', vk: 8 },
  Delete: { key: 'Delete', code: 'Delete', vk: 46 },
  ArrowDown: { key: 'ArrowDown', code: 'ArrowDown', vk: 40 },
  ArrowUp: { key: 'ArrowUp', code: 'ArrowUp', vk: 38 },
  ArrowLeft: { key: 'ArrowLeft', code: 'ArrowLeft', vk: 37 },
  ArrowRight: { key: 'ArrowRight', code: 'ArrowRight', vk: 39 },
  Home: { key: 'Home', code: 'Home', vk: 36 },
  End: { key: 'End', code: 'End', vk: 35 },
  PageUp: { key: 'PageUp', code: 'PageUp', vk: 33 },
  PageDown: { key: 'PageDown', code: 'PageDown', vk: 34 }
};

const wire = value => value instanceof RegExp ? { re: value.source, flags: value.flags } : value;

function makePage({ send, onEvent, root, afterReload }) {
  let timeout = 5000;
  const errorHandlers = [];
  const routes = [];
  onEvent(message => {
    if (message.method === 'Runtime.exceptionThrown') {
      const d = message.params.exceptionDetails;
      const text = d.exception ? (d.exception.description || '').split('\n')[0] : d.text;
      errorHandlers.forEach(fn => fn({ message: text }));
    }
    if (message.method === 'Fetch.requestPaused') handleRoute(message.params);
  });

  async function evaluate(expression) {
    const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
    if (r.result && r.result.exceptionDetails) {
      const d = r.result.exceptionDetails;
      throw new Error(d.exception ? d.exception.description : d.text);
    }
    return r.result && r.result.result ? r.result.result.value : undefined;
  }
  const inject = () => evaluate(IN_PAGE);
  const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
  const argText = arg => arg === undefined ? 'undefined' : JSON.stringify(arg);
  async function until(what, test, ms) {
    const end = Date.now() + (ms === undefined ? timeout : ms);
    let last;
    for (;;) {
      last = await test();
      if (last && last.ok) return last.value;
      if (Date.now() > end) throw new Error('Timed out after ' + (ms === undefined ? timeout : ms) + ' ms: ' + what + (last && last.why ? ' (' + last.why + ')' : ''));
      await sleep(50);
    }
  }

  async function mouse(x, y, click) {
    await send('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y });
    if (!click) return;
    await send('Input.dispatchMouseEvent', { type: 'mousePressed', x, y, button: 'left', buttons: 1, clickCount: 1 });
    await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x, y, button: 'left', buttons: 0, clickCount: 1 });
  }
  async function key(name) {
    const parts = String(name).split('+');
    const main = parts.pop();
    const k = KEYS[main] || (main.length === 1 ? { key: main, code: /[a-z]/i.test(main) ? 'Key' + main.toUpperCase() : '', vk: main.toUpperCase().charCodeAt(0), text: main } : { key: main, code: main, vk: 0 });
    const modifiers = parts.reduce((m, p) => m | ({ Alt: 1, Control: 2, Meta: 4, Shift: 8 }[p] || 0), 0);
    const text = modifiers & 6 ? undefined : k.text;
    await send('Input.dispatchKeyEvent', { type: text ? 'keyDown' : 'rawKeyDown', key: k.key, code: k.code, windowsVirtualKeyCode: k.vk, text, unmodifiedText: text, modifiers });
    await send('Input.dispatchKeyEvent', { type: 'keyUp', key: k.key, code: k.code, windowsVirtualKeyCode: k.vk, modifiers });
  }

  class Locator {
    constructor(steps) { this.steps = steps; }
    get wire() { return JSON.stringify(this.steps); }
    locator(css, options) { return new Locator(this.steps.concat([{ css, filter: filterOf(options) }])); }
    getByRole(role, options = {}) { return new Locator(this.steps.concat([{ role, name: wire(options.name), exact: !!options.exact }])); }
    getByText(text, options = {}) { return new Locator(this.steps.concat([{ text: wire(text), exact: !!options.exact }])); }
    getByLabel(text, options = {}) { return new Locator(this.steps.concat([{ label: wire(text), exact: !!options.exact }])); }
    filter(options) { return new Locator(this.steps.concat([{ filterOnly: filterOf(options) }])); }
    nth(i) { return new Locator(this.steps.concat([{ nth: i }])); }
    first() { return this.nth(0); }
    last() { return this.nth(-1); }
    count() { return evaluate(IN_PAGE + ';window.__pw.all(' + this.wire + ').length'); }
    // The one element, waited for; fn(el, arg) runs in the page.
    async run(fnSource, arg, what, needs) {
      const wireSteps = this.wire;
      return until(what + ' ' + wireSteps, async () => {
        const state = await evaluate(IN_PAGE + ';window.__pw.state(' + wireSteps + ')');
        if (state.count !== 1) return { why: state.count + ' matches' };
        if (needs === 'visible' && !state.visible) return { why: 'not visible' };
        if (needs === 'enabled' && (!state.visible || !state.enabled)) return { why: state.visible ? 'disabled' : 'not visible' };
        const value = await evaluate(IN_PAGE + ';(async () => { const el = window.__pw.one(' + wireSteps + '); return await (' + fnSource + ')(el, ' + argText(arg) + '); })()');
        return { ok: true, value };
      });
    }
    async click() {
      await this.run('el => true', undefined, 'click', 'enabled');
      const at = await evaluate(IN_PAGE + ';window.__pw.point(' + this.wire + ')');
      await mouse(at.x, at.y, true);
    }
    async hover() {
      await this.run('el => true', undefined, 'hover', 'visible');
      const at = await evaluate(IN_PAGE + ';window.__pw.point(' + this.wire + ')');
      await mouse(at.x, at.y, false);
    }
    textContent() { return this.run('el => el.textContent', undefined, 'textContent'); }
    innerText() { return this.run('el => el.innerText', undefined, 'innerText'); }
    getAttribute(name) { return this.run('(el, n) => el.getAttribute(n)', name, 'getAttribute'); }
    inputValue() { return this.run('el => el.value', undefined, 'inputValue'); }
    isChecked() { return this.run("el => el.checked === true || el.getAttribute('aria-checked') === 'true' || el.getAttribute('aria-pressed') === 'true'", undefined, 'isChecked'); }
    isDisabled() { return this.run("el => !!(el.disabled || el.getAttribute('aria-disabled') === 'true' || el.closest('fieldset[disabled]'))", undefined, 'isDisabled'); }
    async isEnabled() { return !(await this.isDisabled()); }
    // A checkbox, switch or aria-checked button: clicked only when it isn't already as wanted, then checked.
    async setChecked(on) {
      if ((await this.isChecked()) !== !!on) await this.click();
      if ((await this.isChecked()) !== !!on) throw new Error((on ? 'check' : 'uncheck') + ': still ' + (on ? 'unchecked' : 'checked') + ' after a click: ' + this.wire);
    }
    check() { return this.setChecked(true); }
    uncheck() { return this.setChecked(false); }
    async isVisible() {
      const state = await evaluate(IN_PAGE + ';window.__pw.state(' + this.wire + ')');
      if (state.count > 1) throw new Error('isVisible: ' + state.count + ' matches for ' + this.wire);
      return state.count === 1 && state.visible;
    }
    async isHidden() { return !(await this.isVisible()); }
    focus() { return this.run('el => { el.focus(); return true; }', undefined, 'focus'); }
    evaluate(fn, arg) { return this.run(fn.toString(), arg, 'evaluate'); }
    evaluateAll(fn, arg) { return evaluate(IN_PAGE + ';(async () => await (' + fn.toString() + ')(window.__pw.all(' + this.wire + '), ' + argText(arg) + '))()'); }
    allTextContents() { return evaluate(IN_PAGE + ';window.__pw.all(' + this.wire + ').map(el => el.textContent)'); }
    boundingBox() { return this.run('el => { const r = el.getBoundingClientRect(); return { x: r.x, y: r.y, width: r.width, height: r.height }; }', undefined, 'boundingBox'); }
    scrollIntoViewIfNeeded() { return this.run("el => { el.scrollIntoView({ block: 'nearest', inline: 'nearest' }); return true; }", undefined, 'scrollIntoViewIfNeeded'); }
    dispatchEvent(type, init) {
      return this.run(`(el, a) => {
        const init = Object.assign({ bubbles: true, cancelable: true, composed: true }, a.init || {});
        const t = a.type;
        const E = /^(click|dblclick|mouse|contextmenu)/.test(t) ? MouseEvent : /^pointer/.test(t) ? PointerEvent : /^key/.test(t) ? KeyboardEvent :
          /^(focus|blur)/.test(t) ? FocusEvent : /^(input|beforeinput)$/.test(t) ? InputEvent : /^wheel$/.test(t) ? WheelEvent : Event;
        el.dispatchEvent(new E(t, init));
        return true;
      }`, { type, init }, 'dispatchEvent');
    }
    async fill(value) {
      await this.run(`el => {
        el.focus();
        if ('value' in el) { el.value = ''; if (el.select) try { el.select(); } catch (e) {} }
        else if (el.isContentEditable) el.textContent = '';
        return true;
      }`, undefined, 'fill', 'enabled');
      if (String(value) === '') await this.run("el => { el.dispatchEvent(new Event('input', { bubbles: true })); return true; }", undefined, 'fill');
      else await send('Input.insertText', { text: String(value) });
    }
    async press(name) {
      await this.focus();
      await key(name);
    }
    async waitFor(options = {}) {
      const state = options.state || 'visible';
      await until('waitFor ' + state + ' ' + this.wire, async () => {
        const s = await evaluate(IN_PAGE + ';window.__pw.state(' + this.wire + ')');
        const ok = state === 'attached' ? s.count >= 1 : state === 'detached' ? s.count === 0 : state === 'hidden' ? !(s.count === 1 && s.visible) : s.count === 1 && s.visible;
        return ok ? { ok: true } : { why: s.count + ' matches' };
      }, options.timeout);
    }
    // A native <select>: the options whose value or label match, then input and change, as Playwright does. A
    // DovahHubChoices button (DHUB-134): open it with a click and click the matching option in its list.
    async selectOption(values) {
      const wanted = (Array.isArray(values) ? values : [values]).map(v => typeof v === 'object' && v ? v : { any: String(v) });
      const kind = await this.run("el => el.tagName === 'SELECT' ? 'select' : el.getAttribute('aria-haspopup') === 'listbox' ? 'list' : 'other'", undefined, 'selectOption');
      if (kind === 'select') {
        return this.run(`(el, wanted) => {
          const picked = Array.from(el.options).filter(o => wanted.some(w => w.any !== undefined ? (o.value === w.any || o.label === w.any || o.textContent.trim() === w.any) : (w.value !== undefined ? o.value === w.value : o.label === w.label)));
          if (!picked.length) throw new Error('selectOption: no option ' + JSON.stringify(wanted));
          Array.from(el.options).forEach(o => { o.selected = picked.includes(o); });
          el.dispatchEvent(new Event('input', { bubbles: true }));
          el.dispatchEvent(new Event('change', { bubbles: true }));
          return picked.map(o => o.value);
        }`, wanted, 'selectOption', 'enabled');
      }
      if (kind !== 'list' || wanted.length !== 1) throw new Error('selectOption: not a <select> or a list button: ' + this.wire);
      const w = wanted[0];
      await this.click();
      const at = await until('the open list\'s option ' + JSON.stringify(w), async () => {
        const found = await evaluate(IN_PAGE + `;(() => {
          const w = ${JSON.stringify(w)};
          const all = Array.from(document.querySelectorAll('.wf-select-menu .wf-select-option'));
          const el = all.find(o => w.any !== undefined ? (o.dataset.value === w.any || o.textContent.trim() === w.any) : (w.value !== undefined ? o.dataset.value === w.value : o.textContent.trim() === w.label));
          if (!el) return null;
          el.scrollIntoView({ block: 'nearest' });
          const r = el.getBoundingClientRect();
          return { x: r.left + r.width / 2, y: r.top + r.height / 2, value: el.dataset.value };
        })()`);
        return found ? { ok: true, value: found } : { why: 'not in the list' };
      });
      await mouse(at.x, at.y, true);
      return [at.value];
    }
  }
  function filterOf(options) {
    if (!options) return undefined;
    const f = {};
    if (options.hasText !== undefined) f.hasText = wire(options.hasText);
    if (options.has) f.has = options.has.steps;
    return f;
  }

  async function handleRoute(params) {
    const url = params.request.url;
    const match = routes.find(r => r.re.test(url));
    if (!match) { await send('Fetch.continueRequest', { requestId: params.requestId }); return; }
    let handled = false;
    const route = {
      request: () => ({ url: () => url, method: () => params.request.method }),
      fulfill: async (o = {}) => {
        handled = true;
        const body = Buffer.from(o.body === undefined ? '' : o.body);
        const headers = Object.entries(Object.assign({}, o.headers || {}, o.contentType ? { 'Content-Type': o.contentType } : {})).map(([name, value]) => ({ name, value: String(value) }));
        await send('Fetch.fulfillRequest', { requestId: params.requestId, responseCode: o.status || 200, responseHeaders: headers, body: body.toString('base64') });
      },
      continue: async () => { handled = true; await send('Fetch.continueRequest', { requestId: params.requestId }); },
      abort: async () => { handled = true; await send('Fetch.failRequest', { requestId: params.requestId, errorReason: 'Failed' }); }
    };
    try { await match.handler(route); } catch (e) { if (!handled) await send('Fetch.continueRequest', { requestId: params.requestId }); }
  }
  const globRe = glob => new RegExp('^' + glob.split('**').map(part => part.split('*').map(s => s.replace(/[.+?^${}()|[\]\\]/g, '\\$&')).join('[^/]*')).join('.*') + '$');

  const page = {
    locator: (css, options) => new Locator([{ css, filter: filterOf(options) }]),
    getByRole: (role, options) => new Locator([]).getByRole(role, options),
    getByText: (text, options) => new Locator([]).getByText(text, options),
    getByLabel: (text, options) => new Locator([]).getByLabel(text, options),
    evaluate: (fn, arg) => evaluate(typeof fn === 'function' ? '(async () => await (' + fn.toString() + ')(' + argText(arg) + '))()' : String(fn)),
    async waitForFunction(fn, arg, options = {}) {
      const source = typeof fn === 'function' ? fn.toString() : '() => (' + fn + ')';
      return until('waitForFunction ' + source.slice(0, 80), async () => {
        const value = await evaluate('(async () => await (' + source + ')(' + argText(arg) + '))()');
        return value ? { ok: true, value } : {};
      }, options.timeout);
    },
    waitForTimeout: ms => sleep(ms),
    setDefaultTimeout(ms) { timeout = ms; },
    async setViewportSize({ width, height }) {
      await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false });
      await sleep(100);
    },
    viewportSize: () => null,
    async screenshot(options = {}) {
      const shot = await send('Page.captureScreenshot', { format: 'png', captureBeyondViewport: !!options.fullPage });
      const data = Buffer.from(shot.result.data, 'base64');
      if (options.path) {
        const file = path.resolve(root, options.path);
        fs.mkdirSync(path.dirname(file), { recursive: true });
        fs.writeFileSync(file, data);
      }
      return data;
    },
    on(event, fn) { if (event === 'pageerror') errorHandlers.push(fn); },
    async reload() {
      const loaded = new Promise(resolve => { const off = onEvent(m => { if (m.method === 'Page.loadEventFired') { off(); resolve(); } }); });
      await send('Page.reload', { ignoreCache: true });
      await loaded;
      await sleep(1500);
      await inject();
      if (afterReload) await afterReload();  // DHUB-237: the harness's simulated native, put back
    },
    async route(glob, handler) {
      // Every request pauses while a route is set; the ones no route matches go on unchanged.
      if (!routes.length) await send('Fetch.enable', { patterns: [{ urlPattern: '*' }] });
      routes.push({ re: globRe(glob), handler });
    },
    url: () => evaluate('location.href'),
    keyboard: { press: name => key(name) },
    mouse: { click: (x, y) => mouse(x, y, true), move: (x, y) => mouse(x, y, false) },
    request: {
      async get(url, options = {}) {
        const controller = new AbortController();
        const timer = setTimeout(() => controller.abort(), options.timeout || timeout);
        try {
          const response = await fetch(url, { signal: controller.signal });
          const text = await response.text();
          return { ok: () => response.ok, status: () => response.status, text: async () => text };
        } finally { clearTimeout(timer); }
      }
    },
    context: () => ({ newPage: async () => { throw new Error('one page per check'); } })
  };
  return { page, inject };
}

// A check written as "async page => { ... }": its function, and the setup files and tab its "// setup:" line names.
function readSnippet(file) {
  const text = fs.readFileSync(file, 'utf8');
  const setup = /^\/\/ setup: (.+)$/m.exec(text);
  const steps = setup ? setup[1].split(';').map(s => s.trim()).filter(Boolean) : [];
  const fn = require('vm').runInThisContext('(' + text.trim().replace(/;\s*$/, '') + '\n)', { filename: file });
  return {
    fn,
    setups: steps.filter(s => s.endsWith('.js')).map(s => path.join(path.dirname(file), s)),
    tab: (steps.find(s => s.startsWith('tab ')) || '').slice(4).trim()
  };
}
// DHUB-237: "async (page, harness) =>" too, for a check that restarts the simulated native.
const isSnippet = file => /^(\s*\/\/[^\n]*\n)*\s*async\s+(page|\(\s*page\s*(,\s*harness\s*)?\))\s*=>/.test(fs.readFileSync(file, 'utf8'));

module.exports = { makePage, readSnippet, isSnippet };
