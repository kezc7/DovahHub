(function () {
  'use strict';
  const languages = [
    ['en', 'English'], ['fr', 'Fran\u00e7ais'], ['de', 'Deutsch'], ['it', 'Italiano'],
    ['es', 'Espa\u00f1ol'], ['pl', 'Polski'], ['tr', 'T\u00fcrk\u00e7e'],
    ['zh-CN', '\u7b80\u4f53\u4e2d\u6587'], ['ja', '\u65e5\u672c\u8a9e'], ['ko', '\ud55c\uad6d\uc5b4']
  ];
  const known = code => languages.some(row => row[0] === code);
  const catalog = window.DovahHubTranslations || { source: {}, locales: {} };
  let language = 'en';
  try { const saved = localStorage.getItem('dovahhub.language'); if (known(saved)) language = saved; } catch (error) { /* no storage */ }
  // Only English (translations/en.js, loaded before this file) and the chosen language load. The
  // language remembered here loads now, while the page is still being read, so it is there before
  // the page's own scripts; one chosen later loads first and shows once its script arrives.
  const scriptFor = code => 'translations/' + code + '.js';
  const loading = new Map();
  function loadLanguage(code) {
    if (code === 'en' || catalog.locales[code]) return Promise.resolve(true);
    if (!loading.has(code)) {
      loading.set(code, new Promise(resolve => {
        const script = document.createElement('script');
        script.src = scriptFor(code);
        script.onload = () => resolve(!!catalog.locales[code]);
        script.onerror = () => { loading.delete(code); resolve(false); };
        document.head.appendChild(script);
      }));
    }
    return loading.get(code);
  }
  if (language !== 'en' && document.readyState === 'loading') document.write('<script src="' + scriptFor(language) + '"><\/script>');
  const bindings = new Map();
  const attributeBindings = new Map();
  let cleanupQueued = false;
  function scheduleCleanup() {
    if (cleanupQueued) return;
    cleanupQueued = true;
    Promise.resolve().then(() => {
      cleanupQueued = false;
      bindings.forEach((binding, node) => { if (!node.isConnected) bindings.delete(node); });
      attributeBindings.forEach((binding, node) => { if (!node.isConnected) attributeBindings.delete(node); });
    });
  }
  class Message extends String {
    constructor(key, values) {
      super(catalog.source[key] || key);
      this.key = key; this.values = values || [];
    }
    toString() { return render(this); }
    valueOf() { return render(this); }
    toJSON() { if (this.original !== undefined) return this.original; if (this.plural) return format(catalog.source[pluralKey(this.plural, 'en')] || this.key, this.values, true); return this.parts ? this.parts.map(value => value instanceof Message ? value.toJSON() : String(value == null ? '' : value)).join('') : format(catalog.source[this.key] || this.key, this.values, true); }
  }
  function format(text, values, english) {
    return String(text).replace(/\{(\d+)\}/g, (_, index) => {
      const value = values[Number(index)];
      return value === undefined || value === null ? '' : value instanceof Message && english ? value.toJSON() : String(value);
    });
  }
  function render(message) {
    // Native text keeps the plugin's own English wording.
    if (message.original !== undefined && language === 'en') return message.original;
    // The game's clock ("10:42 PM"): as it is in English, on a 24-hour clock in the other languages.
    if (message.clock) return language === 'en' ? message.clock.text : String(message.clock.hours).padStart(2, '0') + ':' + message.clock.minutes;
    if (message.parts) return message.parts.map(value => value instanceof Message ? render(value) : String(value == null ? '' : value)).join('');
    const key = message.plural ? pluralKey(message.plural, language) : message.key;
    const translated = language !== 'en' && catalog.locales[language] && catalog.locales[language][key];
    return format(translated || catalog.source[key] || key, message.values);
  }
  function message(key, values) { return new Message(key, values); }
  // A number with its noun ("1 child", "2 children"): the singular message where the language's own plural rule says
  // singular (French also for 0, Polish only for 1), the plural one otherwise. It's picked each time the text is shown,
  // so a language change picks again. Each language's plural message must read right for every other count: Polish's
  // and Turkish's do for the nouns used with it (one form for 2 and up), and Chinese, Japanese and Korean have one form.
  function pluralKey(plural, code) {
    let category = plural.n === 1 ? 'one' : 'other';
    try { category = new Intl.PluralRules(code).select(plural.n); } catch (error) { /* no plural rules: English's */ }
    return category === 'one' ? plural.one : plural.other;
  }
  function count(n, oneKey, otherKey) {
    const counted = new Message(otherKey, [n]);
    counted.plural = { n: Number(n), one: oneKey, other: otherKey };
    return counted;
  }
  const englishKeys = new Map(Object.entries(catalog.source).map(([key, value]) => [value, key]));
  // Use only for interface labels and result messages, never game records or user names.
  function ui(value) {
    if (value instanceof Message) return value;
    const key = englishKeys.get(value);
    if (key) return message(key);
    // Native results with a name or number in them, and dates, match by their template.
    return typeof value === 'string' ? native(value) : value;
  }
  function phrase(english, values) {
    const key = englishKeys.get(english);
    return key ? message(key, values) : format(english, values || []);
  }
  function join(parts) {
    const value = message('');
    value.parts = parts;
    return value;
  }
  function result(value) {
    if (value instanceof Message || typeof value !== 'string') return value;
    // Exact first: the nested wardrobe forms below come before any general template.
    const exactKey = englishKeys.get(value);
    if (exactKey) return message(exactKey);
    const keyed = fromLearned(value.trim());
    if (keyed) { keyed.original = value; return keyed; }
    const unchanged = ' Nothing was changed.';
    if (value.endsWith(unchanged)) return join([result(value.slice(0, -unchanged.length)), ui(unchanged)]);
    const retry = 'Last attempt: ';
    if (value.startsWith(retry)) return phrase('Last attempt: {0}', [result(value.slice(retry.length))]);
    // These templates belong to player wardrobe results. Captured names are opaque data.
    for (const template of ['Changed into {0}.', 'Not carried or changed: {0}', 'Ambiguous item identity: {0}',
      'Cannot remove protected or quest equipment: {0}', 'The game does not allow using {0} in a preset.']) {
      const [prefix, suffix] = template.split('{0}');
      if (value.startsWith(prefix) && value.endsWith(suffix) && value.length > prefix.length + suffix.length) {
        return phrase(template, [value.slice(prefix.length, suffix ? -suffix.length : undefined)]);
      }
    }
    return native(value);
  }
  // Text the plugin sends in English (labels, results, story lines, dates) is translated here when the
  // catalogue has it: exactly, or as a template whose {n} parts are names, numbers and game records.
  // Those parts are translated only when they are themselves interface text or a date. Names, items and
  // places from the game never become catalogue text by accident: only whole known phrases change.
  let templates = null;
  const escape = text => text.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  function compileTemplates() {
    templates = [];
    for (const [key, value] of Object.entries(catalog.source)) {
      if (!/\{\d+\}/.test(value) || !/[A-Za-z]{2,}/.test(value.replace(/\{\d+\}/g, ''))) continue;
      const order = [];
      const pattern = escape(value).replace(/\\\{(\d+)\\\}/g, (_, n) => { order.push(Number(n)); return '([\\s\\S]+?)'; });
      // The places a travel line lists ("discovering A, B and C") are read as a list.
      const lists = new Set((value.match(/(?:discovering|through|reaching) \{\d+\}/g) || []).map(m => Number(/\d+/.exec(m)[0])));
      templates.push({ key, order, lists, re: new RegExp('^' + pattern + '$'), weight: value.replace(/\{\d+\}/g, '').length });
    }
    templates.sort((a, b) => b.weight - a.weight);
  }
  const DAYS = ['Sundas', 'Morndas', 'Tirdas', 'Middas', 'Turdas', 'Fredas', 'Loredas'];
  const MONTHS = ['Morning Star', "Sun's Dawn", 'First Seed', "Rain's Hand", 'Second Seed', 'Midyear', "Sun's Height", 'Last Seed', 'Hearthfire', 'Frostfall', "Sun's Dusk", 'Evening Star'];
  const datePattern = new RegExp('^(' + DAYS.join('|') + '), (\\d{1,2})(?:st|nd|rd|th) of (' + MONTHS.map(escape).join('|') + ')$');
  function nativeDate(text) {
    const m = datePattern.exec(text);
    if (!m) return null;
    return phrase('{0}, day {1} of {2}', [phrase(m[1]), m[2], phrase(m[3])]);
  }
  const clockPattern = /^(\d{1,2}):(\d{2}) (AM|PM)$/;
  function nativeClock(text) {
    const m = clockPattern.exec(text);
    if (!m || Number(m[1]) < 1 || Number(m[1]) > 12) return null;
    const value = message('');
    value.clock = { text: text, hours: Number(m[1]) % 12 + (m[3] === 'PM' ? 12 : 0), minutes: m[2] };
    return value;
  }
  // A date with the time after it ("Morndas, 17th of Last Seed, 10:42 PM").
  function nativeDateTime(text) {
    const at = text.lastIndexOf(', ');
    const clock = at > 0 ? nativeClock(text.slice(at + 2)) : null;
    const date = clock ? nativeDate(text.slice(0, at)) : null;
    return date ? join([date, ', ', clock]) : null;
  }
  // Texts native built with Ui(): their words, with the catalogue template and parts that made them.
  // Native sends them ahead of the script that shows them, so these need no guessing.
  const learned = new Map();
  function learn(list) {
    (Array.isArray(list) ? list : []).forEach(entry => {
      if (!entry || typeof entry.s !== 'string' || typeof entry.t !== 'string') return;
      const text = entry.s.trim();
      learned.delete(text);
      learned.set(text, { t: entry.t, a: Array.isArray(entry.a) ? entry.a.map(String) : [] });
    });
    while (learned.size > 4000) learned.delete(learned.keys().next().value);
  }
  function fromLearned(text) {
    const entry = learned.get(text);
    if (!entry) return null;
    const key = englishKeys.get(entry.t);
    if (!key) { gap('no catalogue entry for native template "' + entry.t + '"'); return null; }
    return message(key, entry.a.map(part => nativePart(part.trim(), false)));
  }
  // Each gap once, in DovahHub.log: native English the catalogue doesn't have shows in English.
  const gaps = new Set();
  function gap(line) {
    if (gaps.has(line) || gaps.size >= 300) return;
    gaps.add(line);
    const log = '[i18n] ' + line;
    try { console.warn(log); } catch (error) { /* no console */ }
    if (typeof window.dovahhubLog === 'function') window.dovahhubLog(log);
  }
  function native(value) {
    if (value == null || value instanceof Message || typeof value !== 'string') return value;
    const text = value.trim();
    if (!text) return value;
    const found = lookupNative(text);
    if (found) found.original = value;
    else if (language !== 'en' && /[A-Za-z]{2,}\s+[A-Za-z]{2,}/.test(text)) gap('no translation for native text "' + text.slice(0, 200) + '" (' + language + ')');
    return found || value;
  }
  function lookupNative(text) {
    const key = englishKeys.get(text);
    if (key) return message(key);
    const keyed = fromLearned(text);
    if (keyed) return keyed;
    // Text native sent before it said how it was built (records kept in the save): matched by its words.
    const date = nativeDate(text) || nativeClock(text) || nativeDateTime(text);
    if (date) return date;
    if (!templates) compileTemplates();
    for (const t of templates) {
      const m = t.re.exec(text);
      if (!m) continue;
      const values = [];
      t.order.forEach((n, i) => { values[n] = nativePart(m[i + 1], t.lists.has(n)); });
      return message(t.key, values);
    }
    return null;
  }
  // A part of a native sentence: a known phrase, a date, a milestone with its tier ("Wanderer II") or a
  // list of places ("A, B and 2 more places"). Anything else is a name or record and stays as it is.
  function nativePart(text, isList) {
    const key = englishKeys.get(text);
    if (key) return message(key);
    const keyed = fromLearned(text);
    if (keyed) return keyed;
    const date = nativeDate(text) || nativeClock(text) || nativeDateTime(text);
    if (date) return date;
    const tier = /^(.+) (I|II|III|IV|V)$/.exec(text);
    if (tier && englishKeys.has(tier[1])) return join([message(englishKeys.get(tier[1])), ' ' + tier[2]]);
    const list = /^(.+?)((?:, .+?)*) and (?:(\d+) more places?|(.+))$/.exec(text);
    if (isList && list) {
      const items = [list[1]].concat(list[2] ? list[2].slice(2).split(', ') : []);
      if (list[4] !== undefined) items.push(list[4]);
      const head = items.slice(0, -1).join(', ');
      if (list[3] !== undefined) return phrase(list[3] === '1' ? '{0} and {1} more place' : '{0} and {1} more places', [items.join(', '), list[3]]);
      return phrase('{0} and {1}', [head, items[items.length - 1]]);
    }
    return text;
  }
  function setText(element, value) {
    if (!element) return '';
    // Only explicit messages are translated. Game/mod/user strings stay untouched.
    bindings.delete(element);
    element.removeAttribute && element.removeAttribute('data-i18n');
    const text = value instanceof Message ? render(value) : value == null ? '' : String(value);
    element.textContent = text;
    // An empty translation still leaves a text node, so a later language change has one to update.
    if (element.nodeType === 1 && !element.firstChild) element.appendChild(document.createTextNode(''));
    if (value instanceof Message) bindings.set(element.nodeType === 1 ? element.firstChild : element, { message: value, last: text });
    scheduleCleanup();
    return text;
  }
  function textNode(value) {
    const node = document.createTextNode('');
    setText(node, value);
    return node;
  }
  function setHTML(element, value) {
    bindings.delete(element);
    element.removeAttribute('data-i18n');
    element.innerHTML = value;
    applyStatic(element);
    scheduleCleanup();
    return value;
  }
  function setAttribute(element, name, value) {
    element.removeAttribute('data-i18n-' + name);
    const attributes = attributeBindings.get(element) || new Map();
    attributes.delete(name);
    const text = value instanceof Message ? render(value) : String(value);
    element.setAttribute(name, text);
    if (value instanceof Message) attributes.set(name, { message: value, last: text });
    if (attributes.size) attributeBindings.set(element, attributes);
    scheduleCleanup();
    return text;
  }
  function applyStatic(root) {
    root.querySelectorAll('[data-i18n]').forEach(element => {
      const key = element.getAttribute('data-i18n');
      if (Object.prototype.hasOwnProperty.call(catalog.source, key)) setText(element, message(key));
    });
    for (const attr of ['aria-label', 'title', 'placeholder']) {
      root.querySelectorAll('[data-i18n-' + attr + ']').forEach(element => {
        const key = element.getAttribute('data-i18n-' + attr);
        if (Object.prototype.hasOwnProperty.call(catalog.source, key)) setAttribute(element, attr, message(key));
      });
    }
  }
  let pending = Promise.resolve();
  let request = 0;
  // Applies at once when the language is already loaded; otherwise once its script arrives (the
  // latest choice wins, and a script that can't load leaves English). ready() waits for it.
  function setLanguage(code, save) {
    const wanted = known(code) ? code : 'en';
    const mine = ++request;
    if (wanted === 'en' || catalog.locales[wanted]) {
      applyLanguage(wanted, save);
      pending = Promise.resolve();
      return pending;
    }
    pending = loadLanguage(wanted).then(loaded => {
      if (mine !== request) return;
      if (!loaded) console.warn('DovahHub: ' + scriptFor(wanted) + ' could not be loaded; showing English');
      applyLanguage(loaded ? wanted : 'en', save && loaded);
    });
    return pending;
  }
  function applyLanguage(code, save) {
    language = code;
    document.documentElement.lang = language;
    document.documentElement.dataset.language = language;
    try { localStorage.setItem('dovahhub.language', language); } catch (error) { /* no storage */ }
    applyStatic(document);
    bindings.forEach((binding, element) => {
      if (!element.isConnected || element.textContent !== binding.last) { bindings.delete(element); return; }
      binding.last = render(binding.message);
      element.textContent = binding.last;
    });
    attributeBindings.forEach((attributes, element) => {
      if (!element.isConnected) { attributeBindings.delete(element); return; }
      attributes.forEach((binding, name) => {
        if (element.getAttribute(name) !== binding.last) { attributes.delete(name); return; }
        binding.last = render(binding.message);
        element.setAttribute(name, binding.last);
      });
    });
    const picker = document.getElementById('setting-language');
    if (picker) picker.value = language;
    if (save && typeof window.dovahhubSetLanguage === 'function') window.dovahhubSetLanguage(JSON.stringify({ language: language }));
    window.dispatchEvent(new CustomEvent('dovahhubLanguageChanged', { detail: { language: language } }));
  }
  window.DovahHubI18n = { message: message, count: count, ui: ui, phrase: phrase, join: join, result: result, native: native, learn: learn, setText: setText, textNode: textNode, setHTML: setHTML, setAttribute: setAttribute,
    setLanguage: setLanguage, ready: () => pending, languages: languages, getLanguage: () => language, applyStatic: applyStatic };
  document.documentElement.lang = language;
  document.documentElement.dataset.language = language;
  document.addEventListener('DOMContentLoaded', function () {
    const picker = document.getElementById('setting-language');
    if (picker) {
      picker.replaceChildren();
      languages.forEach(row => { const option = document.createElement('option'); option.value = row[0]; option.textContent = row[1]; picker.appendChild(option); });
      picker.addEventListener('change', () => setLanguage(picker.value, true));
    }
    setLanguage(language, false);
  });
}());
