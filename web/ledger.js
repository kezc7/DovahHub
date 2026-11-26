// DHUB-104/105: the Ledger tab. Entries newest first with a category rail; the balance by game day and earned/spent by
// category, drawn on canvases in the theme's own colours; this session's facts; the settings. Native: hub/Ledger.inc
// through dovahhubLedgerGet and dovahhubLedgerChange. DHUB-107 fills Assets and Best hauls (window.dovahhubLedgerExtras).
(function () {
  'use strict';
  const P = function (text, values) { return DovahHubI18n.phrase(text, values); };
  const $ = function (id) { return document.getElementById(id); };
  const route = document.querySelector('[data-route-panel="ledger"]');
  const NAMES = function () {
    return { trade: P('Trade'), training: P('Training'), loot: P('Loot'), found: P('Found'), reward: P('Rewards'), payment: P('Payments'),
             fines: P('Fines'), stashed: P('Stashed'), other: P('Other') };
  };
  let data = null;
  let range = 'week';
  let category = 'all';

  function el(tag, cls, text) {
    const node = document.createElement(tag);
    if (cls) node.className = cls;
    if (text !== undefined) DovahHubI18n.setText(node, text);
    return node;
  }
  function gold(value) {
    const n = Math.abs(Number(value) || 0);
    return (value < 0 ? '−' : value > 0 ? '+' : '') + n.toLocaleString('en-US');
  }
  function plain(value) { return (Number(value) || 0).toLocaleString('en-US'); }
  function categoryName(key) { const text = String(key || ''); return NAMES()[text] || text.charAt(0).toUpperCase() + text.slice(1); }
  function ask(extra) {
    if (typeof window.dovahhubLedgerGet === 'function') window.dovahhubLedgerGet(JSON.stringify(Object.assign({ range: range, category: category }, extra || {})));
  }
  function change(request) {
    if (typeof window.dovahhubLedgerChange === 'function') window.dovahhubLedgerChange(JSON.stringify(request));
  }

  function themeColor(name, fallback) {
    const value = getComputedStyle(document.documentElement).getPropertyValue(name).trim() || getComputedStyle(document.body).getPropertyValue(name).trim();
    return value || fallback;
  }

  // The balance by game day, with a mark at each large entry.
  function drawBalance() {
    const canvas = $('ledger-balance');
    const ctx = canvas.getContext('2d');
    const box = canvas.getBoundingClientRect();
    const ratio = window.devicePixelRatio || 1;
    canvas.width = Math.max(1, Math.round(box.width * ratio));
    canvas.height = Math.max(1, Math.round(box.height * ratio));
    ctx.setTransform(ratio, 0, 0, ratio, 0, 0);
    const w = box.width, h = box.height;
    ctx.clearRect(0, 0, w, h);
    const accent = themeColor('--accent', '#d8b46b'), muted = themeColor('--muted', '#8b8f93'), lineRgb = themeColor('--line-rgb', '150, 150, 140');
    const points = (data && data.balance) || [];
    ctx.font = '12px ' + getComputedStyle(document.body).fontFamily;
    if (points.length < 2) {
      ctx.fillStyle = muted;
      ctx.fillText(String(P('The chart fills in as your gold changes.')), 12, h / 2);
      return;
    }
    const left = 44, right = w - 10, top = 16, bottom = h - 24;
    const first = points[0][0], last = points[points.length - 1][0];
    const top$ = Math.max(1, Math.max.apply(null, points.map(function (p) { return p[1]; })));
    const x = function (day) { return last === first ? left : left + (day - first) / (last - first) * (right - left); };
    const y = function (value) { return bottom - value / top$ * (bottom - top); };
    ctx.strokeStyle = 'rgba(' + lineRgb + ', .25)';
    ctx.lineWidth = 1;
    [0, 0.5, 1].forEach(function (f) { ctx.beginPath(); ctx.moveTo(left, top + f * (bottom - top)); ctx.lineTo(right, top + f * (bottom - top)); ctx.stroke(); });
    ctx.fillStyle = muted;
    ctx.fillText(plain(top$), 2, top + 4);
    ctx.fillText('0', 2, bottom + 4);
    if (data.firstDate) ctx.fillText(String(data.firstDate), left, h - 6);
    ctx.textAlign = 'right';
    ctx.fillText(String(P('Today')), right, h - 6);
    ctx.textAlign = 'left';
    ctx.beginPath();
    points.forEach(function (p, i) { if (i) ctx.lineTo(x(p[0]), y(p[1])); else ctx.moveTo(x(p[0]), y(p[1])); });
    ctx.lineTo(x(last), bottom); ctx.lineTo(x(first), bottom); ctx.closePath();
    ctx.globalAlpha = 0.14; ctx.fillStyle = accent; ctx.fill(); ctx.globalAlpha = 1;
    ctx.beginPath();
    points.forEach(function (p, i) { if (i) ctx.lineTo(x(p[0]), y(p[1])); else ctx.moveTo(x(p[0]), y(p[1])); });
    ctx.strokeStyle = accent; ctx.lineWidth = 2; ctx.stroke();
    (data.marks || []).forEach(function (mark) {
      const mx = x(Math.floor(mark.days)), my = y(mark.balance);
      ctx.beginPath(); ctx.arc(mx, my, 4, 0, Math.PI * 2); ctx.fillStyle = accent; ctx.fill();
    });
  }

  // Earned and spent by category, two bars a row.
  function drawBars() {
    const canvas = $('ledger-bars');
    const ctx = canvas.getContext('2d');
    const box = canvas.getBoundingClientRect();
    const ratio = window.devicePixelRatio || 1;
    canvas.width = Math.max(1, Math.round(box.width * ratio));
    canvas.height = Math.max(1, Math.round(box.height * ratio));
    ctx.setTransform(ratio, 0, 0, ratio, 0, 0);
    const w = box.width, h = box.height;
    ctx.clearRect(0, 0, w, h);
    const accent = themeColor('--accent', '#d8b46b'), muted = themeColor('--muted', '#8b8f93'), ink = themeColor('--ink-soft', '#cfcac0'), lineRgb = themeColor('--line-rgb', '150, 150, 140');
    const totals = (data && data.totals) || {};
    const rows = Object.keys(totals).map(function (key) { return { key: key, income: totals[key].income || 0, spending: totals[key].spending || 0 }; })
      .filter(function (r) { return r.income || r.spending; }).sort(function (a, b) { return (b.income + b.spending) - (a.income + a.spending); }).slice(0, 8);
    ctx.font = '12px ' + getComputedStyle(document.body).fontFamily;
    if (!rows.length) { ctx.fillStyle = muted; ctx.fillText(String(P('Nothing earned or spent yet.')), 8, h / 2); return; }
    const most = Math.max.apply(null, rows.map(function (r) { return Math.max(r.income, r.spending); }));
    const labelW = 86, numberW = 104, mid = labelW + Math.max(0, w - labelW - numberW) / 2, half = Math.max(0, (w - labelW - numberW) / 2 - 4);
    const step = Math.min(26, (h - 8) / rows.length);
    rows.forEach(function (r, i) {
      const cy = 8 + i * step + step / 2;
      ctx.fillStyle = ink; ctx.textBaseline = 'middle';
      ctx.fillText(String(categoryName(r.key)), 0, cy);
      const out = r.spending / most * half, inn = r.income / most * half;
      ctx.fillStyle = 'rgba(' + lineRgb + ', .6)'; ctx.fillRect(mid - out, cy - 5, out, 10);
      ctx.fillStyle = accent; ctx.fillRect(mid, cy - 5, inn, 10);
      ctx.fillStyle = muted; ctx.textAlign = 'right';
      ctx.fillText((r.income ? '+' + plain(r.income) : '') + (r.income && r.spending ? ' / ' : '') + (r.spending ? '−' + plain(r.spending) : ''), w, cy);
      ctx.textAlign = 'left';
    });
    ctx.textBaseline = 'alphabetic';
  }

  function entryText(row) {
    const name = categoryName(row.category);
    if (row.category === 'trade') {
      const who = row.who ? DovahHubI18n.join([name, ' · ', row.who]) : name;
      const parts = [];
      if (row.sold) parts.push(P('sold {0}', [row.sold]));
      if (row.bought) parts.push(P('bought {0}', [row.bought]));
      if (row.bestName) parts.push(P('best: {0} {1}', [row.bestName, plain(row.bestValue)]));
      return { title: who, note: DovahHubI18n.join(parts.reduce(function (all, part, i) { if (i) all.push(' · '); all.push(part); return all; }, [])) };
    }
    const title = row.note ? DovahHubI18n.join([name, ' · ', row.note]) : row.who ? DovahHubI18n.join([name, ' · ', row.who]) : name;
    return { title: title, note: row.module ? ((window.dovahhubModuleTitle && window.dovahhubModuleTitle(row.module)) || row.module) : '' };
  }

  function renderList() {
    const list = $('ledger-list');
    list.replaceChildren();
    const rows = (data && data.rows) || [];
    if (!rows.length) {
      list.appendChild(el('p', 'wf-wardrobe-empty', data && data.settings && !data.settings.enabled ? P('The ledger is off. Turn it on under Settings on the right.') : P('No gold has changed hands here yet.')));
      return;
    }
    let day = null;
    rows.forEach(function (row) {
      const thisDay = Math.floor(row.days);
      if (thisDay !== day) {
        day = thisDay;
        const header = el('div', 'hearth-list-group hearth-loot-day');
        header.appendChild(el('span', '', String(row.date || '').split(',').slice(0, 2).join(',') || P('Today')));
        list.appendChild(header);
      }
      const text = entryText(row);
      const item = el('div', 'hearth-list-row wf-ledger-row');
      const name = el('span', 'hearth-row-name');
      const box = el('span');
      box.append(el('b', '', text.title), el('small', '', text.note));
      name.appendChild(box);
      const amount = el('span', 'wf-ledger-amount' + (row.amount > 0 ? ' is-in' : ''), gold(row.amount));
      const where = el('span', 'hearth-row-cell', row.place || '—');
      const when = el('span', 'hearth-row-cell', String(row.date || '').split(',').pop().trim() || '—');
      item.append(name, amount, where, when);
      list.appendChild(item);
    });
  }

  function renderRail() {
    const counts = (data && data.counts) || {};
    let all = 0;
    Object.keys(counts).forEach(function (k) { all += counts[k]; });
    route.querySelectorAll('[data-ledger-count]').forEach(function (node) {
      const key = node.dataset.ledgerCount;
      DovahHubI18n.setText(node, String(key === 'all' ? all : counts[key] || 0));
    });
    // Siblings' own categories (DHUB-106): a rail entry each.
    const known = Object.keys(NAMES()).concat(['all']);
    const extra = $('ledger-rail-modules');
    extra.replaceChildren();
    Object.keys(counts).filter(function (k) { return known.indexOf(k) < 0; }).sort().forEach(function (k) {
      const button = el('button', 'hearth-rail-item' + (category === k ? ' is-selected' : ''));
      button.type = 'button';
      button.dataset.ledgerCategory = k;
      const icon = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
      icon.setAttribute('class', 'hearth-rail-item__icon');
      icon.setAttribute('aria-hidden', 'true');
      const use = document.createElementNS('http://www.w3.org/2000/svg', 'use');
      use.setAttribute('href', '#cat-misc');
      icon.appendChild(use);
      const label = el('span');
      label.appendChild(el('b', '', categoryName(k)));
      button.append(icon, label, el('small', 'hearth-rail-count', String(counts[k])));
      button.addEventListener('click', function () { pick(k); });
      extra.appendChild(button);
    });
    route.querySelectorAll('#ledger-rail > [data-ledger-category]').forEach(function (button) {
      button.classList.toggle('is-selected', button.dataset.ledgerCategory === category);
    });
  }

  function renderSide() {
    const session = (data && data.session) || {};
    DovahHubI18n.setText($('ledger-fact-earned'), plain(session.earned));
    DovahHubI18n.setText($('ledger-fact-spent'), plain(session.spent));
    DovahHubI18n.setText($('ledger-fact-best'), session.bestName ? P('{0}, {1}', [session.bestName, plain(session.bestValue)]) : '—');
    const settings = (data && data.settings) || { enabled: true, keepDays: 90 };
    $('ledger-enabled').checked = !!settings.enabled;
    $('ledger-keep').value = String(settings.keepDays);
    renderAssets();
    renderHauls();
  }

  // DHUB-107: Assets: gold, homes with a known price, what other mods say you hold, and a net worth.
  function facts(rows) {
    const list = el('dl', 'hearth-facts');
    rows.forEach(function (row) {
      const item = el('div');
      item.append(el('dt', '', row[0]), el('dd', '', row[1]));
      list.appendChild(item);
    });
    return list;
  }
  function renderAssets() {
    const host = $('ledger-assets');
    const assets = data && data.assets;
    host.hidden = !assets;
    host.replaceChildren();
    if (!assets) return;
    host.append(el('div', 'hearth-rule'), el('div', 'hearth-detail-kicker', P('Assets')));
    const rows = [[P('Gold'), plain(assets.gold)]];
    (assets.homes || []).forEach(function (home) { rows.push([DovahHubI18n.join([P('Homes'), ' · ', home.name]), home.value === null ? P('price not known') : plain(home.value)]); });
    (assets.modules || []).forEach(function (block) {
      (block.rows || []).forEach(function (row) { rows.push([DovahHubI18n.join([block.title, ' · ', row.label]), plain(row.value)]); });
    });
    rows.push([P('Net worth'), plain(assets.netWorth)]);
    const list = facts(rows);
    list.lastChild.classList.add('wf-ledger-worth');
    host.appendChild(list);
    const notes = (data.notes || []).slice(-5).reverse();
    if (notes.length) {
      host.appendChild(el('div', 'wf-ledger-notes-title', P('Noted by other mods')));
      host.appendChild(facts(notes.map(function (n) { return [n.note || categoryName(n.category), n.amount ? gold(n.amount) : '—']; })));
    }
  }
  function renderHauls() {
    const host = $('ledger-runs');
    const hauls = (data && data.hauls) || [];
    host.hidden = !hauls.length && !(data && data.inRun);
    host.replaceChildren();
    if (host.hidden) return;
    host.append(el('div', 'hearth-rule'), el('div', 'hearth-detail-kicker', P('Best hauls')));
    if (data.inRun) host.appendChild(el('p', 'hearth-detail-note hearth-detail-note--top', P('In {0} now: the haul counts when you come out.', [data.inRun])));
    host.appendChild(facts(hauls.map(function (h) { return [h.place, '+' + plain(h.haul)]; })));
    host.appendChild(el('p', 'hearth-detail-note hearth-detail-note--top', P('A haul is the gold found plus the sale value of what you carried out, less what you spent trading in the day before going in.')));
  }

  function render() {
    if (!data || route.hidden) return;
    route.querySelectorAll('[data-ledger-range]').forEach(function (chip) { chip.classList.toggle('is-selected', chip.dataset.ledgerRange === range); });
    renderRail();
    renderList();
    renderSide();
    drawBalance();
    drawBars();
  }

  function pick(next) { category = next; ask(); }

  route.querySelectorAll('#ledger-rail > [data-ledger-category]').forEach(function (button) {
    button.addEventListener('click', function () { pick(button.dataset.ledgerCategory); });
  });
  route.querySelectorAll('[data-ledger-range]').forEach(function (chip) {
    chip.addEventListener('click', function () { range = chip.dataset.ledgerRange; ask(); });
  });
  $('ledger-enabled').addEventListener('change', function () { change({ action: 'settings', enabled: $('ledger-enabled').checked }); });
  $('ledger-keep').addEventListener('change', function () { change({ action: 'settings', keepDays: Number($('ledger-keep').value) }); });
  window.addEventListener('resize', function () { if (data && !route.hidden) { drawBalance(); drawBars(); } });

  window.dovahhubSetLedger = function (next) {
    if (!next || typeof next !== 'object' || !Array.isArray(next.rows)) return;
    data = next;
    range = next.range || range;
    category = next.category || category;
    render();
  };
  window.dovahhubLedgerEnter = function () { if (data) render(); ask(); };
  window.dovahhubLedgerReset = function () { data = null; category = 'all'; };
  // The self-test: the Ledger has its data and is drawn.
  window.dovahhubLedgerShown = function () { return !!data && !route.hidden; };
}());
