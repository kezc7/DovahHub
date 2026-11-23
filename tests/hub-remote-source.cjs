// DHUB-99/100: the phone layout and the Now snapshot, native and page side.
//  - The phone layout is chosen by width in a browser only (phone.js), a module's phone.css only then (modules.js), and
//    the page links a web manifest the server serves with its own type.
//  - The snapshot is built on the game thread from the wardrobe poll, only while a browser is connected: each poll in
//    combat, every third otherwise. Web::PublishNow swaps the last snapshot's pointer under a lock held for that alone;
//    browsers get the diff, a new browser the whole snapshot first, a browser behind one full frame in place of the
//    waiting one. tests/web-access.cpp runs it over HTTP; tests/now-browser-check.js the page.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const web = read('src/WebAccess.cpp'), now = read('src/NowImpl.cpp')  /* DHUB-195 */, main = read('src/main.cpp');
const phone = read('web/phone.js'), modules = read('web/modules.js'), page = read('web/index.html');

assert(phone.includes("const phone = root.classList.contains('is-web') && narrow.matches;") && phone.includes("const QUERY = '(max-width: 760px)';"), 'phone layout: a browser narrower than 760 px only');
assert(modules.includes("if (String(file.name || '').toLowerCase() === 'phone.css') style.media = window.dovahhubPhoneQuery"), 'a module\'s phone.css only in the phone layout');
assert(page.includes('<link rel="manifest" href="manifest.webmanifest">') && web.includes('{ ".webmanifest", "application/manifest+json" }'), 'the manifest is linked and served');

assert(main.includes('NowImpl::Tick();') && /if \(DovahHub::Web::Clients\(\) == 0\) \{[\s\S]{0,80}return;/.test(now), 'built on the wardrobe poll, only while a browser is connected');
assert(/const bool combat = ready && player->IsInCombat\(\);\s*if \(!combat && \+\+ticks < 3\) return;/.test(now), 'each poll in combat, every third otherwise');
assert(!/AddTask|AddUITask/.test(now), 'never AddTask');
const publish = web.slice(web.indexOf('void PublishNow('), web.indexOf('std::size_t Clients()'));
assert(/\{\s*const std::lock_guard lock\{ nowMutex \};\s*nowFull = full;  \/\/ the pointer swap, and nothing else, under the lock\s*\}/.test(publish), 'the snapshot is swapped in under a lock held for the swap alone');
assert(publish.includes('waiting->frame = full;') && publish.includes('client->queue.push_back({ diff, true });'), 'a browser behind gets one full frame; the others the diff');
assert(/if \(sendNow\) \{[\s\S]{0,300}const std::lock_guard lock\{ nowMutex \};\s*full = nowFull;/.test(web), 'a new browser gets the whole snapshot first');
assert(!/ExecuteJavaScript/.test(publish), 'the snapshot goes to browsers only, never the in-game page');
console.log('PASS hub remote: the phone layout by width in a browser, the manifest, a snapshot built only while watched and swapped, diffs to browsers');
