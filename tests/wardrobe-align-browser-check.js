// node tests/module-host-browser-check.js --check tests/wardrobe-align-browser-check.js [shot.png]
// DHUB-50: in every Wardrobe column, in both Your outfits and Companions, the help text, buttons,
// rows and fields start where the column's heading text starts. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  await DovahHubI18n.setLanguage('en', false);
  window.dovahhubSetModules(['inventory'], []);
  const tab = document.querySelector('.hearth-route-tab[data-route="wardrobe"]');
  tab.hidden = false;
  tab.click();
  const wait = () => new Promise(resolve => setTimeout(resolve, 150));
  await wait();
  const blocks = ['.hearth-panel-heading > span', '.wf-wardrobe-mode > :first-child', 'p', '.wf-wardrobe-buttons > :first-child',
    '.wf-wardrobe-situation', '.hearth-detail-kicker', '.wf-wardrobe-when > h2', '.wf-wardrobe-name', '.wf-family-field', '.wf-family-check', '.wf-wardrobe-search'].join(', ');
  const visible = el => el.getClientRects().length && el.getBoundingClientRect().width > 2;
  const measure = (mode) => {
    for (const column of document.querySelectorAll('[data-route-panel="wardrobe"] .hearth-panel')) {
      const style = getComputedStyle(column);
      const edge = column.getBoundingClientRect().left + parseFloat(style.borderLeftWidth) + parseFloat(style.paddingLeft);
      const name = column.className.split(' ').find(c => c.startsWith('wf-wardrobe-tab__'));
      let seen = 0;
      for (const el of column.querySelectorAll(blocks)) {
        if (!visible(el) || el.closest('.wf-wardrobe-tab__empty, .wf-wardrobe-list, #player-outfit-list, .wf-wardrobe-slots, .hearth-companion-portrait-frame')) continue;
        const left = el.getBoundingClientRect().left;
        check(Math.abs(left - edge) < 1.5, `${mode} ${name}: "${(el.textContent || el.placeholder || '').trim().slice(0, 40)}" starts at ${Math.round(left - edge)} px from the column's inset`);
        ++seen;
      }
      check(edge - column.getBoundingClientRect().left > 20, `${mode} ${name}: the column has an inset`);
      if (name !== 'wf-wardrobe-tab__edit') check(seen >= 2, `${mode} ${name}: blocks were measured (${seen})`);
    }
  };
  document.querySelector('[data-wardrobe-mode="companions"]').click();
  await wait();
  measure('Companions');
  document.getElementById('wardrobe-new').click();
  await wait();
  measure('Companions, editing an outfit');
  document.querySelector('[data-wardrobe-mode="player"]').click();
  await wait();
  measure('Your outfits');
  return checks;
};
