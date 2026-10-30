/* Modules other SKSE plugins register with DovahHub (src/api/DovahHub_API.h). Each one with a tab
   gets a tab button in its group, a panel with its own index.html, css and js (read by native from
   the module's pageDir), and one object, window.dovahhubModule("<id>"), that talks to its DLL
   through native. Modules with settings get a section on the Settings tab. Also the Dovah suite
   table under Settings, Diagnostics. Runs after index.html's script, whose tab code it reuses. */
(function () {
  'use strict';
  const PREFIX = 'module-';
  const CALL_TIMEOUT_MS = 15000;
  // Replies come back to every page showing DovahHub (the game and any browser), so tokens carry
  // this page's own prefix.
  const pageToken = Math.random().toString(36).slice(2, 10);
  let nextCall = 1;
  const pending = new Map();
  const modules = new Map();
  let activeModuleRoute = '';
  let pendingRoute = '';

  function warn(text) {
    if (typeof window.wfTrace === 'function') window.wfTrace('modules: ' + text);
    else if (window.console) console.warn('[modules] ' + text);
  }

  function safe(fn, what, value) {
    try { fn(value); } catch (error) { warn(what + ': ' + (error && error.message ? error.message : error)); }
  }

  function slug(text) {
    return String(text || '').toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '') || 'group';
  }

  function makeApi(entry) {
    return Object.freeze({
      id: entry.id,
      get root() { return entry.body; },
      call: function (request, payload) {
        return new Promise(function (resolve) {
          if (typeof window.dovahhubModuleCall !== 'function') { resolve({ error: 'not in the game' }); return; }
          const token = pageToken + '-' + (nextCall++);
          const timer = setTimeout(function () { pending.delete(token); resolve({ error: 'no reply' }); }, CALL_TIMEOUT_MS);
          pending.set(token, { resolve: resolve, timer: timer });
          window.dovahhubModuleCall(JSON.stringify({ module: entry.id, request: String(request), payload: payload === undefined ? {} : payload, token: token }));
        });
      },
      onPush: function (fn) { if (typeof fn === 'function') entry.pushHandlers.push(fn); },
      onEvent: function (fn) { if (typeof fn === 'function') entry.eventHandlers.push(fn); }
    });
  }

  window.dovahhubModule = function (id) {
    const entry = modules.get(String(id || '').toLowerCase());
    return entry ? entry.api : null;
  };

  window.dovahhubModuleReply = function (token, reply) {
    const call = pending.get(String(token));
    if (!call) return;  // another page's, or timed out
    pending.delete(String(token));
    clearTimeout(call.timer);
    call.resolve(reply);
  };

  window.dovahhubModulePush = function (id, json) {
    const entry = modules.get(String(id));
    if (!entry) return;
    entry.pushHandlers.forEach(function (fn) { safe(fn, entry.id + ' push handler', json); });
  };

  function fire(route, event) {
    const entry = route && route.indexOf(PREFIX) === 0 ? modules.get(route.slice(PREFIX.length)) : null;
    if (!entry) return;
    entry.eventHandlers.forEach(function (fn) { safe(fn, entry.id + ' ' + event + ' handler', event); });
  }

  // index.html's route switch calls this after every tab change.
  window.dovahhubModulesRouteChanged = function (route) {
    if (activeModuleRoute && activeModuleRoute !== route) fire(activeModuleRoute, 'tabHidden');
    const next = route && route.indexOf(PREFIX) === 0 ? route : '';
    if (next && next !== activeModuleRoute) fire(next, 'tabShown');
    activeModuleRoute = next;
    if (route !== pendingRoute) pendingRoute = '';
  };

  // Native's OpenTab: a core route or "module-<id>". A module tab still loading opens when it's in.
  window.dovahhubShowTab = function (route) {
    const tab = document.querySelector('.hearth-route-tab[data-route="' + CSS.escape(String(route)) + '"]');
    if (!tab || tab.hidden || tab.classList.contains('wf-module-off')) {
      if (String(route).indexOf(PREFIX) === 0) pendingRoute = String(route);
      return;
    }
    if (!tab.classList.contains('is-active')) tab.click();
    if (typeof applyNavGroup === 'function') applyNavGroup();
  };
  window.dovahhubPendingModuleRoute = function (route) { pendingRoute = String(route || ''); };

  // The page shows on open and hides on close; module pages see that as their tab shown or hidden.
  const opening = window.dovahhubOpening;
  window.dovahhubOpening = function (screen) {
    if (typeof opening === 'function') opening(screen);
    if (activeModuleRoute) fire(activeModuleRoute, 'tabShown');
  };
  const closed = window.dovahhubClosed;
  window.dovahhubClosed = function () {
    if (typeof closed === 'function') closed();
    if (activeModuleRoute) fire(activeModuleRoute, 'tabHidden');
  };

  // ---- tabs and panels ----
  function groupKey(info) {
    if (info.coreGroup) return info.group;
    const key = 'mod-' + slug(info.group);
    let button = document.querySelector('.wf-nav-group[data-group="' + CSS.escape(key) + '"]');
    if (!button) {
      button = document.createElement('button');
      button.type = 'button';
      button.className = 'wf-nav-group';
      button.dataset.group = key;
      button.textContent = info.group;
      // New groups go after Collections, before Settings, in the order they first appear.
      const settings = document.querySelector('.wf-nav-group[data-group="settings"]');
      settings.parentNode.insertBefore(button, settings);
      if (typeof navGroupButtons !== 'undefined') navGroupButtons.splice(navGroupButtons.indexOf(settings), 0, button);
      button.addEventListener('click', function () { navGroupClicked(button); });
    }
    return key;
  }

  function buildTab(entry) {
    const info = entry.info;
    const group = groupKey(info);
    const route = PREFIX + entry.id;
    const tab = document.createElement('button');
    tab.type = 'button';
    tab.className = 'hearth-route-tab';
    tab.dataset.group = group;
    tab.dataset.route = route;
    tab.dataset.module = entry.id;
    tab.setAttribute('role', 'tab');
    tab.setAttribute('aria-selected', 'false');
    tab.innerHTML = '<svg class="hearth-route-tab__icon" aria-hidden="true"><use href="#nav-mods"/></svg><span></span>';
    tab.querySelector('span').textContent = info.tab;
    // After the group's last tab (a new group's first goes before Settings' tabs).
    const routes = document.querySelector('.hearth-routes');
    const inGroup = Array.from(routes.querySelectorAll('.hearth-route-tab[data-group="' + CSS.escape(group) + '"]'));
    const after = inGroup[inGroup.length - 1];
    if (after) after.after(tab);
    else routes.insertBefore(tab, routes.querySelector('.hearth-route-tab[data-group="settings"]'));
    tab.addEventListener('click', function () { routeTabClicked(tab); });
    if (typeof navTabs !== 'undefined') {
      navTabs.length = 0;
      Array.prototype.push.apply(navTabs, routes.querySelectorAll('.hearth-route-tab[data-route]'));
    }

    const panel = document.createElement('section');
    panel.className = 'hearth-route';
    panel.dataset.routePanel = route;
    panel.setAttribute('aria-label', info.tab);
    panel.hidden = true;
    panel.innerHTML = '<div class="hearth-workspace hearth-workspace--module"><section class="hearth-panel wf-module-panel"><div class="wf-module-body"><p class="hearth-detail-note">Loading…</p></div></section></div>';
    document.querySelector('.hearth-routes-content').appendChild(panel);
    entry.tab = tab;
    entry.panel = panel;
    entry.body = panel.querySelector('.wf-module-body');
    if (typeof window.dovahhubModuleFiles === 'function') window.dovahhubModuleFiles(JSON.stringify({ module: entry.id }));
    else entry.body.innerHTML = '<p class="hearth-detail-note">This tab’s page is loaded in the game.</p>';
  }

  function removeEntry(entry) {
    if (entry.tab) {
      if (entry.tab.classList.contains('is-active')) document.querySelector('.hearth-route-tab[data-route="people"]').click();
      entry.tab.remove();
      if (typeof navTabs !== 'undefined') {
        const at = navTabs.indexOf(entry.tab);
        if (at >= 0) navTabs.splice(at, 1);
      }
    }
    if (entry.panel) entry.panel.remove();
    document.querySelectorAll('[data-module-files="' + CSS.escape(entry.id) + '"]').forEach(function (node) { node.remove(); });
    modules.delete(entry.id);
  }

  // A module's index.html is the panel's content: a whole document gives its body. Scripts in it
  // don't run; the module's .js files do.
  function pageBody(html) {
    const text = String(html || '');
    const doc = new DOMParser().parseFromString(/<body[\s>]/i.test(text) ? text : '<body>' + text + '</body>', 'text/html');
    doc.querySelectorAll('script').forEach(function (node) { node.remove(); });
    return doc.body.innerHTML;
  }

  window.dovahhubModuleFilesLoaded = function (id, files) {
    const entry = modules.get(String(id));
    if (!entry || entry.loaded || !entry.body) return;
    entry.loaded = true;
    if (!files || files.error) warn(entry.id + ': ' + (files && files.error ? files.error : 'no files'));
    entry.body.innerHTML = files && files.html ? pageBody(files.html) :
      '<p class="hearth-detail-note">This tab’s page wasn’t found (' + (entry.info.pageDir || '') + 'index.html).</p>';
    (files && Array.isArray(files.css) ? files.css : []).forEach(function (file) {
      const style = document.createElement('style');
      style.dataset.moduleFiles = entry.id;
      style.textContent = String(file.text || '');
      document.head.appendChild(style);
    });
    (files && Array.isArray(files.js) ? files.js : []).forEach(function (file) {
      const script = document.createElement('script');
      script.dataset.moduleFiles = entry.id;
      script.textContent = String(file.text || '') + '\n//# sourceURL=dovahhub-modules/' + entry.id + '/' + String(file.name || 'module.js');
      document.head.appendChild(script);
    });
    if (activeModuleRoute === PREFIX + entry.id) fire(activeModuleRoute, 'tabShown');
    if (pendingRoute === PREFIX + entry.id) window.dovahhubShowTab(pendingRoute);
  };

  // index.html's applyModules passes native's list here before it gates tabs.
  window.dovahhubApplyRegisteredModules = function (list) {
    if (!Array.isArray(list)) return;
    const seen = new Set();
    list.forEach(function (info) {
      if (!info || typeof info.id !== 'string' || !info.id) return;
      seen.add(info.id);
      let entry = modules.get(info.id);
      if (!entry) {
        entry = { id: info.id, info: info, tab: null, panel: null, body: null, loaded: false, pushHandlers: [], eventHandlers: [], controls: {} };
        entry.api = makeApi(entry);
        modules.set(info.id, entry);
      }
      entry.info = info;
      if (info.tab && !entry.tab) buildTab(entry);
    });
    modules.forEach(function (entry, id) { if (!seen.has(id)) removeEntry(entry); });
    renderSettings();
    if (typeof applyNavGroup === 'function') applyNavGroup();
    if (pendingRoute) window.dovahhubShowTab(pendingRoute);
  };

  // ---- module settings on the Settings tab ----
  const settingsHost = document.getElementById('module-settings');

  function settingRow(entry, setting) {
    const row = document.createElement('div');
    row.className = 'hearth-setting-row';
    const label = document.createElement('div');
    label.className = 'hearth-setting-label';
    const name = document.createElement('b');
    name.textContent = String(setting.label || setting.key);
    label.appendChild(name);
    if (setting.note) {
      const note = document.createElement('small');
      note.textContent = String(setting.note);
      label.appendChild(note);
    }
    row.appendChild(label);
    const key = String(setting.key);
    const send = function (value) {
      entry.api.call('setting', { key: key, value: value }).then(function (reply) {
        if (reply && reply.error) warn(entry.id + ' setting ' + key + ': ' + reply.error);
      });
    };
    let control;
    if (setting.type === 'toggle') {
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'wf-check wf-check--solo';
      button.setAttribute('role', 'checkbox');
      button.setAttribute('aria-label', name.textContent);
      button.addEventListener('click', function () {
        const on = button.getAttribute('aria-checked') !== 'true';
        button.setAttribute('aria-checked', on ? 'true' : 'false');
        send(on);
      });
      control = { el: button, set: function (value) { button.setAttribute('aria-checked', value === true ? 'true' : 'false'); } };
    } else if (setting.type === 'choice' || setting.type === 'range') {
      // A range is a drop-down of its steps, so the controller's A then left/right works as on
      // DovahHub's own settings.
      const select = document.createElement('select');
      select.className = 'hearth-select';
      select.setAttribute('aria-label', name.textContent);
      const options = [];
      if (setting.type === 'choice') {
        (Array.isArray(setting.options) ? setting.options : []).forEach(function (option) {
          options.push(typeof option === 'object' && option ? { value: option.value, label: option.label || String(option.value) } : { value: option, label: String(option) });
        });
      } else {
        const min = Number(setting.min), max = Number(setting.max), step = Number(setting.step) > 0 ? Number(setting.step) : 1;
        if (Number.isFinite(min) && Number.isFinite(max) && max >= min) {
          for (let i = 0, value = min; value <= max + 1e-9 && i < 201; i += 1, value = min + i * step) {
            const rounded = Math.round(value * 1000) / 1000;
            options.push({ value: rounded, label: String(rounded) + (setting.unit ? ' ' + setting.unit : '') });
          }
        }
      }
      options.forEach(function (option, index) {
        const element = document.createElement('option');
        element.value = String(index);
        element.textContent = option.label;
        select.appendChild(element);
      });
      select.addEventListener('change', function () {
        const option = options[Number(select.value)];
        if (option) send(option.value);
      });
      control = { el: select, set: function (value) {
        let best = -1;
        options.forEach(function (option, index) {
          if (option.value === value || (typeof value === 'number' && typeof option.value === 'number' &&
            (best < 0 || Math.abs(option.value - value) < Math.abs(options[best].value - value)))) best = index;
        });
        if (best >= 0) select.value = String(best);
      } };
    } else {
      const input = document.createElement('input');
      input.type = 'text';
      input.className = 'wf-module-text';
      input.maxLength = Number(setting.max) > 0 ? Number(setting.max) : 120;
      input.setAttribute('aria-label', name.textContent);
      input.addEventListener('change', function () { send(input.value); });
      control = { el: input, set: function (value) { input.value = value === undefined || value === null ? '' : String(value); } };
    }
    row.appendChild(control.el);
    if (setting.value !== undefined) control.set(setting.value);
    entry.controls[key] = control;
    return row;
  }

  // Rebuilt only when a module or its schema changes: every settings send passes the list again,
  // and a rebuild would show the schema's values over the ones the module sent.
  let renderedSettings = '';
  function renderSettings() {
    if (!settingsHost) return;
    const key = JSON.stringify(Array.from(modules.values()).map(function (entry) { return [entry.id, entry.info.settings || null]; }));
    if (key === renderedSettings) return;
    renderedSettings = key;
    settingsHost.replaceChildren();
    modules.forEach(function (entry) {
      const schema = entry.info.settings;
      entry.controls = {};
      if (!schema || !Array.isArray(schema.settings) || !schema.settings.length) return;
      const kicker = document.createElement('div');
      kicker.className = 'hearth-detail-kicker';
      kicker.textContent = String(schema.title || entry.info.tab || entry.id);
      settingsHost.appendChild(kicker);
      schema.settings.forEach(function (setting) {
        if (setting && typeof setting.key === 'string' && setting.key) settingsHost.appendChild(settingRow(entry, setting));
      });
      const rule = document.createElement('div');
      rule.className = 'hearth-rule';
      settingsHost.appendChild(rule);
    });
    if (typeof activeRoute === 'function' && activeRoute() === 'settings') window.dovahhubModuleSettingsEnter();
  }

  // Opening Settings asks each module for its current values.
  window.dovahhubModuleSettingsEnter = function () {
    modules.forEach(function (entry) {
      if (!entry.info.settings) return;
      entry.api.call('settings', {}).then(function (values) {
        if (!values || typeof values !== 'object' || values.error) return;
        Object.keys(values).forEach(function (key) {
          if (entry.controls[key]) entry.controls[key].set(values[key]);
        });
      });
    });
  };

  // ---- Settings, Diagnostics: the Dovah suite ----
  const suiteRows = document.getElementById('suite-rows');
  window.dovahhubShowSuite = function (rows) {
    if (!suiteRows || !Array.isArray(rows)) return;
    suiteRows.replaceChildren();
    rows.forEach(function (row) {
      if (!row || typeof row.name !== 'string') return;
      const tr = document.createElement('tr');
      const status = String(row.status || '');
      tr.className = status === 'not installed' ? 'is-absent' : status.indexOf('no API') === 0 ? 'is-warning' : 'is-present';
      if (!row.suite) tr.classList.add('is-other');
      [row.name, row.version || '—', status].forEach(function (text, index) {
        const td = document.createElement(index === 0 ? 'th' : 'td');
        if (index === 0) td.scope = 'row';
        td.textContent = String(text);
        if (index === 0 && row.dll) td.title = row.dll;
        tr.appendChild(td);
      });
      suiteRows.appendChild(tr);
    });
  };
})();
