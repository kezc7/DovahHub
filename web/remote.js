// DHUB-101: Settings > Web access > Paired devices (in game only: a phone can't manage the list). Each device with its
// name, when and where it was last seen, its Actions switch and Revoke (pressed twice). Native: Settings.inc through
// dovahhubWebDevices and dovahhubWebDeviceChange.
(function () {
  'use strict';
  const P = function (text, values) { return DovahHubI18n.phrase(text, values); };
  const $ = function (id) { return document.getElementById(id); };
  let devices = [];
  let armed = '';

  function el(tag, cls, text) {
    const node = document.createElement(tag);
    if (cls) node.className = cls;
    if (text !== undefined) DovahHubI18n.setText(node, text);
    return node;
  }
  function ago(seconds) {
    const now = Date.now() / 1000;
    const minutes = Math.max(0, Math.round((now - seconds) / 60));
    if (!seconds) return P('never');
    if (minutes < 2) return P('Seen now');
    if (minutes < 120) return P('Seen {0} minutes ago', [minutes]);
    const days = Math.round(minutes / 1440);
    return days < 2 ? P('Seen {0} hours ago', [Math.round(minutes / 60)]) : P('Seen {0} days ago', [days]);
  }
  function change(request) {
    if (typeof window.dovahhubWebDeviceChange === 'function') window.dovahhubWebDeviceChange(JSON.stringify(request));
  }

  function render() {
    const host = $('setting-web-devices');
    const row = $('setting-web-devices-row');
    const network = $('setting-web-network');
    const on = network && network.getAttribute('aria-checked') === 'true';
    row.hidden = host.hidden = !on && !devices.length;
    host.replaceChildren();
    if (!devices.length) {
      host.appendChild(el('p', 'hearth-detail-note wf-web-devices__empty', P('No phone or tablet has paired yet.')));
      return;
    }
    devices.forEach(function (device) {
      const item = el('div', 'wf-web-device');
      const text = el('div', 'wf-web-device__name');
      text.append(el('b', '', device.name), el('small', '', DovahHubI18n.join([ago(device.seen), device.address ? ' · ' + device.address : ''])));
      const actions = el('label', 'wf-web-device__actions');
      const toggle = el('button', 'wf-check wf-check--solo');
      toggle.type = 'button';
      toggle.setAttribute('role', 'checkbox');
      toggle.setAttribute('aria-checked', device.actions ? 'true' : 'false');
      DovahHubI18n.setAttribute(toggle, 'aria-label', P('Actions'));
      toggle.addEventListener('click', function () { change({ id: device.id, action: 'actions', on: !device.actions }); });
      actions.append(toggle, el('small', '', P('Actions')));
      const revoke = el('button', 'hearth-proof-button wf-wardrobe-small' + (armed === device.id ? ' hearth-proof-button--danger' : ''), armed === device.id ? P('Sure?') : P('Revoke'));
      revoke.type = 'button';
      revoke.addEventListener('click', function () {
        if (armed !== device.id) { armed = device.id; render(); return; }
        armed = '';
        change({ id: device.id, action: 'revoke' });
      });
      item.append(text, actions, revoke);
      host.appendChild(item);
    });
  }

  window.dovahhubSetWebDevices = function (list) {
    devices = Array.isArray(list) ? list : [];
    if (!devices.some(function (d) { return d.id === armed; })) armed = '';
    render();
  };
  window.dovahhubWebDevicesEnter = function () {
    if (typeof window.dovahhubWebDevices === 'function') window.dovahhubWebDevices('{}');
    else render();
  };
  const network = $('setting-web-network');
  if (network && typeof MutationObserver === 'function') new MutationObserver(render).observe(network, { attributes: true, attributeFilter: ['aria-checked'] });
}());
