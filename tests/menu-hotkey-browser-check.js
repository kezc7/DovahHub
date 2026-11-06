// node tests/module-host-browser-check.js --check tests/menu-hotkey-browser-check.js
// DHUB-64: Settings shows DovahMenu's own key (GetHotkey) under DovahHub's, and a picked key that is
// DovahMenu's says so instead of "also opens DovahMenu (DovahMenu)". Without DovahMenu nothing shows.
// Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  let menu = true;
  const asked = [];
  window.dovahhubKeyOwner = raw => {
    const { chord, token } = JSON.parse(raw);
    asked.push(chord);
    const owner = !menu ? '' : chord === 'F3' ? 'DovahMenu' : chord === 'F4' ? 'DovahWorks' : '';
    setTimeout(() => window.dovahhubKeyOwnerReply(token, { available: menu, owner, hubKey: menu ? 'F3' : '' }), 0);
  };
  await DovahHubI18n.setLanguage('en', false);
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  await wait(200);
  const hint = document.getElementById('setting-menu-key');
  check(asked.includes('') && !hint.hidden && hint.textContent === 'DovahMenu opens with F3.', 'Settings shows DovahMenu\'s key: ' + hint.textContent);
  const select = document.getElementById('setting-open-key');
  const owner = document.getElementById('setting-open-key-owner');
  const pick = label => {
    const option = Array.from(select.options).find(o => o.textContent.trim() === label);
    if (!option) throw Error('no option ' + label);
    select.value = option.value;
    select.dispatchEvent(new Event('change'));
  };
  pick('F4');
  await wait(100);
  check(!owner.hidden && /DovahWorks/.test(owner.textContent), 'another mod\'s key names that mod: ' + owner.textContent);
  {
    pick('F3');
    await wait(100);
    check(owner.textContent === "F3 is DovahMenu's own key: it opens DovahMenu's list.", 'DovahMenu\'s own key is named as such: ' + owner.textContent);
  }
  await DovahHubI18n.setLanguage('fr', false);
  check(hint.textContent === 'DovahMenu s\'ouvre avec F3.', 'in French: ' + hint.textContent);
  await DovahHubI18n.setLanguage('en', false);
  menu = false;
  document.querySelector('.hearth-route-tab[data-route="people"]').click();
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  await wait(200);
  check(hint.hidden, 'without DovahMenu the line is hidden');
  return checks;
};
