// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageAlchemy where this section was,
// passing what it uses from the page (P, N, icon, emptyState, lootCell, lootCountCell) and taking back what the page uses (alchemyRail, ALCHEMY_MODES, renderAlchemy),
// so it runs at the same moment with the same names.
window.DovahHubPageAlchemy = function (page) {
    const P = page.P, N = page.N, icon = page.icon, emptyState = page.emptyState, lootCell = page.lootCell, lootCountCell = page.lootCountCell;
    // --- Alchemy. Native sends every ingredient with its effects, which are discovered and how many
    // are carried; the page applies the vanilla rule (two or three ingredients sharing an effect
    // brew a potion with every shared effect). Undiscovered effects stay hidden unless "Show
    // undiscovered" is on. ---
    const alchemyRail = document.getElementById('alchemy-rail');
    const alchemyTitle = document.getElementById('alchemy-title');
    const alchemyDescription = document.getElementById('alchemy-description');
    const alchemyCount = document.getElementById('alchemy-count');
    const alchemySpoilers = document.getElementById('alchemy-spoilers');
    const alchemySearchInput = document.getElementById('alchemy-search');
    const alchemyHead = document.getElementById('alchemy-head');
    const alchemyList = document.getElementById('alchemy-list');
    const alchemyDetailKicker = document.getElementById('alchemy-detail-kicker');
    const alchemyDetailName = document.getElementById('alchemy-detail-name');
    const alchemyDetailSub = document.getElementById('alchemy-detail-sub');
    const alchemyDetailFirstKicker = document.getElementById('alchemy-detail-first-kicker');
    const alchemyDetailFirst = document.getElementById('alchemy-detail-first');
    const alchemyDetailSecondKicker = document.getElementById('alchemy-detail-second-kicker');
    const alchemyDetailSecond = document.getElementById('alchemy-detail-second');
    const ALCHEMY_MODES = {
      brew: { title: DovahHubI18n.message("s_6c779c91d268"), description: DovahHubI18n.message("s_3cad1f6c0f63"), unit: DovahHubI18n.message("s_31d2aa3280d4"), head: [P('Effect'), P('Carried'), P('Type'), P('Ingredients')] },
      effects: { title: DovahHubI18n.message("s_8f25a859269c"), description: DovahHubI18n.message("s_de8860dd0442"), unit: DovahHubI18n.message("s_31d2aa3280d4"), head: [P('Effect'), P('Carried'), P('Type'), P('Ingredients')] },
      ingredients: { title: DovahHubI18n.message("s_f9e84ee2ac46"), description: DovahHubI18n.message("s_fb2be6fc64ce"), unit: DovahHubI18n.message("s_13d43133bb66"), head: [P('Ingredient'), P('Carried'), P('Known'), P('Effects')] }
    };
    let latestIngredients = [];
    let alchemyMode = 'brew';
    let alchemyShowAll = false;
    let alchemySearchQuery = '';
    let selectedAlchemyKey = null;

    // effect id -> { id, name, hostile, entries: [{ ingredient, known }] }
    function alchemyEffectIndex() {
      const index = new Map();
      latestIngredients.forEach(function (ingredient) {
        ingredient.effects.forEach(function (effect) {
          if (!effect.known && !alchemyShowAll) return;
          let entry = index.get(effect.id);
          if (!entry) {
            entry = { id: effect.id, name: effect.name, hostile: effect.hostile, entries: [] };
            index.set(effect.id, entry);
          }
          entry.entries.push({ ingredient: ingredient, known: effect.known });
        });
      });
      return index;
    }

    function visibleEffectIds(ingredient) {
      return ingredient.effects.filter(function (e) { return e.known || alchemyShowAll; }).map(function (e) { return e.id; });
    }

    function carriedWith(effect) {
      return effect.entries.filter(function (e) { return e.ingredient.count > 0; });
    }

    // Pairs of carried ingredients that share this effect, with every
    // effect the pair shares (what the potion would have).
    function brewPairs(effect, effectsById) {
      const carried = carriedWith(effect).map(function (e) { return e.ingredient; });
      const pairs = [];
      for (let i = 0; i < carried.length; i++) {
        for (let j = i + 1; j < carried.length; j++) {
          const b = visibleEffectIds(carried[j]);
          const shared = visibleEffectIds(carried[i]).filter(function (id) { return b.includes(id); });
          pairs.push({ a: carried[i], b: carried[j], shared: shared.map(function (id) { return effectsById.get(id); }).filter(Boolean) });
        }
      }
      return pairs.sort(function (x, y) {
        const badX = x.shared.filter(function (e) { return e.hostile !== effect.hostile; }).length;
        const badY = y.shared.filter(function (e) { return e.hostile !== effect.hostile; }).length;
        return badX - badY || y.shared.length - x.shared.length;
      });
    }

    function alchemyRow(key, iconId, main, cells, extraClass) {
      const row = document.createElement('div');
      row.className = 'hearth-list-row hearth-list-row--loot' + (extraClass ? ' ' + extraClass : '') + (key === selectedAlchemyKey ? ' is-selected' : '');
      row.tabIndex = 0;
      row.dataset.meridianId = 'alchemy-' + key;
      const name = document.createElement('span');
      name.className = 'hearth-row-name';
      const label = document.createElement('span');
      DovahHubI18n.setText(label, main);
      name.append(icon(iconId), label);
      row.append.apply(row, [name].concat(cells));
      return row;
    }

    function detailLine(label, value, className) {
      const row = document.createElement('div');
      row.className = 'hearth-stat hearth-alchemy-line' + (className ? ' ' + className : '');
      const text = document.createElement('span');
      DovahHubI18n.setText(text, label);
      const strong = document.createElement('strong');
      DovahHubI18n.setText(strong, value);
      row.append(icon('cat-ingredients', ''), text, strong);
      return row;
    }

    function showAlchemyEffect(effect, effectsById) {
      DovahHubI18n.setText(alchemyDetailKicker, DovahHubI18n.message("s_720b5dbc5319"));
      DovahHubI18n.setText(alchemyDetailName, effect.name);
      DovahHubI18n.setText(alchemyDetailSub, DovahHubI18n.join([DovahHubI18n.join([DovahHubI18n.join([(effect.hostile ? DovahHubI18n.message("s_8830787a92b3") : DovahHubI18n.message("s_44f2883d174d")), ' · ']), effect.entries.length]), (effect.entries.length === 1 ? DovahHubI18n.message("s_1d86ee919ae2") : DovahHubI18n.message("s_78b6cea453db"))]));
      DovahHubI18n.setText(alchemyDetailFirstKicker, DovahHubI18n.message("s_432c5c36d228"));
      alchemyDetailFirst.replaceChildren();
      effect.entries.slice().sort(function (a, b) {
        return (b.ingredient.count > 0) - (a.ingredient.count > 0) || a.ingredient.name.localeCompare(b.ingredient.name);
      }).forEach(function (e) {
        alchemyDetailFirst.appendChild(detailLine(e.ingredient.name + (e.known ? '' : ' (undiscovered)'),
          e.ingredient.count > 0 ? '×' + e.ingredient.count : DovahHubI18n.message("s_bd727b476b2f"), e.ingredient.count > 0 ? 'is-carried' : 'is-missing'));
      });
      DovahHubI18n.setText(alchemyDetailSecondKicker, DovahHubI18n.message("s_265a1d34bef3"));
      alchemyDetailSecond.replaceChildren();
      const pairs = brewPairs(effect, effectsById);
      if (pairs.length === 0) {
        const need = 2 - carriedWith(effect).length;
        alchemyDetailSecond.appendChild(detailLine(need > 0 ? DovahHubI18n.message("s_ac46d638699c", [need, need === 1 ? '' : DovahHubI18n.message("s_a0f1490a20d0")]) : DovahHubI18n.message("s_6eef6648406c"), '—', 'is-empty'));
        return;
      }
      pairs.slice(0, 12).forEach(function (pair) {
        const others = pair.shared.filter(function (e) { return e.id !== effect.id; }).map(function (e) { return e.name; });
        const row = detailLine(pair.a.name + ' + ' + pair.b.name, others.length ? '+' + others.length : '', 'hearth-alchemy-pair');
        if (others.length) {
          const also = document.createElement('small');
          DovahHubI18n.setText(also, DovahHubI18n.message("s_9754d745875c", [others.join(', ')]));
          row.querySelector('span').appendChild(also);
        }
        alchemyDetailSecond.appendChild(row);
      });
      if (pairs.length > 12) alchemyDetailSecond.appendChild(detailLine(DovahHubI18n.message("s_f459eedf2c95", [pairs.length - 12]), '', 'is-empty'));
    }

    function showAlchemyIngredient(ingredient, effectsById) {
      DovahHubI18n.setText(alchemyDetailKicker, DovahHubI18n.message("s_7ddfd264324f"));
      DovahHubI18n.setText(alchemyDetailName, ingredient.name);
      const known = ingredient.effects.filter(function (e) { return e.known; }).length;
      DovahHubI18n.setText(alchemyDetailSub, DovahHubI18n.message("s_a16c92abb354", [ingredient.count > 0 ? DovahHubI18n.message("s_d6cfe60ade6d", [ingredient.count]) : DovahHubI18n.message("s_bd727b476b2f"), known, ingredient.effects.length]));
      DovahHubI18n.setText(alchemyDetailFirstKicker, DovahHubI18n.message("s_8f25a859269c"));
      alchemyDetailFirst.replaceChildren();
      ingredient.effects.forEach(function (effect) {
        const shown = effect.known || alchemyShowAll;
        alchemyDetailFirst.appendChild(detailLine(shown ? effect.name : DovahHubI18n.message("s_2220f30ad69e"),
          shown ? DovahHubI18n.join([effect.hostile ? P('Harmful') : P('Beneficial'), effect.known ? '' : P(' · hidden')]) : '?',
          shown ? (effect.hostile ? 'is-harmful' : 'is-beneficial') : 'is-empty'));
      });
      DovahHubI18n.setText(alchemyDetailSecondKicker, DovahHubI18n.message("s_a4557a3ff043"));
      alchemyDetailSecond.replaceChildren();
      const mine = visibleEffectIds(ingredient);
      const partners = latestIngredients.filter(function (other) {
        return other !== ingredient && other.count > 0;
      }).map(function (other) {
        const shared = visibleEffectIds(other).filter(function (id) { return mine.includes(id); });
        return { other: other, shared: shared.map(function (id) { return effectsById.get(id); }).filter(Boolean) };
      }).filter(function (p) { return p.shared.length > 0; })
        .sort(function (a, b) { return b.shared.length - a.shared.length || a.other.name.localeCompare(b.other.name); });
      if (partners.length === 0) {
        alchemyDetailSecond.appendChild(detailLine(DovahHubI18n.message("s_ac7ecc7b052e"), '—', 'is-empty'));
        return;
      }
      partners.slice(0, 12).forEach(function (p) {
        const row = detailLine(p.other.name, '×' + p.other.count, 'hearth-alchemy-pair');
        const also = document.createElement('small');
        DovahHubI18n.setText(also, p.shared.map(function (e) { return e.name; }).join(', '));
        row.querySelector('span').appendChild(also);
        alchemyDetailSecond.appendChild(row);
      });
    }

    function clearAlchemyDetail() {
      DovahHubI18n.setText(alchemyDetailKicker, DovahHubI18n.message("s_9a976fc228b6"));
      DovahHubI18n.setText(alchemyDetailName, '—');
      DovahHubI18n.setText(alchemyDetailSub, (latestIngredients.length ? DovahHubI18n.message("s_47be89351092") : DovahHubI18n.message("s_996482947829")));
      alchemyDetailFirst.replaceChildren();
      alchemyDetailSecond.replaceChildren();
    }

    function renderAlchemy() {
      const mode = ALCHEMY_MODES[alchemyMode];
      DovahHubI18n.setText(alchemyTitle, mode.title);
      DovahHubI18n.setText(alchemyDescription, mode.description);
      Array.from(alchemyHead.children).forEach(function (cell, i) { DovahHubI18n.setText(cell, mode.head[i]); });
      alchemySpoilers.classList.toggle('is-selected', alchemyShowAll);
      alchemySpoilers.setAttribute('aria-pressed', alchemyShowAll ? 'true' : 'false');

      const effectsById = alchemyEffectIndex();
      const effects = Array.from(effectsById.values());
      const brewable = effects.filter(function (e) {
        return new Set(carriedWith(e).map(function (x) { return x.ingredient.id; })).size >= 2;
      });
      DovahHubI18n.setText(alchemyRail.querySelector('[data-count-for="brew"]'), String(brewable.length));
      DovahHubI18n.setText(alchemyRail.querySelector('[data-count-for="effects"]'), String(effects.length));
      DovahHubI18n.setText(alchemyRail.querySelector('[data-count-for="ingredients"]'), String(latestIngredients.filter(function (i) { return i.count > 0; }).length));

      alchemyList.replaceChildren();
      const q = alchemySearchQuery;
      let items;
      if (alchemyMode === 'ingredients') {
        items = latestIngredients.filter(function (i) {
          return !q || i.name.toLowerCase().includes(q) || i.effects.some(function (e) { return (e.known || alchemyShowAll) && e.name.toLowerCase().includes(q); });
        }).sort(function (a, b) { return (b.count > 0) - (a.count > 0) || a.name.localeCompare(b.name); })
          .map(function (i) { return { key: 'i:' + i.id, ingredient: i }; });
      } else {
        items = (alchemyMode === 'brew' ? brewable : effects).filter(function (e) {
          return !q || e.name.toLowerCase().includes(q) || e.entries.some(function (x) { return x.ingredient.name.toLowerCase().includes(q); });
        }).sort(function (a, b) { return a.name.localeCompare(b.name); })
          .map(function (e) { return { key: 'e:' + e.id, effect: e }; });
      }
      DovahHubI18n.setText(alchemyCount, DovahHubI18n.join([DovahHubI18n.join([DovahHubI18n.join([items.length, ' ']), mode.unit]), (items.length === 1 ? '' : 'S')]));

      if (!items.some(function (item) { return item.key === selectedAlchemyKey; })) {
        selectedAlchemyKey = items.length ? items[0].key : null;
      }
      if (items.length === 0) {
        alchemyList.appendChild(latestIngredients.length === 0
          ? emptyState(DovahHubI18n.message("s_65f79cb50ddb"), DovahHubI18n.message("s_ce740e8a89c4"), true)
          : alchemyMode === 'brew' && !q
            ? emptyState(DovahHubI18n.message("s_24cb38738c44"), DovahHubI18n.message("s_46eb2b513fec"), true)
            : emptyState(DovahHubI18n.message("s_17e7aebf9715"), DovahHubI18n.message("s_1bdc3a27f8ae")));
        clearAlchemyDetail();
        return;
      }

      items.forEach(function (item) {
        let row;
        if (item.ingredient) {
          const i = item.ingredient;
          const known = i.effects.filter(function (e) { return e.known; }).length;
          row = alchemyRow(item.key, 'cat-ingredients', i.name, [
            lootCountCell((i.count || 0)),
            lootCell(known + ' / ' + i.effects.length, ''),
            lootCell((i.effects.filter(function (e) { return e.known || alchemyShowAll; }).map(function (e) { return e.name; }).join(', ') || DovahHubI18n.message("s_f28fbb7552de")), '')
          ], i.count > 0 ? '' : 'is-muted');
        } else {
          const e = item.effect;
          const carried = carriedWith(e);
          row = alchemyRow(item.key, e.hostile ? 'sch-destruction' : 'sch-restoration', e.name, [
            lootCountCell(carried.length),
            lootCell(e.hostile ? DovahHubI18n.message("s_cd180343d16e") : DovahHubI18n.message("s_0b312798cc0b"), ''),
            lootCell((carried.map(function (x) { return x.ingredient.name; }).join(', ') || DovahHubI18n.message("s_56c251b1bafa", [e.entries.length])), '')
          ], e.hostile ? 'is-harmful' : 'is-beneficial');
        }
        row.addEventListener('click', function () {
          selectedAlchemyKey = item.key;
          alchemyList.querySelectorAll('.hearth-list-row').forEach(function (r) { r.classList.toggle('is-selected', r === row); });
          if (item.ingredient) showAlchemyIngredient(item.ingredient, effectsById);
          else showAlchemyEffect(item.effect, effectsById);
        });
        alchemyList.appendChild(row);
      });
      const selected = items.find(function (item) { return item.key === selectedAlchemyKey; });
      if (selected.ingredient) showAlchemyIngredient(selected.ingredient, effectsById);
      else showAlchemyEffect(selected.effect, effectsById);
    }

    alchemyRail.addEventListener('click', function (event) {
      const button = event.target.closest('.hearth-rail-item');
      if (!button) return;
      alchemyRail.querySelectorAll('.hearth-rail-item').forEach(function (item) {
        item.classList.toggle('is-selected', item === button);
      });
      alchemyMode = button.dataset.mode;
      selectedAlchemyKey = null;
      renderAlchemy();
    });

    alchemySpoilers.addEventListener('click', function () {
      alchemyShowAll = !alchemyShowAll;
      renderAlchemy();
    });

    alchemySearchInput.addEventListener('input', function () {
      alchemySearchQuery = alchemySearchInput.value.trim().toLowerCase();
      renderAlchemy();
    });

    window.dovahhubSetAlchemy = function (payload) {
      const list = payload && Array.isArray(payload.ingredients) ? payload.ingredients : [];
      latestIngredients = list.filter(function (i) {
        return i && typeof i.id === 'string' && typeof i.name === 'string' && i.name.length > 0 && Array.isArray(i.effects);
      }).map(function (i) {
        return {
          id: i.id,
          name: i.name,
          count: Number.isInteger(i.count) && i.count > 0 ? i.count : 0,
          effects: i.effects.filter(function (e) {
            return e && typeof e.id === 'string' && typeof e.name === 'string' && e.name.length > 0;
          }).map(function (e) {
            return { id: e.id, name: e.name, known: e.known === true, hostile: e.hostile === true };
          })
        };
      }).filter(function (i) { return i.effects.length > 0; });
      renderAlchemy();
    };
    // The mode and the selection, for the page's "remember where I was", which reads them and puts them back.
    const alchemySelection = {
      get: function () { return selectedAlchemyKey; },
      set: function (key) { selectedAlchemyKey = key; },
      mode: function () { return alchemyMode; },
      setMode: function (mode) { alchemyMode = mode; }
    };
    return { alchemyRail, ALCHEMY_MODES, renderAlchemy, alchemySelection };
};
