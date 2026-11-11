// What they told you: wiring and safety checks on the real sources.
const fs=require('node:fs'),assert=require('node:assert/strict');
const native=fs.readFileSync('src/Talk.cpp','utf8'),main=require('./lib/source.cjs').readSource('src/main.cpp'),page=fs.readFileSync('web/talk.js','utf8');
const html=fs.readFileSync('web/index.html','utf8'),pack=fs.readFileSync('scripts/package.ps1','utf8');
// Named people only; the text from the subtitles, under their lock; work on the game thread under a save epoch.
assert(native.includes('base->IsUnique()')&&native.includes('RE::BSSpinLockGuard locker(manager->lock);'));
assert(native.includes('boundary != epoch.load()')&&native.includes('DovahHub::GameThread::Defer('));
// Combat, detection and crime lines are not kept: only listed subtypes map to a kind.
for(const kept of ['kRumors','kHello','kIdle','kCustom','kScene','kForceGreet'])assert(native.includes('case S::'+kept),kept);
for(const dropped of ['kAttack','kHit','kMurder','kAlertIdle','kCombatGrunt'])assert(!native.includes('case S::'+dropped),dropped);
assert(native.includes('IsCurrentSpeaker(handle)'));
// Read-only.
assert(!/->(?:SetActorValue|ModActorValue|AddObjectToContainer|RemoveItem|EvaluatePackage)\(/.test(native));
for(const call of ['DovahHub::Talk::Save(a_intfc)','DovahHub::Talk::Load(a_intfc, version, length)','DovahHub::Talk::Revert()','DovahHub::Talk::SetReady(true)','DovahHub::Talk::Configure('])assert(main.includes(call),call);
assert(main.includes('"dovahhubGetTalk"')&&!/innerHTML|insertAdjacentHTML/.test(page));
assert(html.includes('data-person-view="talk"')&&html.includes('<script src="talk.js"></script>')&&pack.includes('talk.js')&&pack.includes('talk.css'));
console.log('PASS talk source: named people, subtitle text under its lock, game-thread epoch, combat/crime lines dropped, said-to-you check, read-only, co-save and page wiring, packaged');
