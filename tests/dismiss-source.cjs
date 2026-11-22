// Dismiss / Force kick wiring: NFF's own RemoveFollower first, the game's DialogueFollower only for
// the follower it holds, the kick through the script engine, in game only, confirmed on the page.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const dismiss = fs.readFileSync('src/Dismiss.cpp', 'utf8');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const web = fs.readFileSync('src/WebAccess.cpp', 'utf8');
const page = fs.readFileSync('web/index.html', 'utf8');

// NFF's controller quest as its DialogueFollowerScript finds it: GetFormFromFile(17231, "nwsFollowerFramework.esp").
assert(dismiss.includes('kNffController = 0x434F') && 17231 === 0x434F);
assert(dismiss.includes('"nwsFollowerControllerScript"') && dismiss.includes('"RemoveFollower", a_actor, static_cast<std::int32_t>(0), static_cast<std::int32_t>(0)'));
// Skyrim.esm DialogueFollower and CurrentFollowerFaction.
assert(dismiss.includes('kDialogueFollower = 0x750BA') && dismiss.includes('kCurrentFollowerFaction = 0x5C84E'));
// The game's DismissFollower acts on its own alias, so only when that alias holds this actor; never with NFF.
const normal = dismiss.slice(dismiss.indexOf('std::string Normal('), dismiss.indexOf('nlohmann::json Companion('));
assert(normal.indexOf('kNffController') < normal.indexOf('HeldBy(quest, a_actor)'));
assert(normal.includes('if (HeldBy(quest, a_actor))') && normal.includes('"DismissFollower"'));
// The kick: script-engine calls only, no flags poked by hand.
for (const fn of ['"SetPlayerTeammate", false, true', '"SetFactionRank", faction', '"SetActorValue", RE::BSFixedString("WaitingForPlayer")', '"EvaluatePackage"']) {
  assert(dismiss.includes(fn), fn);
}
assert(!/boolBits|kPlayerTeammate|teammateCount/.test(dismiss));
// Native listener, followers only, then a companions refresh.
assert(main.includes('{ "dovahhubDismissCompanion", OnWebDismissCompanion }'));
const listener = main.slice(main.indexOf('void OnWebDismissCompanion('), main.indexOf('void OnWebWardrobeCancel('));
// DHUB-162: who follows you is the party check (Follower Control's followers too), not the game's teammate flag.
assert(listener.includes('!InPlayerParty(actor)') && listener.includes('RefreshCompanions(g_view)'));
// Not from a browser.
assert(/kInGameOnly = \{[\s\S]*"dovahhubDismissCompanion"[\s\S]*\};/.test(web));
// The page asks first.
assert(page.includes('id="companion-dismiss-confirm"') && page.includes("window.dovahhubDismissCompanion(JSON.stringify({ refId: dismissAsk.refId, force: dismissAsk.force }))"));
assert(page.includes('checkDismissed();\n      renderCompanionList();') || page.includes('checkDismissed();\r\n      renderCompanionList();'));
console.log('PASS dismiss: NFF first, game follower only when held, kick via scripts, in game only, confirmed');
