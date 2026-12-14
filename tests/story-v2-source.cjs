// Your Story: on by default, life events, chapter titles, travel passages, quotes, cover, options.
const fs=require('node:fs'),assert=require('node:assert/strict');
const read=p=>require('./lib/source.cjs').readSource(p);
const state=read('src/BiographyState.cpp'),narrative=read('src/BiographyNarrative.cpp'),bio=read('src/Biography.cpp'),main=read('src/main.cpp'),page=read('web/story.js'),html=read('web/index.html');
// 1. On by default; a story you turned off stays off.
assert(read('src/BiographyState.h').includes('bool enabled = true, chosen = false')&&state.includes('if (!next.options.chosen && !next.options.enabled) next.options.enabled=true;')&&bio.includes('next.chosen=true;'));
// 2. Life events: what was already true is remembered silently; turning recording back on re-baselines.
assert(state.includes('if (first) continue;')&&bio.includes('if(next.enabled && !store.options.enabled) store.baselined=false;'));
assert(bio.includes('const auto facts=helpers.life();  // outside the lock')&&bio.includes('now-last<(force ? 2000 : 10000)'));
for(const source of ['DovahHub::Family::Snapshot(true)','DovahHub::Homes::Owned()','DovahHub::Together::Joined()','DovahHub::Milestones::kTable'])assert(main.includes(source),source);
// Older versions can still read the saved options mask.
assert(state.includes('next.categories=data.at("categories").get<unsigned>() & All;'));
// 3. Chapters named after their biggest moment.
assert(narrative.includes('rank>chapters.back()["rank"].get<int>()')&&narrative.includes('int Rank(const Event& e)'));
// 4. Three or more discoveries in a row read as one passage, not while searching.
assert(bio.includes('if(end-i>=3)')&&bio.includes('search.empty() && !category'));
// 5. Quotes come from What they told you, matched by the quest's own key.
assert(main.includes('DovahHub::Talk::Quote(row["subjectId"]')&&read('src/Talk.cpp').includes('info->parentTopic->ownerQuest'));
// 6. The cover: game totals, the newest picture (path-checked on the page), contents.
assert(page.includes('function cover()')&&page.includes("/^story-photos\\/[0-9a-f]{16}-[0-9]+(-[0-9a-f]{8})?\\.jpg$/.test(photo.photo)")&&main.includes('DovahHub::Biography::Entry('));
// 7. Fewer options, each applied as it changes.
for(const gone of ['story-apply','story-quests','story-progress','story-exploration','story-combat','story-auto-chapters','story-notifications'])assert(!html.includes('id="'+gone+'"')&&!page.includes("byId('"+gone.slice(6)+"')"),gone);
assert(page.includes("['enabled', 'perspective', 'detail', 'dates'].forEach"));
assert(!/innerHTML|insertAdjacentHTML/.test(page));
console.log('PASS story source: on by default, silent baseline, life sources, readable mask, titled chapters, travel passages, quest quotes, cover, fewer options');
