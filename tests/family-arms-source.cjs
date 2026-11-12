// DHUB-83: the spouse's and children's cards on the Family page ask DovahHeraldry for their arms through
// dovahhubShowArms, by the actor's refId, as the companion card does; DovahHeraldry's kMsgArmsChanged and opening
// DovahHub ask again. tests/family-arms-browser-check.js covers the page.
const fs = require('node:fs'), assert = require('node:assert/strict');
const { readSource } = require('./lib/source.cjs');
const main = readSource('src/main.cpp').replace(/\r\n/g, '\n');
const family = fs.readFileSync('web/family.js', 'utf8').replace(/\r\n/g, '\n');
const heraldry = fs.readFileSync('web/heraldry.js', 'utf8'), css = fs.readFileSync('web/family.css', 'utf8');

const body = (name) => { const start = family.indexOf('  function ' + name + '('); assert(start > 0, name); return family.slice(start, family.indexOf('\n  }\n', start)); };
assert(body('memberArms').includes("window.dovahhubShowArms(image, actor)") && body('memberArms').includes('image.hidden = true'), 'hidden until DovahHeraldry answers');
assert(body('card').includes('memberArms(button, member.actor);'), 'spouse and child cards');
assert(body('parentCard').includes('if (parent.spouse) memberArms(node, parent.actor);'), 'a spouse who is a parent, and no other parent');
assert(/kMsgArmsChanged\) \{[\s\S]{0,300}DovahHub::Core::RunScript\("window\.dovahhubRefreshArms && window\.dovahhubRefreshArms\(\);/.test(main), 'kMsgArmsChanged asks again (DHUB-110 also asks for the gallery then)');
assert(heraldry.includes("document.querySelectorAll('img[data-heraldry-actor]')") && heraldry.includes('window.dovahhubRefreshArms();'), 'every arms image, also on open');
// The Family page's player card: the couple's arms when married, else the player's own; nowhere else asks for them.
const surface = fs.readFileSync('src/hub/PersonSurface.inc', 'utf8');
assert(family.includes("window.dovahhubShowArms(arms, 'player', 'impaled');") && surface.includes('const bool impaled = player && ExtractJsonStringField(a_payload, "view") == "impaled";') &&
       surface.includes('const char* raw = impaled ? api->GetArmsSvg(key.c_str(), "impaled") : nullptr;') && surface.includes('if (!raw) raw = api->GetArmsSvg(key.c_str(), "shield");'), 'impaled for the player only, falling back to the shield');
assert(heraldry.includes("const shown = key === 'player' && view === 'impaled' ? 'impaled' : '';") && heraldry.includes('image.dataset.heraldryView'), 'the view is kept for the refresh');
const rules = css.slice(css.indexOf('/* DHUB-83'), css.indexOf('.wf-family-tree .wf-family-card {'));
assert(rules.includes('.wf-coat-of-arms--member') && !/#[0-9a-f]{3,6}\b|rgba?\(/i.test(rules) && !/--dv-/.test(rules), 'no colours of its own');
console.log('PASS family arms: spouse and child cards ask DovahHeraldry by refId, again on kMsgArmsChanged and on open; the player card the couple\'s arms when married');
