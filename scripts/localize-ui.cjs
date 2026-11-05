// Builds the explicit UI bindings and English catalog. Requires acorn under build/i18n-tools.
// Run once on untranslated sources; --inventory collects without changing the page.
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const acorn = require('../build/i18n-tools/node_modules/acorn');
const catalog = {};
const locations = {};
const inventoryOnly = process.argv.includes('--inventory');
const skip = /^(?:DovahHub(?: v.*)?|SKSE|PrismaUI|Magelight(?: UI)?|OStim|OBody|Wheeler|DovahWheel|Chronicle|MiniPets|English|Fran\u00e7ais|Deutsch|Italiano|Espa\u00f1ol|Polski|T\u00fcrk\u00e7e|LB|RB|LT|RT|LS|RS|ESC|Esc|PNG|JPEG|HTML|CSS|JSON|[A-Z]|F\d+|[0-9., /%+\-]+)$/;
const keyFor = text => 's_' + crypto.createHash('sha1').update(text).digest('hex').slice(0, 12);
function record(text, file) {
  if (typeof text !== 'string' || !/[A-Za-z]/.test(text) || skip.test(text.trim()) || /(?:https?:\/\/|[A-Z]:\\|\.(?:dll|ini|js|css)\b|^#[\w-]+$)/i.test(text)) return null;
  const key = keyFor(text);
  catalog[key] = text;
  (locations[key] ||= new Set()).add(file);
  return key;
}
function walk(node, visit, parent) {
  if (!node || typeof node.type !== 'string') return;
  if (visit(node, parent) === false) return;
  for (const [key, value] of Object.entries(node)) {
    if (key === 'start' || key === 'end') continue;
    if (Array.isArray(value)) value.forEach(child => walk(child, visit, node));
    else if (value && typeof value.type === 'string') walk(value, visit, node);
  }
}
function js(source, file) {
  const ast = acorn.parse(source, { ecmaVersion: 'latest', sourceType: 'script' });
  const edits = [];
  const raw = node => source.slice(node.start, node.end);
  const hasString = node => node.type === 'Literal' && typeof node.value === 'string' ||
    node.type === 'BinaryExpression' && node.operator === '+' && (hasString(node.left) || hasString(node.right));
  function phrase(node) {
    if (!node) return '';
    if (node.type === 'Literal' && typeof node.value === 'string') {
      const key = record(node.value, file);
      return key ? 'DovahHubI18n.message(' + JSON.stringify(key) + ')' : raw(node);
    }
    if (node.type === 'ConditionalExpression') return '(' + raw(node.test) + ' ? ' + phrase(node.consequent) + ' : ' + phrase(node.alternate) + ')';
    if (node.type === 'LogicalExpression') return '(' + raw(node.left) + ' ' + node.operator + ' ' + phrase(node.right) + ')';
    if (node.type === 'TemplateLiteral') {
      let text = '';
      const args = [];
      node.quasis.forEach((part, index) => { text += part.value.cooked; if (index < node.expressions.length) { text += '{' + args.length + '}'; args.push(raw(node.expressions[index])); } });
      const key = record(text, file);
      if (key) return 'DovahHubI18n.message(' + JSON.stringify(key) + ', [' + args.join(', ') + '])';
    }
    if (node.type === 'BinaryExpression' && node.operator === '+') {
      const parts = [];
      const flatten = n => { if (n.type === 'BinaryExpression' && n.operator === '+' && hasString(n)) { flatten(n.left); flatten(n.right); } else parts.push(n); };
      flatten(node);
      // Never change numeric addition with no literal text in the expression.
      if (parts.some(p => p.type === 'Literal' && typeof p.value === 'string' && /[A-Za-z]/.test(p.value))) {
        let text = ''; const args = [];
        for (const part of parts) {
          if (part.type === 'Literal' && typeof part.value === 'string') text += part.value;
          else { text += '{' + args.length + '}'; args.push(phrase(part)); }
        }
        const key = record(text, file);
        if (key) return 'DovahHubI18n.message(' + JSON.stringify(key) + ', [' + args.join(', ') + '])';
      }
    }
    return raw(node);
  }
  // Helpers that put a parameter into textContent can accept a bound UI message.
  const helpers = new Map();
  const functions = [];
  walk(ast, (node, parent) => {
    const name = node.id && node.id.name || parent && parent.type === 'VariableDeclarator' && parent.id.name;
    if (!/Function/.test(node.type) || !name) return;
    functions.push({ node, name });
    const indices = new Set();
    walk(node.body, child => {
      if (child !== node.body && /Function/.test(child.type)) return false;
      if (child.type === 'AssignmentExpression' && child.left.type === 'MemberExpression' && child.left.property.name === 'textContent' && child.right.type === 'Identifier') {
        const index = node.params.findIndex(p => p.name === child.right.name);
        if (index >= 0) indices.add(index);
      }
    });
    if (indices.size) helpers.set(name, indices);
  });
  // Follow labels through wrappers such as button -> el and fact -> el.
  let changed = true;
  while (changed) {
    changed = false;
    for (const { node, name } of functions) {
      const indices = helpers.get(name) || new Set();
      walk(node.body, child => {
        if (child !== node.body && /Function/.test(child.type)) return false;
        const values = [];
        if (child.type === 'AssignmentExpression' && child.left.type === 'MemberExpression' && child.left.property.name === 'textContent') values.push(child.right);
        if (child.type === 'CallExpression' && child.callee.type === 'Identifier' && helpers.has(child.callee.name)) {
          helpers.get(child.callee.name).forEach(index => { if (child.arguments[index]) values.push(child.arguments[index]); });
        }
        for (const value of values) walk(value, part => {
          if (part.type !== 'Identifier') return;
          const index = node.params.findIndex(param => param.name === part.name);
          if (index >= 0 && !indices.has(index)) { indices.add(index); changed = true; }
        });
      });
      if (indices.size) helpers.set(name, indices);
    }
  }
  const labelObjects = new Set();
  walk(ast, node => {
    if (node.type === 'VariableDeclarator' && node.init && node.init.type === 'ObjectExpression' && /labels|roles|titles|statuses|headings|names|days|months/i.test(node.id.name)) labelObjects.add(node.init);
  });
  function markup(text) {
    return text.replace(/>([^<>]+)(?=<|$)/g, (match, value) => {
      const key = record(value, file);
      return key ? '><span data-i18n="' + key + '">' + value + '</span>' : match;
    }).replace(/\s(aria-label|title|placeholder)="([^"]+)"/g, (match, attr, value) => {
      const key = record(value, file);
      return key ? match + ' data-i18n-' + attr + '="' + key + '"' : match;
    });
  }
  function markupExpression(node) {
    if (node.type === 'Literal' && typeof node.value === 'string') return JSON.stringify(markup(node.value));
    if (node.type === 'BinaryExpression' && node.operator === '+') return '(' + markupExpression(node.left) + ' + ' + markupExpression(node.right) + ')';
    if (node.type === 'ConditionalExpression') return '(' + raw(node.test) + ' ? ' + markupExpression(node.consequent) + ' : ' + markupExpression(node.alternate) + ')';
    return raw(node);
  }
  walk(ast, (node, parent) => {
    if (node.type === 'AssignmentExpression' && node.operator === '=' && node.left.type === 'MemberExpression' && node.left.property.name === 'textContent') {
      edits.push({ start: node.start, end: node.end, text: 'DovahHubI18n.setText(' + raw(node.left.object) + ', ' + phrase(node.right) + ')' });
      return false;
    }
    if (node.type === 'AssignmentExpression' && node.operator === '=' && node.left.type === 'MemberExpression' && node.left.property.name === 'innerHTML') {
      edits.push({ start: node.start, end: node.end, text: 'DovahHubI18n.setHTML(' + raw(node.left.object) + ', ' + markupExpression(node.right) + ')' });
      return false;
    }
    if (node.type === 'AssignmentExpression' && node.operator === '=' && node.left.type === 'MemberExpression' && ['title', 'placeholder'].includes(node.left.property.name)) {
      edits.push({ start: node.start, end: node.end, text: 'DovahHubI18n.setAttribute(' + raw(node.left.object) + ', ' + JSON.stringify(node.left.property.name) + ', ' + phrase(node.right) + ')' });
      return false;
    }
    if (node.type === 'CallExpression') {
      const name = node.callee.type === 'Identifier' ? node.callee.name : '';
      const member = node.callee.type === 'MemberExpression' ? node.callee.property.name : '';
      if (member === 'setAttribute' && node.arguments[0] && ['title', 'placeholder', 'aria-label'].includes(node.arguments[0].value) && node.arguments[1]) {
        edits.push({ start: node.start, end: node.end, text: 'DovahHubI18n.setAttribute(' + raw(node.callee.object) + ', ' + raw(node.arguments[0]) + ', ' + phrase(node.arguments[1]) + ')' });
        return false;
      }
      if (member === 'createTextNode' && node.arguments[0]) {
        edits.push({ start: node.start, end: node.end, text: 'DovahHubI18n.textNode(' + phrase(node.arguments[0]) + ')' });
        return false;
      }
      const indices = helpers.get(name);
      if (indices) node.arguments.forEach((argument, index) => {
        if (!indices.has(index)) return;
        const text = phrase(argument);
        if (text !== raw(argument)) edits.push({ start: argument.start, end: argument.end, text });
      });
      if (member === 'append' || member === 'prepend' || member === 'replaceChildren') {
        node.arguments.forEach(argument => {
          const text = phrase(argument);
          if (text !== raw(argument)) edits.push({ start: argument.start, end: argument.end, text: 'DovahHubI18n.textNode(' + text + ')' });
        });
      }
    }
    if (node.type === 'Property' && !node.computed && (['label', 'none', 'hint', 'description', 'note', 'empty', 'title', 'caption', 'unit'].includes(node.key.name || node.key.value) ||
        labelObjects.has(parent) && node.value.type === 'Literal' && typeof node.value.value === 'string' && /^[A-Z][a-z]/.test(node.value.value))) {
      const text = phrase(node.value);
      if (text !== raw(node.value)) { edits.push({ start: node.value.start, end: node.value.end, text }); return false; }
    }
    if (node.type === 'Literal' && typeof node.value === 'string' && /<\/?[a-z][\w:-]*(?:\s|>)/i.test(node.value)) {
      const text = markup(node.value);
      if (text !== node.value) edits.push({ start: node.start, end: node.end, text: JSON.stringify(text) });
    }
  });
  // Nested helper arguments can overlap a containing text assignment. The containing edit wins.
  edits.sort((a, b) => a.start - b.start || b.end - a.end);
  const kept = [];
  for (const edit of edits) if (!kept.length || edit.start >= kept.at(-1).end) kept.push(edit);
  let output = source;
  for (const edit of kept.reverse()) output = output.slice(0, edit.start) + edit.text + output.slice(edit.end);
  return output;
}
function html(source, file) {
  // Preserve scripts while annotating only text authored in the page, never game data.
  const scripts = [];
  source = source.replace(/<script\b[^>]*>[\s\S]*?<\/script>/gi, script => {
    const index = scripts.push(script.replace(/^(<script\b[^>]*>)([\s\S]*)(<\/script>)$/i, (_, open, body, close) => open + (body.trim() ? js(body, file) : body) + close)) - 1;
    return '<!--SCRIPT_' + index + '-->';
  });
  const entities = text => text.replace(/&nbsp;/g, '\u00a0').replace(/&amp;/g, '&').replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&#39;/g, "'").replace(/&ndash;/g, '\u2013').replace(/&mdash;/g, '\u2014');
  // Bind individual text nodes: mixed paragraphs retain their links, emphasis and live counters.
  source = source.replace(/>([^<>]+)</g, (match, text) => {
    if (/^\s*$/.test(text)) return match;
    const value = entities(text.trim());
    const key = record(value, file);
    if (!key) return match;
    return '>' + text.replace(text.trim(), '<span data-i18n="' + key + '">' + text.trim() + '</span>') + '<';
  });
  // Spans are not valid in option/title/textarea; bind those elements instead.
  source = source.replace(/<(option|title|textarea)([^>]*)><span data-i18n="([^"]+)">([\s\S]*?)<\/span><\/\1>/gi,
    (_, tag, attrs, key, text) => '<' + tag + attrs + ' data-i18n="' + key + '">' + text + '</' + tag + '>');
  source = source.replace(/<[a-z][^<>]*>/gi, tag => tag.replace(/\s(aria-label|title|placeholder)="([^"]+)"/gi, (match, attr, value) => {
    const key = record(entities(value), file);
    return key ? match + ' data-i18n-' + attr + '="' + key + '"' : match;
  }));
  return source.replace(/<!--SCRIPT_(\d+)-->/g, (_, index) => scripts[Number(index)]);
}
const files = fs.readdirSync('web').filter(file => file.endsWith('.js') && !['i18n.js', 'translations.js', 'controller.js', 'web-bridge.js'].includes(file));
for (const file of ['index.html', ...files]) {
  const full = path.join('web', file), source = fs.readFileSync(full, 'utf8');
  if (source.includes('DovahHubI18n.message(')) throw new Error('Already bound: ' + full);
  const output = file.endsWith('.html') ? html(source, full) : js(source, full);
  if (!inventoryOnly) fs.writeFileSync(full, output);
}
fs.writeFileSync('build/i18n-english.json', JSON.stringify(catalog, null, 2));
fs.writeFileSync('build/i18n-locations.json', JSON.stringify(Object.fromEntries(Object.entries(locations).map(([key, value]) => [key, [...value]])), null, 2));
console.log(Object.keys(catalog).length + ' English UI messages');
