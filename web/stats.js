// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageStats where this section was,
// passing what it uses from the page (P, N) and taking back what the page uses (renderStats),
// so it runs at the same moment with the same names.
window.DovahHubPageStats = function (page) {
    const P = page.P, N = page.N;
    // --- Vanilla General Stats: one read-only snapshot; no custom tracking. ---
    const statsCategories = ['General', 'Quest', 'Combat', 'Magic', 'Crafting', 'Crime'];
    const statsRail = document.getElementById('stats-rail');
    const statsList = document.getElementById('stats-list');
    const statsStatus = document.getElementById('stats-status');
    let statsCategory = 'General';
    let vanillaStats = [];
    let statsAvailable = false;
    let statsReason = P("Open Stats in Skyrim to load this character's counters.");
    // The game's category ids, shown as its menu names them ("Quest" lists quests: "Quêtes").
    function statsCategoryName(category) {
      return category === 'Quest' ? P('Quests') : DovahHubI18n.ui(category);
    }
    // A vanilla counter by the catalogue's name for it; a mod's own counter as the game labels it.
    function statName(stat) {
      const known = DovahHubI18n.ui(stat.name);
      return typeof known === 'object' ? known : stat.label;
    }
    function renderStats() {
      DovahHubI18n.setText(document.getElementById('stats-title'), statsCategoryName(statsCategory));
      DovahHubI18n.setAttribute(statsList, 'aria-label', DovahHubI18n.message("s_414ef6562505", [statsCategoryName(statsCategory)]));
      statsRail.querySelectorAll('button').forEach(function (button) {
        const selected = button.dataset.category === statsCategory;
        button.classList.toggle('is-selected', selected);
        button.setAttribute('aria-pressed', String(selected));
      });
      statsList.replaceChildren();
      const entries = statsAvailable ? vanillaStats.filter(function (stat) { return stat.category === statsCategory; }) : [];
      entries.forEach(function (stat) {
        const row = document.createElement('div');
        row.className = 'wf-stats-row';
        row.tabIndex = 0;
        row.dataset.meridianId = 'stats-' + stat.category + '-' + stat.name;
        const name = document.createElement('dt');
        DovahHubI18n.setText(name, statName(stat));
        const value = document.createElement('dd');
        DovahHubI18n.setText(value, stat.value.toLocaleString('en-US'));
        row.append(name, value);
        statsList.appendChild(row);
      });
      statsList.scrollTop = 0;
      statsStatus.hidden = entries.length > 0;
      DovahHubI18n.setText(statsStatus, (statsAvailable ? DovahHubI18n.message("s_c35b107ee496") : statsReason));
    }
    statsRail.addEventListener('click', function (event) {
      const button = event.target.closest('button[data-category]');
      if (!button || !statsCategories.includes(button.dataset.category)) return;
      statsCategory = button.dataset.category;
      renderStats();
    });
    window.dovahhubSetStats = function (payload) {
      statsAvailable = !!payload && payload.available === true;
      statsReason = payload && typeof payload.reason === 'string' && payload.reason ? N(payload.reason) : P('Stats are unavailable.');
      vanillaStats = payload && Array.isArray(payload.entries) ? payload.entries.filter(function (stat) {
        return stat && typeof stat.name === 'string' && stat.name && typeof stat.label === 'string' &&
          statsCategories.includes(stat.category) && Number.isInteger(stat.value) && stat.value >= 0 && stat.value <= 4294967295;
      }) : [];
      renderStats();
    };
    return { renderStats };
};
