// DovahDamage's tab inside DovahHub. GPL-3.0-or-later; see LICENSE.
//
// Overview, Fights, Days, Records, Followers, Foes (DDA-43) and Arsenal (DDA-46) pages, all from one "snapshot" request to
// DovahDamage.dll through window.dovahhubModule('damage'). Refreshed whenever the tab is shown, and
// when the DLL says the language changed. Every word on the page comes from the snapshot's "text",
// in DovahDamage's Language setting (locales/ in the source); dates arrive already written out.
(function () {
  'use strict';

  function mount(mod, doc) {
    const root = mod.root.querySelector('.ddmg') || mod.root;
    // the tab and its settings, so the Chinese, Japanese and Korean fonts in damage.css reach both
    const panel = mod.root.closest('.wf-module-panel') || root;
    let text = {};

    function t(key, values) {
      const pattern = Object.prototype.hasOwnProperty.call(text, key) ? String(text[key]) : key;
      return pattern.replace(/\{(\d+)\}/g, (_, index) => {
        const value = values ? values[Number(index)] : undefined;
        return value === undefined || value === null ? '' : String(value);
      });
    }
    function el(tag, className, content) {
      const node = doc.createElement(tag);
      if (className) node.className = className;
      if (content !== undefined) node.textContent = content;
      return node;
    }
    function button(className, onClick) {
      const node = el('button', className);
      node.type = 'button';
      node.addEventListener('click', onClick);
      return node;
    }
    // 12,345 with the language's own separator, without relying on toLocaleString
    function whole(value) {
      const n = Math.round(Number(value) || 0);
      const group = Object.prototype.hasOwnProperty.call(text, 'page.numberGroup') ? text['page.numberGroup'] : ',';
      return String(n).replace(/\B(?=(\d{3})+(?!\d))/g, group);
    }
    function duration(seconds) {
      const s = Math.max(0, Math.round(Number(seconds) || 0));
      const m = Math.floor(s / 60);
      return m ? t('page.minutes', [m, String(s % 60).padStart(2, '0')]) : t('page.seconds', [s]);
    }
    // The kit's stat: a label, the figure, a note, and for dealt and taken a bar of their share
    // (gold for dealt, the kit's health red for taken).
    function stat(label, value, note, bar) {
      const node = el('div', 'dv-stat' + (bar && bar.kind ? ' dv-stat--' + bar.kind : ''));
      node.append(el('span', 'dv-stat__label', label), el('b', 'dv-stat__value', value));
      if (bar) {
        const track = el('span', 'dv-stat__bar');
        const fill = el('i');
        fill.style.width = Math.max(0, Math.min(100, Math.round(bar.share * 100))) + '%';
        track.append(fill);
        node.append(track);
      }
      if (note) node.append(el('p', 'ddmg__note', note));
      return node;
    }
    function stats(nodes) {
      const node = el('div', 'ddmg__stats');
      nodes.forEach(child => node.append(child));
      return node;
    }
    // dealt and taken out of both: what each bar shows
    function shares(dealt, taken) {
      const d = Math.max(0, Number(dealt) || 0), k = Math.max(0, Number(taken) || 0);
      const total = d + k;
      return total > 0 ? [{ share: d / total }, { share: k / total, kind: 'health' }] : [null, null];
    }
    // The kit's setting row, read-only: a name over its detail, and its figures.
    function item(name, meta, figures, live) {
      const row = el('div', 'dv-setting-row' + (live ? ' ddmg__live' : ''));
      const label = el('div', 'dv-setting-row__label');
      label.append(el('b', '', name));
      if (meta) label.append(el('small', '', meta));
      row.append(label, el('span', 'dv-setting-row__value', figures));
      return row;
    }
    // DDA-46: a row with a bar of its share under the name, as on the Arsenal page
    function barRow(name, meta, figures, share) {
      const row = item(name, meta, figures);
      const track = el('span', 'dv-stat__bar ddmg__rowbar');
      const fill = el('i');
      fill.style.width = Math.max(0, Math.min(100, Math.round(share * 100))) + '%';
      track.append(fill);
      row.querySelector('.dv-setting-row__label').append(track);
      return row;
    }
    function section(title, children, empty) {
      const node = el('div', 'ddmg__group');
      node.append(el('p', 'dv-kicker', title));
      if (!children.length && empty) node.append(el('p', 'ddmg__note', empty));
      children.forEach(child => node.append(child));
      return node;
    }
    function list(rows) {
      const node = el('div', 'ddmg__rows');
      rows.forEach(row => node.append(row));
      return node;
    }
    // target and weapon or spell: names from the game
    function hitNote(amount, target, source) {
      if (!(Number(amount) > 0)) return '';
      return [target, source].filter(Boolean).join(', ');
    }
    function fightSummary(fight) {
      return t('page.fightSummary', [whole(fight.dealt), whole(fight.taken), whole(fight.kills)]);
    }
    function fightBlock(fight, live) {
      const [dealtBar, takenBar] = shares(fight.dealt, fight.taken);
      const tiles = stats([
        stat(t('page.dealt'), whole(fight.dealt), fight.followerDealt > 0 ? t('page.followersDealt', [whole(fight.followerDealt)]) : '', dealtBar),
        stat(t('page.taken'), whole(fight.taken), '', takenBar),
        stat(t('page.kills'), whole(fight.kills)),
        stat(t('page.biggestHit'), whole(fight.biggestHit), hitNote(fight.biggestHit, fight.biggestHitTarget, fight.biggestHitSource)),
        stat(live ? t('page.soFar') : t('page.length'), duration(fight.seconds))]);
      const foes = (fight.foes || []).map(foe => item(foe.name || t('page.someone'), foe.killed ? t('page.killed') : '',
        t('page.foeTaken', [whole(foe.taken)])));
      const where = [fight.place, fight.date].filter(Boolean).join(' · ');
      const parts = [tiles];
      if (where) parts.unshift(el('p', 'ddmg__note', where));
      if (foes.length) parts.push(list(foes));
      return parts;
    }

    const pages = {};
    const chips = {};
    const bar = el('div', 'dv-tabs');
    bar.setAttribute('role', 'tablist');
    ['overview', 'fights', 'days', 'records', 'followers', 'foes', 'arsenal', 'settings'].forEach(id => {
      chips[id] = button('dv-tab', () => show(id));
      chips[id].setAttribute('role', 'tab');
      chips[id].dataset.page = id;
      bar.append(chips[id]);
      pages[id] = el('div', 'ddmg__page dv-list');
    });

    let current = 'overview';
    let started = false;
    function show(id) {
      const opening = id === 'settings' && current !== 'settings';
      current = id;
      Object.keys(pages).forEach(key => {
        pages[key].hidden = key !== id;
        chips[key].classList.toggle('is-active', key === id);
        chips[key].setAttribute('aria-selected', key === id ? 'true' : 'false');
      });
      return opening ? loadOptions() : Promise.resolve();
    }

    // The self-test's Settings step (DDA-14): open the Settings page, count what it shows, close it again
    // and tell the DLL. The DLL sends {"selfTest":"settings"} until it hears back.
    let selfTesting = false;
    function selfTest(message) {
      let data = message;
      if (typeof data === 'string') {
        try { data = JSON.parse(data); } catch (e) { return false; }
      }
      if (!data || data.selfTest !== 'settings') return false;
      if (selfTesting) return true;
      selfTesting = true;
      start();
      const back = current === 'settings' ? 'overview' : current;
      if (current === 'settings') current = 'overview';
      Promise.resolve(show('settings')).then(() => {
        const page = pages.settings;
        // the options only: the Style, Preview and Reset rows (DDA-43, DDA-47) are the page's own
        const counts = {
          page: 'settings',
          sections: page.querySelectorAll('.ddmg__group:not(.ddmg__extra) > .dv-kicker').length,
          rows: page.querySelectorAll('.dv-setting-row:not(.ddmg__extra)').length,
          controls: page.querySelectorAll('.dv-setting-row:not(.ddmg__extra) :is(.dv-toggle, .dv-slider, .dv-select)').length,
        };
        show(back);
        counts.closed = page.hidden === true;
        return mod.call('selftest', counts);
      }).catch(error => mod.call('selftest', { page: 'settings', error: String(error) }))
        .then(() => { selfTesting = false; }, () => { selfTesting = false; });
      return true;
    }

    // ---- Settings: every INI option, from the DLL's "options" answer, in the kit's controls. A change
    // goes through the same "setting" request as DovahHub's own settings, applies straight away and is
    // written to DovahDamage.ini. Refused values go back to what they were.
    function decimals(step) {
      const text = String(step);
      return text.indexOf('.') < 0 ? 0 : text.length - text.indexOf('.') - 1;
    }
    function figure(value, row) {
      const places = decimals(row.step || 1);
      const mark = Object.prototype.hasOwnProperty.call(text, 'page.decimalMark') ? text['page.decimalMark'] : '.';
      const fixed = Number(value).toFixed(places);
      const parts = fixed.split('.');
      const integer = whole(Math.abs(Number(parts[0])));
      const shown = (Number(value) < 0 ? '-' : '') + integer + (parts[1] ? mark + parts[1] : '');
      return row.unit ? shown + ' ' + row.unit : shown;
    }
    function fill(slider) {
      const min = Number(slider.min), max = Number(slider.max);
      const share = max > min ? (Number(slider.value) - min) / (max - min) : 0;
      slider.style.setProperty('--dv-value', Math.round(share * 100) + '%');
    }
    function setting(row) {
      const node = el('div', 'dv-setting-row');
      const label = el('div', 'dv-setting-row__label');
      label.append(el('b', '', row.label));
      if (row.note) label.append(el('small', '', row.note));
      const status = el('small', 'ddmg__status');
      status.hidden = true;
      label.append(status);
      const control = el('div', 'dv-setting-row__control');
      if (row.restart) control.append(el('span', 'dv-chip dv-chip--muted', t('page.afterRestart')));
      let value = row.value;
      const say = key => { status.textContent = key ? t(key) : ''; status.hidden = !key; };
      // sends the change; on a refusal the control shows the old value again
      function send(next, show, undo) {
        say('');
        Promise.resolve(mod.call('setting', { key: row.key, value: next })).then(reply => {
          if (!reply || reply.error) { undo(value); say(reply && reply.reason === 'order' ? 'page.settingRefusedOrder' : 'page.settingRefused'); return; }
          value = Object.prototype.hasOwnProperty.call(reply, 'value') && reply.value !== null ? reply.value : next;
          show(value);
          if (reply.saved === false) say('page.settingNotSaved');
        }).catch(() => { undo(value); say('page.settingRefused'); });
      }
      if (row.type === 'toggle') {
        const toggle = button('dv-toggle', () => {
          const next = toggle.getAttribute('aria-checked') !== 'true';
          paint(next);
          send(next, paint, paint);
        });
        toggle.setAttribute('role', 'switch');
        const track = el('span', 'dv-toggle__track');
        track.append(el('i'));
        const word = el('span');
        toggle.append(track, word);
        function paint(on) {
          toggle.setAttribute('aria-checked', on ? 'true' : 'false');
          word.textContent = on ? t('page.on') : t('page.off');
        }
        paint(!!value);
        control.append(toggle);
      } else if (row.type === 'range') {
        const slider = el('input', 'dv-slider');
        slider.type = 'range';
        slider.min = String(row.min);
        slider.max = String(row.max);
        slider.step = String(row.step);
        slider.setAttribute('aria-label', row.label);
        const shown = el('span', 'dv-setting-row__value');
        function paint(v) { slider.value = String(v); fill(slider); shown.textContent = figure(v, row); }
        slider.addEventListener('input', () => { fill(slider); shown.textContent = figure(slider.value, row); });
        slider.addEventListener('change', () => send(Number(slider.value), paint, paint));
        paint(value);
        control.append(slider, shown);
      } else {
        // DDA-26: no native <select>, which a pad can't open (team rule, 17 Nov). DovahHub's one list for every
        // choice (DovahHubChoices.button, DHUB-134): A opens it, the D-pad moves in it, A picks, B closes, and while
        // it's closed the D-pad moves on to the next row. With an older DovahHub, a button that steps to the next
        // choice on each press, so the page still works by pad.
        const choices = (row.options || []).map(option => ({ value: String(option.value), label: option.label }));
        let swatch = null;
        if (row.type === 'colour') {
          // the setting's own colour, shown beside its name
          swatch = el('span', 'ddmg__swatch');
          swatch.setAttribute('aria-hidden', 'true');
          control.append(swatch);
        }
        const tint = v => { if (swatch) swatch.style.backgroundColor = String(v); };
        let picker;
        let paint;
        const choose = next => { tint(next); send(next, paint, paint); };
        if (window.DovahHubChoices && typeof window.DovahHubChoices.button === 'function') {
          picker = window.DovahHubChoices.button({ choices, value: String(value), label: row.label, className: 'dv-select ddmg__choice', onChoose: choose });
          paint = v => { picker.setChoice(String(v)); tint(v); };
        } else {
          picker = button('dv-select ddmg__choice', () => {
            const at = choices.findIndex(c => c.value === picker.dataset.value);
            const next = choices[(at + 1) % choices.length];
            if (!next || next.value === picker.dataset.value) return;
            paint(next.value);
            choose(next.value);
          });
          picker.setAttribute('aria-label', row.label);
          paint = v => {
            const choice = choices.find(c => c.value === String(v));
            picker.dataset.value = String(v);
            picker.textContent = choice ? choice.label : String(v);
            tint(v);
          };
        }
        paint(value);
        control.append(picker);
      }
      node.append(label, control);
      return node;
    }
    // DDA-47 and DDA-43: the page's own rows, around the options: Style with Preview numbers first, Reset to defaults
    // last. Each marked ddmg__extra, so the self-test and the browser check count only the options. A DLL or DovahHub
    // too old for one leaves it out.
    function extraRow(title, note, control) {
      const row = el('div', 'dv-setting-row ddmg__extra');
      const label = el('div', 'dv-setting-row__label');
      label.append(el('b', '', title));
      if (note) label.append(el('small', '', note));
      const holder = el('div', 'dv-setting-row__control');
      holder.append(control);
      row.append(label, holder);
      return row;
    }
    function extraSection(title, rows) {
      const node = section(title, [list(rows)]);
      node.classList.add('ddmg__extra');
      return node;
    }
    function styleSection(reply) {
      if (!Array.isArray(reply.presets) || !reply.presets.length) return null;
      const choices = reply.presets.map(p => ({ value: String(p.value), label: p.label }));
      const current = String(reply.style || 'Custom');
      if (!choices.some(c => c.value === current)) choices.push({ value: current, label: reply.custom || current });
      const choose = name => {
        if (name === current || !reply.presets.some(p => String(p.value) === name)) return;
        Promise.resolve(mod.call('preset', { name })).then(() => loadOptions()).catch(() => {});
      };
      let picker;
      if (window.DovahHubChoices && typeof window.DovahHubChoices.button === 'function') {
        picker = window.DovahHubChoices.button({ choices, value: current, label: t('page.style'), className: 'dv-select ddmg__style', onChoose: choose });
      } else {
        picker = button('dv-select ddmg__style', () => {
          const presets = choices.filter(c => reply.presets.some(p => String(p.value) === c.value));
          const at = presets.findIndex(c => c.value === current);
          choose(presets[(at + 1) % presets.length].value);
        });
        picker.textContent = (choices.find(c => c.value === current) || { label: current }).label;
      }
      const preview = button('dv-button ddmg__preview', () => { mod.call('preview', {}); });
      preview.textContent = t('page.previewButton');
      return extraSection(t('page.styleTitle'), [extraRow(t('page.style'), t('page.styleNote'), picker),
        extraRow(t('page.preview'), t('page.previewNote'), preview)]);
    }
    function resetSection() {
      if (typeof mod.confirm !== 'function') return null;
      const reset = button('dv-button ddmg__reset', () => {
        Promise.resolve(mod.confirm({ text: t('page.resetConfirm'), yes: t('page.resetYes'), no: t('page.cancel'), danger: true }))
          .then(yes => yes ? Promise.resolve(mod.call('reset', {})).then(() => loadOptions()) : null).catch(() => {});
      });
      reset.textContent = t('page.resetButton');
      return extraSection(t('page.resetTitle'), [extraRow(t('page.reset'), t('page.resetNote'), reset)]);
    }
    let optionsLanguage = '';
    // set when the tab comes back on screen with its Settings page showing (DDA-33)
    let reloadOnReturn = false;
    function loadOptions() {
      return Promise.resolve(mod.call('options', {})).then(reply => {
        if (!reply || reply.error || !Array.isArray(reply.sections)) {
          pages.settings.replaceChildren(el('p', 'ddmg__note', t('page.noAnswer')));
          return;
        }
        optionsLanguage = String(reply.language || '');
        const parts = reply.sections.map(group => section(group.title, [list((group.rows || []).map(setting))]));
        const style = styleSection(reply);
        const reset = resetSection();
        if (style) parts.unshift(style);
        if (reset) parts.push(reset);
        pages.settings.replaceChildren(...parts);
      }).catch(() => {});
    }
    // DovahHub's "Loading…" from index.html stays until the first answer brings the words
    function start() {
      if (started) return;
      started = true;
      root.replaceChildren(bar);
      Object.keys(pages).forEach(id => root.append(pages[id]));
    }

    function render(data) {
      text = data.text && typeof data.text === 'object' ? data.text : {};
      const language = String(data.language || 'en');
      root.lang = language;
      panel.setAttribute('data-ddmg-lang', language);
      start();
      Object.keys(chips).forEach(id => { chips[id].textContent = t('page.' + id); });

      const session = data.session || {};
      const lifetime = data.lifetime || {};
      const fights = data.fights || [];
      const days = data.days || [];
      const records = data.records || {};
      const followers = data.followers || [];

      const [sessionDealt, sessionTaken] = shares(session.dealt, session.taken);
      const sessionTiles = stats([
        stat(t('page.dealt'), whole(session.dealt), '', sessionDealt),
        stat(t('page.taken'), whole(session.taken), '', sessionTaken),
        stat(t('page.hits'), whole(session.hits)),
        stat(t('page.kills'), whole(session.kills)),
        stat(t('page.biggestHit'), whole(session.biggestHit), hitNote(session.biggestHit, session.biggestHitTarget, session.biggestHitSource))]);
      const [lifetimeDealt, lifetimeTaken] = shares(lifetime.dealt, lifetime.taken);
      const lifetimeTiles = stats([
        stat(t('page.dealt'), whole(lifetime.dealt), '', lifetimeDealt),
        stat(t('page.taken'), whole(lifetime.taken), '', lifetimeTaken),
        stat(t('page.hits'), whole(lifetime.hits)),
        stat(t('page.kills'), whole(lifetime.kills))]);
      const latest = data.open || fights[0];
      pages.overview.replaceChildren(
        section(t('page.sinceLoaded'), [sessionTiles]),
        section(data.open ? t('page.thisFight') : t('page.lastFight'), latest ? fightBlock(latest, !!data.open) : [], t('page.noFights')),
        section(t('page.thisCharacter'), [lifetimeTiles]));

      pages.fights.replaceChildren(section(t('page.recentFights'),
        fights.length ? [list(fights.map(f => item(f.place || t('page.unknownPlace'),
          [f.date, duration(f.seconds), Number(f.dps) > 0 ? t('page.dps', [whole(f.dps)]) : ''].filter(Boolean).join(' · '), fightSummary(f))))] : [],
        t('page.noFightsHint')));

      pages.days.replaceChildren(section(t('page.byDay'),
        days.length ? [list(days.map(d => item(d.date || t('page.day', [d.day]), t('page.dayMeta', [whole(d.fights), whole(d.hits)]),
          t('page.fightSummary', [whole(d.dealt), whole(d.taken), whole(d.kills)]))))] : [], t('page.nothingYet')));

      const best = (label, record, format, withSource) => {
        if (!record || !(Number(record.value) > 0)) return item(label, t('page.notYet'), '');
        const meta = [record.what, withSource ? record.source : '', record.date].filter(Boolean).join(' · ');
        return item(label, meta, format(record.value));
      };
      pages.records.replaceChildren(section(t('page.records'), [list([
        best(t('page.biggestHit'), records.biggestHit, whole, true),
        best(t('page.mostDamage'), records.mostDamageFight, whole, false),
        best(t('page.mostKills'), records.mostKillsFight, whole, false),
        best(t('page.longestFight'), records.longestFight, duration, false),
        best(t('page.highestDps'), records.highestDps, v => t('page.dps', [whole(v)]), false)])]));

      // a new language redraws the settings in it, and so does coming back to the tab on its Settings page:
      // the settings may have changed on DovahHub's own Settings tab meanwhile (DDA-33)
      const reload = reloadOnReturn;
      reloadOnReturn = false;
      if (current === 'settings' && (reload || (optionsLanguage && optionsLanguage !== language))) loadOptions();
      pages.followers.replaceChildren(section(t('page.followers'),
        followers.length ? [list(followers.map(f => item(f.name || t('page.follower'),
          f.biggestHit > 0 ? (f.biggestHitTarget ? t('page.followerBiggestOn', [whole(f.biggestHit), f.biggestHitTarget]) : t('page.followerBiggest', [whole(f.biggestHit)])) : '',
          t('page.followerSummary', [whole(f.dealt), whole(f.taken)]))))] : [],
        t('page.noFollowers')));

      // DDA-43: the Foes page, the per-race records, most kills first
      const races = data.races || [];
      pages.foes.replaceChildren(section(t('page.foesTitle'),
        races.length ? [el('p', 'ddmg__note', t('page.foesNote', [whole(races.length)])),
          list(races.map(r => item(r.name || t('page.someone'), t('page.raceMeta', [r.date || t('page.notYet'), whole(r.hits), whole(r.biggestHit)]),
            t('page.raceSummary', [whole(r.kills), whole(r.dealt), whole(r.taken)]))))] : [],
        t('page.foesEmpty')));
      // DDA-46: the Arsenal page, the player's weapons and spells, most damage first, each with its share
      const arsenal = data.arsenal || [];
      const arsenalTotal = arsenal.reduce((sum, a) => sum + Math.max(0, Number(a.dealt) || 0), 0) || 1;
      pages.arsenal.replaceChildren(section(t('page.arsenalTitle'),
        arsenal.length ? [el('p', 'ddmg__note', t('page.arsenalNote')),
          list(arsenal.map(a => barRow(a.name || t('page.someone'),
            t('page.armsMeta', [whole(a.hits), whole(a.kills), whole(a.biggestHit), whole(Number(a.hits) > 0 ? a.dealt / a.hits : 0)]),
            t('page.armsDealt', [whole(a.dealt)]), (Number(a.dealt) || 0) / arsenalTotal)))] : [],
        t('page.arsenalEmpty')));
      show(current);
    }

    function refresh() {
      return Promise.resolve(mod.call('snapshot', {})).then(reply => {
        if (!reply || reply.error) {
          // without an answer there are no words to show it in; once there are, say so
          if (started) {
            pages.overview.replaceChildren(el('p', 'ddmg__note', t('page.noAnswer')));
            show('overview');
          }
          return;
        }
        render(reply);
      }).catch(() => {});
    }

    refresh();
    mod.onEvent(name => {
      if (name !== 'tabShown') return;
      reloadOnReturn = current === 'settings';
      refresh();
    });
    // sent when the Language setting changes
    // and the self-test's Settings step
    mod.onPush(message => { if (!selfTest(message)) refresh(); });
    return { refresh, show };
  }

  const mod = typeof window.dovahhubModule === 'function' ? window.dovahhubModule('damage') : null;
  if (mod) mount(mod, document);
})();
