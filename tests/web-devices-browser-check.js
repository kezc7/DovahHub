// node tests/module-host-browser-check.js --check tests/web-devices-browser-check.js
// DHUB-101: Settings > Web access > Paired devices, in game. The list asks native when Settings opens; each device shows
// its name, when and where it was last seen, its Actions switch and Revoke (pressed twice); nothing shows while the home
// network is off and no device paired. Simulated native; never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const asks = [], changes = [];
  const now = Math.round(Date.now() / 1000);
  window.dovahhubWebDevices = () => { asks.push(1); setTimeout(() => window.dovahhubSetWebDevices([
    { id: 'a1b2c3d4', name: 'Kitchen tablet', address: '192.168.1.40', paired: now - 99999, seen: now - 30, actions: true },
    { id: 'e5f6a7b8', name: 'My phone', address: '192.168.1.23', paired: now - 99999, seen: now - 2 * 86400, actions: false }]), 10); };
  window.dovahhubWebDeviceChange = raw => changes.push(JSON.parse(raw));
  document.getElementById('setting-web-network').setAttribute('aria-checked', 'true');
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  await wait(80);
  verify(asks.length === 1, 'Settings asks for the devices when it opens');
  const rows = Array.from(document.querySelectorAll('#setting-web-devices .wf-web-device'));
  verify(rows.length === 2 && !document.getElementById('setting-web-devices-row').hidden, 'a row per device');
  verify(/Kitchen tablet/.test(rows[0].textContent) && /Seen now · 192\.168\.1\.40/.test(rows[0].textContent) && /Seen 2 days ago/.test(rows[1].textContent), 'its name, when and where it was last seen');
  verify(rows[0].querySelector('.wf-check').getAttribute('aria-checked') === 'true' && rows[1].querySelector('.wf-check').getAttribute('aria-checked') === 'false', 'its Actions switch');
  rows[1].querySelector('.wf-check').click();
  verify(changes.length === 1 && changes[0].id === 'e5f6a7b8' && changes[0].action === 'actions' && changes[0].on === true, 'turning Actions on is sent');
  rows[0].querySelector('.hearth-proof-button').click();
  verify(changes.length === 1 && /Sure\?/.test(document.querySelector('#setting-web-devices .wf-web-device .hearth-proof-button').textContent), 'Revoke asks first');
  document.querySelector('#setting-web-devices .wf-web-device .hearth-proof-button').click();
  verify(changes.length === 2 && changes[1].action === 'revoke' && changes[1].id === 'a1b2c3d4', 'and then revokes that device only');
  window.dovahhubSetWebDevices([]);
  document.getElementById('setting-web-network').setAttribute('aria-checked', 'false');
  await wait(30);
  verify(document.getElementById('setting-web-devices').hidden, 'with the home network off and no device, nothing shows');
  return checks;
};
