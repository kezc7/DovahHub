// DHUB-264: improving (the improve test) and brewing report success only when it happened. A "No" to the game's
// question, or a press the game refused, said "Improved" or "Brewed" before. Brewing checks that an ingredient was used
// (whichever button meant no); improving checks the button chosen. The text is the catalogue's own. Never Skyrim proof.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const smithing = read('src/hub/Smithing.inc'), brewing = read('src/hub/Brewing.inc');

const answer = smithing.slice(smithing.indexOf('void OnWebAnswerGameQuestion('), smithing.indexOf('using SmithingSubMenu'));
assert(/g_questionFollowUp = nullptr;\s*g_lastQuestionAnswer = -1;/.test(answer) && answer.indexOf('g_lastQuestionAnswer = index;') > answer.indexOf('const std::string label'),
  'the answer chosen is kept for the follow-up, -1 when ignored');
const improve = smithing.slice(smithing.indexOf('const auto finish = [index, before](bool a_asked)'), smithing.indexOf('void OnWebSetImproveTest('));
assert(/if \(a_asked && g_lastQuestionAnswer != 0\) \{[\s\S]{0,300}SendCraftResult\(false, Ui\("The game won't improve \{0\} now\.", before\)\);\s*return;/.test(improve), 'an improve answered no is not reported improved');
assert(improve.includes('OfferGameQuestion([finish]() { finish(true); })') && improve.includes('finish(false);'), 'the improve knows whether the game asked');

const brew = brewing.slice(brewing.indexOf('const auto finish = [brewed, before]()'), brewing.indexOf('void OnWebSetAlchemyScreen('));
assert(brew.includes('ObjectCountIn(player, a_held.first)) < a_held.second') && /if \(!used\) \{[\s\S]{0,200}SendCraftResult\(false, Ui\("The game didn't make it; nothing was used\."\)\);\s*return;/.test(brew),
  'a brew that used no ingredient is not reported brewed');
assert(brew.indexOf('if (!used)') < brew.indexOf('Ui("Brewed {0}.", brewed)'), 'brewed only after the check');
console.log('PASS craft answers: improve and brew report success only when it happened');
