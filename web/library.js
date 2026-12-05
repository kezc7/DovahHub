// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageLibrary where this section was,
// passing what it uses from the page (P, N, sendViewState, emptyState, icon, isFollowingHighlight, museumState, setBestiaryFact, lootCell) and taking back what the page uses (libraryTexts, plainBookText, selectedLibraryBook, showLibraryText, renderLibraryList),
// so it runs at the same moment with the same names.
window.DovahHubPageLibrary = function (page) {
    const P = page.P, N = page.N, sendViewState = page.sendViewState, emptyState = page.emptyState, icon = page.icon, isFollowingHighlight = page.isFollowingHighlight, museumState = page.museumState, setBestiaryFact = page.setBestiaryFact, lootCell = page.lootCell;
    // --- Library. Native sends every book the player has read (the game's read flag, saved with
    // the game); spell tomes are left out. Text is asked for only when a book is selected, and
    // Read closes the menu and opens the game's book screen. ---
    const libraryRail = document.getElementById('library-rail');
    const libraryTitle = document.getElementById('library-title');
    const libraryCount = document.getElementById('library-count');
    const librarySearchInput = document.getElementById('library-search');
    const libraryList = document.getElementById('library-list');
    const libraryText = document.getElementById('library-text');
    const libraryReadButton = document.getElementById('library-read');
    const LIBRARY_ICONS = { Books: 'cat-books', 'Skill Books': 'nav-skills', Recipes: 'cat-food', Journals: 'nav-journey', Notes: 'cat-scrolls', Keepsakes: 'cat-scrolls' };
    // A keepsake's kind, as other mods name it (AddLibraryEntry).
    const KEEPSAKE_KINDS = { letter: P('Letter'), poster: P('Poster') };
    const LIBRARY_PREVIEW_LENGTH = 1500;
    let latestLibrary = [];
    // DHUB-207: the game's books, and every keepsake native sent; the shelf shows only those of registered add-ons.
    let libraryBooks = [];
    let libraryKeepsakes = [];
    let activeLibraryCategory = 'all';
    let librarySearchQuery = '';
    let selectedLibraryKey = null;
    const libraryTexts = {};

    // Book text is Skyrim's own markup (<p>, <br>, <font>, <img>,
    // [pagebreak]). It is shown as plain text only, never as HTML.
    function plainBookText(markup) {
      const entities = { '&lt;': '<', '&gt;': '>', '&amp;': '&', '&quot;': '"', '&apos;': "'", '&nbsp;': ' ' };
      return markup
        .replace(/\[pagebreak\]/gi, '\n\n')
        .replace(/<br\s*\/?>/gi, '\n')
        .replace(/<\/?p\b[^>]*>/gi, '\n')
        .replace(/<[^>]*>/g, '')
        .replace(/&(lt|gt|amp|quot|apos|nbsp);/g, function (match) { return entities[match]; })
        .replace(/[ \t]+\n/g, '\n')
        .replace(/\n{3,}/g, '\n\n')
        .trim();
    }

    function selectedLibraryBook() {
      return latestLibrary.find(function (b) { return b.formId === selectedLibraryKey; }) || null;
    }

    function readSelectedLibraryBook() {
      const book = selectedLibraryBook();
      // Another mod's keepsake opens on that mod's tab. DHUB-207: if that mod has gone, say so.
      if (book && book.module) {
        if (!(window.dovahhubOpenModuleEntry && window.dovahhubOpenModuleEntry(book.module, book.key))) {
          DovahHubI18n.setText(libraryText, DovahHubI18n.message("s_1aab9f182430"));
        }
        return;
      }
      if (!book || typeof window.dovahhubLibraryAction !== 'function') return;
      sendViewState();
      window.dovahhubLibraryAction(JSON.stringify({ formId: book.formId, action: 'read' }));
    }

    function showLibraryText(book) {
      if (!book) {
        DovahHubI18n.setText(libraryText, '');
        return;
      }
      if (book.module) {
        DovahHubI18n.setText(libraryText, P('Opens on the {0} tab.', [book.source]));
        return;
      }
      const text = libraryTexts[book.formId];
      if (text === undefined) {
        DovahHubI18n.setText(libraryText, DovahHubI18n.message("s_f06f0325c959"));
        if (typeof window.dovahhubLibraryAction === 'function') {
          window.dovahhubLibraryAction(JSON.stringify({ formId: book.formId, action: 'text' }));
        }
        return;
      }
      if (!text) {
        DovahHubI18n.setText(libraryText, DovahHubI18n.message("s_cf25e0a21856"));
        return;
      }
      DovahHubI18n.setText(libraryText, (text.length > LIBRARY_PREVIEW_LENGTH ? DovahHubI18n.join([text.slice(0, LIBRARY_PREVIEW_LENGTH).trimEnd(), '…']) : text));
      libraryText.scrollTop = 0;
    }

    function showLibraryDetails(book) {
      setBestiaryFact('library-detail-name', book ? book.name : '—');
      const kindName = book && book.module ? (KEEPSAKE_KINDS[book.kind] || P('Keepsake')) : book && book.category === 'Skill Books' && book.skill ? P('Skill Book · {0}', [book.skill]) : book ? P(book.category.replace(/s$/, '')) : '';
      setBestiaryFact('library-detail-kind', book ? (book.source ? DovahHubI18n.join([kindName, ' · ', book.source]) : kindName) : DovahHubI18n.message("s_70be7e89c9aa"));
      libraryReadButton.disabled = !book;
      showLibraryText(book);
    }

    function renderLibraryList() {
      libraryList.replaceChildren();
      libraryRail.querySelectorAll('[data-count-for]').forEach(function (el) {
        const category = el.dataset.countFor;
        DovahHubI18n.setText(el, String(category === 'all'
          ? latestLibrary.length
          : latestLibrary.filter(function (b) { return b.category === category; }).length));
      });
      const visible = latestLibrary.filter(function (book) {
        if (activeLibraryCategory !== 'all' && book.category !== activeLibraryCategory) return false;
        if (!librarySearchQuery) return true;
        return [book.name, book.skill].join(' ').toLowerCase().includes(librarySearchQuery);
      }).sort(function (a, b) {
        return a.name.localeCompare(b.name);
      });
      DovahHubI18n.setText(libraryCount, DovahHubI18n.join([visible.length, (visible.length === 1 ? DovahHubI18n.message("s_1b1b4c3aa194") : DovahHubI18n.message("s_21294118e609"))]));

      if (!visible.some(function (b) { return b.formId === selectedLibraryKey; })) {
        selectedLibraryKey = visible.length > 0 ? visible[0].formId : null;
      }
      if (visible.length === 0) {
        libraryList.appendChild(latestLibrary.length === 0
          ? emptyState(DovahHubI18n.message("s_d063dec937c2"), DovahHubI18n.message("s_522c2e6c1c40"), true)
          : emptyState(DovahHubI18n.message("s_c463fa97a3cc"), DovahHubI18n.message("s_8faf478c5d97")));
        showLibraryDetails(null);
        return;
      }

      visible.forEach(function (book) {
        const row = document.createElement('div');
        row.className = 'hearth-list-row hearth-list-row--library' + (book.formId === selectedLibraryKey ? ' is-selected' : '');
        row.tabIndex = 0;
        row.setAttribute('role', 'button');
        row.dataset.meridianId = 'book-' + book.formId;
        const name = document.createElement('span');
        name.className = 'hearth-row-name';
        const label = document.createElement('span');
        DovahHubI18n.setText(label, book.name);
        name.append(icon(LIBRARY_ICONS[book.category] || 'cat-books'), label);
        // Many notes share one name, so a note also shows the mod it comes from.
        const shelfNote = book.category === 'Skill Books' ? P('Skill Book') : book.category === 'Notes' || book.module ? book.source : '';
        const shelfKind = book.module ? (KEEPSAKE_KINDS[book.kind] || P('Keepsake')) : book.category === 'Skill Books' ? (book.skill || DovahHubI18n.message("s_92c42fcc26bd")) : P(book.category.replace(/s$/, ''));
        row.append(name, lootCell(shelfKind, shelfNote));
        row.addEventListener('click', function () {
          selectedLibraryKey = book.formId;
          libraryList.querySelectorAll('.hearth-list-row').forEach(function (r) { r.classList.toggle('is-selected', r === row); });
          showLibraryDetails(book);
          // Only activation reads: rendering/restoring the list never opens a book.
          // DHUB-202: the page's flag, read now (it is true only while the controller highlight is following).
          if (!isFollowingHighlight()) readSelectedLibraryBook();
        });
        row.addEventListener('keydown', function (event) {
          if (event.key !== 'Enter' && event.key !== ' ') return;
          event.preventDefault();
          if (!event.repeat) row.click();
        });
        libraryList.appendChild(row);
      });
      showLibraryDetails(selectedLibraryBook());
    }

    libraryRail.addEventListener('click', function (event) {
      const button = event.target.closest('.hearth-rail-item');
      if (!button) return;
      libraryRail.querySelectorAll('.hearth-rail-item').forEach(function (item) {
        item.classList.toggle('is-selected', item === button);
      });
      activeLibraryCategory = button.dataset.category;
      DovahHubI18n.setText(libraryTitle, (activeLibraryCategory === 'all' ? DovahHubI18n.message("s_da5ff3a6805d") : DovahHubI18n.ui(activeLibraryCategory)));
      renderLibraryList();
    });

    librarySearchInput.addEventListener('input', function () {
      librarySearchQuery = librarySearchInput.value.trim().toLowerCase();
      renderLibraryList();
    });

    libraryReadButton.addEventListener('click', readSelectedLibraryBook);

    window.dovahhubSetLibrary = function (payload) {
      const text = function (value) { return typeof value === 'string' ? value : ''; };
      const books = payload && Array.isArray(payload.books) ? payload.books : [];
      libraryBooks = books.filter(function (b) {
        return b && typeof b.formId === 'string' && b.formId && typeof b.name === 'string' && b.name.length > 0;
      }).map(function (b) {
        return {
          formId: b.formId,
          name: b.name,
          category: LIBRARY_ICONS[b.category] ? b.category : 'Books',
          skill: text(b.skill),
          source: text(b.source),
          museum: museumState(b.museum)
        };
      });
      // Other mods' keepsakes, on their own shelf.
      const keepsakes = payload && Array.isArray(payload.keepsakes) ? payload.keepsakes : [];
      libraryKeepsakes = keepsakes.filter(function (k) {
        return k && typeof k.module === 'string' && typeof k.key === 'string' && typeof k.title === 'string' && k.title;
      }).map(function (k) { return { module: k.module, key: k.key, title: k.title, kind: text(k.kind) }; });
      showLibraryShelves();
    };

    // DHUB-207: a keepsake shows only while its add-on is registered (a player who removed one keeps its records in the
    // co-save, and they come back with it); without any, the Keepsakes shelf stays hidden. Asked again whenever the
    // registered add-ons change (modules.js).
    function showLibraryShelves() {
      latestLibrary = libraryBooks.slice();
      libraryKeepsakes.forEach(function (k) {
        const title = window.dovahhubModuleTitle ? window.dovahhubModuleTitle(k.module) : '';
        if (!title) return;
        latestLibrary.push({ formId: 'keepsake:' + k.module + ':' + k.key, name: k.title, category: 'Keepsakes', skill: '', module: k.module, key: k.key,
          kind: k.kind, source: title, museum: museumState(null) });
      });
      const shelf = document.getElementById('library-keepsakes');
      shelf.hidden = !latestLibrary.some(function (b) { return b.module; });
      // The shelf gone while it was open: back to every book, as a click on All would.
      const all = libraryRail.querySelector('.hearth-rail-item[data-category="all"]');
      if (shelf.hidden && activeLibraryCategory === 'Keepsakes' && all) { all.click(); return; }
      renderLibraryList();
    }
    window.dovahhubLibraryModulesChanged = showLibraryShelves;

    // The selection, for the Museum tab and the page's "remember where I was", which read it and put it back.
    const librarySelection = {
      get: function () { return selectedLibraryKey; },
      set: function (key) { selectedLibraryKey = key; }
    };
    return { libraryTexts, plainBookText, selectedLibraryBook, showLibraryText, renderLibraryList, librarySelection };
};
