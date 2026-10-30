// The sample module's page: one button that calls the module's DLL (here DovahHub itself, for a
// page-only module) and shows the reply, one that asks for a PushJson, and the tab events.
(function () {
  'use strict';
  const mod = window.dovahhubModule('sample');
  if (!mod) return;
  const root = mod.root;
  const reply = root.querySelector('#sample-reply');
  const pushed = root.querySelector('#sample-pushed');
  const events = root.querySelector('#sample-events');
  const seen = [];
  root.querySelector('#sample-ping').addEventListener('click', function () {
    reply.textContent = 'Waiting…';
    mod.call('ping', { from: 'the sample page' }).then(function (answer) { reply.textContent = JSON.stringify(answer); });
  });
  root.querySelector('#sample-push').addEventListener('click', function () {
    pushed.textContent = 'Asked; it comes from a worker thread in a moment…';
    mod.call('push', {}).then(function (answer) { if (answer && answer.error) pushed.textContent = JSON.stringify(answer); });
  });
  mod.onPush(function (json) { pushed.textContent = JSON.stringify(json); });
  mod.onEvent(function (name) {
    seen.push(name);
    events.textContent = seen.slice(-4).join(', ');
  });
})();
