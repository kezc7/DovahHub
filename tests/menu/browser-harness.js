/* Test bridge only: this file is not installed or packaged with the mod. index.html?test adds a "Run
   interface checks" control; index.html?test&demo just shows the mockup's nine mods (for screenshots),
   &pad shows the controller prompts, and &hotkeys adds a Hotkeys section like JOJ's (DMN-35). */
(() => {
  const sample = ['Chronicle', 'DovahDamage', 'DovahHeraldry', 'DovahHub', 'DovahStable', 'DovahWheel', 'DovahWorks', 'Follower Control', 'MiniPets']
    .map(name => ({ id: name.replace(/\s+/g, ''), name }));
  const calls = [];
  const query = new URLSearchParams(location.search);
  const push = state => window.dovahmenu?.setState(JSON.parse(JSON.stringify(state)));
  const base = () => ({ entries: sample, locale: 'en', pad: false, message: '' });
  // DMN-35: hotkeys as JOJ's MCM Helper mods give them (labels already translated by the plugin).
  const hotkeySample = [
    { id: 'OGaze:iHeadKey:General', mod: 'OGaze', label: 'Head tracking', key: 'G', shared: ['OGaze: Force tracking', 'BFCO: HotKey: CombAttack(3rd)'] },
    { id: 'OGaze:iPanelKey:General', mod: 'OGaze', label: 'Open the OGaze panel', key: 'N' },
    { id: 'OGaze:iPovKey:General', mod: 'OGaze', label: 'Look through their eyes', key: 'Y' },
    { id: 'Precision:uToggleKey:Keys', mod: 'Precision', label: 'Toggle hitbox display', key: 'Mouse 4', hidden: true },
    { id: 'TrueDirectionalMovement:uTargetLockKey:Controls', mod: 'True Directional Movement', label: 'Toggle Target Lock Key', key: 'Mouse 5' },
    { id: 'Unslaad:iSkip:General', mod: 'Unslaad', label: 'Scene Skip', key: 'Num 0', shared: ['GLENMORIL: Scene Skip Key'] },
  ];
  const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
  // DMN-41: the plugin's side of hiding, for the pad walk. [HiddenHotkeys] as DovahMenu.ini keeps it (lower-case ids),
  // and the state pushed again after each change, as Hub.cpp's Push() does. "Reloading" rebuilds the page from it, as
  // the next game load does. Off for the older checks, which look at one call at a time.
  const ini = { live: false, hidden: new Set() };
  const fromIni = () => ({ ...base(), pad: true, hotkeys: hotkeySample.map(k => ({ ...k, hidden: ini.hidden.has(k.id.toLowerCase()) })) });
  window.magelight = {
    send(name, arg) {
      calls.push({ name, arg });
      if (name === 'dovahmenu_hide' && ini.live) {
        const [id, on] = String(arg).split('\n');
        on === '1' ? ini.hidden.add(id.toLowerCase()) : ini.hidden.delete(id.toLowerCase());
        setTimeout(() => push(fromIni()), 0);
      }
      if (name === 'dovahmenu_ready') setTimeout(() => {
        push({ ...base(), pad: query.has('pad'), locale: query.get('lang') || 'en', ...(query.has('hotkeys') ? { hotkeys: hotkeySample } : {}) });
        if (query.has('demo')) selectDemo();
      }, 0);
    }
  };
  // The mockup: DovahStable selected with the keyboard, DovahHeraldry with the pad.
  function selectDemo() {
    const id = query.has('hotkeys') ? 'hotkey:OGaze:iHeadKey:General' : query.has('pad') ? 'DovahHeraldry' : 'DovahStable';
    document.querySelector(`.dv-row[data-id="${id}"]`)?.dispatchEvent(new MouseEvent('mouseenter'));
  }
  window.addEventListener('DOMContentLoaded', () => {
    if (query.has('demo')) return;
    const control = document.createElement('details');
    control.id = 'test-controls';
    control.style.cssText = 'position:fixed;left:3px;top:3px;z-index:20;background:#111;color:#fff;font:12px sans-serif;max-width:320px';
    control.innerHTML = '<summary>Browser regression controls</summary><button id="run-tests">Run interface checks</button><pre id="test-results" style="white-space:pre-wrap;max-height:70vh;overflow:auto"></pre>';
    document.body.append(control);
    const $ = id => document.getElementById(id);
    const key = (name, more = {}) => document.dispatchEvent(new KeyboardEvent('keydown', { key: name, bubbles: true, cancelable: true, ...more }));
    const rows = () => [...document.querySelectorAll('.dv-row')];
    const chosen = () => document.querySelector('.dv-row.is-selected')?.dataset.id;
    const sent = name => calls.filter(c => c.name === name);
    $('run-tests').onclick = async () => {
      let passed = 0, failed = 0;
      const lines = [];
      const check = (ok, label) => { ok ? ++passed : ++failed; lines.push((ok ? 'PASS ' : 'FAIL ') + label); $('test-results').textContent = lines.join('\n'); };
      push(base()); await sleep(10);
      check(rows().length === 9 && rows().map(r => r.textContent).join() === sample.map(e => e.name).join(), 'the list shows one name per mod, in the order given');
      check(chosen() === 'Chronicle', 'the first mod is selected');
      check(!document.querySelector('#panel input, #panel select, #panel details, #panel aside'), 'nothing else on the panel: no search, settings or details');
      key('ArrowDown'); key('ArrowDown'); check(chosen() === 'DovahHeraldry', 'down moves the selection');
      key('ArrowUp'); check(chosen() === 'DovahDamage', 'up moves it back');
      key('End'); check(chosen() === 'MiniPets', 'End goes to the last mod');
      key('ArrowDown', { repeat: true }); check(chosen() === 'MiniPets', 'a held Down stops at the end (DMN-55)');
      key('ArrowDown'); check(chosen() === 'Chronicle', 'a fresh Down on the last row wraps to the first (DMN-55)');
      key('ArrowUp'); check(chosen() === 'MiniPets', 'and Up on the first wraps to the last');
      key('ArrowUp', { repeat: true }); key('Home'); key('ArrowUp', { repeat: true }); check(chosen() === 'Chronicle', 'a held Up stops at the top');
      key('Home'); check(chosen() === 'Chronicle', 'Home goes to the first');
      key('ArrowDown'); let opens = sent('dovahmenu_open').length; key('Enter');
      check(sent('dovahmenu_open').length === opens + 1 && sent('dovahmenu_open').at(-1).arg === 'DovahDamage', 'Enter (A on the pad) opens the selected mod');
      check(sent('dovahmenu_log').at(-1)?.arg === 'Enter on DovahDamage', 'each open is reported to the native log');
      rows()[4].dispatchEvent(new MouseEvent('mouseenter')); check(chosen() === 'DovahStable', 'the mouse hovers the selection');
      opens = sent('dovahmenu_open').length; rows()[5].click();
      check(sent('dovahmenu_open').length === opens + 1 && sent('dovahmenu_open').at(-1).arg === 'DovahWheel', 'a left click opens that mod');
      let closes = sent('dovahmenu_close').length; key('Escape'); check(sent('dovahmenu_close').length === closes + 1, 'Esc (B on the pad) closes DovahMenu');
      closes = sent('dovahmenu_close').length; $('close-prompt').click(); check(sent('dovahmenu_close').length === closes + 1, 'clicking the Close prompt closes too');
      opens = sent('dovahmenu_open').length; $('open-prompt').click(); check(sent('dovahmenu_open').length === opens + 1, 'clicking the Open prompt opens the selected mod');

      check($('open-glyph').textContent === 'Enter' && $('close-glyph').textContent === 'Esc', 'keyboard prompts: Enter Open, Esc Close');
      check(getComputedStyle(document.documentElement).getPropertyValue('--dv-accent').trim() === '#d8b46b' && getComputedStyle($('panel')).borderTopColor === 'rgba(196, 170, 118, 0.42)', "the suite kit draws the panel (DovahHub's tokens)");
      check(getComputedStyle(document.querySelector('.dv-row.is-selected')).outlineStyle === 'none', 'no controller ring while the keyboard is in use');
      push({ ...base(), pad: true }); await sleep(10);
      check($('open-glyph').textContent === 'A' && $('close-glyph').textContent === 'B' && document.documentElement.dataset.meridianInput === 'gamepad', 'controller prompts: A Open, B Close');
      check(getComputedStyle(document.querySelector('.dv-row.is-selected')).outlineStyle === 'solid', 'the controller ring is on the selected row');
      document.dispatchEvent(new MouseEvent('mousemove')); check($('open-glyph').textContent === 'Enter', 'moving the mouse brings the keyboard prompts back');
      window.dovahmenu.setPad(true); check($('close-glyph').textContent === 'B', 'the plugin can switch to the pad prompts while open');
      window.dovahmenu.setPad(false);

      push({ ...base(), entries: sample.slice(2).reverse() }); await sleep(10);
      check(chosen() === 'DovahWheel', 'the selection stays on the same mod when the list changes');
      window.dovahmenu.reset(); await sleep(10); check(chosen() === rows()[0].dataset.id && $('list').scrollTop === 0, 'a load or new game puts the selection back at the top');

      push({ ...base(), message: 'error.launch' }); await sleep(10);
      check($('message').textContent === window.DovahMenuLocales.en['error.launch'], 'a failed launch shows one line');
      push(base()); await sleep(10); check($('message').textContent === '' && getComputedStyle($('message')).display === 'none', 'the line goes with the next update');
      // DMN-36: a direct route that didn't open names the screen and points at the log.
      push({ ...base(), message: 'error.notOpened', messageValues: { name: "Crown's Ledger" } }); await sleep(10);
      check($('message').textContent === "Crown's Ledger didn't open; see DovahHub.log.", 'a route that opened nothing names it and points at DovahHub.log');
      push({ ...base(), locale: 'fr', message: 'error.notOpened', messageValues: { name: "Crown's Ledger" } }); await sleep(10);
      check($('message').textContent === window.DovahMenuLocales.fr['error.notOpened'].replace('{name}', "Crown's Ledger"), 'in the hub\'s language too');
      push(base()); await sleep(10); check($('message').textContent === '', 'and its name goes with the line');

      push({ ...base(), entries: [] }); await sleep(10);
      check(!rows().length && document.querySelector('.empty')?.textContent === window.DovahMenuLocales.en.empty && $('open-prompt').disabled, 'no mods: one line and no Open');
      key('Enter'); check(sent('dovahmenu_open').at(-1).arg !== undefined, 'Enter on an empty list sends nothing new');

      const many = Array.from({ length: 30 }, (_, i) => ({ id: 'Mod' + i, name: 'Mod ' + String(i).padStart(2, '0') }));
      push({ ...base(), entries: many.slice(0, 12) }); await sleep(10); const tall = $('panel').offsetHeight;
      push({ ...base(), entries: many }); await sleep(10);
      check($('panel').offsetHeight === tall && $('list').scrollHeight > $('list').clientHeight, 'more mods than fit: the list scrolls and the panel keeps its size');
      key('End'); await sleep(10);
      const last = document.querySelector('.dv-row.is-selected').getBoundingClientRect(), box = $('list').getBoundingClientRect();
      check(last.bottom <= box.bottom + 1, 'the selected row scrolls into view');

      push(base()); await sleep(10);
      const rem = parseFloat(getComputedStyle(document.documentElement).fontSize);
      check(Math.abs($('panel').offsetWidth - 32.85 * rem) < 1.5, `the panel is 32.85rem wide (536px at 1920x1080; ${$('panel').offsetWidth}px here)`);
      check(Math.abs(rows()[0].offsetHeight - 2.95 * rem) < 1.5, 'rows are 2.95rem (48px at 1920x1080)');
      const panel = $('panel').getBoundingClientRect();
      check(Math.abs(panel.left + panel.width / 2 - innerWidth / 2) < 1.5 && Math.abs(panel.top + panel.height / 2 - innerHeight / 2) < 1.5, 'the panel is centred');
      check(getComputedStyle(document.body).backgroundColor === 'rgba(0, 0, 0, 0.38)', 'the game is dimmed to 38% black behind it');

      const codes = Object.keys(window.DovahMenuLocales);
      check(codes.length === 10, 'ten languages are bundled');
      for (const code of codes) {
        push({ ...base(), locale: code }); await sleep(5);
        const own = window.DovahMenuLocales[code], en = window.DovahMenuLocales.en;
        const shown = [document.querySelector('.heading').textContent, $('open-prompt').textContent.replace(/^(Enter|A)/, ''), $('close-prompt').textContent.replace(/^(Esc|B)/, '')];
        check(document.documentElement.lang === code && shown[0] === own.choose && shown[1] === own.open && shown[2] === own.close && (code === 'en' || shown[0] !== en.choose), 'locale ' + code + ': heading and prompts translated');
      }
      push({ ...base(), locale: 'fr', entries: [{ id: 'Pets', name: 'Pets', names: { en: 'Pets', FR: 'Familiers', zh: '宠物' } }] }); await sleep(5);
      check(rows()[0].textContent === 'Familiers', "a dovahmenu.json name in the player's language (code case ignored)");
      push({ ...base(), locale: 'zh-CN', entries: [{ id: 'Pets', name: 'Pets', names: { zh: '宠物' } }] }); await sleep(5);
      check(rows()[0].textContent === '宠物', 'zh-CN falls back to a "zh" name');
      push({ ...base(), locale: 'de', entries: [{ id: 'Pets', name: 'Pets', names: { fr: 'Familiers' } }] }); await sleep(5);
      check(rows()[0].textContent === 'Pets', 'a missing language falls back to the plain name');
      push({ ...base(), entries: [{ id: 'Unsafe', name: '<img src=x onerror=alert(1)>' }] }); await sleep(5);
      check(!$('list').querySelector('img'), "another mod's name is plain text");

      // ---- DMN-35: the Hotkeys section ----
      push({ ...base(), hotkeys: hotkeySample }); await sleep(10);
      const keyRows = () => [...document.querySelectorAll('.dv-row.hotkey')];
      const en = window.DovahMenuLocales.en;
      check(rows().slice(0, 9).map(r => r.textContent).join() === sample.map(e => e.name).join(), 'the mods come first, as before');
      check(document.querySelector('.section')?.textContent === en.hotkeys && document.querySelector('.section-note')?.textContent === en['hotkeys.about'],
            'then a "Hotkeys" section saying what its rows do');
      check([...document.querySelectorAll('.group')].map(g => g.textContent).join() === 'OGaze,True Directional Movement,Unslaad', 'its hotkeys are grouped by mod, one heading per mod');
      check(keyRows().length === 5 && !keyRows().some(r => r.dataset.id.includes('Precision')), 'a hidden hotkey is not shown');
      check(document.querySelector('.dv-row.more')?.textContent === 'Show 1 hidden', 'a last row says how many are hidden');
      const head = keyRows()[0];
      check(head.querySelector('.hotkey-label').textContent === 'Head tracking' && head.querySelector('.hotkey-key').textContent === 'G',
            'a hotkey row shows its label and its key');
      check(head.querySelector('.hotkey-shared')?.textContent === 'Also on this key: OGaze: Force tracking, BFCO: HotKey: CombAttack(3rd)',
            'a key another mod uses too says who, since one press reaches them all');
      check(!keyRows()[1].querySelector('.hotkey-shared'), 'a key nobody else uses has no note');
      key('Home'); check(!$('hide-prompt').hidden && $('open-label').textContent === en.open && $('hide-label').textContent === en.pin, 'on a mod row: Open, and → Pin (DMN-59)');
      key('End'); key('ArrowUp'); key('ArrowUp'); key('ArrowUp'); key('ArrowUp'); key('ArrowUp');
      check(chosen() === 'hotkey:OGaze:iHeadKey:General', 'the selection moves from the mods into the hotkeys');
      check(!$('hide-prompt').hidden && $('open-label').textContent === en.press && $('hide-label').textContent === en.pin, 'on a hotkey row: Press, and → Pin (DMN-59)');
      let presses = sent('dovahmenu_hotkey').length; key('Enter');
      check(sent('dovahmenu_hotkey').length === presses + 1 && sent('dovahmenu_hotkey').at(-1).arg === 'OGaze:iHeadKey:General', 'Enter (A on the pad) presses that hotkey');
      check(sent('dovahmenu_log').at(-1)?.arg === 'Enter on hotkey OGaze:iHeadKey:General', 'each press is reported to the native log');
      key('ArrowRight'); key('ArrowRight');
      check(head.classList.contains('act-focused') && !head.classList.contains('is-selected') && $('open-label').textContent === en.hide,
            'Right twice (the d-pad too) moves past Pin to the row\'s Hide button');
      let hides = sent('dovahmenu_hide').length; presses = sent('dovahmenu_hotkey').length; key('Enter');
      check(sent('dovahmenu_hide').length === hides + 1 && sent('dovahmenu_hide').at(-1).arg === 'OGaze:iHeadKey:General\n1' && sent('dovahmenu_hotkey').length === presses,
            'Enter on Hide hides it, and presses nothing');
      key('ArrowLeft'); key('ArrowLeft'); check(head.classList.contains('is-selected') && !head.classList.contains('act-focused'), 'Left, past Pin, goes back to the row');
      key('ArrowRight'); key('ArrowDown'); check(chosen() === 'hotkey:OGaze:iPanelKey:General' && !document.querySelector('.act-focused'), 'moving to another row leaves the buttons');
      hides = sent('dovahmenu_hide').length; presses = sent('dovahmenu_hotkey').length;
      keyRows()[2].querySelector('.hotkey-hide').click();
      check(sent('dovahmenu_hide').length === hides + 1 && sent('dovahmenu_hotkey').length === presses, 'clicking Hide hides that row and presses nothing');
      presses = sent('dovahmenu_hotkey').length; keyRows()[3].click();
      check(sent('dovahmenu_hotkey').at(-1)?.arg === 'TrueDirectionalMovement:uTargetLockKey:Controls' && sent('dovahmenu_hotkey').length === presses + 1, 'a left click presses that hotkey');
      const more = document.querySelector('.dv-row.more'); more.dispatchEvent(new MouseEvent('mouseenter'));
      check($('open-label').textContent === en.unhide && $('hide-prompt').hidden, 'on the last row: Show');
      more.click(); await sleep(5);
      const hiddenRow = document.querySelector('.dv-row.hotkey.is-hidden');
      check(hiddenRow?.dataset.id === 'hotkey:Precision:uToggleKey:Keys' && document.querySelector('.dv-row.more')?.textContent === en['hotkeys.hideHidden'],
            'it shows the hidden ones, marked, and turns into "hide them again"');
      hiddenRow.dispatchEvent(new MouseEvent('mouseenter')); key('ArrowRight'); key('ArrowRight');
      check($('open-label').textContent === en.unhide, 'a hidden row offers Show');
      hides = sent('dovahmenu_hide').length; key('Enter');
      check(sent('dovahmenu_hide').at(-1)?.arg === 'Precision:uToggleKey:Keys\n0' && sent('dovahmenu_hide').length === hides + 1, 'and Enter shows it again');
      push({ ...base(), hotkeys: hotkeySample.map(k => ({ ...k, hidden: false })) }); await sleep(5);
      check(!document.querySelector('.dv-row.more') && keyRows().length === 6, 'with nothing hidden the last row goes');
      keyRows()[1].dispatchEvent(new MouseEvent('mouseenter'));
      push({ ...base(), hotkeys: hotkeySample.map(k => ({ ...k, hidden: false })).reverse() }); await sleep(5);
      check(chosen() === 'hotkey:OGaze:iPanelKey:General', 'the selection stays on the same hotkey when the list changes');
      push({ ...base(), hotkeys: [{ id: 'X:a:b', mod: '<b>Bold</b>', label: '<img src=x onerror=alert(1)>', key: 'G' }] }); await sleep(5);
      check(!$('list').querySelector('img, b'), "another mod's hotkey text is plain text");
      push({ ...base(), locale: 'fr', hotkeys: hotkeySample }); await sleep(5);
      check(document.querySelector('.section')?.textContent === window.DovahMenuLocales.fr.hotkeys && document.querySelector('.dv-row.more')?.textContent === 'Afficher les masqués (1)',
            'the section is in the player\'s language');
      push({ ...base(), message: 'error.hotkey', hotkeys: hotkeySample }); await sleep(5);
      check($('message').textContent === en['error.hotkey'], 'a key that wasn\'t pressed shows one line');
      push({ ...base(), entries: [], hotkeys: hotkeySample }); await sleep(5);
      check(document.querySelector('.empty') && !$('open-prompt').disabled && chosen() === 'hotkey:OGaze:iHeadKey:General', 'no mods but hotkeys: the hotkeys still work');

      // DHUB-252: as drawn, a heading is a label and never looks like a row: smaller, muted, centred, no row hover or
      // selection, and the mouse passes over it. In a CJK language too.
      for (const lang of ['en', 'ja']) {
        for (const pad of [false, true]) {
          push({ ...base(), locale: lang, pad, pinned: ['mod:dovahstable'], hotkeys: hotkeySample }); await sleep(10);
          const heads = [...document.querySelectorAll('#list .section, #list .group')];
          const row = rows().find(r => !r.classList.contains('is-selected'));
          const rowSize = parseFloat(getComputedStyle(row).fontSize);
          const ring = getComputedStyle(document.querySelector('.dv-row.is-selected'));
          const tag = `(${lang}, ${pad ? 'pad' : 'keyboard'})`;
          check(heads.length >= 5 && heads.every(h => !h.matches('.dv-row, [role=option]')), `headings are not rows ${tag}`);
          check(heads.every(h => parseFloat(getComputedStyle(h).fontSize) < rowSize * .8), `headings are well under a row's size ${tag}`);
          check(heads.every(h => getComputedStyle(h).pointerEvents === 'none' && getComputedStyle(h).outlineStyle === 'none' && getComputedStyle(h).boxShadow === 'none'),
                `the mouse passes over a heading, and it never has the ring ${tag}`);
          const band = getComputedStyle(document.querySelector('.section'));
          check(band.textAlign === 'center' && band.backgroundImage === 'none' && band.backgroundColor !== ring.backgroundColor,
                `a section heading is a centred band, not the selection's gold ${tag}`);
          let onRows = true;
          key('Home'); for (let i = 0; i < rows().length; i++) { onRows = onRows && !!document.querySelector('.is-selected')?.classList.contains('dv-row'); key('ArrowDown'); }
          check(onRows, `down through every row, the selection is never on a heading ${tag}`);
        }
      }
      push({ ...base(), pinned: [] }); await sleep(5);

      // DMN-41 (TEAM-RULES, 17 Nov): the whole page with pad input only. Magelight types the pad as keys while the
      // page holds UI mode: the d-pad is ArrowUp/Down/Left/Right, A is Enter, B is Escape.
      ini.live = true; ini.hidden = new Set(['precision:utogglekey:keys']);
      window.dovahmenu.reset(); push(fromIni()); await sleep(5);
      check(document.documentElement.dataset.meridianInput === 'gamepad' && $('open-glyph').textContent === 'A', 'pad walk: the page is in controller mode');
      const order = rows().map(r => r.dataset.id);
      // After a load the page keeps the selection on the same row id, so the walk first goes up to the top, by pad.
      for (let i = 0; i < order.length && chosen() !== order[0]; i++) key('ArrowUp');
      check(chosen() === order[0], 'pad walk: d-pad up reaches the first row');
      const walked = [chosen()];
      let sideways = true;
      for (let i = 1; i < order.length; i++) {
        key('ArrowDown');
        walked.push(chosen());
        const row = rows()[i];
        if (row.classList.contains('hotkey')) {
          key('ArrowRight');
          const onPin = row.classList.contains('act-focused') && $('open-label').textContent === en.pin;
          key('ArrowLeft');
          sideways = sideways && onPin && row.classList.contains('is-selected');
        }
      }
      check(walked.join() === order.join(), `pad walk: d-pad down reaches all ${order.length} rows in order, none skipped`);
      check(sideways, 'pad walk: on every hotkey row, d-pad right reaches its first button (Pin) and left comes back');
      key('ArrowDown', { repeat: true });
      check(chosen() === order.at(-1), 'pad walk: a held d-pad down stays on the last row');
      key('ArrowDown');
      check(chosen() === order[0], 'pad walk: a fresh d-pad down on the last row wraps to the first (DMN-55)');
      key('ArrowUp');
      check(chosen() === order.at(-1), 'pad walk: d-pad up on the first row wraps to the last');
      // DMN-55: Tab and Shift+Tab hop between the groups: the mods, each mod's hotkeys, "Show N hidden".
      const starts = [0];
      rows().forEach((r, i) => { if (i && (r.classList.contains('more') || (r.classList.contains('hotkey') && r.previousElementSibling?.classList.contains('group')))) starts.push(i); });
      key('Home');
      const hops = [chosen()];
      for (let i = 1; i < starts.length; i++) { key('Tab'); hops.push(chosen()); }
      check(hops.join() === starts.map(i => order[i]).join(), `Tab reaches each of the ${starts.length} groups' first rows in order`);
      key('Tab'); check(chosen() === order[0], 'Tab after the last group wraps to the first mod');
      key('Tab', { shiftKey: true }); check(chosen() === order[starts.at(-1)], 'Shift+Tab from the first row wraps to the last group');
      const wide = starts.findIndex((s, i) => i > 0 && (starts[i + 1] ?? order.length) - s >= 2);
      key('Home'); for (let i = 0; i < wide; i++) key('Tab');
      key('ArrowDown'); key('Tab', { shiftKey: true });
      check(wide > 0 && chosen() === order[starts[wide]], 'Shift+Tab inside a group goes to its first row');
      key('End');
      for (let i = 1; i < order.length; i++) key('ArrowUp');
      check(chosen() === order[0], 'pad walk: d-pad up walks back to the first row');

      const target = 'hotkey:OGaze:iPovKey:General';
      const until = (id, dir) => { for (let i = 0; i < 60 && chosen() !== id; i++) key(dir); return chosen() === id; };
      const moreText = () => document.querySelector('.dv-row.more')?.textContent;
      check(until(target, 'ArrowDown'), 'pad: the d-pad reaches a hotkey row');
      key('ArrowRight'); key('ArrowRight'); key('Enter'); await sleep(5);
      check(sent('dovahmenu_hide').at(-1)?.arg === 'OGaze:iPovKey:General\n1', 'pad: right twice, then A on the row\'s Hide, hides it');
      check(!rows().some(r => r.dataset.id === target) && moreText() === 'Show 2 hidden', 'the row goes, and the last row counts 2 hidden');
      check(!!chosen(), 'a row is still selected after hiding, so the d-pad keeps working');
      window.dovahmenu.reset(); push(fromIni()); await sleep(5);
      check(!rows().some(r => r.dataset.id === target) && moreText() === 'Show 2 hidden', 'after a reload the row is still hidden ([HiddenHotkeys] read back)');

      check(until('hotkeys:more', 'ArrowDown') || !!document.querySelector('.dv-row.more.is-selected'), 'pad: the d-pad reaches "Show 2 hidden"');
      key('Enter'); await sleep(5);
      check(rows().some(r => r.dataset.id === target && r.classList.contains('is-hidden')), 'A on "Show 2 hidden" shows the hidden rows, marked');
      check(until(target, 'ArrowUp'), 'pad: the d-pad reaches the hidden row');
      key('ArrowRight'); key('ArrowRight');
      check($('open-label').textContent === en.unhide, 'its Hide button offers Show');
      key('Enter'); await sleep(5);
      check(sent('dovahmenu_hide').at(-1)?.arg === 'OGaze:iPovKey:General\n0', 'A on Show shows it again');
      window.dovahmenu.reset(); push(fromIni()); await sleep(5);
      check(rows().some(r => r.dataset.id === target && !r.classList.contains('is-hidden')) && moreText() === 'Show 1 hidden', 'after a reload it is still shown');
      const padCloses = sent('dovahmenu_close').length; key('Escape');
      check(sent('dovahmenu_close').length === padCloses + 1, 'B closes DovahMenu');
      ini.live = false;

      push(base());
      lines.push(`${passed} passed, ${failed} failed`);
      $('test-results').textContent = lines.join('\n');
      $('test-results').dataset.failed = String(failed);
      control.open = true;
    };
  });
})();
