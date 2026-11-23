// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageBestiary where this section was,
// passing what it uses from the page (P, N, icon, emptyState, lootCell, lootCountCell) and taking back what the page uses (setBestiaryFact, renderBestiarySummary, renderBestiaryList),
// so it runs at the same moment with the same names.
window.DovahHubPageBestiary = function (page) {
    const P = page.P, N = page.N, icon = page.icon, emptyState = page.emptyState, lootCell = page.lootCell, lootCountCell = page.lootCountCell;
    // --- Bestiary. Native keeps every kill by the player, grouped by display name and race, in the
    // co-save (so it follows the loaded save). Read-only. ---
    const bestiaryRail = document.getElementById('bestiary-rail');
    const bestiaryTitle = document.getElementById('bestiary-title');
    const bestiaryDescription = document.getElementById('bestiary-description');
    const bestiaryCount = document.getElementById('bestiary-count');
    const bestiarySortChips = document.getElementById('bestiary-sort');
    const bestiarySearchInput = document.getElementById('bestiary-search');
    const bestiaryList = document.getElementById('bestiary-list');
    const BESTIARY_ICONS = {
      People: 'nav-people', Undead: 'sch-conjuration', Animals: 'nav-bestiary', Creatures: 'nav-bestiary',
      Daedra: 'sch-destruction', Dragons: 'sch-shouts', Automatons: 'nav-settings', Other: 'cat-misc'
    };
    const BESTIARY_DESCRIPTION = P('Everything this character has killed, saved with your game.');
    let latestBestiary = [];
    let latestBestiaryDropped = 0;
    let activeBestiaryCategory = 'all';
    let bestiarySort = 'kills';
    let bestiarySearchQuery = '';
    let selectedBestiaryKey = null;

    function bestiaryKey(entry) {
      return entry.name + '|' + entry.race + (entry.raceKey ? '|' + entry.raceKey : '');  // DHUB-108: two race forms, one name
    }

    function setBestiaryFact(id, value) {
      DovahHubI18n.setText(document.getElementById(id), value);
    }

    // DHUB-72: DovahDamage's record for the entry's race, or null.
    function bestiaryDamage(value) {
      if (!value || typeof value !== 'object') return null;
      const count = function (n) { return Number.isFinite(n) && n >= 0 ? Math.round(n) : 0; };
      return { kills: count(value.kills), dealt: count(value.dealt), taken: count(value.taken), biggestHit: count(value.biggestHit),
               firstKillDate: typeof value.firstKillDate === 'string' ? value.firstKillDate : '' };
    }

    function showBestiaryDamage(entry) {
      const block = document.getElementById('bestiary-damage');
      const damage = entry && entry.damage;
      if (!block) return;
      block.hidden = !damage;
      if (!damage) return;
      setBestiaryFact('bestiary-damage-kills', damage.kills.toLocaleString('en-US'));
      setBestiaryFact('bestiary-damage-dealt', damage.dealt.toLocaleString('en-US'));
      setBestiaryFact('bestiary-damage-taken', damage.taken.toLocaleString('en-US'));
      setBestiaryFact('bestiary-damage-biggest', damage.biggestHit.toLocaleString('en-US'));
      setBestiaryFact('bestiary-damage-first', damage.firstKillDate || '—');
    }

    function showBestiaryDetails(entry) {
      showBestiaryDamage(entry);
      if (window.dovahhubModuleSectionsFor) window.dovahhubModuleSectionsFor('bestiary', entry ? Object.assign({ name: entry.name, race: entry.race || '' }, entry.raceKey ? { raceKey: entry.raceKey } : {}) : null);
      setBestiaryFact('bestiary-detail-name', entry ? entry.name : '—');
      setBestiaryFact('bestiary-detail-kind', entry ? [entry.category, entry.race].filter(Boolean).join(' · ') : DovahHubI18n.message("s_3797d2e0d394"));
      setBestiaryFact('bestiary-detail-kills', entry ? entry.kills.toLocaleString('en-US') + (entry.kills === 1 ? ' time' : ' times') : '—');
      setBestiaryFact('bestiary-detail-level', entry && entry.maxLevel > 0 ? String(entry.maxLevel) : '—');
      setBestiaryFact('bestiary-detail-first', entry ? (entry.firstDate || '—') : '—');
      setBestiaryFact('bestiary-detail-first-where', entry ? (entry.firstLocation || DovahHubI18n.message("s_e63fd5b8df70")) : '—');
      setBestiaryFact('bestiary-detail-last', entry ? (entry.lastDate || '—') : '—');
      setBestiaryFact('bestiary-detail-last-where', entry ? (entry.lastLocation || DovahHubI18n.message("s_e63fd5b8df70")) : '—');
    }

    function renderBestiarySummary() {
      const total = latestBestiary.reduce(function (sum, e) { return sum + e.kills; }, 0);
      setBestiaryFact('bestiary-fact-total', total.toLocaleString('en-US'));
      setBestiaryFact('bestiary-fact-kinds', String(latestBestiary.length));
      const top = latestBestiary.slice().sort(function (a, b) { return b.kills - a.kills; })[0];
      setBestiaryFact('bestiary-fact-top', top ? top.name + ' (' + top.kills + ')' : '—');
      DovahHubI18n.setText(bestiaryDescription, (latestBestiaryDropped > 0 ? DovahHubI18n.message("s_0629f5dcd98f", [BESTIARY_DESCRIPTION, latestBestiaryDropped]) : BESTIARY_DESCRIPTION));
    }

    function renderBestiaryList() {
      bestiaryList.replaceChildren();
      bestiaryRail.querySelectorAll('[data-count-for]').forEach(function (el) {
        const category = el.dataset.countFor;
        DovahHubI18n.setText(el, String(category === 'all'
          ? latestBestiary.length
          : latestBestiary.filter(function (e) { return e.category === category; }).length));
      });

      let visible = latestBestiary.filter(function (entry) {
        if (activeBestiaryCategory !== 'all' && entry.category !== activeBestiaryCategory) return false;
        if (!bestiarySearchQuery) return true;
        return [entry.name, entry.race, entry.lastLocation].join(' ').toLowerCase().includes(bestiarySearchQuery);
      });
      visible = visible.slice().sort(function (a, b) {
        if (bestiarySort === 'recent') return b.lastDays - a.lastDays;
        if (bestiarySort === 'name') return a.name.localeCompare(b.name);
        return b.kills - a.kills || a.name.localeCompare(b.name);
      });
      DovahHubI18n.setText(bestiaryCount, DovahHubI18n.join([visible.length, (visible.length === 1 ? DovahHubI18n.message("s_939f50d8bace") : DovahHubI18n.message("s_fdc374bb52db"))]));

      if (!visible.some(function (e) { return bestiaryKey(e) === selectedBestiaryKey; })) {
        selectedBestiaryKey = visible.length > 0 ? bestiaryKey(visible[0]) : null;
      }
      if (visible.length === 0) {
        bestiaryList.appendChild(latestBestiary.length === 0
          ? emptyState(DovahHubI18n.message("s_00efdaaadb9e"), DovahHubI18n.message("s_a7279631d1b0"), true)
          : emptyState(DovahHubI18n.message("s_fd0b0b245e65"), DovahHubI18n.message("s_65ddad2a60b3")));
        showBestiaryDetails(null);
        return;
      }

      visible.forEach(function (entry) {
        const row = document.createElement('div');
        row.className = 'hearth-list-row hearth-list-row--loot' + (bestiaryKey(entry) === selectedBestiaryKey ? ' is-selected' : '');
        row.tabIndex = 0;
        row.dataset.meridianId = 'foe-' + bestiaryKey(entry);
        const name = document.createElement('span');
        name.className = 'hearth-row-name';
        const label = document.createElement('span');
        DovahHubI18n.setText(label, entry.name);
        name.append(icon(BESTIARY_ICONS[entry.category] || 'cat-misc'), label);
        row.append(name, lootCountCell(entry.kills), lootCell((entry.lastDate || '—'), ''), lootCell((entry.lastLocation || DovahHubI18n.message("s_e63fd5b8df70")), entry.race));
        row.addEventListener('click', function () {
          selectedBestiaryKey = bestiaryKey(entry);
          bestiaryList.querySelectorAll('.hearth-list-row').forEach(function (r) { r.classList.toggle('is-selected', r === row); });
          showBestiaryDetails(entry);
        });
        bestiaryList.appendChild(row);
      });
      showBestiaryDetails((visible.find(function (e) { return bestiaryKey(e) === selectedBestiaryKey; }) || null));
    }

    bestiaryRail.addEventListener('click', function (event) {
      const button = event.target.closest('.hearth-rail-item');
      if (!button) return;
      bestiaryRail.querySelectorAll('.hearth-rail-item').forEach(function (item) {
        item.classList.toggle('is-selected', item === button);
      });
      activeBestiaryCategory = button.dataset.category;
      DovahHubI18n.setText(bestiaryTitle, (activeBestiaryCategory === 'all' ? DovahHubI18n.message("s_cb35529b5d54") : activeBestiaryCategory));
      renderBestiaryList();
    });

    bestiarySortChips.addEventListener('click', function (event) {
      const chip = event.target.closest('.hearth-filter-chip');
      if (!chip) return;
      bestiarySortChips.querySelectorAll('.hearth-filter-chip').forEach(function (item) {
        item.classList.toggle('is-selected', item === chip);
      });
      bestiarySort = chip.dataset.sort;
      renderBestiaryList();
    });

    bestiarySearchInput.addEventListener('input', function () {
      bestiarySearchQuery = bestiarySearchInput.value.trim().toLowerCase();
      renderBestiaryList();
    });

    window.dovahhubSetBestiary = function (payload) {
      const text = function (value) { return typeof value === 'string' ? value : ''; };
      const entries = payload && Array.isArray(payload.entries) ? payload.entries : [];
      latestBestiary = entries.filter(function (e) {
        return e && typeof e.name === 'string' && e.name.length > 0 && Number.isFinite(e.kills) && e.kills > 0;
      }).map(function (e) {
        return {
          name: e.name,
          race: text(e.race),
          category: BESTIARY_ICONS[e.category] ? e.category : 'Other',
          kills: e.kills,
          maxLevel: Number.isFinite(e.maxLevel) ? e.maxLevel : 0,
          firstDays: Number.isFinite(e.firstDays) ? e.firstDays : 0,
          firstDate: text(e.firstDate),
          firstLocation: text(e.firstLocation),
          lastDays: Number.isFinite(e.lastDays) ? e.lastDays : 0,
          lastDate: text(e.lastDate),
          lastLocation: text(e.lastLocation),
          damage: bestiaryDamage(e.damage),
          raceKey: typeof e.raceKey === 'string' && /^[^|]{1,100}\|0x[0-9A-F]{1,8}$/.test(e.raceKey) ? e.raceKey : ''  // DHUB-108
        };
      });
      latestBestiaryDropped = payload && Number.isFinite(payload.dropped) ? payload.dropped : 0;
      renderBestiaryList();
      renderBestiarySummary();
    };
    // The selection, for the page's "remember where I was", which reads it and puts it back.
    const bestiarySelection = {
      get: function () { return selectedBestiaryKey; },
      set: function (key) { selectedBestiaryKey = key; }
    };
    return { setBestiaryFact, renderBestiarySummary, renderBestiaryList, bestiarySelection };
};
