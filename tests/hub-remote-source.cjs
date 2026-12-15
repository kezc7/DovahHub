// DHUB-99/100: the phone layout and the Now snapshot, native and page side.
//  - The phone layout is chosen by width in a browser only (phone.js), a module's phone.css only then (modules.js), and
//    the page links a web manifest the server serves with its own type.
//  - The snapshot is built on the game thread from the wardrobe poll, only while a browser is connected: each poll in
//    combat, every third otherwise. Browsers get the diff, a new browser the whole snapshot first, a browser behind
//    one full frame in place of the waiting one. A save reset invalidates both the snapshot being built and the frame
//    waiting to be sent. tests/web-access.cpp runs it over HTTP; tests/now-browser-check.js checks the page.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const web = read('src/WebAccess.cpp'), now = read('src/NowImpl.cpp')  /* DHUB-195 */, main = read('src/main.cpp');
const phone = read('web/phone.js'), modules = read('web/modules.js'), page = read('web/index.html');

assert(phone.includes("const phone = root.classList.contains('is-web') && narrow.matches;") && phone.includes("const QUERY = '(max-width: 760px)';"), 'phone layout: a browser narrower than 760 px only');
assert(modules.includes("if (phoneCss) style.media = window.dovahhubPhoneQuery") && modules.includes("if (phoneCss && !document.documentElement.classList.contains('is-web')) return;"), 'a module\'s phone.css only in the phone layout, a browser\'s alone (DHUB-272)');
assert(page.includes('<link rel="manifest" href="manifest.webmanifest">') && web.includes('{ ".webmanifest", "application/manifest+json" }'), 'the manifest is linked and served');

assert(main.includes('NowImpl::Tick();') && /if \(DovahHub::Web::Clients\(\) == 0\) \{[\s\S]{0,80}return;/.test(now), 'built on the wardrobe poll, only while a browser is connected');
assert(/const bool combat = ready && player->IsInCombat\(\);\s*if \(!combat && \+\+ticks < 3\) return;/.test(now), 'each poll in combat, every third otherwise');
assert(!/AddTask|AddUITask/.test(now), 'never AddTask');
const publish = web.slice(web.indexOf('static void QueueNow('), web.indexOf('std::size_t Clients()'));
assert(/const std::lock_guard lock\{ nowMutex \};\s*nowFull = a_full;/.test(publish), 'swapping the snapshot and queuing browser updates are ordered with a reset');
assert(publish.includes('waiting->frame = a_full;') && publish.includes('client->queue.push_back({ a_diff, true });'), 'a browser behind gets one full frame; the others the diff');
assert(publish.includes('client->queue.erase(waiting);') && publish.includes('client->queue.push_back({ a_full, false });'), 'the reset removes queued old data and stays in the stream');
assert(/void Publish\(std::uint64_t a_epoch[^\n]*\n\s*\{\s*const std::lock_guard lock\{ stateMutex \};\s*if \(a_epoch != snapshotEpoch\.load\(\)\) return;/.test(now) &&
  /void Reset\(\)\s*\{\s*const std::lock_guard lock\{ stateMutex \};\s*\+\+snapshotEpoch;[\s\S]*Web::ClearNow\(\)/.test(now),
  'an older snapshot cannot publish after reset');
assert(/if \(a_epoch != snapshotEpoch\.load\(\)\) return Json::array\(\);\s*sections\.Answer/.test(now), 'an older module reply cannot repopulate the cache');
assert(/if \(sendNow\) \{[\s\S]{0,300}const std::lock_guard lock\{ nowMutex \};\s*full = nowFull;/.test(web), 'a new browser gets the whole snapshot first');
assert(!/ExecuteJavaScript/.test(publish), 'the snapshot goes to browsers only, never the in-game page');
console.log('PASS hub remote: the phone layout by width in a browser, the manifest, a snapshot built only while watched and swapped, diffs to browsers');
