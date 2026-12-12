// DHUB-101: pairing and the device list. The list is managed in game only (a phone can't revoke the others or let
// itself act); a device whose Actions are off may only make the read calls; the devices are kept in DovahHub.ini as
// HMACs of their tokens and saved on the game thread; a new code signs every device out. tests/web-pairing.cpp and
// tests/web-access.cpp run it; tests/web-devices-browser-check.js the Settings rows.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const web = read('src/WebAccess.cpp'), settings = read('src/hub/Settings.inc'), main = read('src/main.cpp');
const inGame = web.slice(web.indexOf('kInGameOnly = {'), web.indexOf('};', web.indexOf('kInGameOnly = {')));
assert(inGame.includes('"dovahhubWebDevices", "dovahhubWebDeviceChange"'), 'the device list is managed in game only');
const reads = web.slice(web.indexOf('kBrowserReads = {'), web.indexOf('};', web.indexOf('kBrowserReads = {')));
assert(!/dovahhubSet|Change"|Action"(?!.*RemoteAction)|Save|Edit|Delete/.test(reads.replace('"dovahhubRemoteAction"', '')), 'the read list holds no call that changes something');
assert(/if \(!caller\.actions && !kBrowserReads\.contains\(name\)\) \{\s*a_res\.status = 403;/.test(web), 'a device without Actions gets 403 for anything but a read');
assert(/else if \(!accessCode\.empty\(\) && a_settings\.code != accessCode && !devices\.empty\(\)\) \{\s*devices\.clear\(\);/.test(web), 'a new code signs every device out');
assert(settings.includes('<< "WebDevices=" << g_settings.webDevices <<') && settings.includes('} else if (key == "WebDevices") {'), 'kept in DovahHub.ini');
assert(/void WebDevicesChanged\(const std::string& a_json\)\s*\{\s*DovahHub::GameThread::Defer/.test(settings) && main.includes('}, WebDevicesChanged, RemoteImpl::WebCall, RemoteImpl::RequestGeneration, DovahHub::ModuleHost::RejectPageCall });'), 'saved on the game thread when web access says they changed');
console.log('PASS web devices: managed in game only, read-only until Actions, kept as HMACs in DovahHub.ini, a new code signs all out');
