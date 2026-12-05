// node tests/translation-coverage.cjs [--list] [--json out.json]
// DHUB-56: every piece of interface text reaches every language.
//  1. Catalogues: no missing message, no broken placeholder, no translation left identical to English
//     (names, numbers and true loanwords excepted) and no English words left inside a translation.
//  2. Page sources: no English shown on the page without the catalogue: static HTML text and
//     title/placeholder/aria-label/alt attributes, and string literals the page's scripts show
//     (textContent, setText, el(), append, titles, placeholders, confirmations).
//  3. Native sources: no English the plugin sends to the page or shows as a notification unless the
//     page translates it (it is in the catalogue and the page passes it through DovahHubI18n.ui/result).
// Exits non-zero on any finding. --list prints every finding; --json writes the counts per language.
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const root = path.join(__dirname, '..');
const read = file => require('./lib/source.cjs').readSource(path.join(root, file));
const LANGS = ['fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko'];
const CJK = new Set(['zh-CN', 'ja', 'ko']);
const en = JSON.parse(read('web/locales/en.json'));
const allow = JSON.parse(read('tests/translation-allow.json'));
const findings = [];
const add = (kind, where, text, lang) => findings.push({ kind, where, text, lang: lang || '*' });

// ---- 1. catalogues ----
const placeholders = value => (value.match(/\{\d+\}/g) || []).sort().join(',');
// Text that is the same in every language: names, numbers, symbols, and words the game itself keeps.
const universal = (value, lang) => {
  const loan = loanwordsFor(lang);
  const bare = value.replace(/\{\d+\}/g, '').replace(/[\s\d.,:;!?()\[\]%+\-–—/·•|×#&'"“”‘’…<>=*_]+/g, ' ').trim();
  if (!bare || !/[A-Za-z]{2,}/.test(bare)) return true;
  return allow.names.includes(value.trim()) || bare.split(/\s+/).every(word => allow.names.includes(word) || loan.has(word));
};
// English words a translation should not keep (whole words, any case). Words several of the languages
// share with English (menu, portrait, mode, radio, ...) are not listed.
const ENGLISH = new Set(('the and your you with this that from have has not are will when what which there their they them ' +
  'these those would could should been into only also than then here where while after before about other every each some ' +
  'none nothing something someone anyone show hide choose select change save load remove add settings button click press ' +
  'game player items item people follower followers companion companions open close yes off loading ready please ' +
  'cannot can\'t don\'t isn\'t won\'t doesn\'t today yesterday days day hours hour found named name unknown ' +
  'travel travelling together moments moment quests gifts gift first last again still more less many all any ' +
  'clear reset back next previous new old left right top bottom shown hidden none why how who whose own').split(/\s+/));
const loanwordsFor = lang => new Set([...(allow.loanwords['*'] || []), ...(allow.loanwords[lang] || [])]);
function englishInside(value, lang) {
  const loan = loanwordsFor(lang);
  // Names of several words (mods, file paths, places) are taken out whole first; words are whole
  // words in any script, so "Frühere" is not "here".
  let text = value.replace(/\{\d+\}/g, ' ');
  for (const name of allow.names.filter(n => /[\s.\\/]/.test(n)).sort((a, b) => b.length - a.length)) text = text.split(name).join(' ');
  const words = (text.match(/[\p{L}][\p{L}'’]*/gu) || []).filter(w => /^[A-Za-z'’]+$/.test(w));
  if (CJK.has(lang)) {
    // Any Latin word of three or more letters that is not a name or a kept term.
    return words.filter(w => w.length >= 3 && !allow.names.includes(w) && !loan.has(w) && !loan.has(w.toLowerCase()));
  }
  return words.filter(w => ENGLISH.has(w.toLowerCase()) && !allow.names.includes(w) && !loan.has(w) && !loan.has(w.toLowerCase()));
}
const catalogueCounts = {};
for (const lang of LANGS) {
  const t = JSON.parse(read('web/locales/' + lang + '.json'));
  const counts = catalogueCounts[lang] = { missing: 0, placeholder: 0, identical: 0, english: 0 };
  const ok = new Set(allow.identical[lang] || []);
  for (const [key, english] of Object.entries(en)) {
    const value = t[key];
    if (typeof value !== 'string' || !value.trim()) { counts.missing++; add('missing', key, english, lang); continue; }
    if (placeholders(value) !== placeholders(english)) { counts.placeholder++; add('placeholder', key, value, lang); }
    if (value === english) {
      if (!universal(english, lang) && !ok.has(key)) { counts.identical++; add('identical', key, english, lang); }
      continue;
    }
    const left = englishInside(value, lang);
    if (left.length && !ok.has(key)) { counts.english++; add('english', key, value + '  [' + left.join(', ') + ']', lang); }
  }
}

// ---- 2. page sources ----
const englishSet = new Set(Object.values(en));
// A small tokenizer: strings, templates, comments, regex literals, identifiers and punctuation, enough
// to know which call or assignment a string literal belongs to.
function tokenize(source) {
  const tokens = [];
  let i = 0, line = 1;
  const push = (type, value, extra) => tokens.push(Object.assign({ type, value, line }, extra));
  const regexAllowed = () => {
    for (let k = tokens.length - 1; k >= 0; --k) {
      const t = tokens[k];
      if (t.type === 'punct') return !/^[)\]}]$/.test(t.value);
      if (t.type === 'name') return /^(return|typeof|case|in|of|new|delete|void|throw|else|do|yield|await)$/.test(t.value);
      return false;
    }
    return true;
  };
  function readString(quote) {
    let out = '', j = i + 1;
    while (j < source.length && source[j] !== quote) {
      if (source[j] === '\\') {
        const n = source[j + 1];
        if (n === 'u') { out += String.fromCharCode(parseInt(source.substr(j + 2, 4), 16)); j += 6; continue; }
        out += n === 'n' ? '\n' : n === 't' ? '\t' : n; j += 2; continue;
      }
      if (source[j] === '\n') line++;
      out += source[j++];
    }
    i = j + 1;
    return out;
  }
  function readTemplate() {
    let out = '', j = i + 1, n = 0;
    while (j < source.length && source[j] !== '`') {
      if (source[j] === '\\') { out += source[j + 1]; j += 2; continue; }
      if (source[j] === '$' && source[j + 1] === '{') {
        // Skip the expression, minding nested strings and braces.
        let depth = 1; j += 2;
        while (j < source.length && depth) {
          const c = source[j];
          if (c === '{') depth++;
          else if (c === '}') depth--;
          else if (c === '\'' || c === '"' || c === '`') { const q = c; j++; while (j < source.length && source[j] !== q) { if (source[j] === '\\') j++; j++; } }
          j++;
        }
        out += '{' + (n++) + '}';
        continue;
      }
      if (source[j] === '\n') line++;
      out += source[j++];
    }
    i = j + 1;
    return out;
  }
  while (i < source.length) {
    const c = source[i];
    if (c === '\n') { line++; i++; continue; }
    if (/\s/.test(c)) { i++; continue; }
    if (c === '/' && source[i + 1] === '/') { while (i < source.length && source[i] !== '\n') i++; continue; }
    if (c === '/' && source[i + 1] === '*') { const end = source.indexOf('*/', i + 2); for (let k = i; k < end; k++) if (source[k] === '\n') line++; i = end + 2; continue; }
    if (c === '\'' || c === '"') { const at = line; const v = readString(c); tokens.push({ type: 'string', value: v, line: at }); continue; }
    if (c === '`') { const at = line; const v = readTemplate(); tokens.push({ type: 'string', value: v, line: at, template: true }); continue; }
    if (c === '/' && regexAllowed()) {
      let j = i + 1, cls = false;
      while (j < source.length) { const d = source[j]; if (d === '\\') { j += 2; continue; } if (d === '[') cls = true; else if (d === ']') cls = false; else if (d === '/' && !cls) break; else if (d === '\n') break; j++; }
      j++; while (/[a-z]/.test(source[j] || '')) j++;
      push('regex', source.slice(i, j)); i = j; continue;
    }
    if (/[A-Za-z_$]/.test(c)) { let j = i; while (/[\w$]/.test(source[j] || '')) j++; push('name', source.slice(i, j)); i = j; continue; }
    if (/\d/.test(c)) { let j = i; while (/[\w.]/.test(source[j] || '')) j++; push('number', source.slice(i, j)); i = j; continue; }
    const three = source.substr(i, 3), two = source.substr(i, 2);
    if (['===', '!==', '...', '>>>', '**='].includes(three)) { push('punct', three); i += 3; continue; }
    if (['==', '!=', '<=', '>=', '&&', '||', '??', '=>', '+=', '-=', '++', '--', '?.'].includes(two)) { push('punct', two); i += 2; continue; }
    push('punct', c); i++;
  }
  return tokens;
}

// Is this text prose a person reads (as opposed to an id, class, selector, event or key)?
function prose(text) {
  const t = text.trim();
  if (!/[A-Za-z]{2,}/.test(t)) return false;
  if (/^(?:https?:|mod:|data:|art\/|fonts\/|translations\/|modules\/|#|\.|\[|<\/?[a-z])/i.test(t)) return false;
  if (/^[a-z0-9_$.:-]+$/.test(t)) return false;                     // ids, classes, events, keys
  if (/^[A-Za-z_$][\w$]*$/.test(t) && /[a-z][A-Z]|_/.test(t)) return false;  // camelCase / snake_case identifiers
  if (/^s_[0-9a-f]{12}$/.test(t) || t === 'use strict') return false;
  if (/[{};]\s*$/.test(t) && /:/.test(t)) return false;             // CSS
  if (/^[\w-]+(?:\s+[\w-]+)*$/.test(t) && t === t.toLowerCase() && !/\s/.test(t)) return false;
  if (/^(?:[a-z][\w-]*\s+)+[a-z][\w-]*$/.test(t) && /-/.test(t)) return false;  // class lists
  if (/^(?:[a-z-]+\s*)+$/.test(t) && !/\s[a-z]{3,}\s/.test(' ' + t + ' ') ) return false;
  return /[A-Z][a-z]{2,}|[a-z]{2,}\s+[a-z]{2,}/.test(t);
}
// Calls whose string arguments are never shown as text (or are already the catalogue).
// DHUB-194: an overlay's name (DovahHubOverlays) is for its stack, never shown.
const QUIET = /^(?:DovahHubI18n\.(?:message|phrase|ui|result|join|native|setLanguage)|P|N|console\.\w+|pageLog|logLine|JSON\.(?:stringify|parse)|document\.(?:querySelector|querySelectorAll|getElementById|createElement|createElementNS|createTextNode)|\w+\.(?:querySelector|querySelectorAll|getElementById|closest|matches|addEventListener|removeEventListener|dispatchEvent|getAttribute|removeAttribute|hasAttribute|toggleAttribute|startsWith|endsWith|includes|indexOf|split|replace|replaceAll|match|test|localeCompare|getItem|setItem|removeItem|get|has|delete|add|remove|toggle|contains|getPropertyValue|setProperty|postMessage)|CustomEvent|Event|RegExp|Error|TypeError|fetch|require|define|setTimeout|setInterval|Number|parseInt|parseFloat|Symbol|Promise|URL|Intl\.\w+|window\.dovahhub\w*|dovahhub\w*|window\.DovahHubOverlays\.\w+|call|wardrobeCall|send\w*|request\w*|ask\w*|post\w*)$/;
// Calls whose string arguments are shown: the page's own text helpers.
const SHOWN = /^(?:DovahHubI18n\.(?:setText|textNode|setAttribute|setHTML)|el|text|textNode|append|prepend|appendChild|replaceChildren|after|before|insertAdjacentText|alert|confirm|interactionRow|row|fact|note|message|showPortraitMessage|status|setStatus|showStatus|toast|notify|empty|emptyState|label|option|button|chip|tag|heading|kicker|line|title|hint|warn|failure|explain|showMessage|setMessage|addOption|makeOption|optionFor|stat|statBox)$/i;
function calleeBefore(tokens, k) {
  // tokens[k] is '('; read back a dotted name.
  let j = k - 1, parts = [];
  while (j >= 0 && tokens[j].type === 'name') {
    parts.unshift(tokens[j].value);
    if (j > 0 && (tokens[j - 1].value === '.' || tokens[j - 1].value === '?.')) j -= 2; else break;
  }
  return parts.join('.');
}
function scanScript(source, file, lineOffset) {
  const tokens = tokenize(source);
  const stack = [];  // { callee, open }
  for (let k = 0; k < tokens.length; ++k) {
    const t = tokens[k];
    if (t.type === 'punct') {
      if (t.value === '(' || t.value === '[' || t.value === '{') stack.push({ callee: t.value === '(' ? calleeBefore(tokens, k) : t.value, k });
      else if (t.value === ')' || t.value === ']' || t.value === '}') stack.pop();
      continue;
    }
    // Catalogue lookups by English text (DovahHubI18n.phrase / ui, or the local P): the text must be in
    // the catalogue, or the page shows English. Keys (DovahHubI18n.message) must exist.
    if (t.type === 'string' && (tokens[k - 1] || {}).value === '(') {
      const callee = calleeBefore(tokens, k - 1);
      if (/^(?:DovahHubI18n\.(?:phrase|ui)|P)$/.test(callee) && /[A-Za-z]/.test(t.value) && !englishSet.has(t.value)) add('phrase', file + ':' + (t.line + lineOffset), t.value);
      if (callee === 'DovahHubI18n.message' && /^s_[0-9a-f]{12}$/.test(t.value) && !(t.value in en)) add('key', file + ':' + (t.line + lineOffset), t.value);
    }
    if (t.type !== 'string' || !prose(t.value)) continue;
    const prev = tokens[k - 1] || {}, next = tokens[k + 1] || {};
    // Comparisons, object keys, member access and switch cases are not shown.
    if (['===', '!==', '==', '!=', 'case', 'in'].includes(prev.value) || ['===', '!==', '==', '!=', 'in'].includes(next.value)) continue;
    if (next.value === ':' && (prev.value === '{' || prev.value === ',')) continue;
    if (prev.value === '[' && next.value === ']') continue;
    const callees = stack.filter(s => s.callee && !'([{'.includes(s.callee)).map(s => s.callee);
    const inner = stack.length ? stack[stack.length - 1].callee : '';
    if (callees.some(c => QUIET.test(c))) continue;
    // An assignment target: x.textContent = '...', x.title = '...', x.placeholder = '...'.
    let assigned = '';
    for (let j = k - 1; j >= 0 && j > k - 12; --j) {
      const u = tokens[j];
      if (u.value === ';' || u.value === '{' || u.value === '}' || u.value === ',') break;
      if (u.value === '=' && tokens[j - 1] && tokens[j - 1].type === 'name') { assigned = tokens[j - 1].value; break; }
    }
    const shownCall = callees.some(c => SHOWN.test(c.split('.').pop()) || SHOWN.test(c));
    // A sentence kept in a variable is text waiting to be shown.
    const shownAssign = /^(?:textContent|innerText|title|placeholder|alt|label|text|value)$/.test(assigned) ||
      !!assigned && (t.value.trim().match(/[A-Za-z]+/g) || []).length >= 3 && /[a-z]/.test(t.value);
    // Arrays and objects of labels the page later shows ([['Days together', n], ...]) count too:
    // anything inside [] or {} whose value is prose and is not a key or comparison.
    const inLiteral = inner === '[' || inner === '{';
    if (shownCall || shownAssign || inLiteral) {
      const where = file + ':' + (t.line + lineOffset);
      // DHUB-195: a section moved out of index.html keeps the allowances it had there.
      const asPage = require('./lib/source.cjs').MOVED_PAGE.includes(file) ? 'web/index.html' : file;
      const allowed = list => (list[file] || []).includes(t.value) || (list[asPage] || []).includes(t.value);
      if (!allowed(allow.source) && !allowed(allow.shownByLookup)) add('page', where, t.value);
    }
  }
}
// Static HTML: text outside any data-i18n element, and user-facing attributes without a binding.
function scanHtml(html, file) {
  const lineAt = index => html.slice(0, index).split('\n').length;
  // Inline scripts are scanned as scripts.
  html.replace(/<script\b[^>]*>([\s\S]*?)<\/script>/g, (whole, body, at) => {
    if (body.trim()) scanScript(body, file, lineAt(at + whole.indexOf(body)) - 1);
    return whole;
  });
  const markup = html.replace(/<script\b[\s\S]*?<\/script>|<style\b[\s\S]*?<\/style>|<!--[\s\S]*?-->/g, m => m.replace(/[^\n]/g, ' '));
  const open = [];
  const re = /<(\/?)([a-zA-Z][\w-]*)([^>]*)>|([^<]+)/g;
  let m;
  const VOID = /^(?:area|base|br|col|embed|hr|img|input|link|meta|source|track|wbr|use|path|circle|rect|polygon|line|stop)$/i;
  while ((m = re.exec(markup))) {
    if (m[4] !== undefined) {
      const text = m[4].replace(/&[a-z]+;|&#\d+;/g, ' ').trim();
      // The version mark ("DovahHub v1.2.3-beta") is a name.
      if (text && /[A-Za-z]{2,}/.test(text) && !/^DovahHub v\d/.test(text) && !open.some(e => e.i18n) && !open.some(e => /^(?:svg|symbol|title|option|code|kbd)$/i.test(e.tag))) {
        if (!allow.names.includes(text) && !(allow.source[file] || []).includes(text)) add('html', file + ':' + lineAt(m.index), text);
      }
      continue;
    }
    const [, close, tag, attrs] = m;
    if (close) { for (let j = open.length - 1; j >= 0; --j) if (open[j].tag === tag) { open.length = j; break; } continue; }
    for (const attr of ['title', 'placeholder', 'aria-label', 'alt']) {
      const a = new RegExp('\\s' + attr + '="([^"]*)"').exec(attrs);
      if (a && /[A-Za-z]{2,}/.test(a[1]) && !new RegExp('data-i18n-' + attr + '=').test(attrs) && !allow.names.includes(a[1]) && !(allow.source[file] || []).includes(a[1])) {
        add('html', file + ':' + lineAt(m.index) + ' [' + attr + ']', a[1]);
      }
    }
    if (!VOID.test(tag) && !/\/\s*$/.test(attrs)) open.push({ tag, i18n: /\sdata-i18n="/.test(attrs) });
  }
}
// Ids shown through a lookup (DovahHubI18n.ui, P(variable)) are only translated when the catalogue has them.
for (const [file, list] of Object.entries(allow.shownByLookup)) for (const text of list) if (!englishSet.has(text)) add('phrase', file + ' (shown by lookup)', text);
const webFiles = fs.readdirSync(path.join(root, 'web')).filter(f => f.endsWith('.js') && f !== 'i18n.js');
for (const f of webFiles) scanScript(read('web/' + f), 'web/' + f, 0);
scanHtml(read('web/index.html'), 'web/index.html');

// ---- 3. native sources ----
// String literals with prose in the plugin, other than logs, errors, ids and file names. Each must be in
// the catalogue (the page translates it on arrival) or listed with why it never reaches a player.
const englishValues = new Set(Object.values(en));
const templateValues = Object.values(en).filter(v => /\{\d+\}/.test(v));
// Calls whose text is never shown (logs, exceptions, asserts), blanked out with their lines kept.
function withoutQuietCalls(source) {
  const chars = source.split('');
  // Also DovahHub's own log and diagnostic helpers, and the module API's refusal reasons.
  const re = /\b(?:logger::\w+|SKSE::log::\w+|spdlog::\w+|GameThread::Note|throw\s+[\w:]+|static_assert|std::runtime_error|std::invalid_argument|std::logic_error|log|Log|fail|Fail|LogPlayerExtraLock|Send\w*Snapshot|ResetLootHistory|CloseMcmMod|differ)\s*\(/g;
  let m;
  while ((m = re.exec(source))) {
    let j = m.index + m[0].length, depth = 1;
    while (j < source.length && depth) {
      const c = source[j];
      if (c === '"') { j++; while (j < source.length && source[j] !== '"') { if (source[j] === '\\') j++; j++; } }
      else if (c === '(') depth++;
      else if (c === ')') depth--;
      j++;
    }
    for (let k = m.index; k < j; k++) if (chars[k] !== '\n') chars[k] = ' ';
  }
  // DHUB-191: Boundary::Run and Boundary::Value name their place for the log only; just that first string is blanked, so
  // the body after it is still checked.
  // DHUB-192: a save step's part and description (hub/Lifecycle.inc's add) are for the log too.
  // DHUB-193: and a timer call's LogName.
  const label = /\b(?:Boundary::(?:Run|Value)|add|LogName)\(\s*"(?:[^"\\]|\\.)*"(?:\s*,\s*"(?:[^"\\]|\\.)*")?/g;
  while ((m = label.exec(source))) {
    if (/^add\(/.test(m[0]) && !/Phase::/.test(source.slice(m.index, m.index + m[0].length + 40))) continue;
    for (const s of m[0].matchAll(/"(?:[^"\\]|\\.)*"/g)) {
      const open = m.index + s.index;
      for (let k = open + 1; k < open + s[0].length - 1; k++) chars[k] = ' ';
    }
  }
  return chars.join('');
}
function cppStrings(source) {
  const out = [];
  const lines = withoutQuietCalls(source).split('\n');
  lines.forEach((text, n) => {
    if (/^\s*(?:\/\/|#include|#pragma)/.test(text)) return;
    if (/\b(?:logger::\w+|log::\w+|SKSE::log|throw|static_assert|REL::|LookupByEditorID|GetFormEditorID|std::runtime_error|std::invalid_argument|std::filesystem|fopen|ReadRecord|OpenRecord)\b/.test(text)) return;
    const re = /(?:u8)?"((?:[^"\\]|\\.)*)"/g;
    let m;
    while ((m = re.exec(text))) {
      const value = m[1].replace(/\\n/g, '\n').replace(/\\"/g, '"').replace(/\\\\/g, '\\');
      out.push({ value, line: n + 1, context: text.trim() });
    }
  });
  return out;
}
// DHUB-205: RuntimeGate.h's line goes only to DovahHub.log, before SKSE::Init, on a game version DovahHub won't run on.
const nativeFiles = fs.readdirSync(path.join(root, 'src')).filter(f => /\.(?:cpp|h)$/.test(f) && f !== 'RuntimeGate.h');
for (const f of nativeFiles) {
  for (const s of cppStrings(read('src/' + f))) {
    // Words joined to other text with + are part of a sentence being built, however short (" reached ").
    const q = '"' + s.value.replace(/\\/g, '\\\\').replace(/"/g, '\\"') + '"', qa = s.context.indexOf(q);
    // A single word counts too (" reached ", std::string("Discovered ") + name): an id has no spaces round it.
    const joined = qa >= 0 && (/\+\s*$/.test(s.context.slice(0, qa)) || /^\s*\)?\s*\+/.test(s.context.slice(qa + q.length))) &&
      /[A-Za-z]{2,}/.test(s.value) && !/^[\w.-]+:?$/.test(s.value) && !/^window\.|[\\/"{}[\]<>=]/.test(s.value.trim());
    if (!joined && (!prose(s.value) || !/\s/.test(s.value.trim()) && !/^[A-Z][a-z]{2,}$/.test(s.value.trim()))) continue;
    if (allow.names.includes(s.value.trim())) continue;
    // A string after a // comment is part of the comment.
    const comment = s.context.indexOf('//');
    if (comment >= 0 && comment < s.context.indexOf('"' + s.value.slice(0, 8))) continue;
    // std::format's {} fields are the catalogue's {0}, {1}, ...
    let field = 0;
    s.raw = s.value;
    s.value = s.value.replace(/\{(?::[^}]*)?\}/g, () => '{' + field++ + '}');
    // JSON field names, ini keys and script calls are not text.
    if (/^[A-Za-z]+$/.test(s.value) && /"\s*[,:\]]|\["|\{ *"/.test(s.context.slice(s.context.indexOf('"' + s.value + '"') + s.value.length + 1, s.context.indexOf('"' + s.value + '"') + s.value.length + 4))) continue;
    // A sentence built from parts goes through Ui("template", parts...), and its template must be the
    // catalogue's own English: native says how it built the text, so the page never guesses.
    const call = s.context.indexOf('"' + s.raw.slice(0, 12));
    if (call >= 0 && /\bUi\(\s*$/.test(s.context.slice(0, call))) {
      if (!englishValues.has(s.raw)) add('native-key', 'src/' + f + ':' + s.line, s.raw);
      continue;
    }
    // std::format("Charged to {:.0f}%.", ...) builds a sentence too: it must say how, through Ui().
    const built = s.raw !== s.value && /[A-Za-z]{2,}/.test(s.value.replace(/\{\d+\}/g, ''));
    if (!built && englishValues.has(s.value.trim())) continue;
    // Not text: comparisons and lookups, file and plugin names, path parts, scripts, ini comments,
    // engine node names and the module API's own error replies.
    const quoted = '"' + s.raw.replace(/\\/g, '\\\\').replace(/"/g, '\\"') + '"';
    const at = s.context.indexOf(quoted), before = at >= 0 ? s.context.slice(0, at) : '', after = at >= 0 ? s.context.slice(at + quoted.length) : '';
    if (/(?:==|!=)\s*(?:std::string_view\()?$/.test(before.trimEnd()) || /^\)?\s*(?:==|!=)/.test(after.trimStart())) continue;
    if (/(?:\.(?:find|rfind|starts_with|ends_with|contains|compare|value)|strstr|strcmp|_stricmp|LookupModByName|LookupByEditorID|BSFixedString|GetSetting|GameSettingString|RunScript|ExecuteJavaScript)\s*\([^"]*$/.test(before)) continue;
    if (/\/\s*$/.test(before.trimEnd()) || /^\s*\//.test(after)) continue;
    if (/\.(?:esm|esp|esl|dll|ini|json|log|png|jpe?g|nif|dds|txt|md)$/i.test(s.value.trim()) || /^(?:window\.|; )|&& window\./.test(s.value.trim())) continue;
    if (/^\s*<</.test(s.context) || /"error"\s*[,\]]\s*(?:=\s*)?$/.test(before.trimEnd()) || /\["error"\]\s*=\s*$/.test(before)) continue;
    // DHUB-195: a section moved out of main.cpp keeps the allowances it had there.
    const asMain = require('./lib/source.cjs').MOVED_UNITS.includes('src/' + f) ? 'main.cpp' : f;
    if ((allow.native[f] || []).includes(s.value) || (allow.native[asMain] || []).includes(s.value)) continue;
    add('native', 'src/' + f + ':' + s.line, s.value);
  }
}

// Keyed text reaches the page: the view wrapper sends what Ui() recorded ahead of every script, and the
// page learns it before matching by words.
if (!/ExecuteJavaScript[\s\S]{0,400}UiText::TakeScript\(\)/.test(read('src/WebAccess.cpp'))) add('native-key', 'src/WebAccess.cpp', 'the page script wrapper must send UiText::TakeScript() first');
if (!/learn: learn/.test(read('web/i18n.js')) || !/const keyed = fromLearned\(text\);\s*if \(keyed\) return keyed;\s*\/\/ Text native sent before/.test(read('web/i18n.js'))) add('native-key', 'web/i18n.js', 'native() must look up keyed text before matching words');

// ---- report ----
const byLang = {};
for (const lang of LANGS) byLang[lang] = Object.assign({}, catalogueCounts[lang]);
const shared = { page: 0, html: 0, native: 0, 'native-key': 0, phrase: 0, key: 0 };
for (const f of findings) if (f.lang === '*') shared[f.kind]++;
const total = findings.length;
if (process.argv.includes('--list')) for (const f of findings) console.log([f.kind, f.lang, f.where, JSON.stringify(f.text)].join('\t'));
const jsonAt = process.argv.indexOf('--json');
if (jsonAt > 0) fs.writeFileSync(process.argv[jsonAt + 1], JSON.stringify({ perLanguage: byLang, shared }, null, 2));
console.log('catalogue (missing/placeholder/identical/english): ' + LANGS.map(l => l + ' ' + Object.values(byLang[l]).join('/')).join('  '));
console.log('text outside the catalogue (every language): page scripts ' + shared.page + ', page markup ' + shared.html + ', native ' + shared.native + ', Ui templates not in the catalogue ' + shared['native-key'] +', phrases not in the catalogue ' + shared.phrase + ', unknown keys ' + shared.key);
if (total) { console.log('FAIL translation coverage: ' + total + ' findings (run with --list)'); process.exit(1); }
console.log('PASS translation coverage: ' + Object.keys(en).length + ' messages in ' + LANGS.length + ' languages, no text outside the catalogue');
