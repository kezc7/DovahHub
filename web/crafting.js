// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageCrafting where this section was,
// passing what it uses from the page (icon, P, N, SUBTYPES, isNativeItem3D, updateNative3DHole, museumChip, emptyState, museumMark, isFollowingHighlight, moveHighlight, pageLog, activeRoute, museumState, renderPrompts) and taking back what the page uses (craftingTab, craftingRail, craftingList, atEnchant, craftVerb, stationPicks, enchantAction, renderCrafting, makeSelectedRecipe, gameQuestion, craftingState),
// so it runs at the same moment with the same names.
window.DovahHubPageCrafting = function (page) {
    const icon = page.icon, P = page.P, N = page.N, SUBTYPES = page.SUBTYPES, isNativeItem3D = page.isNativeItem3D, updateNative3DHole = page.updateNative3DHole, museumChip = page.museumChip, emptyState = page.emptyState, museumMark = page.museumMark, isFollowingHighlight = page.isFollowingHighlight, moveHighlight = page.moveHighlight, pageLog = page.pageLog, activeRoute = page.activeRoute, museumState = page.museumState, renderPrompts = page.renderPrompts;
    // --- Crafting. With Settings > Crafting on, native takes over the vanilla crafting menu at
    // stations that make new items and opens here. The tab only exists while a station is
    // remembered (station: null otherwise). Make re-checks everything natively and replies through
    // dovahhubCraftResult. ---
    const craftingTab = document.getElementById('crafting-tab');
    const craftingRail = document.getElementById('crafting-rail');
    const craftingTitle = document.getElementById('crafting-title');
    const craftingCategory = document.getElementById('crafting-category');
    const craftingStatHead = document.getElementById('crafting-stat-head');
    const craftingRailUp = document.getElementById('crafting-rail-up');
    const craftingRailDown = document.getElementById('crafting-rail-down');
    const craftingSearchInput = document.getElementById('crafting-search');
    const craftingList = document.getElementById('crafting-list');
    const craftingMaterials = document.getElementById('crafting-detail-materials');
    const craftingActions = document.getElementById('crafting-actions');
    const craftingActionStatus = document.getElementById('crafting-action-status');
    const CRAFT_KINDS = {
      weapon: { icon: 'cat-weapons', label: DovahHubI18n.message("s_ead533685e26") },
      armour: { icon: 'cat-apparel', label: DovahHubI18n.message("s_fab9348c4fd9") },
      jewellery: { icon: 'it-ring', label: DovahHubI18n.message("s_4360cc060e67") },
      ammo: { icon: 'it-ammo', label: DovahHubI18n.message("s_a15465e0b6d0") },
      scroll: { icon: 'cat-scrolls', label: DovahHubI18n.message("s_090a3c807816") },
      potion: { icon: 'cat-potions', label: DovahHubI18n.message("s_5f4632af950d") },
      food: { icon: 'cat-food', label: DovahHubI18n.message("s_35b259290ec3") },
      ingredient: { icon: 'cat-ingredients', label: DovahHubI18n.message("s_7ddfd264324f") },
      other: { icon: 'cat-misc', label: DovahHubI18n.message("s_0a893ece8e46") }
    };
    // SkyUI-style category tree: groups in the crafting menu's order, each with its sub-kinds. Only
    // what this station can make shows.
    const CRAFT_GROUPS = [
      { id: 'weapons', label: DovahHubI18n.message("s_f32d0645a833"), icon: 'cat-weapons' },
      { id: 'armor', label: DovahHubI18n.message("s_b1fc5d10fc8c"), icon: 'lt-body' },
      { id: 'clothing', label: DovahHubI18n.message("s_d31d367bc5c7"), icon: 'cat-apparel' },
      { id: 'jewelry', label: DovahHubI18n.message("s_1fd8cfa3550c"), icon: 'it-ring' },
      { id: 'scrolls', label: DovahHubI18n.message("s_c79dc6889c1f"), icon: 'cat-scrolls' },
      { id: 'potions', label: DovahHubI18n.message("s_08f100badc92"), icon: 'cat-potions' },
      { id: 'food', label: DovahHubI18n.message("s_35b259290ec3"), icon: 'cat-food' },
      { id: 'misc', label: DovahHubI18n.message("s_0a893ece8e46"), icon: 'cat-misc' }
    ];
    const WEAPON_SUBS = {
      sword: P('Swords'), dagger: P('Daggers'), waraxe: P('War Axes'), mace: P('Maces'), greatsword: P('Greatswords'),
      battleaxe: P('Battleaxes'), warhammer: P('Warhammers'), bow: P('Bows'), crossbow: P('Crossbows'), staff: P('Staves')
    };
    const ARMOR_SUBS = { body: P('Cuirasses'), head: P('Helmets'), hands: P('Gauntlets'), feet: P('Boots'), shield: P('Shields') };
    const CLOTHING_SUBS = { body: P('Clothes'), head: P('Hoods'), hands: P('Gloves'), feet: P('Shoes') };
    // The smelter's tree, by what comes out: one entry per metal (Iron holds smelting iron ore and
    // every iron thing you can melt down), then anything else.
    function smelterGroups() {
      const metals = new Set();
      latestRecipes.forEach(function (recipe) { if (recipe.ingot || recipe.melt) metals.add(metalOf(recipe)); });
      return Array.from(metals).sort(function (a, b) { return a.localeCompare(b); }).map(function (metal) {
        return { id: 'metal-' + metal, label: metal, icon: 'cat-misc' };
      }).concat([{ id: 'misc', label: DovahHubI18n.message("s_6e6a6f2086bb"), icon: 'cat-misc' }]);
    }

    function atSmelter() {
      return !!craftStation && craftStation.type === 'smelter';
    }

    // A grindstone or armour workbench driven through the game's smithing menu (experimental).
    // Rows are the game's improvable entries (id "imp<index>", the game's order); Improve presses
    // its controls.
    function atImprove() {
      return !!craftStation && craftStation.type === 'improve';
    }

    // An alchemy lab driven through the game's alchemy menu (experimental). Rows are its ingredient
    // entries (id "alc<index>"); a click picks or unpicks one, the card is the game's preview, and
    // Brew presses its craft button.
    function atAlchemy() {
      return !!craftStation && craftStation.type === 'alchemy';
    }

    // The arcane enchanter, driven through the game's enchanting menu (experimental). Rows are its
    // entries (id "enc<index>"); a click picks or unpicks, as in the game's list.
    function atEnchant() {
      return !!craftStation && craftStation.type === 'enchant';
    }
    const ENCHANT_GROUPS = [
      { id: 'disenchant', label: DovahHubI18n.message("s_13ad4bee0e3e"), icon: 'cat-scrolls' },
      { id: 'item', label: DovahHubI18n.message("s_44d25b5d1b6d"), icon: 'cat-weapons' },
      { id: 'effect', label: DovahHubI18n.message("s_b69a14fc1dd4"), icon: 'sch-all' },
      { id: 'soulgem', label: DovahHubI18n.message("s_538e994cf241"), icon: 'cat-misc' }
    ];
    const ENCHANT_KIND_LABELS = { disenchant: DovahHubI18n.message("s_22b5c0b5ea30"), item: DovahHubI18n.message("s_ef7536e39622"), effect: DovahHubI18n.message("s_70a0da02a0e1"), soulgem: DovahHubI18n.message("s_ef4e40983af6"), other: DovahHubI18n.message("s_6e6a6f2086bb") };

    function craftIndex(recipe) {
      return Number(String(recipe.id).slice(3));
    }

    function craftGroups() {
      return atEnchant() ? ENCHANT_GROUPS : atSmelter() ? smelterGroups() : CRAFT_GROUPS;
    }

    // "Iron Ingot" -> "Iron"; a name without " Ingot" is used whole.
    function metalOf(recipe) {
      return recipe.name.replace(/\s+ingots?$/i, '') || recipe.name;
    }

    // "2 Iron Ore", plus "+1" when the recipe needs more than one thing.
    function smeltedFrom(recipe) {
      const first = recipe.materials[0];
      if (!first) return '';
      return first.needed + ' ' + first.name + (recipe.materials.length > 1 ? ' +' + (recipe.materials.length - 1) : '');
    }

    // { group, sub } for a recipe; sub is '' for groups without sub-kinds.
    function recipePlace(recipe) {
      if (atEnchant()) {
        return { group: recipe.enchantKind, sub: recipe.enchantKind === 'soulgem' ? '' : recipe.weaponSide ? P('Weapons') : P('Armour') };
      }
      if (atSmelter()) {
        if (recipe.melt || recipe.ingot) return { group: 'metal-' + metalOf(recipe), sub: '' };
        return { group: 'misc', sub: '' };
      }
      switch (recipe.kind) {
        case 'weapon': return { group: 'weapons', sub: WEAPON_SUBS[recipe.subtype] || P('Other') };
        case 'ammo': return { group: 'weapons', sub: P('Ammo') };
        case 'armour':
          return recipe.armorClass === 'clothing' && recipe.subtype !== 'shield'
            ? { group: 'clothing', sub: CLOTHING_SUBS[recipe.subtype] || P('Other') }
            : { group: 'armor', sub: ARMOR_SUBS[recipe.subtype] || P('Other') };
        case 'jewellery': return { group: 'jewelry', sub: '' };
        case 'scroll': return { group: 'scrolls', sub: '' };
        case 'potion': return { group: 'potions', sub: '' };
        case 'food': return { group: 'food', sub: '' };
        default: return { group: 'misc', sub: '' };
      }
    }

    function recipeTypeLabel(recipe) {
      if (atEnchant()) {
        const label = ENCHANT_KIND_LABELS[recipe.enchantKind] || P('Other');
        return recipe.enchantKind === 'effect' && recipe.max ? P('{0} · up to {1}', [label, Math.round(recipe.max)]) : label;
      }
      if (recipe.kind === 'armour' && recipe.armorClass && recipe.subtype !== 'shield') {
        const cls = { heavy: P('Heavy'), light: P('Light'), clothing: P('Cloth') }[recipe.armorClass];
        const slot = SUBTYPES[recipe.subtype] ? SUBTYPES[recipe.subtype].label : '';
        return [cls, slot].filter(Boolean).join(' ');
      }
      return SUBTYPES[recipe.subtype] ? SUBTYPES[recipe.subtype].label : CRAFT_KINDS[recipe.kind].label;
    }

    function recipeMatchesFilter(recipe, filter) {
      if (filter === 'all') return true;
      if (atAlchemy()) return filter.indexOf('fx:') === 0 && recipe.effects.includes(filter.slice(3));
      const place = recipePlace(recipe);
      const parts = filter.split('/');
      return place.group === parts[0] && (parts.length === 1 || place.sub === parts[1]);
    }

    let craftStation = null;
    let latestRecipes = [];
    let activeCraftFilter = 'all';
    let craftSearchQuery = '';
    let selectedRecipeId = null;
    let craftPending = false;

    function recipeIcon(recipe) {
      if (atEnchant()) {
        const group = ENCHANT_GROUPS.find(function (g) { return g.id === recipe.enchantKind; });
        return group ? group.icon : 'cat-misc';
      }
      return SUBTYPES[recipe.subtype] ? SUBTYPES[recipe.subtype].icon : CRAFT_KINDS[recipe.kind].icon;
    }

    function recipeMissing(recipe) {
      return recipe.materials.filter(function (m) { return m.have < m.needed; }).length;
    }

    function selectedRecipe() {
      return latestRecipes.find(function (r) { return r.id === selectedRecipeId; }) || null;
    }

    function setCraftFact(id, value) {
      DovahHubI18n.setText(document.getElementById(id), value);
    }

    // One requirement on the item card, as "Iron Ingot (5/2)"; red when short.
    function materialLine(material) {
      const enough = material.have >= material.needed;
      const line = document.createElement('span');
      line.className = 'wf-craft-mat' + (enough ? '' : ' is-missing');
      DovahHubI18n.setText(line, DovahHubI18n.join([material.name, ' ']));
      const tally = document.createElement('b');
      DovahHubI18n.setText(tally, DovahHubI18n.join([DovahHubI18n.join([DovahHubI18n.join([DovahHubI18n.join(['(', material.have]), '/']), material.needed]), ')']));
      line.appendChild(tally);
      return line;
    }

    // The smelter's card reads as one line, "2 Iron Ore (6) -> 1 Iron Ingot", each requirement
    // red when short.
    function smeltLine(recipe) {
      const line = document.createElement('span');
      line.className = 'wf-craft-mat wf-craft-smelt';
      recipe.materials.forEach(function (m, index) {
        if (index > 0) line.appendChild(DovahHubI18n.textNode(' + '));
        const part = document.createElement('span');
        part.className = m.have >= m.needed ? '' : 'is-missing';
        DovahHubI18n.setText(part, DovahHubI18n.join([DovahHubI18n.join([DovahHubI18n.join([m.needed, ' ']), m.name]), ' ']));
        const tally = document.createElement('b');
        DovahHubI18n.setText(tally, DovahHubI18n.join([DovahHubI18n.join(['(', m.have]), ')']));
        part.appendChild(tally);
        line.appendChild(part);
      });
      const made = document.createElement('span');
      made.className = 'wf-craft-smelt-made';
      DovahHubI18n.setText(made, DovahHubI18n.join([DovahHubI18n.join([DovahHubI18n.join([' → ', recipe.count]), ' ']), recipe.name]));
      line.appendChild(made);
      return line;
    }

    function craftVerb() {
      if (atEnchant()) return enchantAction().verb;
      return (atAlchemy() ? DovahHubI18n.message("s_5e3512c21f4f") : (atImprove() ? DovahHubI18n.message("s_dbd4f74c3634") : (atSmelter() ? DovahHubI18n.message("s_7f5f8c4521f2") : DovahHubI18n.message("s_a94431ee22f0"))));
    }

    // At the alchemy lab and enchanter a row is picked, not made.
    function stationPicks() {
      return atAlchemy() || atEnchant();
    }

    // Enchant or Disenchant, from what is picked.
    function enchantAction() {
      const disenchanting = latestRecipes.some(function (r) { return r.picked && r.enchantKind === 'disenchant'; });
      const e = craftStation && craftStation.enchant;
      if (disenchanting) return { verb: P('Disenchant'), ready: true };
      return { verb: P('Enchant'), ready: !!e && !!e.item && e.effects.length > 0 && !!e.soulGem };
    }

    function renderCraftActions(recipe) {
      craftingActions.replaceChildren();
      if (atEnchant()) {
        const action = enchantAction();
        if (action.verb === 'Enchant' && craftStation.enchant.item) {
          // The name of the item being made, given with the game's rename.
          const name = document.createElement('input');
          name.type = 'text';
          name.className = 'wf-craft-name';
          name.maxLength = 64;
          DovahHubI18n.setAttribute(name, "placeholder", DovahHubI18n.message("s_9c9f03a83941"));
          name.value = craftStation.enchant.name || '';
          DovahHubI18n.setAttribute(name, 'aria-label', DovahHubI18n.message("s_1295b3f1d8be"));
          name.addEventListener('change', function () {
            if (name.value.trim() && typeof window.dovahhubEnchantRename === 'function') {
              window.dovahhubEnchantRename(JSON.stringify({ name: name.value.trim() }));
            }
          });
          craftingActions.appendChild(name);
        }
        const button = document.createElement('button');
        button.type = 'button';
        button.className = 'wf-craft-make';
        // Reachable with the D-pad too (A on it), as well as X.
        DovahHubI18n.setText(button, action.verb);
        button.disabled = craftPending || !action.ready;
        button.addEventListener('click', function () { makeRecipe(null); });
        craftingActions.appendChild(button);
        return;
      }
      if (atAlchemy()) {
        const brew = document.createElement('button');
        brew.type = 'button';
        brew.className = 'wf-craft-make';
        brew.tabIndex = -1;
        DovahHubI18n.setText(brew, DovahHubI18n.message("s_5e3512c21f4f"));
        brew.disabled = craftPending || !craftStation.preview || craftStation.picked < 2;
        brew.addEventListener('click', function () { makeRecipe(null); });
        craftingActions.appendChild(brew);
        return;
      }
      if (!recipe) return;
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'wf-craft-make';
      button.tabIndex = -1;
      DovahHubI18n.setText(button, (recipe.count > 1 ? DovahHubI18n.join([DovahHubI18n.join([craftVerb(), ' ']), recipe.count]) : craftVerb()));
      button.disabled = craftPending || !recipe.canMake;
      button.addEventListener('click', function () { makeRecipe(recipe); });
      craftingActions.appendChild(button);
      if (!recipe.canMake) {
        const note = document.createElement('p');
        note.className = 'wf-craft-card-note';
        DovahHubI18n.setText(note, (atImprove() ? DovahHubI18n.message("s_5b205055cb74") : (atSmelter() ? DovahHubI18n.message("s_1164789b46d1") : DovahHubI18n.message("s_21ea872f20d9"))));
        craftingActions.appendChild(note);
      }
    }

    const craftingMuseum = document.getElementById('crafting-museum');

    // The game draws the item the recipe makes in the open space above the card (the screen is
    // see-through there, so no hole and no backdrop; the world shows behind, as in vanilla).
    let craftPreviewFormId = null;
    function showCraftPreview(recipe) {
      const formId = isNativeItem3D() && recipe && recipe.itemFormId ? recipe.itemFormId : null;
      if (formId === craftPreviewFormId) return;
      craftPreviewFormId = formId;
      updateNative3DHole();
      if (typeof window.dovahhubLoadPreviewModel === 'function' && isNativeItem3D()) {
        window.dovahhubLoadPreviewModel(JSON.stringify({ modelPath: null, formId: formId || '0' }));
      }
    }

    // The alchemy card is the game's own preview of what the picked
    // ingredients make, not the highlighted row.
    function showAlchemyCard() {
      const preview = craftStation.preview;
      const picked = latestRecipes.filter(function (r) { return r.picked; });
      showCraftPreview(null);
      document.getElementById('crafting-side-panel').classList.toggle('is-empty', false);
      setCraftFact('crafting-detail-name', preview ? preview.name : picked.length ? DovahHubI18n.message("s_ed55b7fc06cf") : DovahHubI18n.message("s_e8e90095e57c"));
      setCraftFact('crafting-detail-kind', preview ? (preview.poison ? 'Poison' : 'Potion') + (preview.known ? '' : ' \u00b7 effects not yet known') : '');
      craftingMuseum.replaceChildren();
      ['crafting-detail-stat-row', 'crafting-detail-count-row'].forEach(function (id) { document.getElementById(id).hidden = true; });
      setCraftFact('crafting-detail-weight', '—');
      setCraftFact('crafting-detail-value', '—');
      craftingMaterials.replaceChildren();
      picked.forEach(function (r) {
        const line = document.createElement('span');
        line.className = 'wf-craft-mat';
        DovahHubI18n.setText(line, DovahHubI18n.join([r.name, (r.carried !== null ? DovahHubI18n.join([DovahHubI18n.join([' (', r.carried]), ')']) : '')]));
        craftingMaterials.appendChild(line);
      });
      if (preview) {
        preview.effects.forEach(function (effect) {
          const line = document.createElement('span');
          line.className = 'wf-craft-mat is-effect';
          const magnitude = Number.isFinite(effect.magnitude) && effect.magnitude > 0 ? ' ' + Math.round(effect.magnitude) : '';
          const duration = Number.isFinite(effect.duration) && effect.duration > 0 ? ' for ' + effect.duration + 's' : '';
          DovahHubI18n.setText(line, effect.name + magnitude + duration);
          craftingMaterials.appendChild(line);
        });
      }
      if (!picked.length) {
        const none = document.createElement('span');
        none.className = 'wf-craft-mat';
        DovahHubI18n.setText(none, DovahHubI18n.message("s_d51f7166dae0"));
        craftingMaterials.appendChild(none);
      }
      renderCraftActions(null);
    }

    // The enchanting card is the game's current choice: item, enchantment(s),
    // soul gem and the name, with Enchant or Disenchant.
    function showEnchantCard() {
      const e = craftStation.enchant;
      const action = enchantAction();
      const disenchanting = action.verb === 'Disenchant';
      const picked = latestRecipes.filter(function (r) { return r.picked; });
      showCraftPreview(null);
      document.getElementById('crafting-side-panel').classList.toggle('is-empty', false);
      setCraftFact('crafting-detail-name', disenchanting ? picked.find(function (r) { return r.enchantKind === 'disenchant'; }).name : (e.name || e.item || DovahHubI18n.message("s_2ec2e60f67f8")));
      setCraftFact('crafting-detail-kind', disenchanting ? DovahHubI18n.message("s_c11c40f04a43") : DovahHubI18n.message("s_1bd64f45296d"));
      craftingMuseum.replaceChildren();
      ['crafting-detail-stat-row', 'crafting-detail-count-row'].forEach(function (id) { document.getElementById(id).hidden = true; });
      setCraftFact('crafting-detail-weight', '—');
      setCraftFact('crafting-detail-value', '—');
      craftingMaterials.replaceChildren();
      const line = function (text, extra) {
        const span = document.createElement('span');
        span.className = 'wf-craft-mat' + (extra ? ' ' + extra : '');
        DovahHubI18n.setText(span, text);
        craftingMaterials.appendChild(span);
      };
      if (!disenchanting) {
        line(DovahHubI18n.message("s_abe21a4427f4", [(e.item || '—')]));
        if (e.effects.length) {
          e.effects.forEach(function (effect) {
            const strength = Number.isFinite(effect.magnitude) && effect.magnitude > 0 ? ' ' + Math.round(effect.magnitude) : '';
            line(effect.name + strength, 'is-effect');
            // The game's strength slider: 1 up to what this soul gem and your skill allow.
            if (Number.isFinite(effect.max) && effect.max > 1) {
              const slider = document.createElement('input');
              slider.type = 'range';
              slider.className = 'wf-craft-strength';
              slider.min = '1';
              slider.max = String(Math.round(effect.max));
              slider.step = '1';
              slider.value = String(Math.round(Number.isFinite(effect.magnitude) && effect.magnitude > 0 ? effect.magnitude : effect.max));
              DovahHubI18n.setAttribute(slider, 'aria-label', DovahHubI18n.message("s_bdbcec718e51", [effect.name]));
              slider.addEventListener('change', function () {
                if (typeof window.dovahhubEnchantStrength === 'function') {
                  window.dovahhubEnchantStrength(JSON.stringify({ value: Number(slider.value), name: effect.name }));
                }
              });
              craftingMaterials.appendChild(slider);
            }
          });
        } else {
          line(DovahHubI18n.message("s_871bdb8038c1"));
        }
        line(DovahHubI18n.message("s_b4f35488aaa8", [(e.soulGem || '—')]));
        if (e.allowed > 1) line(DovahHubI18n.message("s_1afab954d6db", [e.allowed]));
      } else {
        line(DovahHubI18n.message("s_d7ae1fafeb56"));
      }
      renderCraftActions(null);
    }

    // The item's enchantment text on the station card: your own item at a grindstone or workbench,
    // the made item at a forge.
    let craftDetailFor = null;
    let craftDetailTimer = 0;
    function requestCraftDetail(recipe) {
      const desc = document.getElementById('crafting-detail-desc');
      clearTimeout(craftDetailTimer);
      craftDetailFor = recipe && recipe.itemFormId && !atSmelter() ? { formId: recipe.itemFormId, owner: atImprove() ? 'player' : 'record' } : null;
      if (!craftDetailFor || desc.dataset.formId !== recipe.itemFormId) { desc.hidden = true; DovahHubI18n.setText(desc, ''); desc.dataset.formId = ''; }
      if (!craftDetailFor) return;
      const want = craftDetailFor;
      craftDetailTimer = setTimeout(function () {
        if (craftDetailFor === want && typeof window.dovahhubItemDetail === 'function') {
          window.dovahhubItemDetail(JSON.stringify(want));
        }
      }, 180);
    }

    function showRecipeDetails(recipe) {
      if (atEnchant()) {
        showEnchantCard();
        return;
      }
      if (atAlchemy()) {
        showAlchemyCard();
        return;
      }
      showCraftPreview(recipe);
      requestCraftDetail(recipe);
      document.getElementById('crafting-side-panel').classList.toggle('is-empty', !recipe);
      setCraftFact('crafting-detail-name', recipe ? recipe.name : '—');
      setCraftFact('crafting-detail-kind', !recipe ? '' : atSmelter() ? recipe.melt ? DovahHubI18n.message("s_ce9f65f9a816") : recipe.ingot ? DovahHubI18n.message("s_9d25070f8c57") : DovahHubI18n.message("s_11ff767fb68b") : recipeTypeLabel(recipe));
      craftingMuseum.replaceChildren();
      if (recipe && recipe.museum) craftingMuseum.appendChild(museumChip(recipe.museum));
      const hasStat = recipe && (recipe.damage !== null || recipe.armor !== null);
      document.getElementById('crafting-detail-stat-row').hidden = !hasStat;
      if (hasStat) {
        setCraftFact('crafting-detail-stat-label', recipe.damage !== null ? DovahHubI18n.message("s_7bf6d1d3a58a") : DovahHubI18n.message("s_b1fc5d10fc8c"));
        setCraftFact('crafting-detail-stat', String(Math.round(recipe.damage !== null ? recipe.damage : recipe.armor)));
      }
      setCraftFact('crafting-detail-weight', recipe && recipe.weight !== null ? String(Math.round(recipe.weight * 100) / 100) : '—');
      setCraftFact('crafting-detail-value', recipe ? recipe.value.toLocaleString('en-US') : '—');
      document.getElementById('crafting-detail-count-row').hidden = !recipe || recipe.count <= 1;
      setCraftFact('crafting-detail-count', recipe ? '×' + recipe.count : '—');
      craftingMaterials.replaceChildren();
      if (recipe) {
        if (recipe.materials.length === 0) {
          const none = document.createElement('span');
          none.className = 'wf-craft-mat';
          DovahHubI18n.setText(none, DovahHubI18n.message("s_b0f09405e7f3"));
          craftingMaterials.appendChild(none);
        }
        if (atSmelter() && recipe.materials.length > 0) craftingMaterials.appendChild(smeltLine(recipe));
        else recipe.materials.forEach(function (m) { craftingMaterials.appendChild(materialLine(m)); });
      }
      renderCraftActions(recipe);
    }

    // The rail is rebuilt from the station's recipes: All, then each group
    // that has something, followed by its sub-kinds (Other last).
    function renderCraftRail() {
      if (atAlchemy()) {
        renderAlchemyRail();
        return;
      }
      const groups = {};
      latestRecipes.forEach(function (recipe) {
        const place = recipePlace(recipe);
        const group = groups[place.group] || (groups[place.group] = { count: 0, subs: {} });
        group.count += 1;
        if (place.sub) group.subs[place.sub] = (group.subs[place.sub] || 0) + 1;
      });
      const valid = [];
      const railButton = function (filter, label, count, iconId, sub) {
        const button = document.createElement('button');
        button.type = 'button';
        button.className = 'wf-craft-node' + (sub ? ' is-sub' : '') + (filter === 'all' || !sub ? ' is-group' : '') + (filter === activeCraftFilter ? ' is-selected' : '');
        button.dataset.label = label;
        button.dataset.filter = filter;
        button.dataset.meridianId = 'craft-rail-' + filter;
        const text = document.createElement('span');
        const b = document.createElement('b');
        DovahHubI18n.setText(b, label);
        text.appendChild(b);
        DovahHubI18n.setAttribute(button, "title", count + (count === 1 ? ' recipe' : ' recipes'));
        if (iconId) button.appendChild(icon(iconId, 'wf-craft-node__icon'));
        button.appendChild(text);
        valid.push(filter);
        return button;
      };
      const buttons = [railButton('all', DovahHubI18n.message("s_6a72085653e4"), latestRecipes.length, 'cat-all', false)];
      craftGroups().forEach(function (def) {
        const group = groups[def.id];
        if (!group) return;
        buttons.push(railButton(def.id, def.label, group.count, def.icon, false));
        Object.keys(group.subs).sort(function (a, b) {
          return (a === 'Other') - (b === 'Other') || a.localeCompare(b);
        }).forEach(function (sub) {
          buttons.push(railButton(def.id + '/' + sub, sub, group.subs[sub], null, true));
        });
      });
      if (!valid.includes(activeCraftFilter)) {
        activeCraftFilter = 'all';
        buttons[0].classList.add('is-selected');
      }
      craftingRail.replaceChildren.apply(craftingRail, buttons);
      const current = buttons.find(function (button) { return button.dataset.filter === activeCraftFilter; });
      DovahHubI18n.setText(craftingCategory, (current && current.dataset.filter !== 'all' ? current.dataset.label : (atSmelter() ? DovahHubI18n.message("s_7f5f8c4521f2") : DovahHubI18n.message("s_6a72085653e4"))));
      updateCraftRailArrows();
    }

    // At the alchemy lab the rail lists the effects you have discovered
    // across your ingredients; choosing one shows the ingredients with it.
    function renderAlchemyRail() {
      const counts = {};
      latestRecipes.forEach(function (recipe) {
        recipe.effects.forEach(function (effect) { counts[effect] = (counts[effect] || 0) + 1; });
      });
      const button = function (filter, label, count, iconId) {
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'wf-craft-node' + (filter === 'all' ? ' is-group' : ' is-sub') + (filter === activeCraftFilter ? ' is-selected' : '');
        b.dataset.label = label;
        b.dataset.filter = filter;
        b.dataset.meridianId = 'craft-rail-' + filter;
        DovahHubI18n.setAttribute(b, "title", count + (count === 1 ? ' ingredient' : ' ingredients'));
        if (iconId) b.appendChild(icon(iconId, 'wf-craft-node__icon'));
        const text = document.createElement('span');
        const strong = document.createElement('b');
        DovahHubI18n.setText(strong, label);
        text.appendChild(strong);
        b.appendChild(text);
        return b;
      };
      const effects = Object.keys(counts).sort(function (a, b) { return a.localeCompare(b); });
      if (activeCraftFilter !== 'all' && !counts[activeCraftFilter.slice(3)]) activeCraftFilter = 'all';
      // DHUB-137: 'all' is the filter key, never translated (the label beside it is).
      const buttons = [button('all', DovahHubI18n.message("s_6a72085653e4"), latestRecipes.length, 'cat-ingredients')].concat(effects.map(function (effect) {
        return button(DovahHubI18n.message("s_69f693698011", [effect]), effect, counts[effect], null);
      }));
      craftingRail.replaceChildren.apply(craftingRail, buttons);
      DovahHubI18n.setText(craftingCategory, (activeCraftFilter === 'all' ? DovahHubI18n.message("s_f9e84ee2ac46") : activeCraftFilter.slice(3)));
      updateCraftRailArrows();
    }

    // SkyUI's up / down chevrons on the tree when it runs past the panel.
    function updateCraftRailArrows() {
      craftingRailUp.hidden = craftingRail.scrollTop <= 1;
      craftingRailDown.hidden = craftingRail.scrollTop + craftingRail.clientHeight >= craftingRail.scrollHeight - 1;
    }
    craftingRail.addEventListener('scroll', updateCraftRailArrows);
    craftingRailUp.addEventListener('click', function () { craftingRail.scrollBy({ top: -craftingRail.clientHeight * .6, behavior: 'smooth' }); });
    craftingRailDown.addEventListener('click', function () { craftingRail.scrollBy({ top: craftingRail.clientHeight * .6, behavior: 'smooth' }); });
    window.addEventListener('resize', updateCraftRailArrows);

    // While you stay at a station the list keeps its order, so making the last of something greys
    // it out in place instead of the selection jumping; it re-sorts on a new category, filter,
    // search or visit. A refresh with the same rows updates them in place.
    let craftOrder = null;        // { key, index: Map(id -> position) }
    let craftRowsKey = '';
    // The highlight was in the list when it emptied (a transaction's
    // in-between rebuild): put it back once rows return.
    let craftListFocusPending = false;
    let craftSelectedIndex = { key: '', index: 0 };  // the selected row's place in the last non-empty list
    let craftRowsById = new Map();

    function renderCrafting() {
      DovahHubI18n.setText(craftingTitle, (craftStation ? craftStation.name : DovahHubI18n.message("s_5af8c124b325")));
      DovahHubI18n.setText(document.getElementById('crafting-title-prompt'), (atEnchant() ? DovahHubI18n.message("s_6f3285ac00c7") : (atAlchemy() ? DovahHubI18n.message("s_5842d8442f99") : (atImprove() ? DovahHubI18n.message("s_a4281e19fdcb") : (atSmelter() ? DovahHubI18n.message("s_5a3d852d9405") : DovahHubI18n.message("s_8996740f6b60"))))));
      document.querySelector('.wf-craft').classList.toggle('is-smelter', atSmelter());
      DovahHubI18n.setText(document.getElementById('crafting-type-head'), (atSmelter() ? DovahHubI18n.message("s_e884850601db") : DovahHubI18n.message("s_3deb74565196")));
      renderCraftRail();

      const visible = latestRecipes.filter(function (recipe) {
        if (!recipeMatchesFilter(recipe, activeCraftFilter)) return false;
        if (!craftSearchQuery) return true;
        return [recipe.name].concat(recipe.materials.map(function (m) { return m.name; }), recipe.effects).join(' ').toLowerCase().includes(craftSearchQuery);
      }).sort(function (a, b) {
        // Like the game's menu: what you can make first, recipes missing materials last, A to Z within
        // each. At the smelter, ore before melted-down items.
        return (b.canMake ? 1 : 0) - (a.canMake ? 1 : 0) ||
          (atSmelter() ? (a.melt ? 1 : 0) - (b.melt ? 1 : 0) : 0) || a.name.localeCompare(b.name) ||
          (atSmelter() ? smeltedFrom(a).localeCompare(smeltedFrom(b)) : 0);
      });
      const orderKey = [activeCraftFilter, craftSearchQuery, craftStation ? craftStation.type : ''].join('|');
      // Where the selected recipe sat, so when it goes (the last one made or
      // smelted) the one that moves into its place is selected, as in the game.
      const previousIndex = craftOrder && craftOrder.key === orderKey && craftOrder.index.has(selectedRecipeId)
        ? craftOrder.index.get(selectedRecipeId) : craftSelectedIndex.key === orderKey ? craftSelectedIndex.index : 0;
      if (craftOrder && craftOrder.key === orderKey && craftOrder.index.has(selectedRecipeId)) {
        craftSelectedIndex = { key: orderKey, index: previousIndex };
      }
      // Was the highlight on a row? A rebuild removes it, and focus would fall back to the rail's All
      // items.
      const highlighted = document.querySelector('[data-meridian-focused]') || document.activeElement;
      const listHadFocus = craftListFocusPending || !!(highlighted && craftingList.contains(highlighted));
      if (craftOrder && craftOrder.key === orderKey) {
        const at = function (r) { return craftOrder.index.has(r.id) ? craftOrder.index.get(r.id) : Infinity; };
        visible.sort(function (a, b) { return at(a) - at(b); });
      }
      craftOrder = { key: orderKey, index: new Map(visible.map(function (r, i) { return [r.id, i]; })) };
      // The stat column is named for what the view holds (Dam, Arm or both).
      const hasDamage = visible.some(function (r) { return r.damage !== null; });
      const hasArmor = visible.some(function (r) { return r.armor !== null; });
      DovahHubI18n.setText(craftingStatHead, (atSmelter() || atAlchemy() ? DovahHubI18n.message("s_906a94bbe416") : (hasDamage && hasArmor ? DovahHubI18n.message("s_560a4d87fd09") : (hasArmor ? DovahHubI18n.message("s_e5748f5738e0") : DovahHubI18n.message("s_9c69f0c563d1")))));
      DovahHubI18n.setText(document.getElementById('crafting-type-head'), (atAlchemy() ? DovahHubI18n.message("s_ec1925846b1a") : (atSmelter() ? DovahHubI18n.message("s_e884850601db") : DovahHubI18n.message("s_3deb74565196"))));

      if (!visible.some(function (r) { return r.id === selectedRecipeId; })) {
        selectedRecipeId = visible.length > 0 ? visible[Math.min(previousIndex, visible.length - 1)].id : null;
      }
      if (visible.length > 0) {
        craftSelectedIndex = { key: orderKey, index: Math.max(0, visible.findIndex(function (r) { return r.id === selectedRecipeId; })) };
      }
      // At the alchemy lab a pick changes rows (marks, greyed-out), so it rebuilds.
      const rowsKey = orderKey + '#' + visible.map(function (r) { return r.id + (atAlchemy() || atEnchant() ? (r.picked ? '+' : '') + (r.canMake ? '' : '-') : ''); }).join(',');
      if (visible.length > 0 && rowsKey === craftRowsKey && craftingList.children.length === visible.length) {
        visible.forEach(function (recipe) {
          const row = craftRowsById.get(recipe.id);
          if (!row) return;
          row._recipe = recipe;
          row.classList.toggle('is-muted', !recipe.canMake);
          row.classList.toggle('is-selected', recipe.id === selectedRecipeId);
          const missing = recipeMissing(recipe);
          if (recipe.canMake) row.removeAttribute('title');
          else DovahHubI18n.setAttribute(row, "title", DovahHubI18n.message("s_1f1ab4fecce4", [missing, missing === 1 ? '' : DovahHubI18n.message("s_a0f1490a20d0")]));
          if (atSmelter() && row.children[2]) DovahHubI18n.setText(row.children[2], (recipe.materials[0] ? String(recipe.materials[0].have) : ''));
        });
        showRecipeDetails(selectedRecipe());
        return;
      }
      craftingList.replaceChildren();
      craftRowsKey = rowsKey;
      craftRowsById = new Map();
      if (visible.length === 0) {
        craftingList.appendChild(latestRecipes.length === 0
          ? (atEnchant() ? emptyState(DovahHubI18n.message("s_dd68cbd4b94d"), DovahHubI18n.message("s_707ae5243ea8"), true)
            : atAlchemy() ? emptyState(DovahHubI18n.message("s_6e9dedc76091"), DovahHubI18n.message("s_6975a9da9860"), true)
            : atImprove() ? emptyState(DovahHubI18n.message("s_2d4d704aca42"), DovahHubI18n.message("s_6ac4ac6b6c99"), true)
            : emptyState(DovahHubI18n.message("s_5d01adee309c"), DovahHubI18n.message("s_7024bb70a714"), true))
          : emptyState(DovahHubI18n.message("s_778064653ccb"), DovahHubI18n.message("s_60c6c515939c")));
        showRecipeDetails(null);
        craftListFocusPending = listHadFocus;
        return;
      }

      visible.forEach(function (recipe) {
        const row = document.createElement('div');
        row.className = 'wf-craft-row' +
          (recipe.id === selectedRecipeId ? ' is-selected' : '') + (recipe.canMake ? '' : ' is-muted') + (recipe.picked ? ' is-picked' : '');
        row.tabIndex = 0;
        row.dataset.meridianId = 'recipe-' + recipe.id;
        const missing = recipeMissing(recipe);
        if (atAlchemy()) DovahHubI18n.setAttribute(row, "title", recipe.canMake ? '' : DovahHubI18n.message("s_facea4fe0972"));
        else if (atEnchant()) DovahHubI18n.setAttribute(row, "title", recipe.canMake ? '' : DovahHubI18n.message("s_f1a0744c1b60"));
        else if (!recipe.canMake) DovahHubI18n.setAttribute(row, "title", DovahHubI18n.message("s_1f1ab4fecce4", [missing, missing === 1 ? '' : DovahHubI18n.message("s_a0f1490a20d0")]));
        const name = document.createElement('span');
        name.className = 'wf-craft-row-name';
        const label = document.createElement('span');
        DovahHubI18n.setText(label, DovahHubI18n.join([(recipe.picked ? '\u2713 ' : ''), (recipe.count > 1 ? DovahHubI18n.join([DovahHubI18n.join([DovahHubI18n.join([recipe.name, ' (']), recipe.count]), ')']) : recipe.name)]));
        name.append(icon(recipeIcon(recipe), 'wf-craft-row-icon'), label);
        if (recipe.museum) name.appendChild(museumMark(recipe.museum));
        const cell = function (text, extra) {
          const el = document.createElement('span');
          el.className = 'wf-craft-cell' + (extra ? ' ' + extra : '');
          DovahHubI18n.setText(el, text);
          return el;
        };
        const stat = recipe.damage !== null ? recipe.damage : recipe.armor;
        const smelter = atSmelter();
        const alchemy = atAlchemy();
        row.append(
          name,
          alchemy ? cell(recipe.effects.length ? recipe.effects.join(', ') : P('Unknown effects')) : smelter ? cell(smeltedFrom(recipe)) : cell(recipeTypeLabel(recipe)),
          alchemy ? cell(recipe.carried === null ? '' : String(recipe.carried), 'wf-col-num') : smelter ? cell(recipe.materials[0] ? String(recipe.materials[0].have) : '', 'wf-col-num') : cell(stat === null ? '' : String(Math.round(stat)), 'wf-col-num'),
          cell(recipe.weight === null ? '' : String(Math.round(recipe.weight * 100) / 100), 'wf-col-num'),
          cell(recipe.value.toLocaleString('en-US'), 'wf-col-num')
        );
        row._recipe = recipe;
        row.addEventListener('click', function () {
          selectedRecipeId = row._recipe.id;
          craftingList.querySelectorAll('.wf-craft-row').forEach(function (r) { r.classList.toggle('is-selected', r === row); });
          DovahHubI18n.setText(craftingActionStatus, '');
          // At the lab and enchanter a click picks, so the D-pad highlight only moves; A or a mouse click
          // picks (moving down the enchanter's list used to try to disenchant).
          if (isFollowingHighlight() && (atAlchemy() || atEnchant())) return;
          if (atAlchemy()) {
            // A click picks or unpicks, as in the game's list.
            if ((row._recipe.canMake || row._recipe.picked) && typeof window.dovahhubAlchemyPick === 'function') {
              window.dovahhubAlchemyPick(JSON.stringify({ index: craftIndex(row._recipe) }));
            }
            return;
          }
          if (atEnchant()) {
            if ((row._recipe.canMake || row._recipe.picked) && typeof window.dovahhubEnchantPick === 'function') {
              window.dovahhubEnchantPick(JSON.stringify({ index: craftIndex(row._recipe) }));
            }
            return;
          }
          showRecipeDetails(row._recipe);
        });
        craftRowsById.set(recipe.id, row);
        craftingList.appendChild(row);
      });
      showRecipeDetails(selectedRecipe());
      craftListFocusPending = false;
      if (listHadFocus && !craftingPanelHidden()) {
        const target = craftRowsById.get(selectedRecipeId) || craftingList.querySelector('.wf-craft-row');
        if (target) moveHighlight(target);
      }
    }

    function craftingPanelHidden() {
      const panel = craftingList.closest('[data-route-panel]');
      return !panel || panel.hidden;
    }

    function makeRecipe(recipe) {
      if (atEnchant()) {
        const action = enchantAction();
        // Log why a press didn't go.
        if (craftPending || !action.ready || typeof window.dovahhubEnchantCraft !== 'function') {
          const e = craftStation.enchant || {};
          pageLog(action.verb + ' not sent: ' + (craftPending ? 'another craft pending' : !action.ready
            ? "not ready (item '" + (e.item || '') + "', soul gem '" + (e.soulGem || '') + "', " + (e.effects ? e.effects.length : 0) + ' effect(s))'
            : 'bridge missing'));
          return;
        }
        pageLog(action.verb + ' pressed');
        craftPending = true;
        DovahHubI18n.setText(craftingActionStatus, (action.verb === 'Disenchant' ? DovahHubI18n.message("s_8d946eb998d2") : DovahHubI18n.message("s_a081b5d1a571")));
        craftingActionStatus.className = 'hearth-item-action-status';
        renderCraftActions(null);
        window.dovahhubEnchantCraft(JSON.stringify({}));
        return;
      }
      if (atAlchemy()) {
        if (craftPending || !craftStation.preview || craftStation.picked < 2 || typeof window.dovahhubAlchemyBrew !== 'function') return;
        craftPending = true;
        DovahHubI18n.setText(craftingActionStatus, DovahHubI18n.message("s_cc46e1fcd60b", [craftStation.preview.name]));
        craftingActionStatus.className = 'hearth-item-action-status';
        renderCraftActions(null);
        window.dovahhubAlchemyBrew(JSON.stringify({}));
        return;
      }
      if (craftPending || !recipe || !recipe.canMake) return;
      if (atImprove()) {
        if (typeof window.dovahhubImproveItem !== 'function') return;
        craftPending = true;
        DovahHubI18n.setText(craftingActionStatus, DovahHubI18n.message("s_e1ed148232b5", [recipe.name]));
        craftingActionStatus.className = 'hearth-item-action-status';
        renderCraftActions(recipe);
        window.dovahhubImproveItem(JSON.stringify({ index: Number(String(recipe.id).slice(3)), name: recipe.name }));
        return;
      }
      if (typeof window.dovahhubCraftItem !== 'function') return;
      craftPending = true;
      DovahHubI18n.setText(craftingActionStatus, DovahHubI18n.join([DovahHubI18n.join([(atSmelter() ? DovahHubI18n.message("s_c1aefc6f84e0") : DovahHubI18n.message("s_3d57265a03b1")), recipe.name]), '…']));
      craftingActionStatus.className = 'hearth-item-action-status';
      renderCraftActions(recipe);
      window.dovahhubCraftItem(JSON.stringify({ id: recipe.id }));
    }

    function makeSelectedRecipe() {
      makeRecipe(selectedRecipe());
    }

    craftingRail.addEventListener('click', function (event) {
      const button = event.target.closest('.wf-craft-node');
      if (!button) return;
      activeCraftFilter = button.dataset.filter;
      renderCrafting();
    });

    craftingSearchInput.addEventListener('input', function () {
      craftSearchQuery = craftingSearchInput.value.trim().toLowerCase();
      renderCrafting();
    });

    // E makes the selected recipe, as the vanilla menu's activate key does.
    document.addEventListener('keydown', function (event) {
      if (event.ctrlKey || event.altKey || event.metaKey || event.repeat) return;
      if (activeRoute() !== 'crafting' || event.key.toLowerCase() !== 'e') return;
      // DHUB-257: an open dialog or list of DovahHub's has the keys, as on Inventory.
      if (window.DovahHubOverlays && window.DovahHubOverlays.top()) return;
      const target = event.target;
      if (target && (target.tagName === 'INPUT' || target.tagName === 'TEXTAREA' || target.tagName === 'SELECT' || target.isContentEditable)) return;
      event.preventDefault();
      makeSelectedRecipe();
    });

    window.dovahhubSetCrafting = function (payload) {
      const text = function (value) { return typeof value === 'string' ? value : ''; };
      const number = function (value) { return Number.isFinite(value) ? value : null; };
      const station = payload && payload.station && typeof payload.station.name === 'string' ? payload.station : null;
      const arrived = station && !craftStation;
      if (arrived || !station) {
        // A new visit: fresh order and preview.
        craftPreviewFormId = null;
        craftOrder = null;
        craftRowsKey = '';
      }
      craftStation = station ? { name: station.name, skill: text(station.skill), type: text(station.type) } : null;
      if (craftStation && craftStation.type === 'alchemy') {
        const preview = station.preview && typeof station.preview.name === 'string' ? station.preview : null;
        craftStation.preview = preview ? {
          name: preview.name,
          known: preview.known === true,
          poison: preview.poison === true,
          effects: Array.isArray(preview.effects) ? preview.effects.filter(function (e) { return e && typeof e.name === 'string'; }) : []
        } : null;
        craftStation.picked = Number.isFinite(station.picked) ? station.picked : 0;
      }
      if (craftStation && craftStation.type === 'enchant') {
        const e = station.enchant || {};
        craftStation.enchant = {
          item: text(e.item), soulGem: text(e.soulGem), name: text(e.name),
          allowed: Number.isFinite(e.allowed) ? e.allowed : 1,
          effects: Array.isArray(e.effects) ? e.effects.filter(function (x) { return x && typeof x.name === 'string'; }) : []
        };
      }
      const recipes = payload && Array.isArray(payload.recipes) ? payload.recipes : [];
      latestRecipes = recipes.filter(function (r) {
        return r && typeof r.id === 'string' && typeof r.name === 'string' && r.name.length > 0;
      }).map(function (r) {
        const materials = Array.isArray(r.materials) ? r.materials : [];
        return {
          id: r.id,
          itemFormId: typeof r.itemFormId === 'string' ? r.itemFormId : null,
          name: r.name,
          count: Number.isFinite(r.count) && r.count > 0 ? r.count : 1,
          kind: CRAFT_KINDS[r.kind] ? r.kind : 'other',
          subtype: text(r.subtype),
          value: Number.isFinite(r.value) ? r.value : 0,
          weight: Number.isFinite(r.weight) && r.weight >= 0 ? r.weight : null,
          armorClass: ['heavy', 'light', 'clothing'].includes(r.armorClass) ? r.armorClass : '',
          damage: number(r.damage),
          armor: number(r.armor),
          canMake: r.canMake === true,
          ingot: r.ingot === true,
          melt: r.melt === true,
          museum: museumState(r.museum),
          carried: Number.isFinite(r.carried) ? r.carried : null,
          enchantKind: text(r.enchantKind) || 'other',
          weaponSide: r.weaponSide === true,
          max: Number.isFinite(r.max) ? r.max : null,
          picked: r.picked === true,
          effects: Array.isArray(r.effects) ? r.effects.filter(function (e) { return typeof e === 'string'; }) : [],
          materials: materials.filter(function (m) { return m && typeof m.name === 'string'; }).map(function (m) {
            return { name: m.name, needed: Number.isFinite(m.needed) ? m.needed : 0, have: Number.isFinite(m.have) ? m.have : 0 };
          })
        };
      });

      craftingTab.hidden = !craftStation;
      // Station mode: the crafting screen stands alone like the game's (no tab bar, world visible).
      document.documentElement.classList.toggle('is-station', !!craftStation);
      if (arrived) {
        // A fresh station: start from the whole list and switch to it.
        activeCraftFilter = 'all';
        craftSearchQuery = '';
        craftingSearchInput.value = '';
        selectedRecipeId = null;
        craftSelectedIndex = { key: '', index: 0 };
        craftPending = false;
        DovahHubI18n.setText(craftingActionStatus, '');
      }
      renderCrafting();
      // The verb follows the picks at the enchanter.
      if (craftStation) renderPrompts();
      if (arrived) {
        craftingTab.click();
      } else if (!craftStation && activeRoute() === 'crafting') {
        document.querySelector('.hearth-route-tab[data-route="inventory"]').click();
      }
    };

    // The game asked something (its message box, hidden behind DovahHub):
    // show it and send the chosen button back. Native runs the game's own
    // answer, then refreshes the station.
    const gameQuestion = document.getElementById('game-question');
    const gameQuestionText = document.getElementById('game-question-text');
    const gameQuestionButtons = document.getElementById('game-question-buttons');
    // DHUB-181: Escape doesn't act behind the game's question (it waits for one of its buttons). DHUB-194: an overlay that
    // holds Escape while it's on top.
    if (window.DovahHubOverlays) window.DovahHubOverlays.register({ name: 'game question', root: gameQuestion, escape: 'block' });
    window.dovahhubGameQuestion = function (question) {
      if (!question) {
        gameQuestion.hidden = true;
        return;
      }
      // Message boxes may use simple HTML; show its text only. DHUB-166: parsed into a document of its own (as mcmPlain
      // does), where nothing in the text runs or loads; an element of this page would run an onerror at once.
      const parsed = new DOMParser().parseFromString(String(question.text || '').replace(/<br\s*\/?>/gi, '\n'), 'text/html');
      DovahHubI18n.setText(gameQuestionText, (((parsed.body.textContent || '').trim() || DovahHubI18n.message("s_084f33af9513"))));
      const labels = Array.isArray(question.buttons) && question.buttons.length ? question.buttons : [P('Yes'), P('No')];
      gameQuestionButtons.replaceChildren.apply(gameQuestionButtons, labels.map(function (label, index) {
        const button = document.createElement('button');
        button.type = 'button';
        button.className = 'wf-craft-make';
        DovahHubI18n.setText(button, String(label));
        button.addEventListener('click', function () {
          gameQuestion.hidden = true;
          if (typeof window.dovahhubAnswerGameQuestion === 'function') {
            window.dovahhubAnswerGameQuestion(JSON.stringify({ index: index }));
          }
        });
        return button;
      }));
      gameQuestion.hidden = false;
      const first = gameQuestionButtons.querySelector('button');
      if (first) first.focus();
    };

    window.dovahhubCraftResult = function (result) {
      craftPending = false;
      DovahHubI18n.setText(craftingActionStatus, (result && typeof result.message === 'string' ? N(result.message) : ''));
      craftingActionStatus.className = 'hearth-item-action-status ' + (result && result.ok ? 'is-ok' : 'is-warning');
      renderCraftActions(selectedRecipe());
    };
    // The station and the recipe whose details are showing, for the page's item-detail reply and the controller.
    const craftingState = {
      station: function () { return craftStation; },
      detailFor: function () { return craftDetailFor; }
    };
    return { craftingTab, craftingRail, craftingList, atEnchant, craftVerb, stationPicks, enchantAction, renderCrafting, makeSelectedRecipe, gameQuestion, craftingState };
};
