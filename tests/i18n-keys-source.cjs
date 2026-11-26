// DHUB-137: a key the page compares (a search target, a filter, a failure reason) is never passed through
// DovahHubI18n.message. An earlier translation pass did that to "actor"/"parent" (Family's searches: "Find another
// parent" set the member's NPC), the alchemy rail's "all" filter and the preview failure reasons "missing"/"timeout",
// so in any language other than English (and here in English too) the comparisons failed.
const assert = require('node:assert/strict');
const fs = require('node:fs');

const family = fs.readFileSync('web/family.js', 'utf8');
const html = require('./lib/source.cjs').readPage();  // DHUB-195: index.html and the tabs moved out of it

assert(family.includes("showSearch('actor');") && family.includes("showSearch('parent');"), 'Family searches take the keys actor and parent');
assert(!/showSearch\(DovahHubI18n\.message/.test(family), 'never a translated search target');
assert(/if \(searchTarget === 'parent'\)/.test(family), 'which the pick compares');

assert(!/fail(Preview|LivePortrait)\(generation, [^;]*DovahHubI18n\.message/.test(html), 'preview and portrait failure reasons are keys');
assert(html.includes("failPreview(generation, 'missing');") && html.includes("failPreview(generation, 'timeout');"), 'missing and timeout');
assert(/if \(reason === 'missing'\)/.test(html) && /if \(reason === 'timeout'\)/.test(html), 'which nifFailureMessage compares');

assert(html.includes("const buttons = [button('all', DovahHubI18n.message("), 'the alchemy rail\'s All filter is the key all');
assert(/filter === 'all' \? ' is-group'/.test(html), 'which the rail compares');

// The general rule: no message whose English text is a bare lowercase word is handed to a function as its first argument
// where that function compares its argument to the same word.
const en = JSON.parse(fs.readFileSync('web/locales/en.json', 'utf8'));
for (const [file, text] of [['web/family.js', family], ['web/index.html', html]]) {
  for (const m of text.matchAll(/\b(showSearch|failPreview|failLivePortrait|button)\(([^()]*?)DovahHubI18n\.message\("(s_[0-9a-f]+)"\)/g)) {
    const word = en[m[3]] || '';
    assert(!/^[a-z]+$/.test(word) || m[1] === 'button' && m[2].trim() !== '', file + ': ' + m[1] + ' is given the translated word "' + word + '"');
  }
}
console.log('PASS i18n keys: Family search targets, preview failure reasons and the alchemy All filter are keys, never translated text');
