/* DovahHub in a web browser. The game's web server adds this to the page: the page's calls go to
   the game over the network, and the game's updates come back as a stream. In game it isn't loaded. */
(function () {
  'use strict';
  const config = window.__dovahhubWeb;
  if (!config || typeof config.token !== 'string') return;
  document.documentElement.classList.add('is-web');

  function post(path, body) {
    return fetch(path, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', 'X-DovahHub-Token': config.token },
      body: body
    });
  }
  (Array.isArray(config.calls) ? config.calls : []).forEach(function (name) {
    window[name] = function (payload) {
      post('/api/call', JSON.stringify({ name: name, payload: typeof payload === 'string' ? payload : '' })).catch(function () { /* shown by the stream status */ });
    };
  });

  // A line at the top while the game can't be reached.
  let banner = null;
  function status(text) {
    if (!banner) {
      banner = document.createElement('div');
      banner.className = 'wf-web-status';
      document.body.appendChild(banner);
    }
    banner.textContent = text;
    banner.hidden = !text;
  }

  let failures = 0;
  function connect() {
    const source = new EventSource('/api/events?t=' + encodeURIComponent(config.token));
    source.onopen = function () { failures = 0; status(''); };
    source.onmessage = function (event) {
      let script;
      try { script = JSON.parse(event.data); } catch (error) { return; }
      try { (0, eval)(script); } catch (error) { console.error('DovahHub update failed', error); }
    };
    source.onerror = function () {
      failures += 1;
      status('Can’t reach Skyrim. Trying again…');
      // After the game restarts the old page's key no longer works: load the page again.
      if (failures >= 3) {
        post('/api/refresh', '{}').then(function (response) {
          if (response.status === 401) location.reload();
        }).catch(function () { /* the game isn't running */ });
      }
    };
  }

  // Coming back to the tab gets fresh data (the game limits how often).
  document.addEventListener('visibilitychange', function () {
    if (document.visibilityState === 'visible') post('/api/refresh', '{}').catch(function () {});
  });

  document.addEventListener('DOMContentLoaded', function () {
    if (typeof window.dovahhubOpening === 'function') window.dovahhubOpening('');
    connect();
  });
}());
