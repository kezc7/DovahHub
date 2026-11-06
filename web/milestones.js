/* Milestones: tiers worked out from the game's own counters (the Stats snapshot), so they
   include everything done before install. Nothing is tracked or stored here. */
(function () {
  'use strict';
  const $ = function (id) { return document.getElementById(id); };
  const route = document.querySelector('[data-route-panel="milestones"]');
  const NUMERALS = ['I', 'II', 'III', 'IV', 'V'];
  const P = DovahHubI18n.phrase, N = DovahHubI18n.native;
  // Group names as shown (their ids are the table's own English names).
  const GROUP_NAMES = { All: P('All'), Exploration: P('Exploration'), Combat: P('Combat'), Magic: P('Magic'), Crafting: P('Crafting'), Quests: P('Quests'), Life: P('Life'), Underworld: P('Underworld') };
  const GROUPS = [
    { id: 'Exploration', icon: 'loc-all' },
    { id: 'Combat', icon: 'cat-weapons' },
    { id: 'Magic', icon: 'nav-magic' },
    { id: 'Crafting', icon: 'nav-crafting' },
    { id: 'Quests', icon: 'nav-quests' },
    { id: 'Life', icon: 'ui-gold' },
    { id: 'Underworld', icon: 'cat-keys' }
  ];
  // The table comes from the DLL with the counters (src/MilestoneTable.h), so Your Story
  // and this tab agree on every tier.
  let MILESTONES = [];
  function readTable(list) {
    const known = {};
    GROUPS.forEach(function (g) { known[g.id] = true; });
    return (Array.isArray(list) ? list : []).filter(function (m) {
      return m && known[m.group] && typeof m.title === 'string' && m.title && typeof m.counter === 'string' && m.counter &&
        typeof m.text === 'string' && Array.isArray(m.tiers) && m.tiers.length >= 1 && m.tiers.length <= 5 &&
        m.tiers.every(function (t, i) { return Number.isInteger(t) && t > 0 && (!i || t > m.tiers[i - 1]); });
    }).map(function (m) { return [m.group, m.title, m.counter, m.tiers.slice(), m.text]; });
  }
  const groupOf = {};
  GROUPS.forEach(function (g) { groupOf[g.id] = g; });
  let stats = null;   // normalised counter name -> value; null until the game answers
  let available = false;
  let reason = '';
  let group = 'All';

  function key(text) { return String(text || '').toLowerCase().replace(/[^a-z0-9]/g, ''); }
  function el(tag, cls, text) {
    const n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text !== undefined) DovahHubI18n.setText(n, text);
    return n;
  }
  function icon(id, cls) {
    const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
    svg.setAttribute('class', cls);
    svg.setAttribute('aria-hidden', 'true');
    const use = document.createElementNS('http://www.w3.org/2000/svg', 'use');
    use.setAttribute('href', '#' + id);
    svg.appendChild(use);
    return svg;
  }
  function count(n) { return Number(n).toLocaleString('en-US'); }

  // Each milestone with the game's value, or absent when the counter is not in this game.
  function evaluate() {
    const list = [];
    let missing = 0;
    MILESTONES.forEach(function (m) {
      const value = stats[key(m[2])];
      if (value === undefined) { missing++; return; }
      const tiers = m[3];
      const reached = tiers.filter(function (t) { return value >= t; }).length;
      const from = reached ? tiers[reached - 1] : 0;
      const next = reached < tiers.length ? tiers[reached] : null;
      list.push({ group: m[0], title: m[1], counter: m[2], tiers: tiers, text: m[4], value: value, reached: reached,
        next: next, progress: next === null ? 1 : (value - from) / (next - from) });
    });
    return { list: list, missing: missing };
  }

  function card(m) {
    const done = m.next === null;
    const box = el('div', 'wf-mile' + (m.reached ? ' is-earned' : '') + (done ? ' is-done' : ''));
    box.tabIndex = 0;
    box.dataset.meridianId = 'milestone-' + key(m.title);
    const head = el('div', 'wf-mile-head');
    head.appendChild(icon(groupOf[m.group].icon, 'wf-mile-icon'));
    const name = el('div');
    name.append(el('b', '', DovahHubI18n.join([N(m.title), m.reached ? ' ' + NUMERALS[m.reached - 1] : ''])),
      el('small', 'wf-mile-tier', done ? DovahHubI18n.message("s_39a923fe1214") : m.reached ? DovahHubI18n.message("s_6056eb7b919a", [m.reached, m.tiers.length]) : DovahHubI18n.message("s_8de95fd5b412")));
    head.appendChild(name);
    box.appendChild(head);
    box.appendChild(el('p', '', N(m.text)));
    const bar = el('div', 'wf-mile-bar');
    const fill = el('i');
    fill.style.width = Math.max(0, Math.min(100, m.progress * 100)).toFixed(1) + '%';
    bar.appendChild(fill);
    box.appendChild(bar);
    const nums = el('div', 'wf-mile-num');
    nums.append(el('span', '', count(m.value)), el('span', '', done ? DovahHubI18n.message("s_1f5a1abf2f08") : DovahHubI18n.message("s_ab46923ed35c", [NUMERALS[m.reached], count(m.next)])));
    box.appendChild(nums);
    return box;
  }

  function render() {
    const rail = $('milestones-rail');
    const grid = $('milestones-grid');
    const note = $('milestones-note');
    rail.replaceChildren();
    grid.replaceChildren();
    if (!stats || !available) {
      DovahHubI18n.setText($('milestones-title'), DovahHubI18n.message("s_e7bdefe8f85d"));
      DovahHubI18n.setText($('milestones-sub'), '');
      DovahHubI18n.setText(note, (stats ? (N(reason) || DovahHubI18n.message("s_e1fc51c0c5b7")) : DovahHubI18n.message("s_317c08677b8d")));
      note.hidden = false;
      return;
    }
    const result = evaluate();
    const tally = function (items) {
      return { got: items.reduce(function (s, m) { return s + m.reached; }, 0), of: items.reduce(function (s, m) { return s + m.tiers.length; }, 0) };
    };
    [{ id: 'All', icon: 'ui-star' }].concat(GROUPS).forEach(function (g) {
      const items = g.id === 'All' ? result.list : result.list.filter(function (m) { return m.group === g.id; });
      if (!items.length) return;
      const t = tally(items);
      const button = el('button', 'hearth-rail-item' + (group === g.id ? ' is-selected' : ''));
      button.type = 'button';
      button.dataset.meridianId = 'milestones-group-' + key(g.id);
      button.setAttribute('aria-pressed', group === g.id ? 'true' : 'false');
      button.appendChild(icon(g.icon, 'hearth-rail-item__icon'));
      const label = el('span');
      label.append(el('b', '', GROUP_NAMES[g.id] || g.id), el('small', '', t.got + ' / ' + t.of));
      button.appendChild(label);
      button.addEventListener('click', function () { group = g.id; render(); });
      rail.appendChild(button);
    });

    const shown = group === 'All' ? result.list : result.list.filter(function (m) { return m.group === group; });
    const t = tally(shown);
    DovahHubI18n.setText($('milestones-title'), DovahHubI18n.message("s_7388d66750e0", [t.got, t.of]));
    const open = shown.filter(function (m) { return m.next !== null; });
    const closest = open.sort(function (a, b) { return b.progress - a.progress; })[0];
    DovahHubI18n.setText($('milestones-sub'), (closest ? DovahHubI18n.message("s_96c8eb33bb40", [N(closest.title), NUMERALS[closest.reached], count(closest.next - closest.value)]) : DovahHubI18n.message("s_45f968c97688")));
    shown.slice().sort(function (a, b) { return (b.reached ? 1 : 0) - (a.reached ? 1 : 0); })
      .forEach(function (m) { grid.appendChild(card(m)); });
    DovahHubI18n.setText(note, (result.missing ? DovahHubI18n.message("s_8e2586f3c09e", [result.missing === 1 ? P('{0} milestone is', [result.missing]) : P('{0} milestones are', [result.missing]), result.missing === 1 ? DovahHubI18n.message("s_cc604445fc3f") : DovahHubI18n.message("s_688fcd370a5b")]) : ''));
    note.hidden = !result.missing;
  }

  // The Stats tab's snapshot feeds this too.
  const previous = window.dovahhubSetStats;
  window.dovahhubSetStats = function (payload) {
    if (typeof previous === 'function') previous(payload);
    available = !!payload && payload.available === true;
    reason = payload && typeof payload.reason === 'string' ? payload.reason : '';
    MILESTONES = readTable(payload && payload.milestones);
    stats = {};
    (payload && Array.isArray(payload.entries) ? payload.entries : []).forEach(function (s) {
      if (!s || typeof s.name !== 'string' || !Number.isInteger(s.value) || s.value < 0) return;
      stats[key(s.name)] = s.value;
    });
    if (!route.hidden) render();
  };
  window.dovahhubMilestonesEnter = function () {
    render();
    if (typeof window.dovahhubGetStats === 'function') window.dovahhubGetStats('');
  };
  window.dovahhubMilestonesReset = function () { stats = null; available = false; group = 'All'; };
}());
