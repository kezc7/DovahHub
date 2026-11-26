// DHUB-124: an open event stream from another device closes when who may read changes (a device signed out, a new
// code or key, a device pushed out by a new pairing, the home network or web access off), and checks the security
// state again before it sends anything. The behaviour is tested against the real server in tests/web-access.cpp;
// this pins the lock order: the clients' lock is never taken under the access lock.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const web = fs.readFileSync('src/WebAccess.cpp', 'utf8').replace(/\r\n/g, '\n');

// API review L8: and which device it is, so a change to that device's Actions reaches only its streams.
assert(/bool remote = false;\s*std::string device;[^\n]*\n\s*std::uint64_t generation = 0;/.test(web), 'each stream knows whether it is remote and what it was let in under');
assert(/return \(a_client\.stopping && a_client\.stopping->load\(\)\) \|\| \(a_client\.remote && a_client\.generation != securityGeneration\.load\(\)\);/.test(web), 'only other devices\' streams go stale on a security change (this PC\'s stay); every stream ends when its server stops (DHUB-156)');
// The stream: the generation is read before the pairing is checked again, so a change after either leaves it stale.
assert(/const auto generation = securityGeneration\.load\(\);\s*const bool remote = !IsLocal\(a_req\);\s*const auto caller = remote \? Identify\(a_req\) : Caller\{\};\s*if \(remote && !caller\.paired\) \{\s*a_res\.status = 401;/.test(web));
// API review L8: an Actions change is pushed to the device's streams after the access lock is let go.
assert(/done = Devices::SetActions\(devices, a_id, a_on\);\s*\}\s*if \(done\) \{[\s\S]{0,600}Push\(/.test(web), 'the clients\' lock is taken after the access lock is released');
assert(/\[client, first = true, sendNow = true\]\(std::size_t, httplib::DataSink& a_sink\) mutable \{\s*if \(Stale\(\*client\)\) \{\s*Close\(\*client\);\s*return false;/.test(web), 'checked before anything is written');
assert(/if \(client->closed \|\| Stale\(\*client\)\) \{\s*client->closed = true;\s*client->queue\.clear\(\);\s*return false;\s*\}\s*for \(auto& item : client->queue\) ready\.push_back/.test(web), 'and again with the frames in hand');
// Every change: revoke, Apply (code, key, network off), eviction on pairing (both ways in).
assert(/done = Devices::Revoke\(devices, a_id\);\s*\}\s*if \(done\) \{\s*SecurityChanged\("a device was signed out"\);/.test(web), 'revoke, after the access lock is released');
assert(/security = devicesLoaded && \(a_settings\.code != accessCode \|\| key != accessKey \|\| \(networkAllowed && !a_settings\.network\)\);\s*if \(security\) securityGeneration\.fetch_add\(1\);/.test(web), 'a new code or key, or the home network off');
assert(/accessKey = key;\s*\}\s*if \(security\) CloseRemote\(/.test(web), 'closed once the access lock is released');
// DHUB-173: pairing is the only way a device is added now (the 0.98.8 cookie isn't moved to a device any more).
assert.equal((web.match(/evicted = [^;]*devices\.size\(\) <= before;/g) || []).length, 1, 'eviction is noticed where a device is added');
assert(/std::thread\(\[evicted\] \{  \/\/ outside the access lock\s*if \(evicted\) CloseRemote\(/.test(web), 'a pushed-out device is closed outside the access lock');
// CloseRemote takes the clients' lock: never inside a scope holding the access lock.
const closeRemote = web.slice(web.indexOf('void CloseRemote('), web.indexOf('void SecurityChanged('));
assert(closeRemote.includes('const std::lock_guard lock{ clientsMutex };') && !closeRemote.includes('accessMutex'));
for (const call of web.matchAll(/(?:CloseRemote|SecurityChanged)\("/g)) {
  // The nearest enclosing block that takes the access lock must have closed before the call.
  const before = web.slice(0, call.index);
  const lockAt = before.lastIndexOf('lock_guard lock{ accessMutex }') > before.lastIndexOf('lock_guard access{ accessMutex }') ? before.lastIndexOf('lock_guard lock{ accessMutex }') : before.lastIndexOf('lock_guard access{ accessMutex }');
  const between = before.slice(lockAt);
  let depth = 0;
  for (const c of between) depth += c === '{' ? 1 : c === '}' ? -1 : 0;
  assert(depth <= 0 || between.includes('std::thread(['), 'no stream is closed under the access lock (at ' + web.slice(call.index, call.index + 40) + ')');
}
console.log('PASS web stream security: other devices\' streams close on revoke, a new code or key, eviction and network off, checked again before sending, never under the access lock');
