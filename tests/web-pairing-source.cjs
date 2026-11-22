// DHUB-109: web access refuses any address outside the home network before pairing is asked about, a paired browser
// never carries the access code, and the key is kept in DovahHub.ini and never sent to a page. Re-pinned for DHUB-101
// (0.99.0): the cookie is now each device's own random token (WebDevices.h), kept only as its HMAC under that key, and a
// 0.98.8 signed cookie is refused (DHUB-173). tests/web-pairing.cpp covers the ranges, the cookie and the devices;
// tests/web-access.cpp pairs over HTTP.
const fs = require('node:fs'), assert = require('node:assert/strict');
const web = fs.readFileSync('src/WebAccess.cpp', 'utf8').replace(/\r\n/g, '\n');
const settings = fs.readFileSync('src/hub/Settings.inc', 'utf8').replace(/\r\n/g, '\n');

const routes = web.slice(web.indexOf('a_server.set_pre_routing_handler('), web.indexOf('a_server.Get("/pair"'));
const check = routes.indexOf('if (!IsLocal(a_req) && !Pairing::PrivateAddress(a_req.remote_addr)) {'), pairing = routes.indexOf('if (a_req.path == "/pair" || Paired(a_req, &a_res)) {');
assert(check > 0 && pairing > check, 'every request from outside the home network is refused, before pairing');
const paired = web.slice(web.indexOf('Caller Identify(const httplib::Request& a_req'), web.indexOf('std::string ContentType('));
assert(paired.includes('Pairing::CookieValue(a_req.get_header_value("Cookie"), Pairing::kCookie)') && paired.includes('Devices::Find(devices, accessKey, cookie)'), 'paired by the device\'s own token');
// DHUB-173: a 0.98.8 signed cookie isn't taken any more (one kept after a revoke paired again); the device pairs again.
assert(!paired.includes('Pairing::CookieValid(') && !paired.includes('Devices::Pair('), 'no device is made from a 0.98.8 cookie');
assert(!/== accessCode|CookieCode|dovahhub_code=" \+ accessCode/.test(web), 'no cookie is compared with or carries the code');
const pair = web.slice(web.indexOf('a_server.Post("/pair"'), web.indexOf('a_server.Get("/api/events"'));
assert(pair.includes('Devices::Pair(devices, accessKey, a_req.get_param_value("name"), a_req.remote_addr, Now())') && pair.includes('paired.token + "; Path=/; Max-Age=31536000; SameSite=Strict; HttpOnly"') &&
       pair.includes('Pairing::kOldCookie) + "=" + "; Path=/; Max-Age=0'), 'a token of its own, and the old cookie cleared');
assert(!/Set-Cookie[^\n]*accessCode/.test(pair), 'the code is never in a cookie');
assert(/#ifdef DOVAHHUB_WEB_TEST\n\s*host = "127\.0\.0\.1";/.test(web), 'only the tests bind to loopback with the home network on');
// The key: loaded, saved, made once the home network is on, passed to the server, and never in the page's settings.
assert(settings.includes('} else if (key == "WebKey") {') && settings.includes('<< "WebKey=" << g_settings.webKey <<'), 'kept in DovahHub.ini');
assert(settings.includes('if (g_settings.webNetwork && !DovahHub::Web::ValidKey(g_settings.webKey)) {') &&
       settings.includes('DovahHub::Web::Apply({ g_settings.webAccess, g_settings.webPort, g_settings.webNetwork, g_settings.webCode, g_settings.webKey, g_settings.webDevices });'), 'made when needed and handed over');
const page = settings.slice(settings.indexOf('{ "network", g_settings.webNetwork }') - 400, settings.indexOf('{ "network", g_settings.webNetwork }') + 400);
assert(!page.includes('webKey'), 'never sent to a page');
console.log('PASS web pairing: outside addresses refused before pairing, a signed cookie and never the code, the key kept in DovahHub.ini and never sent to a page');
