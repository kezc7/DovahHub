/* Modules other SKSE plugins register with DovahHub (src/api/DovahHub_API.h). Each one with a tab
   gets a tab button under Integrations, a panel with its own index.html, css and js (read by native from
   the module's pageDir), and one object, window.dovahhubModule("<id>"), that talks to its DLL
   through native. Modules with settings get a section on the Settings tab, and modules that call
   AddSection a block on Companions, Character or Bestiary. Also the Dovah suite table under Settings,
   Diagnostics. Runs after index.html's script, whose tab code it reuses. */
(function () {
  'use strict';
  const PREFIX = 'module-';
  const GROUP = 'integrations';
  const CALL_TIMEOUT_MS = 15000;
  // Replies come back to every page showing DovahHub (the game and any browser), so tokens carry
  // this page's own prefix.
  const pageToken = Math.random().toString(36).slice(2, 10);
  let nextCall = 1;
  const pending = new Map();
  const modules = new Map();
  let activeModuleRoute = '';
  let rememberedIntegration = '';
  window.dovahhubRememberIntegration = function (route) {
    rememberedIntegration = String(route || '');
    const tab = document.querySelector('.hearth-route-tab[data-route="' + CSS.escape(rememberedIntegration) + '"]');
    if (tab && typeof navLastTab !== 'undefined') navLastTab.integrations = tab;
  };
  let pendingRoute = '';

  function warn(text) {
    if (typeof window.wfTrace === 'function') window.wfTrace('modules: ' + text);
    else if (window.console) console.warn('[modules] ' + text);
  }

  function safe(fn, what, value) {
    try { fn(value); } catch (error) { warn(what + ': ' + (error && error.message ? error.message : error)); }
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
      onEvent: function (fn) { if (typeof fn === 'function') entry.eventHandlers.push(fn); },
      confirm: confirmBox,
      // previewActor(frame, refId, {yawDegrees, onStatus}): one nearby actor on the shared native surface.
      // Returns a disposer; call it before redrawing the frame or leaving the tab. onStatus receives
      // "Ready" or "Failed"; keep a fallback image until Ready. No change to the live actor.
      previewActor: function (frame, refId, options) {
        return window.dovahhubPreviewActor(entry.panel, frame, refId, options);
      },
      // DHUB-51 (DovahHub 0.97.7): previews the module asks for, as DovahHub_API.h's RequestPreview describes.
      // requestPreview(json) -> Promise of {handle, result}: result "Ok", or why not ("Refused" past a limit...).
      requestPreview: function (spec) {
        return window.dovahhubModuleRequestPreview(entry.id, spec);
      },
      // showPreview(frame, handle, {yawDegrees, onStatus, head}) -> a disposer, as previewActor. Turns with a drag,
      // the wheel, the right stick and the triggers.
      showPreview: function (frame, handle, options) {
        const o = Object.assign({}, options || {}, { module: entry.id });
        return window.dovahhubPreviewModule(entry.panel, frame, handle, o);
      },
      // capturePreview(handle, {width, height}) -> Promise of {status: "saved", path} or {status: "failed", reason}. The
      // preview must be showing; the picture is the frame's centre, never scaled up. DHUB-240 (DovahHub 0.99.48, API 1.1:
      // a module that registered with apiMinor = kApiMinor, or "apiMinor": 1 in module.json): the picture is saved outside the page
      // folder, and path ("modules/<id>/<ticket>.png") is shown with showPicture, not as an <img src>. API 1.0: path is
      // "modules/<id>/captures/<ticket>.png" in the page folder, which works as an <img src> as before.
      capturePreview: function (handle, size) {
        return window.dovahhubModuleCapturePreview(handle, size);
      },
      // DHUB-240 (DovahHub 0.99.48): showPicture(element, path[, onMissing]) puts a capture in an <img> (or SVG <image>)
      // once DovahHub has read it, unless the element was given another picture meanwhile; loadPicture(path) -> Promise
      // of a URL, or null when there's no such picture. Either path form works: a page-folder path that DovahHub can't
      // find in its pictures folder is tried as it is (an API 1.0 capture still in the page folder).
      showPicture: function (element, path, onMissing) { showModulePicture(element, path, onMissing); },
      loadPicture: function (path) { return loadModulePicture(path); },
      // DHUB-81 (DovahHub 0.98.5): itemIcon(element, formKey, className) puts the item's icon in element, from the
      // icons DovahHub's own lists use (by its Inventory category and kind). A plain placeholder shows at once, and
      // stays when DovahHub has no icon for it (no such item, or outside the game). Promise of true when it found one.
      itemIcon: function (element, formKey, className) {
        return itemIconInto(element, formKey, className);
      },
      // DHUB-236 (DovahHub 0.99.44): the prompt bar while this module's tab is open. setPrompts([{pad, key, text, run}]):
      // pad is a control name ('south', 'west', 'north', 'east', 'leftTrigger', 'rightTrigger', 'back', 'start',
      // 'leftThumb', 'rightThumb', 'dpadUp'...), a list of them (shown "LT / RT"), or null for none in the pad form; key
      // is the keyboard form's text ('E', 'Esc', '← / →'), or null. text is shown as it is (in your own language). run,
      // a function, makes the prompt clickable, and pressing its pad button on your tab runs it instead of what DovahHub
      // would do with that button (A, X, Y, the triggers, View, Menu, the sticks' clicks; B too, so B can close your own
      // dialog before DovahHub). LB and RB always stay DovahHub's tab switch. keys: KeyboardEvent.key values that run it
      // from the keyboard ('Escape', 'e'); a one-letter key does without. DovahHub adds B Close and LB / RB Switch tab
      // (Esc Close on the keyboard) when your list has none. setPrompts(null) gives the bar back to DovahHub.
      setPrompts: function (list) { setModulePrompts(entry, list); },
      // DHUB-237 (DovahHub 0.99.44): capture mode, for a module reading the next button or key itself (DovahPad's binding
      // capture). capture({onButton, onKey, onEnd, prompts}) -> {end()}. While it runs DovahHub acts on no press: every pad
      // button reaches onButton({control, phase: 'press'|'release'}), B included, and every key onKey({code, key, dik,
      // phase}). It ends when you call end() (onEnd('done')), when B is held for two seconds (onEnd('held')), on Escape
      // (onEnd('escape')), or when the tab changes, DovahHub closes or another capture starts (onEnd('closed')). prompts,
      // as setPrompts, show while it runs (the default: hold B, Stop).
      capture: function (options) { return startModuleCapture(entry, options); }
    });
  }

  // ---- DHUB-240: mod.showPicture and mod.loadPicture, a module's captures through DovahHub's picture request
  // (window.DovahHubPictures, index.html). A path DovahHub won't read (an API 1.0 capture, still in the page folder) is
  // used as it is: mod:// serves the page folder. ----
  const MODULE_PICTURE_PATH = /^modules\/[a-z0-9_-]{1,32}\/(captures\/)?[A-Za-z0-9._-]+$/;
  function loadModulePicture(path) {
    const clean = String(path || '').split('?')[0];
    return new Promise(function (resolve) {
      if (!MODULE_PICTURE_PATH.test(clean)) { resolve(null); return; }
      const pictures = window.DovahHubPictures;
      const asItIs = function () { resolve(clean.indexOf('/captures/') > 0 ? clean : null); };
      if (!pictures || typeof pictures.load !== 'function') { asItIs(); return; }
      pictures.load(clean, function (url) { if (url) resolve(url); else asItIs(); });
    });
  }
  function showModulePicture(element, path, onMissing) {
    if (!element) return;
    const clean = String(path || '').split('?')[0];
    element.dataset.modulePictureFor = clean;
    loadModulePicture(clean).then(function (url) {
      if (element.dataset.modulePictureFor !== clean) return;
      if (!url) { if (typeof onMissing === 'function') onMissing(); return; }
      if (element.tagName.toLowerCase() === 'image') element.setAttribute('href', url);
      else element.src = url;
    });
  }

  // ---- mod.itemIcon: one native read per form key for the page's life, asked in batches (a list asking for many
  // icons at once is one call). ----
  const ITEM_KEY = /^[^|\\/:*?"<>]{1,100}\|(0x)?[0-9A-Fa-f]{1,8}$/;
  const itemIconCache = new Map();  // key -> Promise of {found, category, subtype}
  const itemIconAsks = new Map();   // token -> {resolvers, timer}
  let itemIconBatch = null, itemIconNext = 0;
  function flushItemIcons() {
    const batch = itemIconBatch;
    itemIconBatch = null;
    const keys = Array.from(batch.keys());
    for (let i = 0; i < keys.length; i += 200) {
      const part = new Map(keys.slice(i, i + 200).map(function (key) { return [key, batch.get(key)]; }));
      const token = 'ii-' + pageToken + '-' + (++itemIconNext);
      const timer = setTimeout(function () {
        itemIconAsks.delete(token);
        part.forEach(function (resolve, key) { itemIconCache.delete(key); resolve({ found: false }); });  // asked again next time
      }, CALL_TIMEOUT_MS);
      itemIconAsks.set(token, { part: part, timer: timer });
      window.dovahhubItemIcon(JSON.stringify({ token: token, keys: Array.from(part.keys()) }));
    }
  }
  function itemIconInfo(key) {
    if (typeof key !== 'string' || !ITEM_KEY.test(key)) return Promise.resolve({ found: false });
    if (itemIconCache.has(key)) return itemIconCache.get(key);
    const promise = new Promise(function (resolve) {
      if (typeof window.dovahhubItemIcon !== 'function') { resolve({ found: false }); return; }
      if (!itemIconBatch) { itemIconBatch = new Map(); setTimeout(flushItemIcons, 0); }
      itemIconBatch.set(key, resolve);
    });
    itemIconCache.set(key, promise);
    return promise;
  }
  window.dovahhubItemIconReply = function (token, rows) {
    const ask = itemIconAsks.get(token);
    if (!ask) return;
    itemIconAsks.delete(token);
    clearTimeout(ask.timer);
    const byKey = new Map((Array.isArray(rows) ? rows : []).filter(function (r) { return r && typeof r.key === 'string'; }).map(function (r) { return [r.key, r]; }));
    ask.part.forEach(function (resolve, key) {
      const row = byKey.get(key);
      resolve(row && row.found ? { found: true, category: String(row.category || ''), subtype: String(row.subtype || '') } : { found: false });
    });
  };
  function itemIconInto(element, formKey, className) {
    if (!element || typeof window.dovahhubItemIconSvg !== 'function') return Promise.resolve(false);
    const draw = function (info) {
      element.replaceChildren(window.dovahhubItemIconSvg(info, className));
      element.dataset.itemKey = String(formKey);
    };
    draw({ found: false });
    return itemIconInfo(formKey).then(function (info) {
      // A newer call for another item owns the element now.
      if (element.dataset.itemKey !== String(formKey)) return false;
      draw(info);
      return !!info.found;
    });
  }

  // mod.confirm({text, yes, no, danger}): a Promise of true (yes) or false (no, B, or another confirm
  // taking its place). DovahHub's own question box; the controller stays inside it and starts on the
  // safe button, since window.confirm doesn't work with a pad.
  let openConfirm = null;
  // DovahHub's own pages use it too: window.confirm shows nothing in the game's web view.
  window.dovahhubConfirm = function (options) { return confirmBox(options); };
  function confirmBox(options) {
    const settings = options && typeof options === 'object' ? options : { text: options };
    if (openConfirm) openConfirm(false);
    return new Promise(function (resolve) {
      const before = document.querySelector('[data-meridian-focused]') || document.activeElement;
      const overlay = document.createElement('div');
      overlay.className = 'wf-game-question wf-module-confirm';
      overlay.setAttribute('role', 'alertdialog');
      overlay.setAttribute('aria-modal', 'true');
      const box = document.createElement('div');
      box.className = 'wf-game-question__box';
      const text = document.createElement('p');
      DovahHubI18n.setText(text, (settings.text || DovahHubI18n.ui('Are you sure?')));
      const buttons = document.createElement('div');
      buttons.className = 'wf-game-question__buttons';
      const yes = document.createElement('button');
      yes.type = 'button';
      yes.className = 'hearth-proof-button' + (settings.danger ? ' hearth-proof-button--danger' : '');
      DovahHubI18n.setText(yes, (settings.yes || DovahHubI18n.ui('Yes')));
      const no = document.createElement('button');
      no.type = 'button';
      no.className = 'hearth-proof-button';
      DovahHubI18n.setText(no, (settings.no || DovahHubI18n.ui('Cancel')));
      buttons.appendChild(yes);
      // A third answer between Yes and Cancel, when asked for: the promise resolves with 'other'.
      let other = null;
      if (settings.other) {
        other = document.createElement('button');
        other.type = 'button';
        other.className = 'hearth-proof-button';
        DovahHubI18n.setText(other, settings.other);
        buttons.appendChild(other);
      }
      buttons.appendChild(no);
      box.append(text, buttons);
      overlay.appendChild(box);
      document.body.appendChild(overlay);
      let dispose = null;
      let done = function (answer) {  // DHUB-181: let: wrapped below to stop its key listener
        if (openConfirm !== done) return;
        openConfirm = null;
        if (dispose) dispose();
        overlay.remove();
        if (before && typeof before.focus === 'function' && document.contains(before)) before.focus();
        resolve(answer);
      };
      openConfirm = done;
      // DHUB-181: Escape is Cancel, as B is. DHUB-194: as the top overlay; closing DovahHub cancels it too.
      const pop = window.DovahHubOverlays ? window.DovahHubOverlays.push({ name: 'module confirm', close: function () { done(false); }, closeOnHubClose: true }) : function () {};
      const answered = done;
      done = function (answer) { pop(); answered(answer); };
      openConfirm = done;
      yes.addEventListener('click', function () { done(true); });
      no.addEventListener('click', function () { done(false); });
      if (other) other.addEventListener('click', function () { done('other'); });
      if (window.MeridianInput && typeof window.MeridianInput.attachNavigation === 'function') {
        dispose = window.MeridianInput.attachNavigation({ root: overlay, initialFocus: no, onBack: function () { done(false); return true; } });
      }
      no.focus();
    });
  }

  // DHUB-181: a close answers an open confirm box with Cancel.
  window.dovahhubCancelModuleConfirm = function () { if (openConfirm) openConfirm(false); };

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

  // A module's tab title, for Your Story's rows of its moments.
  // A module's keepsake on the Library's Keepsakes shelf (AddLibraryEntry): its tab opens, and it hears
  // "libraryOpen" with the entry's key, to show the entry there.
  window.dovahhubOpenModuleEntry = function (id, key) {
    const entry = modules.get(String(id));
    if (!entry || !entry.api) return false;
    if (entry.tab) entry.tab.click();
    entry.api.call('libraryOpen', { key: String(key), language: DovahHubI18n.getLanguage() });
    return true;
  };

  window.dovahhubModuleTitle = function (id) {
    const entry = modules.get(String(id || ''));
    return entry ? String(entry.info.tab || (entry.info.settings && entry.info.settings.title) || entry.id) : '';
  };

  window.dovahhubModulePush = function (id, json) {
    // DHUB-97: {"mapLayerChanged":"horses"}: the module's map pins moved; the Map asks again.
    if (json && typeof json === 'object' && typeof json.mapLayerChanged === 'string' && window.dovahhubAtlasLayerChanged) window.dovahhubAtlasLayerChanged(String(id), json.mapLayerChanged);
    const entry = modules.get(String(id));
    if (!entry) return;
    entry.pushHandlers.forEach(function (fn) { safe(fn, entry.id + ' push handler', json); });
  };

  function fire(route, event) {
    const entry = route && route.indexOf(PREFIX) === 0 ? modules.get(route.slice(PREFIX.length)) : null;
    if (!entry) return;
    entry.eventHandlers.forEach(function (fn) { safe(fn, entry.id + ' ' + event + ' handler', event); });
  }

  // DHUB-139: a module's tab is only "shown" while the Hub is on screen. Native says dovahhubClosed at every page load
  // while it's closed (the first, and each time the host loads the page again), so the last tab put back then is told
  // nothing; the next open tells it tabShown. A page with no native (the web page, tests) is on screen.
  let onScreen = true;

  // index.html's route switch calls this after every tab change.
  window.dovahhubModulesRouteChanged = function (route) {
    // DHUB-237: a capture belongs to its tab.
    if (activeCapture && PREFIX + activeCapture.entry.id !== route) activeCapture.finish('closed');
    if (onScreen && activeModuleRoute && activeModuleRoute !== route) fire(activeModuleRoute, 'tabHidden');
    const next = route && route.indexOf(PREFIX) === 0 ? route : '';
    if (onScreen && next && next !== activeModuleRoute) fire(next, 'tabShown');
    activeModuleRoute = next;
    if (route === pendingRoute) pendingRoute = '';
  };

  // Native's OpenTab: a core route or "module-<id>". A module tab still loading opens when it's in.
  window.dovahhubShowTab = function (route) {
    const tab = document.querySelector('.hearth-route-tab[data-route="' + CSS.escape(String(route)) + '"]');
    if (!tab || tab.hidden || tab.classList.contains('wf-module-off')) {
      if (String(route).indexOf(PREFIX) === 0) pendingRoute = String(route);
      return;
    }
    pendingRoute = '';
    if (!tab.classList.contains('is-active')) tab.click();
    if (typeof applyNavGroup === 'function') applyNavGroup();
  };
  window.dovahhubPendingModuleRoute = function (route) { pendingRoute = String(route || ''); };
  window.dovahhubCancelPendingModuleRoute = function () { pendingRoute = ''; };

  // The page shows on open and hides on close; module pages see that as their tab shown or hidden.
  const opening = window.dovahhubOpening;
  window.dovahhubOpening = function (screen) {
    onScreen = true;
    if (typeof opening === 'function') opening(screen);
    if (activeModuleRoute) fire(activeModuleRoute, 'tabShown');
  };
  const closed = window.dovahhubClosed;
  window.dovahhubClosed = function () {
    const was = onScreen;
    onScreen = false;
    if (activeCapture) activeCapture.finish('closed');  // DHUB-237
    // API review L12: the add-on still hears tabHidden if a step of the page's own close throws.
    try {
      if (typeof closed === 'function') closed();
    } finally {
      if (was && activeModuleRoute) fire(activeModuleRoute, 'tabHidden');
    }
  };

  // ---- tabs and panels ----
  // Every module with a page or with settings has its own Integrations tab. A settings-only module
  // (DovahMenu) gets one named after its settings that shows them straight away; one whose page is
  // DovahHub's own tab (DovahWheel's wheels) gets the Settings button on that tab instead.
  const HOSTED = { wheel: 'wheels' };
  // DHUB-213 (merge cut 1): a feature built into DovahHub registers as a module like any other, but its tab sits in its
  // own group, after that group's tabs, with its own icon (DHUB-210's design): Damage at the end of Journey, and (DHUB-215)
  // Herald at the end of Character.
  const BUILT_IN = { damage: { group: 'journey', icon: '#st-weapon' }, heraldry: { group: 'character', icon: '#loc-shield' } };
  function tabTitle(entry) {
    if (entry.info.tab) return String(entry.info.tab);
    return hasSettings(entry) ? String(entry.info.settings.title || entry.id) : '';
  }

  function buildTab(entry) {
    const info = entry.info;
    const title = tabTitle(entry);
    const route = PREFIX + entry.id;
    const tab = document.createElement('button');
    tab.type = 'button';
    tab.className = 'hearth-route-tab';
    const builtIn = BUILT_IN[entry.id];
    tab.dataset.group = builtIn ? builtIn.group : GROUP;
    tab.dataset.route = route;
    tab.dataset.module = entry.id;
    tab.setAttribute('role', 'tab');
    tab.setAttribute('aria-selected', 'false');
    DovahHubI18n.setHTML(tab, "<svg class=\"hearth-route-tab__icon\" aria-hidden=\"true\"><use href=\"#nav-mods\"/></svg><span></span>");
    if (builtIn) tab.querySelector('use').setAttribute('href', builtIn.icon);
    DovahHubI18n.setText(tab.querySelector('span'), builtIn ? DovahHubI18n.ui(title) : title);
    const routes = document.querySelector('.hearth-routes');
    if (builtIn) {
      const own = routes.querySelectorAll('.hearth-route-tab[data-group="' + builtIn.group + '"]');
      const last = own[own.length - 1];
      routes.insertBefore(tab, last ? last.nextSibling : routes.querySelector('.hearth-route-tab[data-group="settings"]'));
    }
    // In title order, so the tabs don't move with the order the plugins happen to load in; before
    // Settings' tabs.
    const order = title.toLowerCase();
    const next = Array.from(routes.querySelectorAll('.hearth-route-tab[data-group="' + GROUP + '"]')).find(function (other) {
      return other.textContent.toLowerCase() > order;
    });
    if (!builtIn) routes.insertBefore(tab, next || routes.querySelector('.hearth-route-tab[data-group="settings"]'));
    tab.addEventListener('click', function () { routeTabClicked(tab); });
    if (typeof navTabs !== 'undefined') {
      navTabs.length = 0;
      Array.prototype.push.apply(navTabs, routes.querySelectorAll('.hearth-route-tab[data-route]'));
    }

    const panel = document.createElement('section');
    panel.className = 'hearth-route';
    panel.dataset.routePanel = route;
    DovahHubI18n.setAttribute(panel, 'aria-label', title);
    panel.hidden = true;
    // A module with settings gets a cog at the panel's top right: its settings show in place of its page.
    DovahHubI18n.setHTML(panel, ((("<div class=\"hearth-workspace hearth-workspace--module\"><section class=\"hearth-panel wf-module-panel\">" + "<button type=\"button\" class=\"hearth-proof-button wf-module-cog\" aria-pressed=\"false\" hidden><svg aria-hidden=\"true\"><use href=\"#nav-settings\"/></svg><span><span data-i18n=\"s_c7f73bb54d92\">Settings</span></span></button>") + "<div class=\"wf-module-body\"><p class=\"hearth-detail-note\"><span data-i18n=\"s_33ce417454bf\">Loading…</span></p></div>") + "<div class=\"wf-module-settings\" hidden></div></section></div>"));
    document.querySelector('.hearth-routes-content').appendChild(panel);
    entry.tab = tab;
    if (!builtIn && rememberedIntegration === route && typeof navLastTab !== 'undefined') navLastTab.integrations = tab;
    entry.panel = panel;
    entry.body = panel.querySelector('.wf-module-body');
    entry.settingsBox = panel.querySelector('.wf-module-settings');
    entry.cog = panel.querySelector('.wf-module-cog');
    entry.cog.addEventListener('click', function () { showModuleSettings(entry, entry.settingsBox.hidden); });
    entry.settingsOnly = !info.tab;
    if (entry.settingsOnly) {
      // Nothing but settings: they are the page, with no button to reach them.
      entry.loaded = true;
      entry.body.hidden = true;
      entry.settingsBox.hidden = false;
      tab.addEventListener('click', function () { askSettingValues(entry); });
    } else if (typeof window.dovahhubModuleFiles === 'function') window.dovahhubModuleFiles(JSON.stringify({ module: entry.id }));
    else DovahHubI18n.setHTML(entry.body, "<p class=\"hearth-detail-note\"><span data-i18n=\"s_54797def7026\">This tab’s page is loaded in the game.</span></p>");
  }

  // The Settings button and settings on a tab of DovahHub's own: its page is the button's "back".
  function attachToTab(entry, route) {
    const panel = document.querySelector('[data-route-panel="' + route + '"]');
    const body = panel && panel.querySelector('.hearth-workspace');
    const tab = document.querySelector('.hearth-route-tab[data-route="' + route + '"]');
    if (!panel || !body || !tab) return false;
    const holder = document.createElement('div');
    holder.className = 'wf-module-hosted';
    DovahHubI18n.setHTML(holder, "<button type=\"button\" class=\"hearth-proof-button wf-module-cog\" aria-pressed=\"false\" hidden><svg aria-hidden=\"true\"><use href=\"#nav-settings\"/></svg><span><span data-i18n=\"s_c7f73bb54d92\">Settings</span></span></button>");
    const settings = document.createElement('div');
    settings.className = 'hearth-workspace hearth-workspace--module';
    DovahHubI18n.setHTML(settings, "<section class=\"hearth-panel wf-module-panel\"><div class=\"wf-module-settings\" hidden></div></section>");
    panel.insertBefore(holder, body);
    panel.appendChild(settings);
    entry.hosted = { holder: holder, settings: settings };
    entry.tab = tab;
    entry.body = body;
    entry.settingsBox = settings.querySelector('.wf-module-settings');
    entry.cog = holder.querySelector('.wf-module-cog');
    entry.loaded = true;
    // The settings panel shows only while the button is on.
    const sync = function () { settings.hidden = entry.settingsBox.hidden; };
    sync();
    entry.cog.addEventListener('click', function () { showModuleSettings(entry, entry.settingsBox.hidden); sync(); });
    return true;
  }

  function removeTab(entry) {
    if (entry.hosted) {
      showModuleSettings(entry, false);
      entry.hosted.holder.remove();
      entry.hosted.settings.remove();
      entry.hosted = null;
      entry.tab = entry.panel = entry.body = entry.settingsBox = entry.cog = null;
      return;
    }
    if (entry.tab) {
      if (entry.tab.classList.contains('is-active')) routeTabClicked(document.querySelector('.hearth-route-tab[data-route="people"]'), true);
      entry.tab.remove();
      if (typeof navTabs !== 'undefined') {
        const at = navTabs.indexOf(entry.tab);
        if (at >= 0) navTabs.splice(at, 1);
      }
    }
    if (entry.panel) entry.panel.remove();
    entry.tab = entry.panel = entry.body = entry.settingsBox = entry.cog = null;
  }

  function removeEntry(entry) {
    removeTab(entry);
    document.querySelectorAll('[data-module-files="' + CSS.escape(entry.id) + '"]').forEach(function (node) { node.remove(); });
    modules.delete(entry.id);
  }

  // A module's index.html is the panel's content: a whole document gives its body. Its <script> elements
  // are taken out and the module's .js files run instead. Inline on*= handlers stay as written: add-ons are
  // trusted code running in the game's process, so this is not a sandbox (API review I7).
  function pageBody(html) {
    const text = String(html || '');
    const doc = new DOMParser().parseFromString(/<body[\s>]/i.test(text) ? text : '<body>' + text + '</body>', 'text/html');
    doc.querySelectorAll('script').forEach(function (node) { node.remove(); });
    return doc.body.innerHTML;
  }

  window.dovahhubModuleFilesLoaded = function (id, files) {
    const entry = modules.get(String(id));
    if (!entry || entry.loaded || !entry.body) return;
    // DHUB-184: native reads module pages one at a time and says "busy" when too many wait; ask again shortly.
    if (files && files.error === 'busy' && (entry.filesRetries || 0) < 5 && typeof window.dovahhubModuleFiles === 'function') {
      entry.filesRetries = (entry.filesRetries || 0) + 1;
      setTimeout(function () {
        if (!entry.loaded && entry.body && entry.body.isConnected) window.dovahhubModuleFiles(JSON.stringify({ module: entry.id }));
      }, 500 * entry.filesRetries);
      return;
    }
    entry.loaded = true;
    if (!files || files.error) warn(entry.id + ': ' + (files && files.error ? files.error : 'no files'));
    if (files && files.html) {
      DovahHubI18n.setHTML(entry.body, pageBody(files.html));
      // API review L11: DovahHub's own dropdown markup (button[data-choice]) in an add-on's page works as it does in
      // DovahHub's: dropdowns.js upgrades those only once, when it loads, before any add-on page is in.
      if (window.DovahHubChoices && typeof window.DovahHubChoices.upgrade === 'function') {
        entry.body.querySelectorAll('button[data-choice]').forEach(function (button) {
          try { window.DovahHubChoices.upgrade(button); } catch (error) { warn(entry.id + ': ' + String(error)); }
        });
      }
    } else {
      // DHUB-166: the folder as text, never markup, and "" when there is none (the + bound before the || did, so it
      // showed "undefinedindex.html").
      const note = document.createElement('p');
      note.className = 'hearth-detail-note';
      const lead = document.createElement('span');
      lead.dataset.i18n = 's_f2f69b332f9b';
      DovahHubI18n.setText(lead, DovahHubI18n.message('s_f2f69b332f9b'));
      note.append(lead, document.createTextNode(String((entry.info && entry.info.pageDir) || '') + 'index.html).'));
      entry.body.replaceChildren(note);
    }
    (files && Array.isArray(files.css) ? files.css : []).forEach(function (file) {
      const phoneCss = String(file.name || '').toLowerCase() === 'phone.css';
      // DHUB-272: the phone layout is a browser's (is-web) alone: the game's view, however narrow, never takes phone.css.
      if (phoneCss && !document.documentElement.classList.contains('is-web')) return;
      const style = document.createElement('style');
      style.dataset.moduleFiles = entry.id;
      // DHUB-99: a module's phone.css applies only in the phone layout.
      if (phoneCss) style.media = window.dovahhubPhoneQuery || '(max-width: 760px)';
      DovahHubI18n.setText(style, String(file.text || ''));
      document.head.appendChild(style);
    });
    (files && Array.isArray(files.js) ? files.js : []).forEach(function (file) {
      const script = document.createElement('script');
      script.dataset.moduleFiles = entry.id;
      script.textContent = String(file.text || '') + '\n//# sourceURL=dovahhub-modules/' + entry.id + '/' + String(file.name || 'module.js');
      document.head.appendChild(script);
    });
    if (onScreen && activeModuleRoute === PREFIX + entry.id) fire(activeModuleRoute, 'tabShown');
    if (pendingRoute === PREFIX + entry.id) window.dovahhubShowTab(pendingRoute);
  };

  // DHUB-204: with a module offering the "familyGallery" section (DovahHeraldry's arms of everyone else), the gallery
  // gets the People > Arms tab and the Family tab keeps the tree to itself. Without one, Arms stays hidden and the
  // gallery's home stays under the tree, as before.
  function placeFamilyGallery() {
    const tab = document.getElementById('arms-tab');
    const gallery = document.getElementById('family-gallery');
    const armsMain = document.getElementById('arms-main');
    const familyMessage = document.getElementById('family-message');
    if (!tab || !gallery || !armsMain || !familyMessage) return;
    const on = Array.from(modules.values()).some(function (entry) { return entry.info.sections && entry.info.sections.familyGallery; });
    if (on && gallery.parentElement !== armsMain) armsMain.insertBefore(gallery, document.getElementById('arms-empty'));
    else if (!on && gallery.nextElementSibling !== familyMessage) familyMessage.before(gallery);
    if (tab.hidden === !on) return;
    tab.hidden = !on;
    if (!on && tab.classList.contains('is-active')) document.querySelector('.hearth-route-tab[data-route="family"]').click();
  }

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
      const host = !info.tab && HOSTED[info.id];
      if (tabTitle(entry) && !entry.tab && !(host && hasSettings(entry) && attachToTab(entry, host))) buildTab(entry);
      else if (!tabTitle(entry) && entry.tab && (entry.settingsOnly || entry.hosted)) removeTab(entry);
    });
    modules.forEach(function (entry, id) { if (!seen.has(id)) removeEntry(entry); });
    renderSettings();
    placeFamilyGallery();
    if (window.dovahhubLibraryModulesChanged) window.dovahhubLibraryModulesChanged();  // DHUB-207
    if (typeof applyNavGroup === 'function') applyNavGroup();
    if (pendingRoute) window.dovahhubShowTab(pendingRoute);
  };

  // ---- module settings, on the module's own tab behind the cog ----

  function settingRow(entry, setting) {
    const row = document.createElement('div');
    row.className = 'hearth-setting-row dv-setting-row';
    const label = document.createElement('div');
    label.className = 'hearth-setting-label dv-setting-row__label';
    const name = document.createElement('b');
    DovahHubI18n.setText(name, String(setting.label || setting.key));
    label.appendChild(name);
    if (setting.note) {
      const note = document.createElement('small');
      DovahHubI18n.setText(note, String(setting.note));
      label.appendChild(note);
    }
    row.appendChild(label);
    const key = String(setting.key);
    // DHUB-253: a setting the module refuses says why under its row, and the control goes back to the value it kept.
    let kept = setting.value;
    let refusal = null;
    const send = function (value) {
      if (refusal) DovahHubI18n.setText(refusal, '');
      entry.api.call('setting', { key: key, value: value }).then(function (reply) {
        if (reply && reply.error) {
          warn(entry.id + ' setting ' + key + ': ' + reply.error);
          if (!refusal) {
            refusal = document.createElement('small');
            refusal.className = 'wf-module-refusal';
            refusal.setAttribute('role', 'alert');
            label.appendChild(refusal);
          }
          DovahHubI18n.setText(refusal, String(reply.error));
          if (control && kept !== undefined) control.set(kept);
        } else {
          kept = value;
        }
      });
    };
    let control;
    if (setting.type === 'button') {
      const wrap = document.createElement('div');
      wrap.className = 'wf-module-action';
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'hearth-proof-button';
      DovahHubI18n.setText(button, setting.text || setting.label ? String(setting.text || setting.label) : DovahHubI18n.phrase('Run'));
      const note = document.createElement('small');
      note.setAttribute('aria-live', 'polite');
      button.addEventListener('click', function () {
        button.disabled = true;
        DovahHubI18n.setText(note, '');
        entry.api.call('action', { key: key }).then(function (reply) {
          button.disabled = false;
          DovahHubI18n.setText(note, (reply && typeof reply === 'object' ? String(reply.message || reply.error || '') : ''));
        });
      });
      wrap.append(button, note);
      control = { el: wrap, set: function () {} };
    } else if (setting.type === 'status') {
      const text = document.createElement('span');
      text.className = 'wf-module-status';
      text.setAttribute('aria-live', 'polite');
      control = { el: text, set: function (value) { DovahHubI18n.setText(text, (value === undefined || value === null ? '' : String(value))); } };
    } else if (setting.type === 'binding') {
      control = bindingControl(name.textContent, setting, send);
    } else if (setting.type === 'toggle') {
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'wf-check wf-check--solo';
      button.setAttribute('role', 'checkbox');
      DovahHubI18n.setAttribute(button, 'aria-label', name.textContent);
      button.addEventListener('click', function () {
        const on = button.getAttribute('aria-checked') !== 'true';
        button.setAttribute('aria-checked', on ? 'true' : 'false');
        send(on);
      });
      control = { el: button, set: function (value) { button.setAttribute('aria-checked', value === true ? 'true' : 'false'); } };
    } else if (setting.type === 'choice' || setting.type === 'range') {
      // A range is a drop-down of its steps. A (or a click, Enter) opens its list, as on DovahHub's own settings
      // (DHUB-134): one choice, one setting sent.
      const select = window.DovahHubChoices.create();
      select.classList.add('hearth-select');  // DHUB-180: keeps wf-choice-button
      DovahHubI18n.setAttribute(select, 'aria-label', name.textContent);
      const options = [];
      if (setting.type === 'choice') {
        (Array.isArray(setting.options) ? setting.options : []).forEach(function (option) {
          options.push(typeof option === 'object' && option ? { value: option.value, label: (option.label || String(option.value)) } : { value: option, label: String(option) });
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
        DovahHubI18n.setText(element, option.label);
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
      DovahHubI18n.setAttribute(input, 'aria-label', name.textContent);
      input.addEventListener('change', function () { send(input.value); });
      control = { el: input, set: function (value) { input.value = value === undefined || value === null ? '' : String(value); } };
    }
    row.appendChild(control.el);
    if (setting.value !== undefined) control.set(setting.value);
    if (setting.type === 'status' && entry.info.statuses && entry.info.statuses[key] !== undefined) control.set(entry.info.statuses[key]);
    entry.controls[key] = control;
    return row;
  }

  // ---- Which mod already opens with a key, from DovahMenu (FindKeyOwner); resolves {available, owner}.
  // DovahHub's own entries don't count. ----
  const ownerAsks = new Map();
  // An empty chord asks only for DovahMenu's own key (hubKey).
  window.dovahhubAskKeyOwner = function (chord) {
    return new Promise(function (resolve) {
      if (typeof window.dovahhubKeyOwner !== 'function') { resolve({ available: false, owner: '', hubKey: '' }); return; }
      const token = pageToken + '-k' + (nextCall++);
      const timer = setTimeout(function () { ownerAsks.delete(token); resolve({ available: false, owner: '', hubKey: '' }); }, 3000);
      ownerAsks.set(token, function (reply) { clearTimeout(timer); resolve(reply); });
      window.dovahhubKeyOwner(JSON.stringify({ chord: String(chord), token: token }));
    });
  };
  window.dovahhubKeyOwnerReply = function (token, reply) {
    const done = ownerAsks.get(String(token));
    if (!done) return;
    ownerAsks.delete(String(token));
    const owner = reply && typeof reply.owner === 'string' ? reply.owner : '';
    const hubKey = reply && typeof reply.hubKey === 'string' ? reply.hubKey : '';
    done({ available: !!(reply && reply.available), owner: /^DovahHub(\.|$)/.test(owner) ? '' : owner, hubKey: hubKey });
  };

  // ---- DovahMenu lists DovahHub's own tabs under its row (DovahHub.<tab>), named as the tab bar names
  // them, in DovahHub's language. Sent on load, on a language change and when a tab is shown, hidden or switched off. ----
  let menuSent = '', menuTimer = 0;
  function sendMenuText() {
    menuTimer = 0;
    if (typeof window.dovahhubMenuText !== 'function') return;
    const seen = new Set(), tabs = [];
    document.querySelectorAll('.hearth-route-tab[data-route]').forEach(function (tab) {
      const route = tab.dataset.route;
      if (tab.hidden || tab.classList.contains('wf-module-off') || !route || route.indexOf(PREFIX) === 0 || seen.has(route)) return;
      seen.add(route);
      const name = tab.textContent.replace(/\s+/g, ' ').trim();
      if (name) tabs.push({ route: route, name: name });
    });
    const payload = JSON.stringify({ language: DovahHubI18n.getLanguage(), tabs: tabs,
      description: String(DovahHubI18n.phrase("The people you've met, your companions, your character and your story")),
      tabDescription: String(DovahHubI18n.phrase('DovahHub, on the {0} tab', ['{0}'])) });
    if (payload === menuSent) return;
    menuSent = payload;
    window.dovahhubMenuText(payload);
  }
  function menuTextSoon() { if (!menuTimer) menuTimer = setTimeout(sendMenuText, 400); }
  window.addEventListener('dovahhubLanguageChanged', menuTextSoon);
  const tabBar = document.querySelector('.hearth-route-tab[data-route]');
  if (tabBar && typeof MutationObserver === 'function') {
    new MutationObserver(menuTextSoon).observe(tabBar.closest('nav') || tabBar.parentElement, { subtree: true, attributes: true, attributeFilter: ['hidden', 'class'] });
  }
  menuTextSoon();

  // DovahMenu's key text: modifiers, then the key's name ("Shift+N"), or its scan code for keys
  // without a plain name.
  function chordText(value) {
    const plain = /^Key[A-Z]$|^Digit[0-9]$|^F([1-9]|1[0-2])$/;
    const name = value.codeName && plain.test(value.codeName) ? value.codeName.replace(/^Key|^Digit/, '') : String(value.code);
    return [value.ctrl ? 'Ctrl' : '', value.alt ? 'Alt' : '', value.shift ? 'Shift' : ''].filter(Boolean).concat([name]).join('+');
  }

  // ---- "binding" settings: the next key (with Shift, Ctrl or Alt held) or pad button (with a
  // bumper held) is the binding. Codes are the DirectInput scan codes the game's key events carry. ----
  const DIK = (function () {
    const map = { Space: 0x39, Tab: 0x0F, Enter: 0x1C, Backspace: 0x0E, Minus: 0x0C, Equal: 0x0D, BracketLeft: 0x1A, BracketRight: 0x1B,
      Semicolon: 0x27, Quote: 0x28, Backquote: 0x29, Backslash: 0x2B, Comma: 0x33, Period: 0x34, Slash: 0x35,
      F11: 0x57, F12: 0x58, NumpadMultiply: 0x37, NumpadSubtract: 0x4A, NumpadAdd: 0x4E, NumpadDecimal: 0x53, NumpadEnter: 0x9C, NumpadDivide: 0xB5,
      ArrowUp: 0xC8, ArrowDown: 0xD0, ArrowLeft: 0xCB, ArrowRight: 0xCD, Insert: 0xD2, Delete: 0xD3, Home: 0xC7, End: 0xCF, PageUp: 0xC9, PageDown: 0xD1,
      ShiftLeft: 0x2A, ShiftRight: 0x36, ControlLeft: 0x1D, ControlRight: 0x9D, AltLeft: 0x38, AltRight: 0xB8 };
    [['QWERTYUIOP', 0x10], ['ASDFGHJKL', 0x1E], ['ZXCVBNM', 0x2C]].forEach(function (row) {
      row[0].split('').forEach(function (letter, i) { map['Key' + letter] = row[1] + i; });
    });
    '1234567890'.split('').forEach(function (digit, i) { map['Digit' + digit] = 0x02 + i; });
    for (let n = 1; n <= 10; n += 1) map['F' + n] = 0x3A + n;
    [0x52, 0x4F, 0x50, 0x51, 0x4B, 0x4C, 0x4D, 0x47, 0x48, 0x49].forEach(function (code, digit) { map['Numpad' + digit] = code; });
    return map;
  })();
  const MODIFIER_KEYS = { ShiftLeft: 'shift', ShiftRight: 'shift', ControlLeft: 'ctrl', ControlRight: 'ctrl', AltLeft: 'alt', AltRight: 'alt' };
  const PAD_BUTTONS = ['leftShoulder', 'rightShoulder', 'south', 'west', 'north', 'start', 'back', 'leftThumb', 'rightThumb', 'dpadUp', 'dpadDown', 'dpadLeft', 'dpadRight'];

  function keyName(event) {
    const code = String(event.code || '');
    if (code.indexOf('Key') === 0 || code.indexOf('Digit') === 0) return code.slice(code.indexOf('Key') === 0 ? 3 : 5);
    if (code.indexOf('Numpad') === 0) return 'Num ' + code.slice(6);
    if (MODIFIER_KEYS[code]) return MODIFIER_KEYS[code] === 'ctrl' ? 'Ctrl' : MODIFIER_KEYS[code] === 'alt' ? 'Alt' : 'Shift';
    return code.replace(/^Arrow/, '').replace(/([a-z])([A-Z])/g, '$1 $2');
  }

  function padName(control) {
    return typeof controlLabel === 'function' ? controlLabel(control) : control;
  }

  function bindingName(value) {
    if (!value || typeof value !== 'object') return DovahHubI18n.phrase('Not set');
    if (value.name) return String(value.name);
    if (value.device === 'gamepad') return (value.modifier ? padName(value.modifier) + ' + ' : '') + padName(value.button);
    return DovahHubI18n.phrase('Key {0}', [value.code]);
  }

  // DHUB-167: every key capture running, so a close (or the control leaving the page) can end it.
  const keyCaptures = new Set();
  window.dovahhubCancelKeyCaptures = function () { Array.from(keyCaptures).forEach(function (cancel) { cancel(); }); };
  function bindingControl(label, setting, send) {
    const allow = setting.allow === 'keyboard' || setting.allow === 'gamepad' ? setting.allow : 'both';
    const wrap = document.createElement('div');
    wrap.className = 'wf-module-binding';
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'hearth-proof-button';
    DovahHubI18n.setAttribute(button, 'aria-label', label);
    const clear = document.createElement('button');
    clear.type = 'button';
    clear.className = 'hearth-proof-button';
    DovahHubI18n.setText(clear, DovahHubI18n.message("s_719ea396ad92"));
    const owner = document.createElement('small');
    owner.className = 'wf-key-owner';
    owner.hidden = true;
    wrap.append(button, clear, owner);
    let current = null;
    let stop = null;
    const show = function () { DovahHubI18n.setText(button, bindingName(current)); clear.hidden = !current; };
    const finish = function (value) {
      if (stop) stop();
      stop = null;
      keyCaptures.delete(cancelCapture);
      wrap.classList.remove('is-capturing');
      if (value !== undefined) {
        current = value;
        owner.hidden = true;
        // Saved either way; the player sees who else opens with it and can pick again.
        if (value && value.device === 'keyboard') {
          window.dovahhubAskKeyOwner(chordText(value)).then(function (reply) {
            if (current !== value || !reply.owner) return;
            // DovahMenu's own key opens its list, not another mod.
            DovahHubI18n.setText(owner, reply.owner === 'DovahMenu' ? DovahHubI18n.phrase("DovahMenu's own key: it opens DovahMenu's list.") : DovahHubI18n.message("s_48096fb32f7c", [reply.owner]));
            owner.hidden = false;
          });
        }
        if (value) delete value.codeName;
        send(value);
      }
      show();
    };
    const capture = function () {
      if (stop) return;
      // DHUB-272: one capture at a time. Another binding still waiting would take the next key, and this one the key after.
      Array.from(keyCaptures).forEach(function (cancel) { cancel(); });
      wrap.classList.add('is-capturing');
      DovahHubI18n.setText(button, (allow === 'gamepad' ? DovahHubI18n.message("s_ade59116d219") : (allow === 'keyboard' ? DovahHubI18n.message("s_9026d7b5829f") : DovahHubI18n.message("s_e35fe4eb6815"))));
      let lone = '';
      const onKey = function (event) {
        if (!wrap.isConnected) { finish(); return; }  // DHUB-167: redrawn away; the key is the page's again
        event.preventDefault();
        event.stopImmediatePropagation();
        if (event.key === 'Escape') { finish(); return; }
        if (allow === 'gamepad') return;
        const modifier = MODIFIER_KEYS[event.code];
        if (modifier) { lone = event.code; return; }
        lone = '';
        const code = DIK[event.code];
        if (!code) return;
        const parts = [event.ctrlKey ? 'Ctrl' : '', event.altKey ? 'Alt' : '', event.shiftKey ? 'Shift' : ''].filter(Boolean);
        finish({ device: 'keyboard', code: code, codeName: event.code, name: parts.concat([keyName(event)]).join(' + '), shift: !!event.shiftKey, ctrl: !!event.ctrlKey, alt: !!event.altKey });
      };
      const onKeyUp = function (event) {
        if (!wrap.isConnected) { finish(); return; }
        event.preventDefault();
        event.stopImmediatePropagation();
        // A modifier pressed and let go on its own is the binding.
        if (lone && event.code === lone && allow !== 'gamepad') finish({ device: 'keyboard', code: DIK[lone], name: keyName(event), shift: false, ctrl: false, alt: false });
      };
      // DHUB-167: on window, in the capture phase, so it hears a key before any of the page's own document listeners
      // (Escape cancels the capture; it doesn't close DovahHub).
      window.addEventListener('keydown', onKey, true);
      window.addEventListener('keyup', onKeyUp, true);
      // The control redrawn away (settings rebuilt) ends the capture, so nothing is left swallowing input.
      const gone = new MutationObserver(function () { if (!wrap.isConnected) finish(); });
      gone.observe(document.body, { childList: true, subtree: true });
      keyCaptures.add(cancelCapture);
      // DHUB-194: an overlay that keeps its own keys (Escape ends it there); closing DovahHub ends it.
      const popOverlay = window.DovahHubOverlays ? window.DovahHubOverlays.push({ name: 'key capture', escape: 'own', close: function () { cancelCapture(); }, closeOnHubClose: true }) : function () {};
      let padStop = null;
      if (allow !== 'keyboard' && window.MeridianInput && typeof window.MeridianInput.attachNavigation === 'function') {
        let modifier = '';
        let used = false;
        padStop = window.MeridianInput.attachNavigation({ root: wrap, initialFocus: button, onBack: function () { finish(); return true; }, onAction: function (event) {
          const control = String(event.control || '');
          if (event.phase === 'press' && control === 'east') { finish(); return true; }
          if (PAD_BUTTONS.indexOf(control) < 0) return true;
          if (event.phase === 'press') {
            if ((control === 'leftShoulder' || control === 'rightShoulder') && !modifier) { modifier = control; used = false; return true; }
            used = true;
            finish({ device: 'gamepad', button: control, modifier: modifier, name: (modifier ? padName(modifier) + ' + ' : '') + padName(control) });
          } else if (event.phase === 'release' && control === modifier && !used) {
            finish({ device: 'gamepad', button: control, modifier: '', name: padName(control) });
          }
          return true;
        } });
      }
      stop = function () {
        window.removeEventListener('keydown', onKey, true);
        window.removeEventListener('keyup', onKeyUp, true);
        gone.disconnect();
        if (padStop) padStop();
        popOverlay();
      };
    };
    const cancelCapture = function () { if (stop) finish(); };
    button.addEventListener('click', capture);
    clear.addEventListener('click', function () { finish(null); });
    show();
    return { el: wrap, set: function (value) { current = value && typeof value === 'object' ? value : null; if (!stop) show(); } };
  }
  // DHUB-91: Wardrobe > Loadouts sets its keys with the same control.
  window.dovahhubBindingControl = bindingControl;

  // ---- DHUB-236: a module's own prompt bar, while its tab is open ----
  const PROMPT_CONTROLS = ['south', 'east', 'west', 'north', 'leftTrigger', 'rightTrigger', 'back', 'start', 'leftThumb', 'rightThumb',
    'dpadUp', 'dpadDown', 'dpadLeft', 'dpadRight', 'leftShoulder', 'rightShoulder'];
  const HUB_CONTROLS = ['leftShoulder', 'rightShoulder'];  // always DovahHub's tab switch
  function cleanPrompts(list) {
    if (!Array.isArray(list)) return null;
    return list.slice(0, 12).map(function (item) {
      if (!item || typeof item !== 'object') return null;
      const pads = (Array.isArray(item.pad) ? item.pad : item.pad ? [item.pad] : []).map(String).filter(function (c) { return PROMPT_CONTROLS.indexOf(c) >= 0; });
      const text = String(item.text == null ? '' : item.text).slice(0, 60);
      if (!text || (!pads.length && item.key == null)) return null;
      const keys = (Array.isArray(item.keys) ? item.keys : item.keys ? [item.keys] : []).map(String);
      const key = item.key == null ? null : String(item.key).slice(0, 16);
      if (key && key.length === 1 && !keys.length) keys.push(key);
      return { pad: pads, key: key, keys: keys, text: text, run: typeof item.run === 'function' ? item.run : null };
    }).filter(Boolean);
  }
  function setModulePrompts(entry, list) {
    entry.prompts = cleanPrompts(list);
    if (activeModuleRoute === PREFIX + entry.id && typeof renderPrompts === 'function') renderPrompts();
  }
  function promptsShown(entry) {
    return entry.capture ? entry.capture.prompts : entry.prompts;
  }
  // index.html's renderPrompts asks this first: [{glyph, text, run}] for the open module tab, or null for DovahHub's own.
  window.dovahhubModulePrompts = function (route, gamepad, label) {
    const entry = route && route.indexOf(PREFIX) === 0 ? modules.get(route.slice(PREFIX.length)) : null;
    const list = entry && promptsShown(entry);
    if (!list) return null;
    const name = typeof label === 'function' ? label : function (c) { return c; };
    const out = [];
    list.forEach(function (item) {
      if (gamepad && item.pad.length) out.push({ glyph: item.pad.map(name).join(' / '), text: item.text, run: item.run });
      else if (!gamepad && item.key) out.push({ glyph: item.key, text: item.text, run: item.run });
    });
    if (entry.capture) return out;
    const has = function (control) { return list.some(function (item) { return item.pad.indexOf(control) >= 0; }); };
    if (gamepad) {
      if (!has('east')) out.push({ glyph: name('east'), text: DovahHubI18n.phrase('Close'), run: null, hub: 'close' });
      if (!has('leftShoulder') && !has('rightShoulder')) out.push({ glyph: name('leftShoulder') + ' / ' + name('rightShoulder'), text: DovahHubI18n.phrase('Switch tab'), run: null });
    } else if (!list.some(function (item) { return item.keys.indexOf('Escape') >= 0; })) {
      out.push({ glyph: 'ESC', text: DovahHubI18n.phrase('Close'), run: null, hub: 'close' });
    }
    return out;
  };
  function openModuleEntry() {
    if (!activeModuleRoute || !onScreen) return null;
    return modules.get(activeModuleRoute.slice(PREFIX.length)) || null;
  }
  // index.html's controller handler asks this first: true when the open module tab's prompt owns the button.
  window.dovahhubModulePadAction = function (event) {
    const entry = openModuleEntry();
    if (!entry || !entry.prompts || entry.capture || HUB_CONTROLS.indexOf(event.control) >= 0) return false;
    const item = entry.prompts.find(function (p) { return p.run && p.pad.indexOf(event.control) >= 0; });
    if (!item) return false;
    if (event.phase === 'press') safe(item.run, entry.id + ' prompt', event.control);
    return true;
  };
  window.addEventListener('keydown', function (event) {
    const entry = openModuleEntry();
    if (!entry || !entry.prompts || entry.capture || event.repeat) return;
    const target = event.target;
    if (target && (target.isContentEditable || /^(INPUT|TEXTAREA|SELECT)$/.test(target.tagName)) && event.key !== 'Escape') return;
    if (window.DovahHubOverlays && window.DovahHubOverlays.top()) return;  // a list or dialog of DovahHub's has the keys
    const item = entry.prompts.find(function (p) {
      return p.run && p.keys.some(function (k) { return k === event.key || (k.length === 1 && k.toLowerCase() === String(event.key).toLowerCase()); });
    });
    if (!item) return;
    event.preventDefault();
    event.stopImmediatePropagation();
    safe(item.run, entry.id + ' prompt', event.key);
  }, true);

  // ---- DHUB-237: capture mode ----
  const CAPTURE_HOLD_MS = 2000;
  let activeCapture = null;
  window.dovahhubModuleCaptureActive = function () { return !!activeCapture; };
  function startModuleCapture(entry, options) {
    const o = options && typeof options === 'object' ? options : {};
    // DHUB-250: the one before ends, and so does any its onEnd started (that one would otherwise be overwritten below
    // with its key listeners still on). Eight at most, for an add-on whose every onEnd starts another.
    for (let ended = 0; activeCapture && ended < 8; ended += 1) activeCapture.finish('closed');
    const capture = { entry: entry, ended: false, prompts: cleanPrompts(o.prompts) || [{ pad: ['east'], key: 'ESC', keys: [], text: DovahHubI18n.phrase('Hold to stop'), run: null }] };
    let holdTimer = 0;
    let navStop = null;
    const tell = function (fn, what, value) { if (typeof fn === 'function') safe(fn, entry.id + ' capture ' + what, value); };
    const onKey = function (event) {
      event.preventDefault();
      event.stopImmediatePropagation();
      if (event.type === 'keydown' && event.key === 'Escape') { capture.finish('escape'); return; }
      if (event.repeat) return;
      tell(o.onKey, 'key', { code: String(event.code || ''), key: String(event.key || ''), dik: DIK[event.code] || 0, phase: event.type === 'keydown' ? 'press' : 'release' });
    };
    capture.finish = function (reason) {
      if (capture.ended) return;
      capture.ended = true;
      if (activeCapture === capture) activeCapture = null;
      entry.capture = null;
      clearTimeout(holdTimer);
      window.removeEventListener('keydown', onKey, true);
      window.removeEventListener('keyup', onKey, true);
      if (navStop) navStop();
      popOverlay();
      document.documentElement.classList.remove('is-module-capture');
      if (typeof renderPrompts === 'function') renderPrompts();
      tell(o.onEnd, 'end', reason);
    };
    // A list or dialog of DovahHub's that was open goes first; the capture is then the top overlay.
    const popOverlay = window.DovahHubOverlays ? window.DovahHubOverlays.push({ name: 'module capture', escape: 'own', close: function () { capture.finish('closed'); }, closeOnHubClose: true, closeOnTabSwitch: true }) : function () {};
    window.addEventListener('keydown', onKey, true);
    window.addEventListener('keyup', onKey, true);
    if (window.MeridianInput && typeof window.MeridianInput.attachNavigation === 'function' && entry.panel) {
      const here = document.querySelector('[data-meridian-focused]');
      navStop = window.MeridianInput.attachNavigation({
        root: entry.panel,
        initialFocus: here && entry.panel.contains(here) ? here : null,
        onBack: function () { return true; },
        onAction: function (event) {
          const control = String(event.control || '');
          if (event.phase !== 'press' && event.phase !== 'release') return true;  // repeats, sticks, trigger travel
          if (PROMPT_CONTROLS.indexOf(control) < 0) return true;
          if (control === 'east') {
            clearTimeout(holdTimer);
            if (event.phase === 'press') holdTimer = setTimeout(function () { capture.finish('held'); }, CAPTURE_HOLD_MS);
          }
          tell(o.onButton, 'button', { control: control, phase: event.phase });
          return true;
        }
      });
    }
    entry.capture = capture;
    activeCapture = capture;
    document.documentElement.classList.add('is-module-capture');
    if (typeof renderPrompts === 'function') renderPrompts();
    return Object.freeze({ end: function () { capture.finish('done'); }, get active() { return !capture.ended; } });
  }

  function hasSettings(entry) {
    const schema = entry.info.settings;
    return !!(schema && Array.isArray(schema.settings) && schema.settings.length);
  }

  // A module's settings, in its own tab behind the cog.
  function fillSettings(entry, host) {
    const schema = entry.info.settings;
    const kicker = document.createElement('div');
    kicker.className = 'hearth-detail-kicker';
    DovahHubI18n.setText(kicker, String(schema.title || entry.info.tab || entry.id));
    host.appendChild(kicker);
    schema.settings.forEach(function (setting) {
      if (setting && typeof setting.key === 'string' && setting.key) host.appendChild(settingRow(entry, setting));
    });
  }

  function askSettingValues(entry) {
    entry.api.call('settings', {}).then(function (values) {
      if (!values || typeof values !== 'object' || values.error) return;
      Object.keys(values).forEach(function (key) {
        if (entry.controls[key]) entry.controls[key].set(values[key]);
      });
    });
  }

  // The cog: the module's settings in place of its page, and back. The module hears tabHidden and
  // tabShown as if its page left and came back.
  function showModuleSettings(entry, on) {
    if (!entry.settingsBox || !hasSettings(entry)) on = false;
    if (!entry.settingsBox || entry.settingsBox.hidden === !on) return;
    entry.settingsBox.hidden = !on;
    entry.body.hidden = on;
    entry.cog.setAttribute('aria-pressed', on ? 'true' : 'false');
    DovahHubI18n.setText(entry.cog.querySelector('span'), (on ? DovahHubI18n.message("s_b52b36b7269f") : DovahHubI18n.message("s_c7f73bb54d92")));
    entry.eventHandlers.forEach(function (fn) { safe(fn, entry.id + ' ' + (on ? 'tabHidden' : 'tabShown') + ' handler', on ? 'tabHidden' : 'tabShown'); });
    if (on) askSettingValues(entry);
  }

  // Rebuilt only when a module or its schema changes: every settings send passes the list again,
  // and a rebuild would show the schema's values over the ones the module sent.
  let renderedSettings = '';
  function settingsKey() {
    return JSON.stringify(Array.from(modules.values()).map(function (entry) { return [entry.id, !!entry.settingsBox, entry.info.settings || null]; }));
  }
  function buildSettings(entry) {
    entry.controls = {};
    if (!entry.settingsBox) return;
    entry.settingsBox.replaceChildren();
    entry.cog.hidden = !hasSettings(entry) || !!entry.settingsOnly;
    if (!hasSettings(entry)) {
      showModuleSettings(entry, false);
      return;
    }
    fillSettings(entry, entry.settingsBox);
    if (!entry.settingsBox.hidden) askSettingValues(entry);
  }
  function renderSettings() {
    const key = settingsKey();
    if (key === renderedSettings) return;
    renderedSettings = key;
    modules.forEach(buildSettings);
  }
  // A module sent its settings again (a new language, new choices): only its own are redrawn, at once,
  // and the values are asked again if they are on screen. One that had none waits for the next refresh,
  // which adds its tab.
  window.dovahhubModuleSettingsChanged = function (id, schema) {
    const entry = modules.get(String(id));
    if (!entry || !schema || typeof schema !== 'object') return;
    if (JSON.stringify(entry.info.settings || null) === JSON.stringify(schema)) return;
    entry.info.settings = schema;
    buildSettings(entry);
    renderedSettings = settingsKey();
  };

  window.dovahhubModuleStatus = function (id, key, text) {
    const entry = modules.get(String(id));
    if (!entry) return;
    if (!entry.info.statuses) entry.info.statuses = {};
    entry.info.statuses[String(key)] = String(text);
    if (entry.controls[key]) entry.controls[key].set(String(text));
  };

  // ---- AddSection blocks: the tab asks when it shows someone; native asks each module ----
  const sectionAsks = {};  // tab -> the token of its latest ask
  const sectionWho = {};   // tab -> who it last asked about
  const sectionNotes = {}; // tab|module -> the module's answer to a row's button, shown with the next rows
  window.dovahhubModuleSectionsFor = function (tab, who) {
    const host = document.querySelector('[data-module-sections="' + CSS.escape(String(tab)) + '"]');
    if (!host) return;
    const wanted = Array.from(modules.values()).some(function (entry) { return entry.info.sections && entry.info.sections[tab]; });
    if (!wanted || !who || typeof window.dovahhubModuleSections !== 'function') {
      delete sectionAsks[tab];
      delete sectionWho[tab];  // DHUB-272: a row button's late answer doesn't ask for the last person's rows again
      host.replaceChildren();
      host.hidden = true;
      return;
    }
    const token = pageToken + '-s' + (nextCall++);
    sectionAsks[tab] = token;
    sectionWho[tab] = who;
    window.dovahhubModuleSections(JSON.stringify(Object.assign({ tab: String(tab), token: token }, who)));
  };

  // Modules follow DovahHub's language: native puts it in the "settings" and "section" requests, and
  // when the player changes it both are asked again, so the replies come in the new language.
  let askedLanguage = DovahHubI18n.getLanguage();
  window.addEventListener('dovahhubLanguageChanged', function (event) {
    const language = event && event.detail ? event.detail.language : DovahHubI18n.getLanguage();
    if (language === askedLanguage) return;
    askedLanguage = language;
    modules.forEach(function (entry) { if (hasSettings(entry)) askSettingValues(entry); });
    Object.keys(sectionAsks).forEach(function (tab) { if (sectionWho[tab]) window.dovahhubModuleSectionsFor(tab, sectionWho[tab]); });
  });

  // DHUB-110: a module's gallery (AddSection "familyGallery"): a shield per entry, drawn with DovahHeraldry's
  // GetArmsSvg as the family cards are, with its name, caption, blazon and the module's button.
  function galleryBlock(tab, token, who, block) {
    const entry = modules.get(String(block.module || ''));
    const box = document.createElement('section');
    box.className = 'wf-module-gallery';
    box.dataset.module = String(block.module || '');
    const kicker = document.createElement('div');
    kicker.className = 'hearth-detail-kicker';
    DovahHubI18n.setText(kicker, String(block.title || ''));
    const grid = document.createElement('div');
    grid.className = 'wf-module-gallery__grid';
    block.shields.forEach(function (shield) {
      if (!shield || typeof shield.key !== 'string' || !shield.name) return;
      const tile = document.createElement('div');
      tile.className = 'wf-module-gallery__shield';
      tile.dataset.key = shield.key;
      const arms = document.createElement('img');
      arms.className = 'wf-module-gallery__arms';
      arms.alt = '';
      arms.hidden = true;
      tile.appendChild(arms);
      if (window.dovahhubShowArms) window.dovahhubShowArms(arms, shield.key);
      const name = document.createElement('b');
      DovahHubI18n.setText(name, String(shield.name));
      tile.appendChild(name);
      if (shield.caption) {
        const caption = document.createElement('small');
        DovahHubI18n.setText(caption, String(shield.caption));
        tile.appendChild(caption);
      }
      if (shield.blazon) {
        const blazon = document.createElement('small');
        blazon.className = 'wf-module-gallery__blazon';
        DovahHubI18n.setText(blazon, String(shield.blazon));
        DovahHubI18n.setAttribute(blazon, 'title', String(shield.blazon));
        tile.appendChild(blazon);
      }
      if (shield.action && shield.actionLabel && entry && entry.api) {
        const button = document.createElement('button');
        button.type = 'button';
        button.className = 'hearth-proof-button wf-module-section-action';
        button.dataset.meridianId = 'section-' + tab + '-' + entry.id + '-' + shield.action + '-' + shield.key;
        DovahHubI18n.setText(button, String(shield.actionLabel));
        button.addEventListener('click', function () {
          if (sectionAsks[tab] !== token) return;  // the gallery changed under the press
          button.disabled = true;
          entry.api.call('sectionAction', { tab: String(tab), actor: shield.key, action: String(shield.action) }).then(function (reply) {
            const said = reply && typeof reply === 'object' ? String(reply.message || reply.error || '') : '';
            if (sectionWho[tab] !== who) return;
            if (said) sectionNotes[tab + '|' + entry.id] = said;
            window.dovahhubModuleSectionsFor(tab, who);
          });
        });
        tile.appendChild(button);
      }
      grid.appendChild(tile);
    });
    box.append(kicker, grid);
    const said = sectionNotes[tab + '|' + String(block.module || '')];
    if (said) {
      delete sectionNotes[tab + '|' + String(block.module || '')];
      const note = document.createElement('p');
      note.className = 'hearth-detail-note';
      note.setAttribute('aria-live', 'polite');
      DovahHubI18n.setText(note, said);
      box.appendChild(note);
    }
    return box;
  }

  window.dovahhubModuleSectionsReply = function (token, tab, blocks) {
    if (sectionAsks[tab] !== token) return;  // another page's, or an older ask
    const host = document.querySelector('[data-module-sections="' + CSS.escape(String(tab)) + '"]');
    if (!host) return;
    host.replaceChildren();
    const who = sectionWho[tab];
    (Array.isArray(blocks) ? blocks : []).forEach(function (block) {
      if (block && Array.isArray(block.shields)) {
        if (block.shields.length) host.appendChild(galleryBlock(tab, token, who, block));
        return;
      }
      if (!block || typeof block !== 'object' || !Array.isArray(block.rows) || !block.rows.some(function (row) { return row && typeof row === 'object'; })) return;
      const entry = modules.get(String(block.module || ''));
      const rule = document.createElement('div');
      rule.className = 'hearth-rule';
      const kicker = document.createElement('div');
      kicker.className = 'hearth-detail-kicker';
      DovahHubI18n.setText(kicker, String(block.title || ''));
      const facts = document.createElement('dl');
      facts.className = 'hearth-facts';
      facts.dataset.module = String(block.module || '');
      block.rows.forEach(function (row) {
        // API review L13: a row that isn't an object (one add-on's slip) is left out; it used to throw here and leave
        // every add-on's section on the tab empty.
        if (!row || typeof row !== 'object') return;
        const item = document.createElement('div');
        const term = document.createElement('dt');
        DovahHubI18n.setText(term, String(row.label || ''));
        const value = document.createElement('dd');
        if (row.action && entry && entry.api && typeof block.actor === 'string') {
          // A row the module made a button: it hears "sectionAction", then the tab asks for its rows again.
          const button = document.createElement('button');
          button.type = 'button';
          button.className = 'hearth-proof-button wf-module-section-action';
          button.dataset.meridianId = 'section-' + tab + '-' + entry.id + '-' + row.action;
          DovahHubI18n.setText(button, String(row.value || row.label));
          button.addEventListener('click', function () {
            if (sectionAsks[tab] !== token) return;  // the rows changed under the press
            button.disabled = true;
            entry.api.call('sectionAction', { tab: String(tab), actor: block.actor, action: String(row.action) }).then(function (reply) {
              const said = reply && typeof reply === 'object' ? String(reply.message || reply.error || '') : '';
              if (sectionWho[tab] !== who) return;  // the tab shows someone else now
              if (said) sectionNotes[tab + '|' + entry.id] = said;
              window.dovahhubModuleSectionsFor(tab, who);
            });
          });
          value.appendChild(button);
        } else {
          DovahHubI18n.setText(value, (row.value === undefined || row.value === null || row.value === '' ? '\u2014' : String(row.value)));
        }
        item.append(term, value);
        facts.appendChild(item);
      });
      host.append(rule, kicker, facts);
      // The module's answer to the last press, shown once under its rows.
      const said = sectionNotes[tab + '|' + String(block.module || '')];
      if (said) {
        delete sectionNotes[tab + '|' + String(block.module || '')];
        const note = document.createElement('p');
        note.className = 'hearth-detail-note';
        note.setAttribute('aria-live', 'polite');
        DovahHubI18n.setText(note, said);
        host.appendChild(note);
      }
    });
    host.hidden = !host.children.length;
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
      tr.className = row.state === 'absent' ? 'is-absent' : 'is-present';
      if (!row.suite) tr.classList.add('is-other');
      [row.name, row.version || '—', status].forEach(function (text, index) {
        const td = document.createElement(index === 0 ? 'th' : 'td');
        if (index === 0) td.scope = 'row';
        DovahHubI18n.setText(td, String(text));
        if (index === 0 && row.dll) DovahHubI18n.setAttribute(td, "title", row.dll);
        tr.appendChild(td);
      });
      suiteRows.appendChild(tr);
    });
  };

  // ---- Settings, Diagnostics: the suite self-test (DHUB-74). Shown only when DovahHub.ini [Debug] bSelfTest=1; native runs
  // it and sends the rows as they come (window.dovahhubSelfTestRow) and the whole state (window.dovahhubSelfTestState). ----
  const selfTest = document.getElementById('selftest');
  const selfTestRun = document.getElementById('selftest-run');
  const selfTestStatus = document.getElementById('selftest-status');
  const selfTestTable = document.getElementById('selftest-table');
  const selfTestRows = document.getElementById('selftest-rows');
  const selfTestStage = document.getElementById('selftest-stage');
  let selfTestRunId = '', selfTestCount = 0;
  function selfTestRow(row) {
    if (!selfTestRows || !row || typeof row.module !== 'string' || row.n !== selfTestCount) return;  // in order, once each
    selfTestCount += 1;
    const tr = document.createElement('tr');
    let cells;
    if (row.done) {
      tr.className = 'is-done';
      cells = [row.module, '', '', DovahHubI18n.phrase('{0} passed, {1} failed, {2} skipped', [row.pass, row.fail, row.skip])];
    } else {
      const result = String(row.result || '');
      tr.className = 'is-' + result;
      cells = [row.module, String(row.step || ''), result.toUpperCase(), String(row.detail || '')];
    }
    cells.forEach(function (text, index) {
      const td = document.createElement(index === 0 ? 'th' : 'td');
      if (index === 0) td.scope = 'row';
      DovahHubI18n.setText(td, text);
      tr.appendChild(td);
    });
    selfTestRows.appendChild(tr);
    selfTestTable.hidden = false;
  }
  window.dovahhubSelfTestRow = selfTestRow;
  window.dovahhubSelfTestState = function (state) {
    if (!selfTest || !state || typeof state !== 'object') return;
    selfTest.hidden = !state.enabled;
    if (selfTestRun) selfTestRun.disabled = !!state.running;
    if (selfTestStage) {
      const was = selfTestStage.hidden;
      selfTestStage.hidden = !state.running;
      // DHUB-112: a run's box comes into view as it appears, so its previews are drawn.
      if (was && !selfTestStage.hidden && window.dovahhubBringIntoView) window.dovahhubBringIntoView(selfTestStage);
    }
    if (state.runId !== selfTestRunId || !Array.isArray(state.rows) || state.rows.length < selfTestCount) {
      selfTestRunId = String(state.runId || '');
      selfTestCount = 0;
      if (selfTestRows) selfTestRows.replaceChildren();
      if (selfTestTable) selfTestTable.hidden = true;
    }
    (Array.isArray(state.rows) ? state.rows : []).forEach(selfTestRow);
    if (!selfTestStatus) return;
    const totals = state.totals || {};
    if (state.running) {
      DovahHubI18n.setText(selfTestStatus, DovahHubI18n.phrase('Running: {0}', [state.current || '\u2026']));
    } else if (state.finished) {
      const parts = [DovahHubI18n.phrase('Done: {0} passed, {1} failed, {2} skipped.', [totals.pass || 0, totals.fail || 0, totals.skip || 0]),
                     ' ', DovahHubI18n.phrase('Written to {0} in the SKSE log folder.', [state.file || ''])];
      if (Array.isArray(state.without) && state.without.length) parts.push(' ', DovahHubI18n.phrase('No self-test: {0}', [state.without.join(', ')]));
      DovahHubI18n.setText(selfTestStatus, DovahHubI18n.join(parts));
    } else {
      DovahHubI18n.setText(selfTestStatus, '');
    }
  };
  window.dovahhubSelfTestRefused = function (why) {
    if (!selfTestStatus) return;
    DovahHubI18n.setText(selfTestStatus, why === 'running' ? DovahHubI18n.phrase('A self-test is already running.')
                                                           : DovahHubI18n.phrase('The self-test is off: set bSelfTest=1 under [Debug] in DovahHub.ini.'));
  };
  if (selfTestRun) {
    selfTestRun.addEventListener('click', function () {
      if (typeof window.dovahhubSelfTestRun !== 'function') return;
      const asked = window.dovahhubConfirm
        ? window.dovahhubConfirm({ text: DovahHubI18n.phrase('This changes the current save. Use a save you can throw away.'), yes: DovahHubI18n.phrase('Run self-test'), danger: true })
        : Promise.resolve(window.confirm(String(DovahHubI18n.phrase('This changes the current save. Use a save you can throw away.'))));
      asked.then(function (yes) {
        if (!yes) return;
        // The 3D box goes on screen first: DovahHub's own preview check draws and captures in it.
        if (selfTestStage) { selfTestStage.hidden = false; selfTestStage.scrollIntoView({ block: 'nearest' }); }
        window.dovahhubSelfTestRun('{}');
      });
    });
  }
})();
