// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageSkills where this section was,
// passing what it uses from the page (P, N, emptyState, activeRoute) and taking back what the page uses (skillList, renderSkillList, stepSkill),
// so it runs at the same moment with the same names.
window.DovahHubPageSkills = function (page) {
    const P = page.P, N = page.N, emptyState = page.emptyState, activeRoute = page.activeRoute;
    // --- Skills. View-only: the 18 vanilla skills and every Custom Skills Framework skill, from
    // dovahhubSetSkills. Laid out like the game's Skills menu: the selected skill's perk tree is a
    // constellation drawn from the game's node positions (CSF's x/y for custom skills), with the
    // skills along the bottom in the game's order. Perks are taken, available (conditions pass and
    // a parent is taken), partly taken (multi-rank) or locked. ---
    const skillRail = document.getElementById('skill-rail');
    const skillList = document.getElementById('skill-list');
    const skillStage = document.getElementById('skill-stage');
    const skillTree = document.getElementById('skill-tree');
    const skillCharLevel = document.getElementById('skill-char-level');
    const skillCharacter = document.getElementById('skill-character');
    const skillCharacterBar = document.getElementById('skill-character-bar');
    const skillPerkPoints = document.getElementById('skill-perk-points');
    const PERK_STATES = { taken: P('Taken'), partial: P('Partly taken'), available: P('Available now'), locked: P('Locked') };
    // The game's skill order: the mage's six, then the warrior's, then the thief's (actor value
    // ids). Custom skills follow, by name.
    const SKILL_GAME_ORDER = [21, 19, 20, 22, 18, 23, 10, 11, 9, 7, 6, 8, 12, 15, 14, 13, 17, 16].map(function (av) { return 'av:' + av; });

    let latestSkills = [];
    let visibleSkills = [];
    let activeSkillCategory = 'all';
    let selectedSkillId = null;
    let selectedPerkId = null;

    function skillNumber(value) {
      return Number.isFinite(value) ? value : null;
    }

    function skillOrder(skill) {
      const index = SKILL_GAME_ORDER.indexOf(skill.id);
      return index < 0 ? SKILL_GAME_ORDER.length : index;
    }

    window.dovahhubSetSkills = function (payload) {
      const character = payload && payload.character;
      if (character && Number.isFinite(character.level)) {
        const xp = Number.isFinite(character.xp) ? Math.floor(character.xp) : 0;
        const threshold = Number.isFinite(character.threshold) ? Math.floor(character.threshold) : 0;
        DovahHubI18n.setText(skillCharLevel, String(character.level));
        DovahHubI18n.setText(skillCharacter, DovahHubI18n.message("s_a43167fa23c0", [xp.toLocaleString(), threshold.toLocaleString()]));
        skillCharacterBar.style.width = (threshold > 0 ? Math.max(0, Math.min(1, xp / threshold)) * 100 : 0) + '%';
        DovahHubI18n.setText(skillPerkPoints, String(character.perkPoints || 0));
      } else {
        DovahHubI18n.setText(skillCharLevel, '—');
        DovahHubI18n.setText(skillCharacter, DovahHubI18n.message("s_8dffb8bac012"));
        skillCharacterBar.style.width = '0%';
        DovahHubI18n.setText(skillPerkPoints, '0');
      }
      latestSkills = payload && Array.isArray(payload.skills) ? payload.skills.filter(function (s) {
        return s && typeof s.id === 'string' && typeof s.name === 'string';
      }).map(function (s) {
        return {
          id: s.id,
          name: s.name,
          category: ['Combat', 'Magic', 'Stealth', 'Custom'].includes(s.category) ? s.category : 'Custom',
          source: typeof s.source === 'string' ? s.source : '',
          description: typeof s.description === 'string' ? s.description : '',
          level: skillNumber(s.level),
          current: skillNumber(s.current),
          progress: skillNumber(s.progress),
          legendary: Number.isInteger(s.legendary) ? s.legendary : null,
          perkPoints: Number.isInteger(s.perkPoints) ? s.perkPoints : null,
          perksTaken: Number.isInteger(s.perksTaken) ? s.perksTaken : 0,
          perksTotal: Number.isInteger(s.perksTotal) ? s.perksTotal : 0,
          nodes: Array.isArray(s.nodes) ? s.nodes.filter(function (n) { return n && typeof n.id === 'string'; }).map(function (n) {
            return {
              id: n.id,
              name: typeof n.name === 'string' ? n.name : P('Perk'),
              description: typeof n.description === 'string' ? n.description : '',
              x: Number.isFinite(n.x) ? n.x : 0,
              y: Number.isFinite(n.y) ? n.y : 0,
              links: Array.isArray(n.links) ? n.links.filter(function (l) { return typeof l === 'string'; }) : [],
              ranks: Number.isInteger(n.ranks) && n.ranks > 0 ? n.ranks : 1,
              taken: Number.isInteger(n.taken) ? n.taken : 0,
              state: PERK_STATES[n.state] ? n.state : 'locked',
              requirement: typeof n.requirement === 'string' ? n.requirement : '',
              otherRequirements: n.otherRequirements === true
            };
          }) : []
        };
      }).sort(function (a, b) {
        return skillOrder(a) - skillOrder(b) || (a.name.toLowerCase() < b.name.toLowerCase() ? -1 : a.name.toLowerCase() > b.name.toLowerCase() ? 1 : 0);
      }) : [];
      const counts = { all: latestSkills.length };
      latestSkills.forEach(function (s) { counts[s.category] = (counts[s.category] || 0) + 1; });
      skillRail.querySelectorAll('[data-count-for]').forEach(function (el) {
        DovahHubI18n.setText(el, String(counts[el.dataset.countFor] || 0));
      });
      renderSkillList();
    };

    skillRail.addEventListener('click', function (event) {
      const button = event.target.closest('[data-category]');
      if (!button) return;
      skillRail.querySelectorAll('[data-category]').forEach(function (item) { item.classList.toggle('is-selected', item === button); });
      activeSkillCategory = button.dataset.category;
      renderSkillList();
    });

    function formatSkillLevel(skill) {
      if (skill.level === null) return '—';
      const base = Math.floor(skill.level);
      const current = skill.current === null ? base : Math.floor(skill.current);
      return current !== base ? base + ' (' + current + ')' : String(base);
    }

    function skillBar(progress) {
      const bar = document.createElement('span');
      bar.className = 'hearth-skill-bar';
      const fill = document.createElement('i');
      fill.style.width = (progress === null ? 0 : Math.round(progress * 100)) + '%';
      bar.appendChild(fill);
      return bar;
    }

    // The strip of skills along the bottom. Selecting one only moves the
    // highlight, so a controller's focus survives it.
    function renderSkillList() {
      skillList.replaceChildren();
      visibleSkills = activeSkillCategory === 'all' ? latestSkills
        : latestSkills.filter(function (s) { return s.category === activeSkillCategory; });
      if (!visibleSkills.some(function (s) { return s.id === selectedSkillId; })) {
        selectedSkillId = visibleSkills.length > 0 ? visibleSkills[0].id : null;
        selectedPerkId = null;
      }
      if (visibleSkills.length === 0) {
        skillList.appendChild(latestSkills.length === 0
          ? emptyState(DovahHubI18n.message("s_3d77a20eb6d6"), DovahHubI18n.message("s_7f18ffdee748"))
          : emptyState(DovahHubI18n.message("s_da7b5b7704ca"), DovahHubI18n.message("s_cc32fb4d6a29")));
        showSkillDetails(null);
        return;
      }
      visibleSkills.forEach(function (skill) {
        const item = document.createElement('button');
        item.type = 'button';
        item.className = 'hearth-sky-skill' + (skill.category === 'Custom' ? ' is-custom' : '');
        item.dataset.skillId = skill.id;
        item.dataset.meridianId = 'skill-' + skill.id;
        const name = document.createElement('span');
        name.className = 'hearth-sky-skill__name';
        DovahHubI18n.setText(name, skill.name);
        const level = document.createElement('b');
        DovahHubI18n.setText(level, formatSkillLevel(skill));
        item.append(name, level, skillBar(skill.progress));
        if (skill.legendary) {
          const legendary = document.createElement('small');
          legendary.className = 'hearth-sky-skill__legendary';
          DovahHubI18n.setAttribute(legendary, "title", DovahHubI18n.message("s_cac97812238f", [skill.legendary, skill.legendary === 1 ? DovahHubI18n.message("s_dbc46702e535") : DovahHubI18n.message("s_62ebe85b335f")]));
          DovahHubI18n.setText(legendary, DovahHubI18n.join(['✦ ', skill.legendary]));
          item.appendChild(legendary);
        }
        item.addEventListener('click', function () { selectSkill(skill.id); });
        skillList.appendChild(item);
      });
      selectSkill(selectedSkillId);
    }

    function selectSkill(id) {
      if (id !== selectedSkillId) selectedPerkId = null;
      selectedSkillId = id;
      skillList.querySelectorAll('.hearth-sky-skill').forEach(function (item) {
        const selected = item.dataset.skillId === id;
        item.classList.toggle('is-selected', selected);
        if (selected) item.scrollIntoView({ block: 'nearest', inline: 'center' });
      });
      showSkillDetails((visibleSkills.find(function (s) { return s.id === id; }) || null));
    }

    // Left / right (or the side arrows) turn to the previous / next skill,
    // wrapping round like the game's menu.
    function stepSkill(delta) {
      if (visibleSkills.length === 0) return;
      const index = visibleSkills.findIndex(function (s) { return s.id === selectedSkillId; });
      selectSkill(visibleSkills[(index + delta + visibleSkills.length) % visibleSkills.length].id);
    }
    document.getElementById('skill-prev').addEventListener('click', function () { stepSkill(-1); });
    document.getElementById('skill-next').addEventListener('click', function () { stepSkill(1); });

    function showSkillDetails(skill) {
      DovahHubI18n.setText(document.getElementById('skill-detail-name'), (skill ? skill.name : '—'));
      DovahHubI18n.setText(document.getElementById('skill-detail-source'), (skill ? DovahHubI18n.join([DovahHubI18n.join([DovahHubI18n.ui(skill.category), ' · ']), (skill.source || DovahHubI18n.message("s_c66a467ce4dd"))]) : '—'));
      DovahHubI18n.setText(document.getElementById('skill-detail-description'), (skill ? (skill.description || DovahHubI18n.message("s_6934ceeb3884")) : DovahHubI18n.message("s_5ba782c09b8c")));
      DovahHubI18n.setText(document.getElementById('skill-detail-level'), (skill ? formatSkillLevel(skill) : '—'));
      document.getElementById('skill-detail-bar').style.width = (skill && skill.progress !== null ? Math.round(skill.progress * 100) : 0) + '%';
      DovahHubI18n.setText(document.getElementById('skill-detail-progress'), (skill && skill.progress !== null ? DovahHubI18n.message("s_4181fc3c631c", [Math.round(skill.progress * 100)]) : ''));
      DovahHubI18n.setText(document.getElementById('skill-detail-legendary'), (skill && skill.legendary !== null ? String(skill.legendary) : '—'));
      DovahHubI18n.setText(document.getElementById('skill-detail-perks'), (skill && skill.perksTotal > 0 ? DovahHubI18n.message("s_7388d66750e0", [skill.perksTaken, skill.perksTotal]) : '—'));
      DovahHubI18n.setText(document.getElementById('skill-detail-points'), (!skill ? '—' : (skill.perkPoints !== null ? DovahHubI18n.message("s_93e4feb60240", [skill.perkPoints]) : DovahHubI18n.message("s_50d0d8dd11a9"))));
      renderPerkTree(skill);
    }

    // The constellation. The game's y grows upward (root at the bottom), so it's flipped. The frame
    // keeps the tree's proportions; lines are SVG and the stars are buttons over it, so every perk
    // is reachable by keyboard and controller.
    let skillTreeFrame = null;
    let skillTreeAspect = 1;

    function renderPerkTree(skill) {
      skillTree.replaceChildren();
      skillTreeFrame = null;
      const nodes = skill ? skill.nodes : [];
      if (nodes.length === 0) {
        if (skill) {
          const note = document.createElement('p');
          note.className = 'hearth-sky-empty';
          DovahHubI18n.setText(note, DovahHubI18n.message("s_7bb4824475e9"));
          skillTree.appendChild(note);
        }
        showPerk(null);
        return;
      }
      if (!nodes.some(function (n) { return n.id === selectedPerkId; })) {
        // Start on the root: the lowest star, as the game does.
        selectedPerkId = nodes.slice().sort(function (a, b) { return a.y - b.y || a.x - b.x; })[0].id;
      }
      const xs = nodes.map(function (n) { return n.x; });
      const ys = nodes.map(function (n) { return n.y; });
      const minX = Math.min.apply(null, xs);
      const minY = Math.min.apply(null, ys);
      const spanX = Math.max.apply(null, xs) - minX;
      const spanY = Math.max.apply(null, ys) - minY;
      // A single column or row of perks still gets a sensible shape.
      skillTreeAspect = Math.max(0.55, Math.min(1.6, (spanX || 1) / (spanY || 1)));
      const pctX = function (n) { return spanX > 0 ? 8 + (n.x - minX) / spanX * 84 : 50; };
      const pctY = function (n) { return spanY > 0 ? 92 - (n.y - minY) / spanY * 84 : 50; };

      const frame = document.createElement('div');
      frame.className = 'hearth-sky-frame';
      const ns = 'http://www.w3.org/2000/svg';
      const svg = document.createElementNS(ns, 'svg');
      svg.setAttribute('viewBox', '0 0 100 100');
      svg.setAttribute('preserveAspectRatio', 'none');
      svg.setAttribute('class', 'hearth-sky-lines');
      svg.setAttribute('aria-hidden', 'true');
      const byId = {};
      nodes.forEach(function (n) { byId[n.id] = n; });
      nodes.forEach(function (n) {
        n.links.forEach(function (id) {
          const child = byId[id];
          if (!child) return;
          const line = document.createElementNS(ns, 'line');
          line.setAttribute('x1', pctX(n)); line.setAttribute('y1', pctY(n));
          line.setAttribute('x2', pctX(child)); line.setAttribute('y2', pctY(child));
          line.setAttribute('vector-effect', 'non-scaling-stroke');
          line.setAttribute('class', 'hearth-sky-link' + (n.taken > 0 && child.taken > 0 ? ' is-taken' : ''));
          svg.appendChild(line);
        });
      });
      frame.appendChild(svg);
      nodes.forEach(function (n) {
        const star = document.createElement('button');
        star.type = 'button';
        star.className = 'hearth-sky-star is-' + n.state;
        star.style.left = pctX(n) + '%';
        star.style.top = pctY(n) + '%';
        star.dataset.perkId = n.id;
        star.dataset.meridianId = 'perk-' + skill.id + '-' + n.id;
        DovahHubI18n.setAttribute(star, 'aria-label', n.name + ', ' + PERK_STATES[n.state]);
        const label = document.createElement('span');
        label.className = 'hearth-sky-star__label';
        DovahHubI18n.setText(label, (n.ranks > 1 ? DovahHubI18n.join([DovahHubI18n.join([DovahHubI18n.join([DovahHubI18n.join([n.name, ' ']), n.taken]), '/']), n.ranks]) : n.name));
        star.appendChild(label);
        star.addEventListener('click', function () { selectPerk(skill, n.id); });
        star.addEventListener('focus', function () { selectPerk(skill, n.id); });
        frame.appendChild(star);
      });
      skillTree.appendChild(frame);
      skillTreeFrame = frame;
      fitSkillTree();
      selectPerk(skill, selectedPerkId);
    }

    // Size the frame to the largest box of the tree's proportions that fits.
    function fitSkillTree() {
      if (!skillTreeFrame) return;
      const width = skillTree.clientWidth;
      const height = skillTree.clientHeight;
      if (!width || !height) return;
      const fitWidth = Math.min(width, height * skillTreeAspect);
      skillTreeFrame.style.width = fitWidth + 'px';
      skillTreeFrame.style.height = (fitWidth / skillTreeAspect) + 'px';
    }
    if (typeof ResizeObserver === 'function') new ResizeObserver(fitSkillTree).observe(skillTree);

    function selectPerk(skill, id) {
      selectedPerkId = id;
      skillTree.querySelectorAll('.hearth-sky-star').forEach(function (star) {
        star.classList.toggle('is-selected', star.dataset.perkId === id);
      });
      showPerk(skill ? (skill.nodes.find(function (n) { return n.id === id; }) || null) : null);
    }

    function showPerk(perk) {
      document.getElementById('skill-perk').hidden = !perk;
      DovahHubI18n.setText(document.getElementById('skill-perk-name'), (perk ? perk.name : DovahHubI18n.message("s_457eec04e641")));
      const state = document.getElementById('skill-perk-state');
      state.replaceChildren();
      if (perk) {
        [PERK_STATES[perk.state], perk.ranks > 1 ? P('Rank {0} of {1}', [perk.taken, perk.ranks]) : ''].forEach(function (text) {
          if (!text) return;
          const chip = document.createElement('span');
          chip.className = 'hearth-item-chip';
          DovahHubI18n.setText(chip, text);
          state.appendChild(chip);
        });
      }
      const requirement = perk && perk.taken < perk.ranks
        ? (perk.requirement && perk.otherRequirements ? P('Requires {0} and other requirements', [N(perk.requirement)]) : perk.requirement ? P('Requires {0}', [N(perk.requirement)]) : perk.otherRequirements ? P('Has other requirements') : '')
        : '';
      DovahHubI18n.setText(document.getElementById('skill-perk-requirement'), requirement);
      DovahHubI18n.setText(document.getElementById('skill-perk-description'), (perk ? perk.description : ''));
    }

    // Left / right arrows turn the skills on the Skills tab, as in the game.
    document.addEventListener('keydown', function (event) {
      if (event.ctrlKey || event.altKey || event.metaKey) return;
      if (activeRoute() !== 'skills') return;
      const target = event.target;
      if (target && (target.tagName === 'INPUT' || target.tagName === 'TEXTAREA' || target.tagName === 'SELECT' || target.isContentEditable)) return;
      if (event.key !== 'ArrowLeft' && event.key !== 'ArrowRight') return;
      event.preventDefault();
      stepSkill(event.key === 'ArrowLeft' ? -1 : 1);
    });
    return { skillList, renderSkillList, stepSkill };
};
