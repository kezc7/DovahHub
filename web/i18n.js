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
    toJSON() { return this.parts ? this.parts.map(value => value instanceof Message ? value.toJSON() : String(value == null ? '' : value)).join('') : format(catalog.source[this.key] || this.key, this.values, true); }
  }
  function format(text, values, english) {
    return String(text).replace(/\{(\d+)\}/g, (_, index) => {
      const value = values[Number(index)];
      return value === undefined || value === null ? '' : value instanceof Message && english ? value.toJSON() : String(value);
    });
  }
  function render(message) {
    if (message.parts) return message.parts.map(value => value instanceof Message ? render(value) : String(value == null ? '' : value)).join('');
    const translated = language !== 'en' && catalog.locales[language] && catalog.locales[language][message.key];
    return format(translated || catalog.source[message.key] || message.key, message.values);
  }
  function message(key, values) { return new Message(key, values); }
  const englishKeys = new Map(Object.entries(catalog.source).map(([key, value]) => [value, key]));
  // Use only for interface labels and result messages, never game records or user names.
  function ui(value) {
    if (value instanceof Message) return value;
    const key = englishKeys.get(value);
    return key ? message(key) : value;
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
    const exact = ui(value);
    if (exact !== value || value instanceof Message || typeof value !== 'string') return exact;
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
    return value;
  }
  function setText(element, value) {
    if (!element) return '';
    // Only explicit messages are translated. Game/mod/user strings stay untouched.
    bindings.delete(element);
    element.removeAttribute && element.removeAttribute('data-i18n');
    const text = value instanceof Message ? render(value) : value == null ? '' : String(value);
    element.textContent = text;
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
  function setLanguage(code, save) {
    language = known(code) ? code : 'en';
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
  window.DovahHubI18n = { message: message, ui: ui, phrase: phrase, join: join, result: result, setText: setText, textNode: textNode, setHTML: setHTML, setAttribute: setAttribute,
    setLanguage: setLanguage, languages: languages, getLanguage: () => language, applyStatic: applyStatic };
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
