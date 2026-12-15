// DHUB-277: every callback PrismaUI or Magelight makes into DovahHub (page ready, console, focus lost, the mod list,
// the party card) runs through Boundary::Run, so a throw is logged and dropped instead of leaving into the host. The
// page calls had this already (DHUB-140). Never Skyrim proof.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const prisma = read('src/host/HostView.cpp');
assert(prisma.includes('#include "Boundary.h"'));
assert(/void OnPrismaDomReady\(PrismaView a_view\)[\s\S]{0,500}DovahHub::Boundary::Run\("PrismaUI's page ready", \[&\]\(\) \{ callback\(a_view\); \}\);/.test(prisma), 'page ready guarded');
assert(/void OnPrismaConsole\([\s\S]{0,200}DovahHub::Boundary::Run\("PrismaUI's page console"/.test(prisma), 'console guarded');
const magelight = read('src/host/MagelightView.cpp');
const onEvent = magelight.slice(magelight.indexOf('void OnEvent(const ML::EventData* a_event, void*)'), magelight.indexOf('void OnLog(int a_level'));
const bare = onEvent.split('\n').filter((l) => /^\s*(g_hudDomReady|lost|list|ready|console)\(/.test(l) || /\)\s*(g_hudDomReady|lost|list|ready|console)\(/.test(l.replace(/Run\([^\n]*/, '')));
assert.deepEqual(bare, [], 'no callback called bare in OnEvent');
assert.equal((onEvent.match(/DovahHub::Boundary::Run\(/g) || []).length, 7, 'seven callbacks guarded');
console.log('PASS host callback guards: PrismaUI and Magelight callbacks run through Boundary::Run');
