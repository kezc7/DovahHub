// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageJourney where this section was,
// passing what it uses from the page (icon, P, N, emptyState) and taking back what the page uses (renderJourney),
// so it runs at the same moment with the same names.
window.DovahHubPageJourney = function (page) {
    const icon = page.icon, P = page.P, N = page.N, emptyState = page.emptyState;
    // --- Journey log. Events native records from the game, stored in the co-save with the
    // bestiary. Newest first under in-game day headers. ---
    const journeyRail = document.getElementById('journey-rail');
    const journeyTitle = document.getElementById('journey-title');
    const journeyDescription = document.getElementById('journey-description');
    const journeyCount = document.getElementById('journey-count');
    const journeySearchInput = document.getElementById('journey-search');
    const journeyList = document.getElementById('journey-list');
    const JOURNEY_KINDS = {
      level: { icon: 'st-level' },
      location: { icon: 'nav-map' },
      quest: { icon: 'nav-quests' },
      dragon: { icon: 'sch-shouts' },
      soul: { icon: 'sch-shouts' },
      skill: { icon: 'nav-skills' }
    };
    const JOURNEY_DESCRIPTION = P("Milestones on this character's road, newest first, saved with your game.");
    let latestJourney = [];
    let latestJourneyDropped = 0;
    let activeJourneyKind = 'all';
    let journeySearchQuery = '';

    // "soul" entries sit under the Dragons filter.
    function journeyFilterKind(entry) {
      return entry.kind === 'soul' ? 'dragon' : entry.kind;
    }

    // Native dates read "Morndas, 17th of Last Seed, 10:42 PM": the day is shown in the page's language.
    function journeyDay(entry) {
      const day = entry.date.split(', ').slice(0, 2).join(', ');
      return day ? N(day) : DovahHubI18n.message("s_0e08213ed268");
    }

    function journeyDate(entry) {
      const time = journeyTime(entry);
      return entry.date ? (time ? DovahHubI18n.join([journeyDay(entry), ', ', time]) : journeyDay(entry)) : '—';
    }

    // An entry keeps what it is about; its sentence is worded here, in the page's language.
    function journeyText(entry) {
      switch (entry.kind) {
        case 'level': return P('Reached level {0}', [entry.name]);
        case 'location': return P('Discovered {0}', [entry.name]);
        case 'quest': return P('Completed {0}', [entry.name]);
        case 'dragon': return P('Slew {0}', [entry.name]);
        case 'soul': return P('Absorbed a dragon soul');
        default: return P('{0} reached {1}', [DovahHubI18n.ui(entry.name), entry.value]);
      }
    }

    function journeyTime(entry) {
      const parts = entry.date.split(', ');
      return parts.length > 2 ? N(parts[parts.length - 1]) : '';
    }

    function renderJourney() {
      // DHUB-96: Sessions lists play sessions and their routes (atlas.js), not journey entries.
      if (activeJourneyKind === 'sessions' && window.dovahhubRenderJourneySessions) {
        window.dovahhubRenderJourneySessions(journeyList, journeyCount, journeyTitle);
        return;
      }
      journeyRail.querySelectorAll('[data-count-for]').forEach(function (el) {
        const kind = el.dataset.countFor;
        DovahHubI18n.setText(el, String(kind === 'all' ? latestJourney.length
          : latestJourney.filter(function (e) { return journeyFilterKind(e) === kind; }).length));
      });
      ['level', 'location', 'quest', 'dragon', 'soul', 'skill'].forEach(function (kind) {
        DovahHubI18n.setText(document.getElementById('journey-fact-' + kind), String(latestJourney.filter(function (e) { return e.kind === kind; }).length));
      });
      const first = latestJourney[0];
      DovahHubI18n.setText(document.getElementById('journey-fact-since'), first ? journeyDate(first) : '—');
      DovahHubI18n.setText(journeyDescription, (latestJourneyDropped > 0 ? DovahHubI18n.message("s_16989ff75035", [JOURNEY_DESCRIPTION, latestJourneyDropped]) : JOURNEY_DESCRIPTION));

      const visible = latestJourney.filter(function (entry) {
        if (activeJourneyKind !== 'all' && journeyFilterKind(entry) !== activeJourneyKind) return false;
        if (!journeySearchQuery) return true;
        return [String(journeyText(entry)), entry.name, String(DovahHubI18n.ui(entry.detail)), entry.location].join(' ').toLowerCase().includes(journeySearchQuery);
      }).reverse();
      DovahHubI18n.setText(journeyCount, DovahHubI18n.join([visible.length, (visible.length === 1 ? DovahHubI18n.message("s_c62b811af828") : DovahHubI18n.message("s_bd5acce36f0b"))]));

      journeyList.replaceChildren();
      if (visible.length === 0) {
        journeyList.appendChild(latestJourney.length === 0
          ? emptyState(DovahHubI18n.message("s_4027ab4d3fe8"), DovahHubI18n.message("s_ac4f32c35d63"), true)
          : emptyState(DovahHubI18n.message("s_7e6525d76ad0"), DovahHubI18n.message("s_23f4e1bb93b8")));
        return;
      }
      let lastDay = null;
      visible.forEach(function (entry) {
        const day = journeyDay(entry);
        if (day !== lastDay) {
          lastDay = day;
          const header = document.createElement('div');
          header.className = 'hearth-list-group';
          DovahHubI18n.setText(header, day);
          journeyList.appendChild(header);
        }
        const row = document.createElement('div');
        row.className = 'hearth-journey-entry hearth-journey-entry--' + entry.kind;
        row.tabIndex = 0;
        row.dataset.meridianId = 'journey-' + entry.seq;
        const text = document.createElement('span');
        const title = document.createElement('b');
        DovahHubI18n.setText(title, journeyText(entry));
        const sub = document.createElement('small');
        const where = [entry.detail ? DovahHubI18n.ui(entry.detail) : '', entry.location].filter(Boolean);
        DovahHubI18n.setText(sub, where.length > 1 ? DovahHubI18n.join([where[0], ' · ', where[1]]) : (where[0] || ''));
        text.append(title, sub);
        const time = document.createElement('em');
        DovahHubI18n.setText(time, journeyTime(entry));
        row.append(icon(JOURNEY_KINDS[entry.kind].icon, ''), text, time);
        journeyList.appendChild(row);
      });
    }

    journeyRail.addEventListener('click', function (event) {
      const button = event.target.closest('.hearth-rail-item');
      if (!button) return;
      journeyRail.querySelectorAll('.hearth-rail-item').forEach(function (item) {
        item.classList.toggle('is-selected', item === button);
      });
      activeJourneyKind = button.dataset.kind;
      DovahHubI18n.setText(journeyTitle, button.querySelector('b').textContent);
      renderJourney();
    });

    journeySearchInput.addEventListener('input', function () {
      journeySearchQuery = journeySearchInput.value.trim().toLowerCase();
      renderJourney();
    });

    window.dovahhubSetJourney = function (payload) {
      const text = function (value) { return typeof value === 'string' ? value : ''; };
      const entries = payload && Array.isArray(payload.entries) ? payload.entries : [];
      latestJourney = entries.filter(function (e) {
        return e && JOURNEY_KINDS[e.kind] && (e.kind === 'soul' || (typeof e.name === 'string' && e.name.length > 0));
      }).map(function (e, index) {
        return {
          seq: Number.isFinite(e.seq) ? e.seq : index,
          kind: e.kind,
          name: text(e.name),
          value: text(e.value),
          detail: text(e.detail),
          days: Number.isFinite(e.days) ? e.days : 0,
          date: text(e.date),
          location: text(e.location)
        };
      });
      latestJourneyDropped = payload && Number.isFinite(payload.dropped) ? payload.dropped : 0;
      renderJourney();
    };
    return { renderJourney };
};
