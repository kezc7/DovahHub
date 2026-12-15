// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageMuseum where this section was,
// passing what it uses from the page (P, N, museumChip, emptyState, icon, activeRoute, libraryTexts, plainBookText, librarySelection, showLibraryText, selectedLibraryBook, setBestiaryFact) and taking back what the page uses (enterMuseumTab, applyMuseumAvailable),
// so it runs at the same moment with the same names.
window.DovahHubPageMuseum = function (page) {
    const P = page.P, N = page.N, museumChip = page.museumChip, emptyState = page.emptyState, icon = page.icon, activeRoute = page.activeRoute, libraryTexts = page.libraryTexts, plainBookText = page.plainBookText, librarySelection = page.librarySelection, showLibraryText = page.showLibraryText, selectedLibraryBook = page.selectedLibraryBook, setBestiaryFact = page.setBestiaryFact;
    // --- Museum tab (Legacy of the Dragonborn). Native sends Legacy's lists when the tab opens
    // (dovahhubGetMuseum); only the chosen list is drawn, 250 rows at a time (Needed alone runs to
    // thousands). ---
    const museumTab = document.getElementById('museum-tab');
    const museumRail = document.getElementById('museum-rail');
    const museumList = document.getElementById('museum-list');
    const museumCount = document.getElementById('museum-count');
    const museumSearchInput = document.getElementById('museum-search');
    const MUSEUM_VIEWS = {
      displayed: { title: DovahHubI18n.message("s_4bbc976963f1"), text: P('Everything you have displayed in the Dragonborn Gallery.'), mark: 'displayed' },
      carried: { title: DovahHubI18n.message("s_906a94bbe416"), text: P('Museum pieces you have on you now, ready to display.'), mark: 'found' },
      found: { title: DovahHubI18n.message("s_bbba84135de6"), text: P('Museum pieces you have found but keep elsewhere.'), mark: 'found' },
      needed: { title: DovahHubI18n.message("s_27c0ee6e6420"), text: P('Museum pieces you haven\u2019t found yet.'), mark: 'needed' }
    };
    const MUSEUM_PAGE = 250;
    let museumItems = [];
    let museumLoaded = false;
    let museumPartial = '';   // "3 of 22" while pages are still coming
    let museumMissing = [];   // page numbers that never came
    let activeMuseumState = 'displayed';
    let museumSearchQuery = '';
    let selectedMuseumId = null;
    let museumShown = MUSEUM_PAGE;

    function showMuseumDetails(item) {
      setBestiaryFact('museum-detail-name', item ? item.name : '\u2014');
      setBestiaryFact('museum-detail-kind', item ? [item.type, item.source].filter(Boolean).join(' \u00b7 ') : DovahHubI18n.message("s_0cb2cfe17332"));
      const state = document.getElementById('museum-detail-state');
      state.replaceChildren();
      if (item) {
        state.appendChild(museumChip(MUSEUM_VIEWS[item.state].mark));
        if (item.state === 'carried') {
          const chip = document.createElement('span');
          chip.className = 'hearth-item-chip';
          DovahHubI18n.setText(chip, DovahHubI18n.message("s_9330d990f6b8"));
          state.appendChild(chip);
        }
      }
    }

    function renderMuseumProgress() {
      const counts = { displayed: 0, carried: 0, found: 0, needed: 0 };
      museumItems.forEach(function (item) { counts[item.state] += 1; });
      museumRail.querySelectorAll('[data-count-for]').forEach(function (el) { DovahHubI18n.setText(el, String(counts[el.dataset.countFor])); });
      const total = museumItems.length;
      const share = total ? counts.displayed / total : 0;
      document.getElementById('museum-bar').style.width = (share * 100).toFixed(1) + '%';
      DovahHubI18n.setText(document.getElementById('museum-figure'), (total ? DovahHubI18n.message("s_472c55aa8f12", [counts.displayed, total, Math.round(share * 100)]) : '\u2014'));
    }

    function renderMuseumList(keepPage) {
      if (!keepPage) museumShown = MUSEUM_PAGE;
      museumList.replaceChildren();
      const view = MUSEUM_VIEWS[activeMuseumState];
      DovahHubI18n.setText(document.getElementById('museum-title'), view.title);
      DovahHubI18n.setText(document.getElementById('museum-description'), view.text);
      if (!museumLoaded) {
        DovahHubI18n.setText(museumCount, '');
        // After every retry, say so instead of waiting for ever.
        museumList.appendChild(museumGaveUp
          ? emptyState(DovahHubI18n.message("s_f1f4f60ac4ac"), DovahHubI18n.message("s_0dcb38832775"), true)
          : emptyState(DovahHubI18n.message("s_1bfb227a0159"), DovahHubI18n.message("s_312dbac420a3"), true));
        showMuseumDetails(null);
        return;
      }
      const visible = museumItems.filter(function (item) {
        return item.state === activeMuseumState && (!museumSearchQuery || item.name.toLowerCase().includes(museumSearchQuery));
      }).sort(function (a, b) { return a.name.localeCompare(b.name); });
      DovahHubI18n.setText(museumCount, DovahHubI18n.join([DovahHubI18n.join([visible.length, (visible.length === 1 ? DovahHubI18n.message("s_80eaa95b0454") : DovahHubI18n.message("s_8d82e8f69e0e"))]), (museumPartial ? DovahHubI18n.join([DovahHubI18n.message("s_3d9e82112c64"), museumPartial]) : (museumMissing.length ? DovahHubI18n.join([DovahHubI18n.join([' · ', museumMissing.length]), DovahHubI18n.message("s_f6b904d8b3e8")]) : ''))]));
      if (!visible.some(function (i) { return i.id === selectedMuseumId; })) selectedMuseumId = visible.length ? visible[0].id : null;
      if (visible.length === 0) {
        museumList.appendChild(emptyState(DovahHubI18n.message("s_76216f7884fd"), museumSearchQuery ? DovahHubI18n.message("s_767bd395e199") : DovahHubI18n.message("s_43114f60569b"), true));
        showMuseumDetails(null);
        return;
      }
      visible.slice(0, museumShown).forEach(function (item) {
        const row = document.createElement('div');
        row.className = 'hearth-list-row hearth-list-row--museum' + (item.id === selectedMuseumId ? ' is-selected' : '');
        row.tabIndex = 0;
        row.dataset.meridianId = 'museum-' + item.id;
        const name = document.createElement('span');
        name.className = 'hearth-row-name';
        const label = document.createElement('span');
        DovahHubI18n.setText(label, item.name);
        name.append(icon(activeMuseumState === 'displayed' ? 'nav-museum' : activeMuseumState === 'needed' ? 'ui-search' : 'nav-inventory'), label);
        const type = document.createElement('span');
        type.className = 'hearth-item-cell';
        DovahHubI18n.setText(type, DovahHubI18n.ui(item.type));
        const from = document.createElement('span');
        from.className = 'hearth-item-cell wf-museum-from';
        DovahHubI18n.setText(from, item.source);
        if (item.plugin && item.plugin !== item.source) DovahHubI18n.setAttribute(from, "title", item.plugin);
        row.append(name, type, from);
        row.addEventListener('click', function () {
          selectedMuseumId = item.id;
          museumList.querySelectorAll('.hearth-list-row').forEach(function (r) { r.classList.toggle('is-selected', r === row); });
          showMuseumDetails(item);
        });
        museumList.appendChild(row);
      });
      if (visible.length > museumShown) {
        const more = document.createElement('button');
        more.type = 'button';
        more.className = 'hearth-proof-button wf-museum-more';
        DovahHubI18n.setText(more, DovahHubI18n.message("s_12f103e7379c", [visible.length - museumShown]));
        more.addEventListener('click', function () {
          museumShown += MUSEUM_PAGE;
          renderMuseumList(true);
        });
        museumList.appendChild(more);
      }
      showMuseumDetails((museumItems.find(function (i) { return i.id === selectedMuseumId; }) || null));
    }

    // A first page that never arrives leaves nothing to ask after, so the whole send is asked for again.
    let museumFirstTimer = 0;
    let museumGaveUp = false;
    function enterMuseumTab() {
      museumGaveUp = false;
      if (typeof window.dovahhubGetMuseum === 'function') {
        window.dovahhubGetMuseum('');
        clearTimeout(museumFirstTimer);
        let tries = 0;
        const check = function () {
          if (museumLoaded || museumIncoming) return;
          if (++tries > 3) {
            museumGaveUp = true;
            window.wfTrace('museum: nothing came after ' + (tries - 1) + ' tries; giving up');
            renderMuseumList();
            return;
          }
          window.wfTrace('museum: nothing came, asking again');
          window.dovahhubGetMuseum('');
          museumFirstTimer = setTimeout(check, 1500);
        };
        museumFirstTimer = setTimeout(check, 1500);
      }
      renderMuseumList();
    }

    museumRail.addEventListener('click', function (event) {
      const button = event.target.closest('.hearth-rail-item');
      if (!button) return;
      museumRail.querySelectorAll('.hearth-rail-item').forEach(function (item) { item.classList.toggle('is-selected', item === button); });
      activeMuseumState = button.dataset.state;
      renderMuseumList();
    });

    let museumSearchTimer = 0;
    museumSearchInput.addEventListener('input', function () {
      clearTimeout(museumSearchTimer);
      museumSearchTimer = setTimeout(function () {
        museumSearchQuery = museumSearchInput.value.trim().toLowerCase();
        renderMuseumList();
      }, 180);
    });

    // Native sends the museum's first page ({send, page, pages}); the page asks for each next one
    // once it has the last (Magelight drops calls sent together), asks again for one that doesn't
    // come within a second, and shows the counts so far. The list waits for every page.
    let museumIncoming = null;  // {send, pages, got: {page: items}, received, timer, tries}
    function cleanMuseumItems(items) {
      const text = function (value) { return typeof value === 'string' ? value : ''; };
      return items.filter(function (i) {
        return i && typeof i.id === 'string' && typeof i.name === 'string' && i.name && MUSEUM_VIEWS[i.state];
      }).map(function (i) {
        const plugin = text(i.plugin);
        return { id: i.id, name: i.name, type: text(i.type), plugin: plugin, source: text(i.source) || plugin, state: i.state };
      });
    }
    function askMuseumPage(page) {
      const incoming = museumIncoming;
      if (!incoming) return;
      clearTimeout(incoming.timer);
      // Leave the incoming native InvokeJS call before requesting another native call.
      setTimeout(function () {
        if (museumIncoming !== incoming || incoming.got[page]) return;
        if (typeof window.dovahhubMuseumPage === 'function') {
          window.dovahhubMuseumPage(JSON.stringify({ send: incoming.send, page: page }));
        } else window.wfTrace('museum request bridge not ready; waiting');
      }, 0);
      incoming.timer = setTimeout(function () {
        if (museumIncoming !== incoming || incoming.got[page]) return;
        if (++incoming.tries > 5) {
          window.wfTrace('museum page ' + (page + 1) + ' of ' + incoming.pages + ' never came; going on without it');
          incoming.missing.push(page + 1);
          incoming.got[page] = [];
          incoming.received++;
          incoming.tries = 0;
          museumTakePages(incoming);
          return;
        }
        window.wfTrace('museum page ' + (page + 1) + ' of ' + incoming.pages + ' late, asking again');
        askMuseumPage(page);
      }, 1000);
    }
    // What has come so far is shown at once; the next page is asked for until all are in (or given up).
    function museumTakePages(incoming) {
      let all = [];
      for (let page = 0; page < incoming.pages; page++) if (incoming.got[page]) all = all.concat(incoming.got[page]);
      museumItems = cleanMuseumItems(all);
      museumLoaded = true;
      museumPartial = incoming.received < incoming.pages ? incoming.received + ' of ' + incoming.pages : '';
      museumMissing = incoming.missing.slice();
      renderMuseumProgress();
      renderMuseumList(true);
      if (incoming.received < incoming.pages) {
        let next = 0;
        while (incoming.got[next]) next++;
        askMuseumPage(next);
        return;
      }
      clearTimeout(incoming.timer);
      if (museumIncoming === incoming) museumIncoming = null;
      window.wfTrace('museum received: ' + museumItems.length + ' item(s)' + (museumMissing.length ? ', page(s) ' + museumMissing.join(', ') + ' missing' : ''));
    }
    window.dovahhubSetMuseum = function (payload) {
      const items = payload && Array.isArray(payload.items) ? payload.items : [];
      const pages = payload && payload.pages > 1 ? payload.pages : 1;
      if (pages > 1) {
        if (!museumIncoming || museumIncoming.send !== payload.send) {
          if (museumIncoming) clearTimeout(museumIncoming.timer);
          museumIncoming = { send: payload.send, pages: pages, got: {}, received: 0, timer: 0, tries: 0, missing: [] };
        }
        const incoming = museumIncoming;
        if (!incoming.got[payload.page]) {
          incoming.got[payload.page] = items;
          incoming.received++;
          incoming.tries = 0;
          window.wfTrace('museum page ' + (payload.page + 1) + ' of ' + pages + ': ' + items.length + ' item(s)');
        }
        museumTakePages(incoming);
        return;
      }
      if (payload && payload.available) window.wfTrace('museum received: ' + items.length + ' item(s)');
      museumItems = cleanMuseumItems(items);
      museumLoaded = true;
      museumPartial = '';
      museumMissing = [];
      renderMuseumProgress();
      renderMuseumList(true);
    };

    // DHUB-260: a save change clears the last save's museum; entering the tab asks native again.
    window.dovahhubMuseumReset = function () {
      clearTimeout(museumFirstTimer);
      if (museumIncoming) clearTimeout(museumIncoming.timer);
      museumIncoming = null;
      museumItems = [];
      museumLoaded = false;
      museumPartial = '';
      museumMissing = [];
      museumGaveUp = false;
      selectedMuseumId = null;
      renderMuseumProgress();
      renderMuseumList();
    };

    // The tab shows only when Legacy's lists are in the game.
    function applyMuseumAvailable(on) {
      museumTab.hidden = !on;
      if (!on && activeRoute() === 'museum') document.querySelector('.hearth-route-tab[data-route="people"]').click();
    }

    window.dovahhubSetLibraryText = function (payload) {
      if (!payload || typeof payload.formId !== 'string') return;
      libraryTexts[payload.formId] = plainBookText(typeof payload.text === 'string' ? payload.text : '');
      if (payload.formId === librarySelection.get()) showLibraryText(selectedLibraryBook());
    };
    return { enterMuseumTab, applyMuseumAvailable };
};
