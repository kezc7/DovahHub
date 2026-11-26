// DHUB-195: moved from index.html's page script as it was. index.html calls DovahHubPageQuests where this section was,
// passing what it uses from the page (P, N, noteBox, emptyState, icon, noteMark) and taking back what the page uses (renderQuestList),
// so it runs at the same moment with the same names.
window.DovahHubPageQuests = function (page) {
    const P = page.P, N = page.N, noteBox = page.noteBox, emptyState = page.emptyState, icon = page.icon, noteMark = page.noteMark;
    // --- Quests view, laid out like the journal: one list on the left, grouped by quest type in the
    // game's order with completed quests last, and the quest's text and objectives beside it. The
    // tracked quest is marked. ---
    const questList = document.getElementById('quest-list');
    const questDetailCategory = document.getElementById('quest-detail-category');
    const questDetailName = document.getElementById('quest-detail-name');
    const questDetailJournal = document.getElementById('quest-detail-journal');
    const questObjectivesList = document.getElementById('quest-objectives-list');
    const questRewardsRule = document.getElementById('quest-rewards-rule');
    const questRewardsKicker = document.getElementById('quest-rewards-kicker');
    const questRewardsList = document.getElementById('quest-rewards-list');

    const QUEST_ICONS = { 'Main Quest': 'q-main', Dawnguard: 'q-main', Dragonborn: 'q-main', Miscellaneous: 'q-misc' };

    let latestQuests = [];
    let selectedQuestId = null;

    // The game's quest types in its own order; anything else goes last.
    const QUEST_GROUP_ORDER = ['Main Quest', 'Dawnguard', 'Dragonborn', 'College of Winterhold', 'Companions',
      'Dark Brotherhood', 'Thieves Guild', 'Civil War', 'Daedric', 'Side Quest', 'Miscellaneous', 'Other'];
    const QUEST_GROUP_LABELS = { 'Side Quest': DovahHubI18n.message("s_a308fa709811") };

    // [{ label, quests }] with open quests by type, then Completed.
    function questGroups() {
      const byName = function (a, b) { return a.name.localeCompare(b.name); };
      const groups = [];
      const open = latestQuests.filter(function (quest) { return !quest.completed; });
      const types = QUEST_GROUP_ORDER.concat(open.map(function (quest) { return quest.category; })
        .filter(function (type, i, all) { return !QUEST_GROUP_ORDER.includes(type) && all.indexOf(type) === i; }));
      types.forEach(function (type) {
        const quests = open.filter(function (quest) { return quest.category === type; });
        // Within a type, the tracked quests come first.
        quests.sort(function (a, b) { return (b.tracked ? 1 : 0) - (a.tracked ? 1 : 0) || byName(a, b); });
        if (quests.length > 0) groups.push({ label: (QUEST_GROUP_LABELS[type] || DovahHubI18n.ui(type)), quests: quests });
      });
      const done = latestQuests.filter(function (quest) { return quest.completed; }).sort(byName);
      if (done.length > 0) groups.push({ label: DovahHubI18n.message("s_1798b3ba42ee"), quests: done });
      return groups;
    }

    const questNotes = noteBox(document.getElementById('quest-notes'));

    function showQuestDetails(quest) {
      questNotes.show(quest);
      if (!quest) {
        DovahHubI18n.setText(questDetailCategory, '—');
        DovahHubI18n.setText(questDetailName, DovahHubI18n.message("s_16e62dbcadc4"));
        DovahHubI18n.setText(questDetailJournal, DovahHubI18n.message("s_26163765e1f0"));
        questObjectivesList.replaceChildren();
        questRewardsRule.hidden = true;
        questRewardsKicker.hidden = true;
        questRewardsList.hidden = true;
        questRewardsList.replaceChildren();
        return;
      }

      DovahHubI18n.setText(questDetailCategory, (quest.completed ? DovahHubI18n.message("s_cf187c2cbbc3", [DovahHubI18n.ui(quest.category)]) : DovahHubI18n.ui(quest.category)));
      DovahHubI18n.setText(questDetailName, quest.name);
      // Many quests (most Miscellaneous ones) have no journal text in the
      // game; like the game's own journal, show the current objectives then.
      const openObjectives = quest.objectives.filter(function (o) { return !o.completed; }).map(function (o) { return o.text; });
      questDetailJournal.classList.toggle('is-objectives', !quest.journal && openObjectives.length > 0);
      DovahHubI18n.setText(questDetailJournal, quest.journal || (openObjectives.length > 0 ? openObjectives.join('\n') : (quest.completed ? DovahHubI18n.message("s_0a945ef74d2e") : DovahHubI18n.message("s_6eaa364366d1"))));

      questObjectivesList.replaceChildren();
      if (quest.objectives.length > 0) {
        quest.objectives.forEach(function (objective) {
          const item = document.createElement('li');
          item.className = 'hearth-objective-item' + (objective.completed ? ' is-completed' : '');
          const marker = document.createElement('span');
          marker.className = 'hearth-objective-marker';
          marker.setAttribute('aria-hidden', 'true');
          const text = document.createElement('span');
          text.className = 'hearth-objective-text';
          DovahHubI18n.setText(text, objective.text);
          item.append(marker, text);
          questObjectivesList.appendChild(item);
        });
      } else {
        const item = document.createElement('li');
        item.className = 'hearth-objective-item';
        const text = document.createElement('span');
        text.className = 'hearth-objective-text';
        DovahHubI18n.setText(text, DovahHubI18n.message("s_ea669bd01717"));
        item.appendChild(text);
        questObjectivesList.appendChild(item);
      }

      questRewardsList.replaceChildren();
      if (quest.rewards.length > 0) {
        quest.rewards.forEach(function (reward) {
          const row = document.createElement('div');
          const dt = document.createElement('dt');
          DovahHubI18n.setText(dt, reward.label);
          const dd = document.createElement('dd');
          DovahHubI18n.setText(dd, reward.value);
          row.append(dt, dd);
          questRewardsList.appendChild(row);
        });
        questRewardsRule.hidden = false;
        questRewardsKicker.hidden = false;
        questRewardsList.hidden = false;
      } else {
        questRewardsRule.hidden = true;
        questRewardsKicker.hidden = true;
        questRewardsList.hidden = true;
      }
    }

    function renderQuestList() {
      questList.replaceChildren();

      const groups = questGroups();
      const all = [].concat.apply([], groups.map(function (group) { return group.quests; }));

      if (!all.some(function (quest) { return quest.id === selectedQuestId; })) {
        selectedQuestId = all.length > 0 ? all[0].id : null;
      }

      if (all.length === 0) {
        questList.appendChild(emptyState(DovahHubI18n.message("s_04d651a4ffd3"), DovahHubI18n.message("s_61129de603de")));
        showQuestDetails(null);
        return;
      }

      groups.forEach(function (group) {
        const heading = document.createElement('div');
        heading.className = 'hearth-quest-group';
        const label = document.createElement('span');
        DovahHubI18n.setText(label, group.label);
        const count = document.createElement('small');
        DovahHubI18n.setText(count, String(group.quests.length));
        heading.append(label, count);
        questList.appendChild(heading);

        group.quests.forEach(function (quest) {
          const row = document.createElement('button');
          row.type = 'button';
          row.className = 'hearth-quest-row' + (quest.id === selectedQuestId ? ' is-selected' : '') + (quest.completed ? ' is-completed' : '');
          row.dataset.meridianId = 'quest-' + quest.id;
          const text = document.createElement('span');
          const name = document.createElement('b');
          DovahHubI18n.setText(name, quest.name);
          text.appendChild(name);
          const glyph = quest.completed ? 'q-done' : (QUEST_ICONS[quest.category] || 'q-misc');
          row.append(icon(glyph), text);
          if (quest.tracked) {
            const mark = document.createElement('em');
            mark.className = 'hearth-quest-tracked';
            DovahHubI18n.setText(mark, '◆');
            DovahHubI18n.setAttribute(mark, "title", DovahHubI18n.message("s_71a392b3c489"));
            row.appendChild(mark);
          }
          if (quest.note) row.appendChild(noteMark());
          row.addEventListener('click', function () {
            selectedQuestId = quest.id;
            questList.querySelectorAll('.hearth-quest-row').forEach(function (r) { r.classList.remove('is-selected'); });
            row.classList.add('is-selected');
            showQuestDetails(quest);
          });
          questList.appendChild(row);
        });
      });

      const selected = all.find(function (quest) { return quest.id === selectedQuestId; });
      showQuestDetails((selected || null));
    }

    window.dovahhubSetQuests = function (payload) {
      const quests = payload && Array.isArray(payload.quests) ? payload.quests : [];
      latestQuests = quests.filter(function (quest) {
        return quest && typeof quest.name === 'string' && quest.name.length > 0;
      }).map(function (quest, index) {
        return {
          id: typeof quest.id === 'string' && quest.id.length > 0 ? quest.id : ('quest-' + index),
          name: quest.name,
          category: typeof quest.category === 'string' && quest.category.length > 0 ? quest.category : 'Miscellaneous',
          completed: quest.completed === true,
          tracked: quest.tracked === true,
          journal: typeof quest.journal === 'string' ? quest.journal : '',
          objectives: Array.isArray(quest.objectives) ? quest.objectives.filter(function (objective) {
            return objective && typeof objective.text === 'string' && objective.text.length > 0;
          }).map(function (objective) {
            return { text: objective.text, completed: objective.completed === true };
          }) : [],
          rewards: Array.isArray(quest.rewards) ? quest.rewards.filter(function (reward) {
            return reward && typeof reward.label === 'string' && typeof reward.value === 'string';
          }) : [],
          noteId: typeof quest.noteId === 'string' ? quest.noteId : '',
          note: typeof quest.note === 'string' ? quest.note : ''
        };
      });

      renderQuestList();
    };
    // The selection, for the page's "remember where I was", which reads it and puts it back.
    const questSelection = {
      get: function () { return selectedQuestId; },
      set: function (id) { selectedQuestId = id; }
    };
    return { renderQuestList, questSelection };
};
