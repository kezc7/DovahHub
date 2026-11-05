// node tests/module-host-browser-check.js --check tests/i18n-browser-check.js [shot.png]
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const api = window.DovahHubI18n, catalog = window.DovahHubTranslations;
  const key = text => Object.keys(catalog.source).find(k => catalog.source[k] === text);
  const picker = document.getElementById('setting-language');
  check(picker.options.length === 10, 'all ten languages have a selectable option');
  const saves = [];
  window.dovahhubSetLanguage = raw => saves.push(JSON.parse(raw));
  const nav = document.querySelector('.wf-nav-group[data-group="people"]');
  const holder = document.createElement('div'); document.body.appendChild(holder);
  const generated = document.createElement('span'); holder.appendChild(generated);
  api.setText(generated, api.message(key('Home')));
  const badge = document.createElement('small'); badge.textContent = '42'; generated.appendChild(badge);
  const raw = document.createElement('span'); holder.appendChild(raw); api.setText(raw, 'Home');
  const input = document.createElement('input'); holder.appendChild(input);
  api.setAttribute(input, 'placeholder', api.message(key('People')));
  for (const [code] of api.languages) {
    picker.value = code; picker.dispatchEvent(new Event('change'));
    const entries = code === 'en' ? catalog.source : catalog.locales[code];
    check(nav.textContent.trim() === entries[key('People')], code + ': navigation changes live');
    check(generated.firstChild.textContent === entries[key('Home')] && badge.textContent === '42', code + ': dynamic labels update without removing badges');
    check(input.placeholder === entries[key('People')], code + ': bound attributes update live');
    check(raw.textContent === 'Home', code + ': game and user text remains unchanged');
  }
  check(saves.length === 10 && saves[9].language === 'ko', 'each user choice saves the language code');
  window.dovahhubSetSettings({language:'de', modules:[]});
  check(api.getLanguage() === 'de' && picker.value === 'de' && saves.length === 10, 'native settings restore language without saving it again');
  api.setLanguage('unknown', false);
  check(api.getLanguage() === 'en', 'unknown language safely falls back to English');
  const templateKey = Object.keys(catalog.source).find(k => catalog.source[k].includes('{0}'));
  api.setText(raw, api.message(templateKey, ['<b>Home</b>', 'Cancel', 'Settings']));
  api.setLanguage('fr', false);
  check(raw.textContent.includes('<b>Home</b>') && !raw.querySelector('b'), 'template values retain original text and cannot become markup');
  for (const [code, family] of [['zh-CN','Chinese'],['ja','Japanese'],['ko','Korean']]) {
    api.setLanguage(code, false);
    await document.fonts.load('16px "DovahHub ' + family + '"');
    check(document.fonts.check('16px "DovahHub ' + family + '"'), code + ': bundled font loads');
    for (const theme of ['skyrim','skyrim-red','skyrim-pink','skyrim-green','skyrim-blue']) {
      document.documentElement.dataset.theme = theme;
      check(getComputedStyle(nav).fontFamily.includes('DovahHub ' + family), code + ': correct navigation font in ' + theme);
    }
  }
  holder.remove();
  document.documentElement.dataset.theme = 'skyrim';
  api.setLanguage('ja', false);
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  return checks;
};
