// DHUB-195: moved from index.html's page script as it was (its "Mods" and "Changing options" sections). index.html
// calls DovahHubPageMods where they were, passing what they use from the page (P, N, controlLabel, icon, moveHighlight, isFollowingHighlight, emptyState, activeRoute, renderPrompts)
// and taking back what the page uses (modsOptions, MCM_GAMEPAD_CONTROLS, enterModsTab, modDialog, modDialogOpen, sendModAction, closeModDialog, modsState), so it runs at the same moment
// with the same names. The controller-highlight flag crosses as a getter and the open dialog goes back through
// modsState, as a let copied at load would stay as it was then (DHUB-202).
window.DovahHubPageMods = function (page) {
    const P = page.P, N = page.N, controlLabel = page.controlLabel, icon = page.icon, moveHighlight = page.moveHighlight, isFollowingHighlight = page.isFollowingHighlight, emptyState = page.emptyState, activeRoute = page.activeRoute, renderPrompts = page.renderPrompts;
    // --- Mods. Native runs SkyUI's own MCM functions on each mod's menu script and reads the
    // options they build. The list arrives through dovahhubSetMods, a page through
    // dovahhubSetModPage, an option's help through dovahhubSetModInfo. ---
    const modsTab = document.querySelector('.hearth-route-tab[data-route="mods"]');
    const modsRail = document.getElementById('mods-rail');
    const modsSearchInput = document.getElementById('mods-search');
    const modsTitle = document.getElementById('mods-title');
    const modsDescription = document.getElementById('mods-description');
    const modsCount = document.getElementById('mods-count');
    const modsPages = document.getElementById('mods-pages');
    const modsOptions = document.getElementById('mods-options');
    const modsStatus = document.getElementById('mods-status');
    const MCM_TYPE = { empty: 0, header: 1, text: 2, toggle: 3, slider: 4, menu: 5, color: 6, keymap: 7, input: 8 };
    const MCM_TYPE_LABELS = ['', P('Section'), P('Text'), P('Switch'), P('Slider'), P('Dropdown'), P('Colour'), P('Key'), P('Text entry')];
    const MCM_FLAG_DISABLED = 0x01;
    // SkyUI's key codes: DirectInput scan codes for the keyboard, 256+ for
    // the mouse, 266+ for controller buttons (the same as SKSE's Input).
    const MCM_KEY_NAMES = (function () {
      const names = { 1: 'Esc', 12: '-', 13: '=', 14: DovahHubI18n.message("s_88d130a66de8"), 15: DovahHubI18n.message("s_fe06eb6459c8"), 26: '[', 27: ']', 28: DovahHubI18n.message("s_2b9eceb7a86a"), 29: DovahHubI18n.message("s_d5eea28930c6"),
        39: ';', 40: '\'', 41: '`', 42: DovahHubI18n.message("s_494064e70529"), 43: '\\', 51: ',', 52: '.', 53: '/', 54: DovahHubI18n.message("s_26a36a6dade2"), 55: DovahHubI18n.message("s_d9b7ea6a730e"),
        56: DovahHubI18n.message("s_c689a8e45c1c"), 57: DovahHubI18n.message("s_6d8c9b124d52"), 58: DovahHubI18n.message("s_2e1767e4b47f"), 69: DovahHubI18n.message("s_5f65544433ad"), 70: DovahHubI18n.message("s_d8ce68357f34"), 71: DovahHubI18n.message("s_7f599763d1d2"), 72: DovahHubI18n.message("s_ae73240d727f"), 73: DovahHubI18n.message("s_57512206c84e"),
        74: DovahHubI18n.message("s_7e7824875302"), 75: DovahHubI18n.message("s_20366cbf7ada"), 76: DovahHubI18n.message("s_c362796219e3"), 77: DovahHubI18n.message("s_73b3ec7af422"), 78: DovahHubI18n.message("s_20b3b8a4760b"), 79: DovahHubI18n.message("s_84584aefa3e4"), 80: DovahHubI18n.message("s_00abc6fb0235"), 81: DovahHubI18n.message("s_92a2b0c04a9c"), 82: DovahHubI18n.message("s_bb8c70bafb75"),
        83: DovahHubI18n.message("s_3980b18d9661"), 87: 'F11', 88: 'F12', 156: DovahHubI18n.message("s_d1ac36560ae8"), 157: DovahHubI18n.message("s_c797b60a5e53"), 181: DovahHubI18n.message("s_6d880c0ccf76"), 183: DovahHubI18n.message("s_eeb06ea0962c"),
        184: DovahHubI18n.message("s_cdd21f785881"), 197: DovahHubI18n.message("s_781961bc81c2"), 199: DovahHubI18n.message("s_70f8bb9a8a53"), 200: DovahHubI18n.message("s_2038bdec9210"), 201: DovahHubI18n.message("s_5c77b5722c41"), 203: DovahHubI18n.message("s_8ae1c34bd37f"), 205: DovahHubI18n.message("s_954daa8b0033"), 207: DovahHubI18n.message("s_a2bb9d34b8a1"),
        208: DovahHubI18n.message("s_bf93e5ce8bc1"), 209: DovahHubI18n.message("s_eebe8b4d2778"), 210: DovahHubI18n.message("s_95802daab3a2"), 211: DovahHubI18n.message("s_f6fdbe48dc54"),
        256: DovahHubI18n.message("s_5b0cd37a669b"), 257: DovahHubI18n.message("s_e1b5767fcb7e"), 258: DovahHubI18n.message("s_4c7bdd811c9f"), 259: DovahHubI18n.message("s_94e94025bcc2"), 260: DovahHubI18n.message("s_037728776743"), 261: DovahHubI18n.message("s_29be9002b774"),
        262: DovahHubI18n.message("s_27e14b6d7bb4"), 263: DovahHubI18n.message("s_614b8300b916"), 264: DovahHubI18n.message("s_747956308395"), 265: DovahHubI18n.message("s_aeef5350092e") };
      '1234567890'.split('').forEach(function (c, i) { names[2 + i] = c; });
      [['QWERTYUIOP', 16], ['ASDFGHJKL', 30], ['ZXCVBNM', 44]].forEach(function (row) {
        row[0].split('').forEach(function (c, i) { names[row[1] + i] = c; });
      });
      for (let i = 0; i < 10; ++i) names[59 + i] = 'F' + (i + 1);
      return names;
    })();
    const MCM_GAMEPAD_CONTROLS = ['dpadUp', 'dpadDown', 'dpadLeft', 'dpadRight', 'start', 'back', 'leftThumb', 'rightThumb',
      'leftShoulder', 'rightShoulder', 'south', 'east', 'west', 'north', 'leftTrigger', 'rightTrigger'];
    let modsAvailable = null;   // null until the first list arrives
    let latestMods = [];
    let modsSearchQuery = '';
    // Grouped like MCM super SEEDED's Mod Configuration: ABC, DEF, ... XYZ by first letter, then
    // OTHER. One group is open at a time; a search shows every match ungrouped.
    const MOD_GROUPS = ['ABC', 'DEF', 'GHI', 'JKL', 'MNO', 'PQR', 'ST', 'UVW', 'XYZ'];
    let openModGroup = null;
    let modPage = null;         // { id, name, pages, page, options }
    let openModId = null;       // the mod native has open
    let lastModName = '';       // reopened when the tab comes back
    let selectedModOption = null;
    let modsWaiting = false;

    function mcmKeyName(code) {
      if (!Number.isFinite(code) || code < 0) return P('None');
      if (code >= 266 && code < 266 + MCM_GAMEPAD_CONTROLS.length) return controlLabel(MCM_GAMEPAD_CONTROLS[code - 266]);
      return MCM_KEY_NAMES[code] || P('Key {0}', [code]);
    }

    // SkyUI slider format strings: {N} is the value with N decimals.
    function mcmSliderText(format, value) {
      if (!Number.isFinite(value)) return '—';
      if (!format || !/\{\d\}/.test(format)) return format || String(value);
      return format.replace(/\{(\d)\}/g, function (_, digits) { return value.toFixed(Number(digits)); });
    }

    // MCM texts may carry the HTML SkyUI's text fields understand (<font color=...>, <br>, &amp;);
    // shown as plain text here.
    function mcmPlain(value) {
      if (typeof value !== 'string' || value.indexOf('<') < 0 && value.indexOf('&') < 0) return typeof value === 'string' ? value : '';
      // DOMParser: nothing in a mod's text runs or loads.
      const doc = new DOMParser().parseFromString(value.replace(/<br\s*\/?>/gi, '\n'), 'text/html');
      return (doc.body.textContent || '').trim();
    }

    function mcmColorText(value) {
      return '#' + ((Number(value) >>> 0) & 0xFFFFFF).toString(16).padStart(6, '0').toUpperCase();
    }

    function mcmValueText(option) {
      switch (option.type) {
        case MCM_TYPE.toggle: return option.number !== 0 ? P('On') : P('Off');
        case MCM_TYPE.slider: return mcmSliderText(option.value, option.number);
        case MCM_TYPE.color: return mcmColorText(option.number);
        case MCM_TYPE.keymap: return mcmKeyName(option.number);
        default: return option.value;
      }
    }

    // SkyUI lays options out in two columns (even positions left, odd right). Shown here as one: the
    // left column, then the right, with gaps trimmed at the ends and not doubled.
    function mcmColumnOrder(options) {
      const column = function (side) {
        const list = options.filter(function (o) { return o.index % 2 === side; });
        const out = [];
        list.forEach(function (o) {
          if (o.type === MCM_TYPE.empty && (out.length === 0 || out[out.length - 1].type === MCM_TYPE.empty)) return;
          out.push(o);
        });
        while (out.length && out[out.length - 1].type === MCM_TYPE.empty) out.pop();
        return out;
      };
      const left = column(0);
      const right = column(1);
      if (left.length && right.length && right[0].type !== MCM_TYPE.header) {
        left.push({ index: -1, type: MCM_TYPE.empty, flags: 0, text: '', value: '', number: 0 });
      }
      return left.concat(right);
    }

    function setModsStatus(text, ok) {
      DovahHubI18n.setText(modsStatus, N(text || ''));
      modsStatus.className = 'hearth-item-action-status' + (text ? (ok ? ' is-ok' : ' is-warning') : '');
    }

    function modGroupOf(name) {
      const first = (name.match(/[A-Za-z]/) ? name.trim().charAt(0) : '').toUpperCase();
      return MOD_GROUPS.find(function (group) { return group.indexOf(first) >= 0 && first; }) || 'OTHER';
    }

    function modRailButton(mod) {
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'hearth-rail-item' + (modsSearchQuery ? '' : ' is-sub') + (modPage && modPage.id === mod.id ? ' is-selected' : '');
      button.dataset.meridianId = 'mod-' + mod.id;
      const label = document.createElement('span');
      const b = document.createElement('b');
      DovahHubI18n.setText(b, mod.name);
      label.appendChild(b);
      button.append(icon('nav-mods', 'hearth-rail-item__icon'), label);
      button.addEventListener('click', function () { openMod(mod); });
      return button;
    }

    function renderModsRail() {
      const focusedId = document.activeElement && modsRail.contains(document.activeElement) ? document.activeElement.dataset.meridianId : '';
      modsRail.replaceChildren();
      DovahHubI18n.setText(modsCount, DovahHubI18n.join([latestMods.length, (latestMods.length === 1 ? DovahHubI18n.message("s_9e250491b6ba") : DovahHubI18n.message("s_da1deacb965e"))]));
      if (modsSearchQuery) {
        latestMods.filter(function (mod) { return mod.name.toLowerCase().includes(modsSearchQuery); })
          .forEach(function (mod) { modsRail.appendChild(modRailButton(mod)); });
      } else {
        const groups = {};
        latestMods.forEach(function (mod) { (groups[modGroupOf(mod.name)] = groups[modGroupOf(mod.name)] || []).push(mod); });
        MOD_GROUPS.concat(['OTHER']).forEach(function (group) {
          const mods = groups[group] || [];
          const open = openModGroup === group;
          const header = document.createElement('button');
          header.type = 'button';
          header.className = 'hearth-rail-item wf-mod-group' + (open ? ' is-open' : '');
          header.dataset.meridianId = 'mod-group-' + group;
          header.setAttribute('aria-expanded', open ? 'true' : 'false');
          header.disabled = mods.length === 0;
          DovahHubI18n.setHTML(header, "<span><b></b></span><small class=\"hearth-rail-count\"></small>");
          DovahHubI18n.setText(header.querySelector('b'), group);
          DovahHubI18n.setText(header.querySelector('small'), String(mods.length));
          header.addEventListener('click', function () {
            openModGroup = open ? null : group;
            renderModsRail();
            const again = modsRail.querySelector('[data-meridian-id="mod-group-' + group + '"]');
            if (again) moveHighlight(again);
          });
          modsRail.appendChild(header);
          if (open) mods.forEach(function (mod) { modsRail.appendChild(modRailButton(mod)); });
        });
      }
      if (focusedId) {
        const again = modsRail.querySelector('[data-meridian-id="' + focusedId + '"]');
        if (again && document.activeElement !== again) again.focus({ preventScroll: true });
      }
    }

    function showModOptionDetails(option, info) {
      const changeable = !!option && !(option.flags & MCM_FLAG_DISABLED) && option.type >= MCM_TYPE.text;
      document.getElementById('mods-option-change').hidden = !changeable;
      document.getElementById('mods-option-default').hidden = !changeable;
      DovahHubI18n.setText(document.getElementById('mods-detail-name'), (option ? (option.text || '—') : '—'));
      DovahHubI18n.setText(document.getElementById('mods-detail-kind'), (option ? [MCM_TYPE_LABELS[option.type], mcmValueText(option)].filter(Boolean).join(' · ') : DovahHubI18n.message("s_a03ff4d886b2")));
      DovahHubI18n.setText(document.getElementById('mods-detail-info'), ((info || '')));
    }

    function modOptionRow(option) {
      if (option.type === MCM_TYPE.empty) {
        const gap = document.createElement('div');
        gap.className = 'hearth-mod-gap';
        gap.style.height = '1rem';
        return gap;
      }
      if (option.type === MCM_TYPE.header) {
        const header = document.createElement('div');
        header.className = 'hearth-detail-kicker';
        header.style.marginTop = '.9rem';
        DovahHubI18n.setText(header, option.text);
        return header;
      }
      const row = document.createElement('div');
      row.className = 'hearth-setting-row dv-setting-row hearth-mod-option' +
        (option.flags & MCM_FLAG_DISABLED ? ' is-muted' : '') +
        (selectedModOption === option.index ? ' is-selected' : '');
      row.tabIndex = 0;
      row.dataset.meridianId = 'mod-option-' + option.index;
      const label = document.createElement('div');
      label.className = 'hearth-setting-label dv-setting-row__label';
      const b = document.createElement('b');
      DovahHubI18n.setText(b, option.text);
      label.appendChild(b);
      row.appendChild(label);
      if (option.type === MCM_TYPE.toggle) {
        const toggle = document.createElement('span');
        toggle.className = 'hearth-toggle dv-toggle';
        toggle.setAttribute('aria-checked', option.number !== 0 ? 'true' : 'false');
        const track = document.createElement('span');
        track.className = 'hearth-toggle__track dv-toggle__track';
        track.appendChild(document.createElement('i'));
        const text = document.createElement('span');
        text.className = 'hearth-toggle__text';
        DovahHubI18n.setText(text, mcmValueText(option));
        toggle.append(track, text);
        row.appendChild(toggle);
      } else {
        const value = document.createElement('span');
        value.className = 'hearth-loot-cell';
        const strong = document.createElement('b');
        DovahHubI18n.setText(strong, mcmValueText(option));
        if (option.type === MCM_TYPE.color) {
          const swatch = document.createElement('i');
          swatch.style.cssText = 'display:inline-block;width:1em;height:1em;margin-right:.5em;vertical-align:-.15em;border:1px solid var(--line-soft);background:' + mcmColorText(option.number);
          strong.prepend(swatch);
        }
        value.appendChild(strong);
        row.appendChild(value);
      }
      row.addEventListener('click', function () {
        const already = selectedModOption === option.index;
        selectedModOption = option.index;
        modsOptions.querySelectorAll('.hearth-mod-option').forEach(function (r) { r.classList.toggle('is-selected', r === row); });
        showModOptionDetails(option, already ? document.getElementById('mods-detail-info').textContent : '');
        if (!already && typeof window.dovahhubHighlightModOption === 'function') {
          window.dovahhubHighlightModOption(JSON.stringify({ id: modPage.id, index: option.index }));
        }
        // The D-pad highlight only selects; A or a click changes it.
        if (!isFollowingHighlight()) activateModOption(option);
      });
      return row;
    }

    function renderModPage() {
      modsOptions.replaceChildren();
      modsPages.replaceChildren();
      modsPages.hidden = true;

      if (modsAvailable === false) {
        DovahHubI18n.setText(modsTitle, DovahHubI18n.message("s_f7320a394c67"));
        DovahHubI18n.setText(modsDescription, DovahHubI18n.message("s_0547691e2b60"));
        modsOptions.appendChild(emptyState(DovahHubI18n.message("s_0764254b846e"), DovahHubI18n.message("s_a4eb30196919"), true));
        showModOptionDetails(null, '');
        return;
      }
      if (!modPage) {
        DovahHubI18n.setText(modsTitle, DovahHubI18n.message("s_f7320a394c67"));
        DovahHubI18n.setText(modsDescription, DovahHubI18n.message("s_c36d97c04037"));
        modsOptions.appendChild(modsAvailable === null || modsWaiting
          ? emptyState(DovahHubI18n.message("s_ed6f1e56d7f7"), DovahHubI18n.message("s_59226faab38c"))
          : latestMods.length === 0
            ? emptyState(DovahHubI18n.message("s_4810c46e4fef"), DovahHubI18n.message("s_ce8b64255804"), true)
            : emptyState(DovahHubI18n.message("s_c3793c8a6580"), DovahHubI18n.message("s_7bef334bc697"), true));
        showModOptionDetails(null, '');
        return;
      }

      DovahHubI18n.setText(modsTitle, modPage.name);
      DovahHubI18n.setText(modsDescription, (modsWaiting ? DovahHubI18n.message("s_f3bfb40851de", [modPage.name]) : (modPage.pages.length > 1 ? DovahHubI18n.message("s_29d441ba1967") : DovahHubI18n.message("s_052ed15e5188"))));
      if (modPage.pages.length > 0) {
        modsPages.hidden = false;
        modPage.pages.forEach(function (name, index) {
          const chip = document.createElement('button');
          chip.type = 'button';
          chip.className = 'hearth-filter-chip' + (index === modPage.page ? ' is-selected' : '');
          DovahHubI18n.setText(chip, name);
          chip.dataset.meridianId = 'mod-page-' + index;
          chip.addEventListener('click', function () { openModPage(index); });
          modsPages.appendChild(chip);
        });
      }

      const options = mcmColumnOrder(modPage.options);
      if (!options.some(function (o) { return o.type !== MCM_TYPE.empty; })) {
        modsOptions.appendChild(modsWaiting
          ? emptyState(DovahHubI18n.message("s_f3bfb40851de", [modPage.name]), DovahHubI18n.message("s_a9456524752f"))
          : emptyState(DovahHubI18n.message("s_2ba6cf30b96c"), modPage.pages.length > 0 ? DovahHubI18n.message("s_f1876f341f7e") : DovahHubI18n.message("s_d790428a1fa0")));
        showModOptionDetails(null, '');
        return;
      }
      const focusedOption = document.activeElement && modsOptions.contains(document.activeElement) ? document.activeElement.dataset.meridianId : '';
      options.forEach(function (option) { modsOptions.appendChild(modOptionRow(option)); });
      if (focusedOption) {
        const again = modsOptions.querySelector('[data-meridian-id="' + focusedOption + '"]');
        if (again) moveHighlight(again);
      }
      const selected = modPage.options.find(function (o) { return o.index === selectedModOption; });
      if (!selected) showModOptionDetails(null, '');
    }

    function openMod(mod) {
      if (!mod || typeof window.dovahhubOpenMod !== 'function') return;
      openModGroup = modGroupOf(mod.name);
      lastModName = mod.name;
      openModId = mod.id;
      modPage = { id: mod.id, name: mod.name, pages: [], page: -1, options: [] };
      selectedModOption = null;
      modsWaiting = true;
      setModsStatus('');
      renderModsRail();
      renderModPage();
      window.dovahhubOpenMod(JSON.stringify({ id: mod.id }));
    }

    function openModPage(index) {
      if (!modPage || modsWaiting || typeof window.dovahhubOpenModPage !== 'function') return;
      modPage.page = index;
      selectedModOption = null;
      modsWaiting = true;
      renderModPage();
      window.dovahhubOpenModPage(JSON.stringify({ id: modPage.id, page: index }));
    }

    function enterModsTab() {
      modsAvailable = modsAvailable === false ? null : modsAvailable;
      modPage = null;
      openModId = null;
      modsWaiting = true;
      renderModPage();
      if (typeof window.dovahhubGetMods === 'function') window.dovahhubGetMods('{}');
    }

    function leaveModsTab() {
      if (openModId !== null && typeof window.dovahhubCloseMod === 'function') window.dovahhubCloseMod('{}');
      openModId = null;
      modPage = null;
      modsWaiting = false;
    }

    document.querySelectorAll('.hearth-route-tab[data-route]').forEach(function (tab) {
      tab.addEventListener('click', function () {
        if (tab.dataset.route === 'mods') enterModsTab();
        else if (openModId !== null || modPage) leaveModsTab();
      });
    });

    modsSearchInput.addEventListener('input', function () {
      modsSearchQuery = modsSearchInput.value.trim().toLowerCase();
      renderModsRail();
    });

    document.getElementById('mods-game-menu').addEventListener('click', function () {
      if (typeof window.dovahhubOpenGameMenu === 'function') window.dovahhubOpenGameMenu('{}');
    });

    window.dovahhubSetMods = function (payload) {
      modsAvailable = !!(payload && payload.available === true);
      const mods = payload && Array.isArray(payload.mods) ? payload.mods : [];
      // No nameless entries.
      latestMods = mods.filter(function (m) {
        return m && Number.isInteger(m.id) && typeof m.name === 'string' && /[A-Za-z0-9]/.test(mcmPlain(m.name));
      }).map(function (m) { return { id: m.id, name: mcmPlain(m.name) }; });
      modsWaiting = false;
      renderModsRail();
      renderModPage();
      // Back on the tab: reopen the mod that was open before.
      const previous = lastModName && latestMods.find(function (m) { return m.name === lastModName; });
      if (previous && activeRoute() === 'mods' && !modPage) openMod(previous);
    };

    // DHUB-214: the built-in list's "Settings" on a mod: DovahHub comes up on this tab with that mod open. The tab
    // reopens lastModName when its list arrives (dovahhubSetMods); when the list is here already, it opens now.
    window.dovahhubShowModNamed = function (name) {
      if (typeof name !== 'string' || !name) return;
      lastModName = mcmPlain(name);
      const found = activeRoute() === 'mods' && !modsWaiting && latestMods.find(function (m) { return m.name === lastModName; });
      if (found && (!modPage || modPage.id !== found.id)) openMod(found);
    };

    window.dovahhubSetModPage = function (payload) {
      if (!payload || !modPage || payload.id !== modPage.id) return;
      if (modsStatus.textContent === 'Working…') setModsStatus('');
      const text = function (value) { return mcmPlain(value); };
      const options = Array.isArray(payload.options) ? payload.options : [];
      modPage = {
        id: payload.id,
        name: text(payload.name) || modPage.name,
        pages: Array.isArray(payload.pages) ? payload.pages.map(text) : [],
        page: Number.isInteger(payload.page) ? payload.page : -1,
        options: options.filter(function (o) {
          return o && Number.isInteger(o.index) && Number.isInteger(o.type) && o.type >= 0 && o.type <= MCM_TYPE.input;
        }).map(function (o) {
          return {
            index: o.index,
            type: o.type,
            flags: Number.isInteger(o.flags) ? o.flags : 0,
            text: text(o.text),
            value: text(o.value),
            number: Number.isFinite(o.number) ? o.number : 0
          };
        })
      };
      modsWaiting = false;
      // Many mods leave their start page blank (or show a picture there):
      // go straight to the first page, as the player would.
      if (modPage.page === -1 && modPage.pages.length > 0 &&
          !modPage.options.some(function (o) { return o.type !== MCM_TYPE.empty; })) {
        renderModsRail();
        openModPage(0);
        return;
      }
      renderModsRail();
      renderModPage();
    };

    // --- Changing options. A (or a click) does what the game's menu does: a switch or text option
    // is pressed at once; a slider, dropdown, colour or text entry opens a dialog with the mod's own
    // range and choices; a key option waits for the next key. Native calls the mod's own
    // SKI_ConfigBase functions and reads the page again.
    const modDialog = document.getElementById('mod-dialog');
    const modDialogBody = document.getElementById('mod-dialog-body');
    const modDialogButtons = document.getElementById('mod-dialog-buttons');
    let modDialogState = null;   // { kind, index, option, value, ... }
    const DX_KEYS = (function () {
      const map = { Escape: 1, Minus: 12, Equal: 13, Backspace: 14, Tab: 15, BracketLeft: 26, BracketRight: 27, Enter: 28,
        ControlLeft: 29, Semicolon: 39, Quote: 40, Backquote: 41, ShiftLeft: 42, Backslash: 43, Comma: 51, Period: 52, Slash: 53,
        ShiftRight: 54, NumpadMultiply: 55, AltLeft: 56, Space: 57, CapsLock: 58, NumLock: 69, ScrollLock: 70, Numpad7: 71,
        Numpad8: 72, Numpad9: 73, NumpadSubtract: 74, Numpad4: 75, Numpad5: 76, Numpad6: 77, NumpadAdd: 78, Numpad1: 79,
        Numpad2: 80, Numpad3: 81, Numpad0: 82, NumpadDecimal: 83, F11: 87, F12: 88, NumpadEnter: 156, ControlRight: 157,
        NumpadDivide: 181, PrintScreen: 183, AltRight: 184, Pause: 197, Home: 199, ArrowUp: 200, PageUp: 201, ArrowLeft: 203,
        ArrowRight: 205, End: 207, ArrowDown: 208, PageDown: 209, Insert: 210, Delete: 211 };
      '1234567890'.split('').forEach(function (d, i) { map['Digit' + d] = 2 + i; });
      'QWERTYUIOP'.split('').forEach(function (c, i) { map['Key' + c] = 16 + i; });
      'ASDFGHJKL'.split('').forEach(function (c, i) { map['Key' + c] = 30 + i; });
      'ZXCVBNM'.split('').forEach(function (c, i) { map['Key' + c] = 44 + i; });
      for (let f = 1; f <= 10; f += 1) map['F' + f] = 58 + f;
      return map;
    })();

    function modDialogOpen() { return !modDialog.hidden; }

    function sendModAction(payload) {
      if (!modPage || typeof window.dovahhubModAction !== 'function') return;
      setModsStatus(DovahHubI18n.message("s_13b7bfcac438"), true);
      window.dovahhubModAction(JSON.stringify(Object.assign({ id: modPage.id }, payload)));
    }

    function closeModDialog() {
      modDialog.hidden = true;
      modDialogState = null;
      const row = modsOptions.querySelector('.hearth-mod-option.is-selected');
      if (row) moveHighlight(row);
      renderPrompts();
    }

    function activateModOption(option) {
      if (!option || (option.flags & MCM_FLAG_DISABLED)) return;
      switch (option.type) {
        case MCM_TYPE.toggle:
        case MCM_TYPE.text:
          sendModAction({ index: option.index, action: 'select' });
          break;
        case MCM_TYPE.slider: sendModAction({ index: option.index, action: 'open', kind: 'slider' }); break;
        case MCM_TYPE.menu: sendModAction({ index: option.index, action: 'open', kind: 'menu' }); break;
        case MCM_TYPE.color: sendModAction({ index: option.index, action: 'open', kind: 'color' }); break;
        case MCM_TYPE.input: sendModAction({ index: option.index, action: 'open', kind: 'input' }); break;
        case MCM_TYPE.keymap: showModDialog({ kind: 'key', index: option.index }, option); break;
        default: break;
      }
    }

    function dialogButton(label, onClick, primary) {
      const b = document.createElement('button');
      b.type = 'button';
      b.className = 'hearth-proof-button' + (primary ? ' is-primary' : '');
      DovahHubI18n.setText(b, label);
      b.addEventListener('click', onClick);
      return b;
    }

    function showModDialog(dialog, option) {
      option = option || (modPage && modPage.options.find(function (o) { return o.index === dialog.index; }));
      modDialogState = Object.assign({ option: option }, dialog);
      DovahHubI18n.setText(document.getElementById('mod-dialog-title'), (option ? option.text : DovahHubI18n.message("s_e31d972229de")));
      modDialogBody.replaceChildren();
      modDialogButtons.replaceChildren();
      const accept = function (action, value, text) {
        sendModAction({ index: dialog.index, action: action, value: value, text: text });
        closeModDialog();
      };
      if (dialog.kind === 'slider') {
        const min = Number.isFinite(dialog.min) ? dialog.min : 0;
        const max = Number.isFinite(dialog.max) && dialog.max > min ? dialog.max : min + 1;
        const step = Number.isFinite(dialog.step) && dialog.step > 0 ? dialog.step : 1;
        const decimals = Math.min(6, (String(step).split('.')[1] || '').length);
        const row = document.createElement('div');
        row.className = 'wf-mod-slider';
        const range = document.createElement('input');
        range.type = 'range'; range.min = String(min); range.max = String(max); range.step = String(step);
        range.value = String(Number.isFinite(dialog.value) ? dialog.value : min);
        DovahHubI18n.setAttribute(range, 'aria-label', option ? option.text : DovahHubI18n.message("s_8dce170de238"));
        const shown = document.createElement('b');
        const show = function () { DovahHubI18n.setText(shown, (option ? mcmSliderText(option.value, Number(range.value)) : Number(range.value).toFixed(decimals))); };
        range.addEventListener('input', show);
        show();
        row.append(range, shown);
        const note = document.createElement('p');
        note.className = 'wf-wardrobe-empty';
        DovahHubI18n.setText(note, DovahHubI18n.message("s_2b38b00ab26a", [min, max, Number.isFinite(dialog.default) ? DovahHubI18n.message("s_9a2b53ab9125", [dialog.default]) : '']));
        modDialogBody.append(row, note);
        modDialogButtons.append(
          dialogButton(DovahHubI18n.message("s_bb54db510a92"), function () { accept('slider', Number(Number(range.value).toFixed(decimals))); }, true),
          Number.isFinite(dialog.default) ? dialogButton(DovahHubI18n.message("s_808d7dca8a74"), function () { range.value = String(dialog.default); show(); }) : DovahHubI18n.textNode(''));
        modDialog.hidden = false;
        moveHighlight(range);
      } else if (dialog.kind === 'menu') {
        const choices = Array.isArray(dialog.choices) ? dialog.choices : [];
        if (!choices.length) {
          const p = document.createElement('p');
          p.className = 'wf-wardrobe-empty';
          DovahHubI18n.setText(p, DovahHubI18n.message("s_6e5254dace49"));
          modDialogBody.appendChild(p);
        }
        const list = document.createElement('div');
        list.className = 'wf-charge__gems';
        choices.forEach(function (text, i) {
          const b = document.createElement('button');
          b.type = 'button';
          b.className = 'wf-charge__gem' + (i === dialog.start ? ' is-current' : '');
          DovahHubI18n.setText(b, DovahHubI18n.join([DovahHubI18n.join([mcmPlain(text), (i === dialog.start ? '  \u2713' : '')]), (i === dialog.default && i !== dialog.start ? DovahHubI18n.message("s_89f59be21650") : '')]));
          b.addEventListener('click', function () { accept('menu', i); });
          list.appendChild(b);
        });
        modDialogBody.appendChild(list);
        modDialog.hidden = false;
        const first = list.querySelector('.is-current') || list.querySelector('button') || document.getElementById('mod-dialog-cancel');
        moveHighlight(first);
      } else if (dialog.kind === 'color') {
        let rgb = Number.isFinite(dialog.value) && dialog.value >= 0 ? dialog.value & 0xffffff : 0xffffff;
        const swatch = document.createElement('span');
        swatch.className = 'wf-wardrobe-swatch';
        const label = document.createElement('b');
        const sliders = [P('Red'), P('Green'), P('Blue')].map(function (name, i) {
          const l = document.createElement('label');
          const span = document.createElement('span');
          DovahHubI18n.setText(span, name);
          const input = document.createElement('input');
          input.type = 'range'; input.min = '0'; input.max = '255'; input.step = '1';
          input.value = String((rgb >> (16 - i * 8)) & 255);
          input.addEventListener('input', function () {
            rgb = (Number(sliders[0].value) << 16) | (Number(sliders[1].value) << 8) | Number(sliders[2].value);
            paint();
          });
          l.append(span, input);
          return input;
        });
        const paint = function () { swatch.style.background = mcmColorText(rgb); DovahHubI18n.setText(label, mcmColorText(rgb)); };
        paint();
        const head = document.createElement('div');
        head.className = 'wf-wardrobe-colour';
        head.append(swatch, label);
        const box = document.createElement('div');
        box.className = 'wf-wardrobe-sliders';
        sliders.forEach(function (input) { box.appendChild(input.parentElement); });
        modDialogBody.append(head, box);
        modDialogButtons.append(dialogButton(DovahHubI18n.message("s_bb54db510a92"), function () { accept('color', rgb); }, true),
          Number.isFinite(dialog.default) && dialog.default >= 0 ? dialogButton(DovahHubI18n.message("s_808d7dca8a74"), function () {
            rgb = dialog.default & 0xffffff;
            sliders.forEach(function (input, i) { input.value = String((rgb >> (16 - i * 8)) & 255); });
            paint();
          }) : DovahHubI18n.textNode(''));
        modDialog.hidden = false;
        moveHighlight(sliders[0]);
      } else if (dialog.kind === 'input') {
        const input = document.createElement('input');
        input.type = 'text';
        input.className = 'wf-wardrobe-name';
        input.maxLength = 1024;
        input.value = typeof dialog.text === 'string' ? dialog.text : '';
        input.addEventListener('keydown', function (event) { if (event.key === 'Enter') { event.preventDefault(); accept('input', 0, input.value); } });
        modDialogBody.appendChild(input);
        modDialogButtons.append(dialogButton(DovahHubI18n.message("s_bb54db510a92"), function () { accept('input', 0, input.value); }, true));
        modDialog.hidden = false;
        input.focus();
        input.select();
      } else if (dialog.kind === 'key') {
        const p = document.createElement('p');
        p.className = 'wf-mod-keywait';
        DovahHubI18n.setText(p, DovahHubI18n.message("s_2a1eb2385e21"));
        modDialogBody.appendChild(p);
        modDialog.hidden = false;
        document.getElementById('mod-dialog-cancel').focus();
      }
      renderPrompts();
    }

    window.dovahhubModDialog = function (dialog) {
      if (!dialog || !modPage || dialog.id !== modPage.id) return;
      setModsStatus('');
      showModDialog(dialog);
    };

    document.getElementById('mod-dialog-cancel').addEventListener('click', closeModDialog);
    modDialog.addEventListener('click', function (event) { if (event.target === modDialog) closeModDialog(); });
    // DHUB-194: Escape closes it when it's the top overlay; a key option takes every other key.
    if (window.DovahHubOverlays) window.DovahHubOverlays.register({ name: 'mod dialog', root: modDialog, close: closeModDialog });
    document.addEventListener('keydown', function (event) {
      if (!modDialogOpen()) return;
      if (modDialogState && modDialogState.kind === 'key') {
        event.preventDefault();
        event.stopImmediatePropagation();
        const code = DX_KEYS[event.code];
        if (code) {
          sendModAction({ index: modDialogState.index, action: 'key', value: code });
          closeModDialog();
        }
        return;
      }
    }, true);

    document.getElementById('mods-option-change').addEventListener('click', function () {
      const option = modPage && modPage.options.find(function (o) { return o.index === selectedModOption; });
      if (option) activateModOption(option);
    });
    document.getElementById('mods-option-default').addEventListener('click', function () {
      if (selectedModOption !== null) sendModAction({ index: selectedModOption, action: 'default' });
    });

    window.dovahhubSetModInfo = function (payload) {
      if (!payload || !modPage || payload.id !== modPage.id || payload.index !== selectedModOption) return;
      const option = modPage.options.find(function (o) { return o.index === payload.index; });
      showModOptionDetails((option || null), mcmPlain(payload.text));
    };

    window.dovahhubModResult = function (result) {
      modsWaiting = false;
      setModsStatus(result && typeof result.message === 'string' ? result.message : '', !!(result && result.ok));
      renderModPage();
    };

    // The open dialog (its kind and the option's index), for the controller's key capture.
    const modsState = {
      dialog: function () { return modDialogState; }
    };
    return { modsOptions, MCM_GAMEPAD_CONTROLS, enterModsTab, modDialog, modDialogOpen, sendModAction, closeModDialog, modsState };
};
