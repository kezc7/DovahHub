// node tests/module-host-browser-check.js --check tests/translation-walk-browser-check.js
// DHUB-56: in each language, every tab is opened (with no game data, so empty states and notes show)
// and no visible text is still the English of a catalogue message that language translates.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const api = window.DovahHubI18n, catalog = window.DovahHubTranslations;
  const frame = () => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  const byEnglish = new Map(Object.entries(catalog.source).map(([key, text]) => [text.trim(), key]));
  const visible = node => { const el = node.parentElement; return !!el && el.getClientRects().length > 0 && getComputedStyle(el).visibility !== 'hidden' && !el.closest('[hidden], script, style, svg, option, [data-dovahhub-english]'); };
  for (const [lang] of api.languages) {
    if (lang === 'en') continue;
    await api.setLanguage(lang, false);
    const locale = catalog.locales[lang];
    const left = new Set();
    // A word the language uses itself (German "Gift" is poison) is that language's text.
    const own = new Set(Object.values(locale).map(v => v.trim()));
    for (const tab of Array.from(document.querySelectorAll('.hearth-route-tab[data-route]'))) {
      if (tab.hidden) continue;
      tab.click();
      await frame();
      const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
      for (let node = walker.nextNode(); node; node = walker.nextNode()) {
        const text = node.nodeValue.trim();
        if (!text || !/[A-Za-z]{3,}/.test(text) || !visible(node)) continue;
        const key = byEnglish.get(text);
        // English text the catalogue has, in a language that translates it differently.
        if (key && locale[key] && locale[key].trim() !== text && !own.has(text)) left.add(tab.dataset.route + ': ' + text);
      }
    }
    check(left.size === 0, lang + ': no English left on any tab' + (left.size ? ' — ' + Array.from(left).slice(0, 12).join(' | ') : ''));
  }
  await api.setLanguage('en', false);
  return checks;
};
