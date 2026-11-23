// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageLoot where this section was,
// passing what it uses from the page (P, N, icon, ITEM_ICONS, museumMark, emptyState, formatCompareValue, museumState) and taking back what the page uses (lootCell, lootCountCell, renderLootList, renderLootSummary),
// so it runs at the same moment with the same names.
window.DovahHubPageLoot = function (page) {
    const P = page.P, N = page.N, icon = page.icon, ITEM_ICONS = page.ITEM_ICONS, museumMark = page.museumMark, emptyState = page.emptyState, formatCompareValue = page.formatCompareValue, museumState = page.museumState;
    // --- Loot view. A session-only history of what entered the player's inventory (native's
    // TESContainerChangedEvent sink), plus the best weapon/armour held, by the damage and armour the
    // game shows. Read-only. Consecutive pickups of the same item from the same source on the same
    // day merge into one row; By Item groups the session per item. ---
    const lootRail = document.getElementById('loot-rail');
    const lootModeChips = document.getElementById('loot-mode');
    const lootSearchInput = document.getElementById('loot-search');
    const lootCount = document.getElementById('loot-count');
    const lootDescription = document.getElementById('loot-description');
    const lootHead = document.getElementById('loot-head');
    const lootList = document.getElementById('loot-list');
    const lootBest = document.getElementById('loot-best');
    const lootFactPickups = document.getElementById('loot-fact-pickups');
    const lootFactItems = document.getElementById('loot-fact-items');
    const lootFactUnique = document.getElementById('loot-fact-unique');
    const lootFactSince = document.getElementById('loot-fact-since');

    const LOOT_DESCRIPTION = P('What you have picked up since this save was loaded, newest first.');
    const BEST_SLOTS = [
      { label: DovahHubI18n.message("s_53132f258437"), icon: 'lt-onehand', unit: DovahHubI18n.message("s_7bf6d1d3a58a") },
      { label: DovahHubI18n.message("s_6cfe89fd9fd7"), icon: 'lt-twohand', unit: DovahHubI18n.message("s_7bf6d1d3a58a") },
      { label: DovahHubI18n.message("s_a47ecf24f045"), icon: 'lt-bow', unit: DovahHubI18n.message("s_7bf6d1d3a58a") },
      { label: DovahHubI18n.message("s_08271419319f"), icon: 'lt-shield', unit: DovahHubI18n.message("s_fab9348c4fd9") },
      { label: DovahHubI18n.message("s_e5ffd15be706"), icon: 'lt-head', unit: DovahHubI18n.message("s_fab9348c4fd9") },
      { label: DovahHubI18n.message("s_718a7e8a582e"), icon: 'lt-body', unit: DovahHubI18n.message("s_fab9348c4fd9") },
      { label: DovahHubI18n.message("s_1f8e3c7cd3b8"), icon: 'lt-hands', unit: DovahHubI18n.message("s_fab9348c4fd9") },
      { label: DovahHubI18n.message("s_7037c84e3199"), icon: 'lt-feet', unit: DovahHubI18n.message("s_fab9348c4fd9") }
    ];

    let latestLootEvents = [];
    let latestLootDropped = 0;
    let latestBest = [];
    let activeLootCategory = 'all';
    let lootMode = 'timeline';
    let lootSearchQuery = '';

    function lootSourceText(event) {
      switch (event.source) {
        case 'looted': return (event.sourceName ? DovahHubI18n.join([DovahHubI18n.message("s_c159997cf6b7"), event.sourceName]) : DovahHubI18n.message("s_5a4151a63a97"));
        case 'container': return (event.sourceName ? DovahHubI18n.join([DovahHubI18n.message("s_6e9b4e1652f2"), event.sourceName]) : DovahHubI18n.message("s_c900bc7d6aa2"));
        case 'actor': return (event.sourceName ? DovahHubI18n.join([DovahHubI18n.message("s_6e9b4e1652f2"), event.sourceName]) : DovahHubI18n.message("s_84e52cdad4f2"));
        case 'picked': return DovahHubI18n.message("s_924a70ff4bab");
        case 'harvested': return (event.sourceName ? DovahHubI18n.join([DovahHubI18n.message("s_1b1e24f0b9fc"), event.sourceName]) : DovahHubI18n.message("s_d7b3e067c529"));
        default: return DovahHubI18n.message("s_4f8132316008");
      }
    }

    function lootMatches(event) {
      if (activeLootCategory !== 'all' && event.category !== activeLootCategory) return false;
      if (!lootSearchQuery) return true;
      return [event.name, event.sourceName, event.location].some(function (text) {
        return text.toLowerCase().includes(lootSearchQuery);
      });
    }

    // Chronological merge of back-to-back pickups of the same item from the
    // same source on the same in-game day (e.g. five arrows off one body).
    function mergedTimeline(events) {
      const merged = [];
      events.forEach(function (event) {
        const last = merged[merged.length - 1];
        if (last && last.formId === event.formId && last.source === event.source &&
            last.sourceName === event.sourceName && last.location === event.location && last.dayIndex === event.dayIndex) {
          last.count += event.count;
          last.pickups += 1;
          last.time = event.time;
          return;
        }
        merged.push(Object.assign({}, event, { pickups: 1 }));
      });
      return merged;
    }

    function lootCell(main, sub) {
      const cell = document.createElement('span');
      cell.className = 'hearth-loot-cell';
      const b = document.createElement('b');
      DovahHubI18n.setText(b, main);
      cell.appendChild(b);
      if (sub) {
        const small = document.createElement('small');
        DovahHubI18n.setText(small, sub);
        cell.appendChild(small);
      }
      return cell;
    }

    function lootNameCell(event) {
      const name = document.createElement('span');
      name.className = 'hearth-row-name';
      const label = document.createElement('span');
      DovahHubI18n.setText(label, event.name);
      name.append(icon(ITEM_ICONS[event.category] || 'cat-misc', 'hearth-row-icon'), label);
      if (event.museum) name.appendChild(museumMark(event.museum));
      return name;
    }

    function lootCountCell(count) {
      const cell = document.createElement('strong');
      cell.className = 'hearth-item-count';
      DovahHubI18n.setText(cell, DovahHubI18n.join(['×', count]));
      return cell;
    }

    function setLootHead(labels) {
      Array.from(lootHead.children).forEach(function (cell, index) { DovahHubI18n.setText(cell, labels[index]); });
    }

    // Merged over the whole session first, then filtered, so a filter never
    // joins two pickups that weren't actually back-to-back.
    function renderLootTimeline() {
      setLootHead([P('Item'), P('Count'), P('Source'), P('When')]);
      let currentDay = null;
      mergedTimeline(latestLootEvents).filter(lootMatches).reverse().forEach(function (event) {
        if (event.dayIndex !== currentDay) {
          currentDay = event.dayIndex;
          const header = document.createElement('div');
          header.className = 'hearth-list-group hearth-loot-day';
          const label = document.createElement('span');
          DovahHubI18n.setText(label, ((event.day || DovahHubI18n.message("s_732ccd69c7a9"))));
          header.appendChild(label);
          lootList.appendChild(header);
        }
        const row = document.createElement('div');
        row.className = 'hearth-list-row hearth-list-row--loot';
        row.tabIndex = 0;
        row.append(
          lootNameCell(event),
          lootCountCell(event.count),
          lootCell(lootSourceText(event), event.location),
          lootCell((event.time || '—'), event.pickups > 1 ? DovahHubI18n.message("s_3273d19974a8", [event.pickups]) : '')
        );
        lootList.appendChild(row);
      });
    }

    function renderLootByItem(visible) {
      setLootHead([P('Item'), P('Total'), P('Last source'), P('Last picked up')]);
      const items = new Map();
      visible.forEach(function (event) {
        const item = items.get(event.formId);
        if (item) {
          item.count += event.count;
          item.pickups += 1;
          item.last = event;
        } else {
          items.set(event.formId, { name: event.name, category: event.category, museum: event.museum, count: event.count, pickups: 1, last: event });
        }
      });
      Array.from(items.values()).sort(function (a, b) { return b.last.seq - a.last.seq; }).forEach(function (item) {
        const row = document.createElement('div');
        row.className = 'hearth-list-row hearth-list-row--loot';
        row.tabIndex = 0;
        row.append(
          lootNameCell(item),
          lootCountCell(item.count),
          lootCell(lootSourceText(item.last), item.pickups > 1 ? DovahHubI18n.message("s_93bb3388e141", [item.pickups]) : item.last.location),
          lootCell((item.last.time || '—'), item.last.day)
        );
        lootList.appendChild(row);
      });
    }

    function renderLootList() {
      lootList.replaceChildren();

      lootRail.querySelectorAll('[data-count-for]').forEach(function (el) {
        const category = el.dataset.countFor;
        DovahHubI18n.setText(el, String(category === 'all'
          ? latestLootEvents.length
          : latestLootEvents.filter(function (e) { return e.category === category; }).length));
      });

      const visible = latestLootEvents.filter(lootMatches);
      DovahHubI18n.setText(lootCount, DovahHubI18n.join([visible.length, (visible.length === 1 ? DovahHubI18n.message("s_ad8f711fd1ec") : DovahHubI18n.message("s_d16cb10b745a"))]));

      if (visible.length === 0) {
        lootList.appendChild(latestLootEvents.length === 0
          ? emptyState(DovahHubI18n.message("s_82adc2ed61a0"), DovahHubI18n.message("s_b713e41220e4"), true)
          : emptyState(DovahHubI18n.message("s_bcdb1e222dea"), DovahHubI18n.message("s_3cd9a8965900")));
        return;
      }

      if (lootMode === 'items') {
        renderLootByItem(visible);
      } else {
        renderLootTimeline();
      }
    }

    function renderLootSummary() {
      const total = latestLootEvents.reduce(function (sum, e) { return sum + e.count; }, 0);
      DovahHubI18n.setText(lootFactPickups, String(latestLootEvents.length));
      DovahHubI18n.setText(lootFactItems, String(total));
      DovahHubI18n.setText(lootFactUnique, String(new Set(latestLootEvents.map(function (e) { return e.formId; })).size));
      const first = latestLootEvents[0];
      DovahHubI18n.setText(lootFactSince, (first ? ([first.day, first.time].filter(Boolean).join(', ') || '—') : '—'));
      DovahHubI18n.setText(lootDescription, (latestLootDropped > 0 ? DovahHubI18n.message("s_b162d2cf1d2d", [LOOT_DESCRIPTION, latestLootEvents.length, latestLootDropped]) : LOOT_DESCRIPTION));

      lootBest.replaceChildren();
      BEST_SLOTS.forEach(function (slot, index) {
        const best = latestBest[index] || null;
        const row = document.createElement('div');
        row.className = 'hearth-best-row' + (best ? '' : ' is-empty');
        const text = document.createElement('span');
        const label = document.createElement('small');
        DovahHubI18n.setText(label, slot.label);
        const name = document.createElement('b');
        DovahHubI18n.setText(name, (best ? best.name : DovahHubI18n.message("s_105552eb5e24")));
        text.append(label, name);
        // Armour "kind" is just the slot name again -- only weapon kinds
        // (Sword, Warhammer, Crossbow...) add anything.
        const kind = best && best.kind !== slot.label ? best.kind : '';
        if (best && (kind || best.equipped || best.count > 1)) {
          const meta = document.createElement('em');
          DovahHubI18n.setText(meta, [kind, best.count > 1 ? '×' + best.count : '', best.equipped ? P('Equipped') : '']
            .filter(Boolean).join(' · '));
          if (best.equipped) meta.classList.add('is-equipped');
          text.appendChild(meta);
        }
        const value = document.createElement('strong');
        if (best) {
          // Whole numbers, rounded as the Inventory tab shows them.
          DovahHubI18n.setText(value, formatCompareValue(best.value));
          const unit = document.createElement('small');
          DovahHubI18n.setText(unit, slot.unit);
          value.appendChild(unit);
        } else {
          DovahHubI18n.setText(value, '—');
        }
        row.append(icon(slot.icon, ''), text, value);
        lootBest.appendChild(row);
      });
    }

    lootRail.addEventListener('click', function (event) {
      const button = event.target.closest('.hearth-rail-item');
      if (!button) return;
      lootRail.querySelectorAll('.hearth-rail-item').forEach(function (item) {
        item.classList.toggle('is-selected', item === button);
      });
      activeLootCategory = button.dataset.category;
      renderLootList();
    });

    lootModeChips.addEventListener('click', function (event) {
      const chip = event.target.closest('.hearth-filter-chip');
      if (!chip) return;
      lootModeChips.querySelectorAll('.hearth-filter-chip').forEach(function (item) {
        item.classList.toggle('is-selected', item === chip);
      });
      lootMode = chip.dataset.mode;
      renderLootList();
    });

    lootSearchInput.addEventListener('input', function () {
      lootSearchQuery = lootSearchInput.value.trim().toLowerCase();
      renderLootList();
    });

    window.dovahhubSetLoot = function (payload) {
      const text = function (value) { return typeof value === 'string' ? value : ''; };
      const events = payload && Array.isArray(payload.events) ? payload.events : [];
      latestLootEvents = events.filter(function (e) {
        return e && typeof e.name === 'string' && e.name.length > 0 && Number.isFinite(e.count) && e.count > 0;
      }).map(function (e) {
        return {
          seq: Number.isFinite(e.seq) ? e.seq : 0,
          formId: text(e.formId) || e.name,
          name: e.name,
          count: e.count,
          category: text(e.category) || 'Misc',
          source: text(e.source) || 'unknown',
          sourceName: text(e.sourceName),
          location: text(e.location),
          day: text(e.day),
          time: text(e.time),
          dayIndex: Number.isFinite(e.dayIndex) ? e.dayIndex : 0,
          museum: museumState(e.museum)
        };
      }).sort(function (a, b) { return a.seq - b.seq; });
      latestLootDropped = payload && Number.isFinite(payload.dropped) ? payload.dropped : 0;
      const best = payload && Array.isArray(payload.best) ? payload.best : [];
      latestBest = BEST_SLOTS.map(function (_, index) {
        const b = best[index];
        return b && typeof b.name === 'string' && b.name.length > 0 && Number.isFinite(b.value)
          ? { name: b.name, kind: text(b.kind), value: b.value, count: Number.isFinite(b.count) ? b.count : 1, equipped: b.equipped === true }
          : null;
      });
      renderLootList();
      renderLootSummary();
    };
    return { lootCell, lootCountCell, renderLootList, renderLootSummary };
};
