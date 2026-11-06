// DHUB_TEST_WIDTH=1920 DHUB_TEST_HEIGHT=1080 node tests/module-host-browser-check.js --check tests/tab-rows-fit-browser-check.js [shot.png]
// DHUB-52: every chip in a tab or filter row, and every page tab, sits on screen and can be clicked at
// both ends (nothing such as the portrait covers it): People's Profile and What they told you, then every
// page, in English and German, in the default theme. Run at 1920x1080 and at a narrow window (1280x720).
// Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const frame = () => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  const person = { id: 'Test.esp|000123', name: 'Sally', race: 'Nord', female: true, refId: 0x123, following: true, recruitable: true, loaded: true };
  // Somewhere a chip's own ends are visible: the point lands on the chip, not on whatever covers it.
  const reachable = (chip, x, y) => { const hit = document.elementFromPoint(x, y); return !!hit && chip.contains(hit); };
  const audit = (where) => {
    const rows = Array.from(document.querySelectorAll('.hearth-companion-filters, [role="tablist"]'))
      .filter(row => row.offsetParent && row.getClientRects().length && !row.closest('[hidden]'));
    let seen = 0;
    rows.forEach(row => {
      const chips = Array.from(row.querySelectorAll('.hearth-filter-chip, .hearth-route-tab')).filter(c => c.offsetParent);
      chips.forEach(chip => {
        const r = chip.getBoundingClientRect();
        if (r.width === 0) return;
        // A row may scroll sideways; only what is scrolled into view needs to show, so bring it in first.
        chip.scrollIntoView({ block: 'nearest', inline: 'nearest' });
        const s = chip.getBoundingClientRect();
        const y = s.top + s.height / 2;
        const name = where + ' "' + chip.textContent.trim() + '"';
        check(s.right <= innerWidth && s.left >= 0, name + ' is on screen');
        check(reachable(chip, s.left + 3, y) && reachable(chip, s.right - 3, y), name + ' can be clicked at both ends');
        ++seen;
      });
    });
    return seen;
  };
  for (const lang of ['en', 'de']) {
    await DovahHubI18n.setLanguage(lang, false);
    window.dovahhubSetPeople({ people: [person] });
    document.querySelector('.hearth-route-tab[data-route="people"]').click();
    await frame();
    check(audit(lang + ' People profile') > 0, lang + ' People profile has chips');
    document.querySelector('[data-person-view="talk"]').click();
    await frame();
    const talkChips = document.querySelectorAll('#person-talk [data-talk-filter]');
    check(talkChips.length === 6, lang + ' What they told you has six filters');
    audit(lang + ' What they told you');
    document.querySelector('[data-person-view="profile"]').click();
    for (const tab of Array.from(document.querySelectorAll('.hearth-route-tab[data-route]'))) {
      if (tab.hidden) continue;
      tab.click();
      await frame();
      audit(lang + ' ' + tab.dataset.route);
    }
  }
  await DovahHubI18n.setLanguage('en', false);
  return checks.filter(label => !/is on screen$/.test(label));
};
