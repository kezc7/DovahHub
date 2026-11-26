// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageCharacter where this section was,
// passing what it uses from the page (P, N, icon, showCharacterModel, setCharacterModelRefId) and taking back what the page uses (),
// so it runs at the same moment with the same names.
window.DovahHubPageCharacter = function (page) {
    const P = page.P, N = page.N, icon = page.icon, showCharacterModel = page.showCharacterModel, setCharacterModelRefId = page.setCharacterModelRefId;
    // --- Character sheet. Read-only numbers native reads on every open: attributes, the inventory
    // menu's damage/armour values for equipped gear, resistances, status and bounties. ---
    const characterName = document.getElementById('character-name');
    const characterSub = document.getElementById('character-sub');
    const characterLevelLabel = document.getElementById('character-level-label');
    const characterLevelXp = document.getElementById('character-level-xp');
    const characterBarLevel = document.getElementById('character-bar-level');
    const characterCarryRow = document.getElementById('character-carry-row');
    const characterGold = document.getElementById('character-gold');
    const characterNote = document.getElementById('character-note');
    const characterArmor = document.getElementById('character-armor');
    const characterArmorNote = document.getElementById('character-armor-note');
    const characterWeapons = document.getElementById('character-weapons');
    const characterResists = document.getElementById('character-resists');
    const characterStone = document.getElementById('character-stone');
    const characterAllMaker = document.getElementById('character-allmaker');
    const characterBlessings = document.getElementById('character-blessings');
    const characterDiseases = document.getElementById('character-diseases');
    const characterVampire = document.getElementById('character-vampire');
    const characterWerewolf = document.getElementById('character-werewolf');
    const characterBounties = document.getElementById('character-bounties');

    const RESISTANCES = [
      ['fire', P('Fire')], ['frost', P('Frost')], ['shock', P('Shock')],
      ['poison', P('Poison')], ['magic', P('Magic')], ['disease', P('Disease')]
    ];
    // The nine holds, matched against crime-faction names by hold or
    // capital (e.g. "Crime Faction Whiterun", "CrimeFactionReach").
    const HOLDS = [
      { label: DovahHubI18n.message("s_116414d8f05b"), keys: ['whiterun'] },
      { label: DovahHubI18n.message("s_16e536fb8b8b"), keys: ['eastmarch', 'windhelm'] },
      { label: DovahHubI18n.message("s_194f1da11bc8"), keys: ['rift', 'riften'] },
      { label: DovahHubI18n.message("s_37e08e59cc31"), keys: ['haafingar', 'solitude'] },
      { label: DovahHubI18n.message("s_887b6aa0733c"), keys: ['reach', 'markarth'] },
      { label: DovahHubI18n.message("s_7da23d7a06fa"), keys: ['falkreath'] },
      { label: DovahHubI18n.message("s_bca0a5f7eed2"), keys: ['hjaalmarch', 'morthal'] },
      { label: DovahHubI18n.message("s_b8dc29ab5c34"), keys: ['pale', 'dawnstar'] },
      { label: DovahHubI18n.message("s_9f888fb97207"), keys: ['winterhold'] }
    ];

    function characterWords(text) {
      // "CrimeFactionReach" -> "crime faction reach"
      return text.replace(/([a-z])([A-Z])/g, '$1 $2').toLowerCase().split(/[^a-z']+/).filter(Boolean);
    }

    function holdOf(factionName) {
      const words = characterWords(factionName);
      return HOLDS.find(function (hold) {
        return hold.keys.some(function (key) { return words.includes(key); });
      }) || null;
    }

    function cleanFactionName(name) {
      const cleaned = name.replace(/([a-z])([A-Z])/g, '$1 $2').replace(/\b(crime|faction)\b/gi, ' ').replace(/\s+/g, ' ').trim();
      return cleaned || name;
    }

    function formatNumber(value) {
      return Number.isFinite(value) ? Math.round(value).toLocaleString('en-US') : '—';
    }

    function setBar(barId, current, max) {
      const bar = document.getElementById(barId);
      const ratio = Number.isFinite(current) && Number.isFinite(max) && max > 0 ? Math.max(0, Math.min(1, current / max)) : 0;
      bar.style.width = (ratio * 100).toFixed(1) + '%';
    }

    function setPool(key, pool) {
      const current = pool && Number.isFinite(pool.current) ? pool.current : NaN;
      const max = pool && Number.isFinite(pool.max) ? pool.max : NaN;
      DovahHubI18n.setText(document.getElementById('character-' + key), (Number.isFinite(current) ? DovahHubI18n.join([formatNumber(current), (Number.isFinite(max) ? DovahHubI18n.join([' / ', formatNumber(max)]) : '')]) : '—'));
      setBar('character-bar-' + key, current, max);
    }

    function characterStatRow(iconId, label, value, className) {
      const row = document.createElement('div');
      row.className = 'hearth-stat' + (className ? ' ' + className : '');
      const text = document.createElement('span');
      DovahHubI18n.setText(text, label);
      const strong = document.createElement('strong');
      DovahHubI18n.setText(strong, value);
      row.append(icon(iconId, ''), text, strong);
      return row;
    }

    function yesNo(value) {
      return value === true ? P('Yes') : value === false ? P('No') : P('Unknown');
    }

    function listOrNone(values) {
      return values.length ? values.join(', ') : P('None');
    }

    window.dovahhubSetCharacter = function (payload) {
      const available = payload && payload.available === true;
      const text = function (value) { return typeof value === 'string' ? value : ''; };
      const strings = function (value) {
        return Array.isArray(value) ? value.filter(function (v) { return typeof v === 'string' && v.length > 0; }) : [];
      };
      const data = available ? payload : {};
      setCharacterModelRefId(Number.isInteger(data.refId) && data.refId > 0 ? data.refId : 0);
      showCharacterModel(true);

      DovahHubI18n.setText(characterName, (available ? (text(data.name) || DovahHubI18n.message("s_bc7819b34ff8")) : '—'));
      if (window.dovahhubShowArms) window.dovahhubShowArms(document.getElementById('character-arms'), available ? 'player' : null);
      characterSub.dataset.cardRace = available ? text(data.race) : '';
      DovahHubI18n.setText(characterSub, available ? DovahHubI18n.join([
        DovahHubI18n.phrase('Level {0}', [Number.isFinite(data.level) ? data.level : '—']),
        text(data.race) ? ' · ' + text(data.race) : '']) : DovahHubI18n.message("s_0650c9e0f93b"));
      // Only the no-save message.
      DovahHubI18n.setText(characterNote, (available ? '' : DovahHubI18n.message("s_98ca5414ec22")));
      characterNote.hidden = available;

      // Level progress: the game's own level XP and the threshold for the next level.
      const xp = Number.isFinite(data.levelXp) ? data.levelXp : NaN;
      const threshold = Number.isFinite(data.levelThreshold) ? data.levelThreshold : NaN;
      DovahHubI18n.setText(characterLevelLabel, (Number.isFinite(data.level) ? DovahHubI18n.message("s_86d072364378", [data.level + 1]) : DovahHubI18n.message("s_f19d88281ad4")));
      DovahHubI18n.setText(characterLevelXp, (Number.isFinite(xp) && Number.isFinite(threshold) && threshold > 0 ? DovahHubI18n.join([Math.floor((xp / threshold) * 100), '%']) : '—'));
      characterBarLevel.style.width = Number.isFinite(xp) && threshold > 0
        ? (Math.max(0, Math.min(1, xp / threshold)) * 100).toFixed(1) + '%'
        : '0%';

      setPool('health', data.health);
      setPool('magicka', data.magicka);
      setPool('stamina', data.stamina);
      setPool('carry', data.carry);
      const carry = data.carry || {};
      characterCarryRow.classList.toggle('is-over', Number.isFinite(carry.current) && Number.isFinite(carry.max) && carry.current > carry.max);
      DovahHubI18n.setText(characterGold, (Number.isFinite(data.gold) ? data.gold.toLocaleString('en-US') : '—'));

      DovahHubI18n.setText(characterArmor, (Number.isFinite(data.armor) ? formatNumber(data.armor) : '—'));
      const pieces = Number.isFinite(data.armorPieces) ? data.armorPieces : 0;
      DovahHubI18n.setText(characterArmorNote, (available ? (pieces === 1 ? DovahHubI18n.message("s_e9bf03f6c90d") : DovahHubI18n.message("s_5b7c3c9cd414", [pieces])) : ''));

      characterWeapons.replaceChildren();
      const weapons = Array.isArray(data.weapons) ? data.weapons.filter(function (w) { return w && typeof w.name === 'string'; }) : [];
      if (weapons.length === 0) {
        characterWeapons.appendChild(characterStatRow('st-weapon', available ? DovahHubI18n.message("s_330b30951f07") : DovahHubI18n.message("s_f32d0645a833"), '—', 'is-empty'));
      }
      weapons.forEach(function (weapon) {
        const row = characterStatRow('st-weapon', '', Number.isFinite(weapon.damage) ? DovahHubI18n.message("s_7bacc39b2a57", [formatNumber(weapon.damage)]) : '—');
        const label = row.querySelector('span');
        const hand = document.createElement('small');
        DovahHubI18n.setText(hand, text(weapon.hand));
        const name = document.createElement('b');
        DovahHubI18n.setText(name, ((weapon.name || DovahHubI18n.message("s_f3a35104c90f"))));
        label.append(hand, name);
        label.classList.add('hearth-character-weapon');
        characterWeapons.appendChild(row);
      });

      characterResists.replaceChildren();
      const resist = data.resist || {};
      RESISTANCES.forEach(function (entry) {
        const value = resist[entry[0]];
        characterResists.appendChild(characterStatRow('st-resist', entry[1],
          Number.isFinite(value) ? Math.round(value) + '%' : '—', 'hearth-resist--' + entry[0]));
      });

      characterStone.dataset.cardStone = available ? text(data.stone) : '';
      DovahHubI18n.setText(characterStone, (available ? (text(data.stone) || DovahHubI18n.message("s_6eef6648406c")) : '—'));
      if (!available) DovahHubI18n.setText(characterAllMaker, '—');
      else {
        const powers = strings(data.allMakerPowers);
        const active = new Set(strings(data.allMakerActive));
        DovahHubI18n.setText(characterAllMaker, (powers.length ? powers.map(function (power) { return String(active.has(power) ? P('{0} — Active', [power]) : P('{0} — Known', [power])); }).join(', ') : DovahHubI18n.message("s_6eef6648406c")));
      }
      DovahHubI18n.setText(characterBlessings, (available ? listOrNone(strings(data.blessings)) : '—'));
      const diseases = strings(data.diseases);
      DovahHubI18n.setText(characterDiseases, (available ? listOrNone(diseases) : '—'));
      characterDiseases.classList.toggle('is-warning', diseases.length > 0);
      DovahHubI18n.setText(characterVampire, (available ? yesNo(data.vampire) : '—'));
      DovahHubI18n.setText(characterWerewolf, (available ? yesNo(data.werewolf) : '—'));

      // Bounties: one row per hold (the highest bounty among that hold's
      // crime factions), then any other faction you currently owe.
      characterBounties.replaceChildren();
      const factions = Array.isArray(data.bounties)
        ? data.bounties.filter(function (b) { return b && typeof b.name === 'string' && b.name && Number.isFinite(b.gold); })
        : [];
      const holdGold = new Map();
      const others = [];
      factions.forEach(function (faction) {
        const hold = holdOf(faction.name);
        if (hold) {
          holdGold.set(hold.label, Math.max(holdGold.get(hold.label) || 0, faction.gold));
        } else if (faction.gold > 0) {
          others.push({ label: cleanFactionName(faction.name), gold: faction.gold });
        }
      });
      const rows = HOLDS.filter(function (hold) { return holdGold.has(hold.label); })
        .map(function (hold) { return { label: hold.label, gold: holdGold.get(hold.label) }; })
        .concat(others.sort(function (a, b) { return b.gold - a.gold; }));
      if (rows.length === 0) {
        characterBounties.appendChild(characterStatRow('st-gold', available ? DovahHubI18n.message("s_f484c2ae4a4d") : DovahHubI18n.message("s_eba0bf6d59aa"), '—', 'is-empty'));
      }
      rows.forEach(function (entry) {
        characterBounties.appendChild(characterStatRow('st-gold', entry.label,
          entry.gold > 0 ? DovahHubI18n.message("s_2b008282f83e", [entry.gold.toLocaleString('en-US')]) : DovahHubI18n.message("s_6eef6648406c"), entry.gold > 0 ? 'is-wanted' : 'is-clear'));
      });
    };
    window.dovahhubSetCharacter({ available: false });
};
