// Dismiss: Dovah Follower Control first (its members through its own Dismiss, its own-AI followers
// left alone), never a force kick on either, then NFF and the game's DialogueFollower as before.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const dismiss = fs.readFileSync('src/Dismiss.cpp', 'utf8');
const page = fs.readFileSync('web/index.html', 'utf8');
const api = fs.readFileSync('src/api/DFC_API.h', 'utf8');
const main = require('./lib/source.cjs').readSource('src/main.cpp');

assert(api.includes('// Game thread. kFollower* for a reference') && main.includes('result = DovahHub::Dismiss::Companion(actor, force);'));
assert(api.includes('kApiVersion2 = 2') && api.includes('std::int32_t (*GetFollowerKind)(std::uint32_t formID);') && api.includes('Result (*Dismiss)(std::uint32_t formID);'));
const companion = dismiss.slice(dismiss.indexOf('    nlohmann::json Companion('));
assert(companion.includes('DFC_API::RequestApi2()') && companion.includes('dfc->GetFollowerKind(a_actor->GetFormID())'));
// DFC is asked before NFF and the game, and before any force kick.
const asked = companion.indexOf('dfc->GetFollowerKind(');
assert(asked > 0 && asked < companion.indexOf('Normal(a_actor)') && asked < companion.indexOf('"SetPlayerTeammate"'));
assert(companion.includes('result["route"] = "own";') && companion.includes(' follows you their own way; part ways in their dialogue.'));
assert(companion.includes('dfc->Dismiss(a_actor->GetFormID())') && companion.includes('result["route"] = "dfc";') && companion.includes(' left your party.'));
// Own-AI and member routes return before the force kick.
const own = companion.indexOf('result["route"] = "own";'), member = companion.indexOf('result["route"] = "dfc";'), kick = companion.indexOf('"SetPlayerTeammate"');
assert(companion.indexOf('return result;', own) < kick && companion.indexOf('return result;', member) < kick);
// Only "not in the party" falls through to today's routes.
assert(companion.includes('if (done != DFC_API::Result::NotInParty) {'));
assert(page.includes("if (result.route === 'dfc' || result.route === 'own') dismissSent.dfc = true;"));
assert(page.includes('!(sent && sent.stillFollowing && !sent.force && !sent.dfc)'));
console.log('PASS dismiss: DFC members through DFC, own-AI left alone, never force kicked, NFF and the game after');
// DHUB-282 item 13: with Follower Control before 0.9.2 (no API version 2), a party member is still dismissed through
// DFC, with its version-1 dismiss command, and never force kicked; anyone else takes the other routes as before.
{
  const src = require('node:fs').readFileSync('src/Dismiss.cpp', 'utf8').replace(/\r\n/g, '\n');
  const v1 = src.slice(src.indexOf('} else if (const auto* dfc1 = DFC_API::RequestApi();'), src.indexOf('const auto route = Normal(a_actor);'));
  assert(v1.includes('dfc1->IsInParty(a_actor->GetFormID())') && v1.includes('dfc1->Command(a_actor->GetFormID(), DFC_API::kCommandDismiss)'), 'v1 dismisses a member through DFC');
  assert(/if \(done != DFC_API::Result::NotInParty\) \{[\s\S]{0,700}return result;/.test(v1) && v1.indexOf('return result;') < v1.length, 'and stops there unless DFC says not in the party');
  assert(src.indexOf('DFC_API::RequestApi2()') < src.indexOf('DFC_API::RequestApi();'), 'version 2 first');
  console.log('PASS DFC dismiss: Follower Control before 0.9.2 still dismisses its members');
}
