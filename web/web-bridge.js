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

  // A line at the top: while the game can't be reached, or for a moment when it refuses a call.
  let banner = null;
  let readOnlyShown = 0;
  let bannerTimer = 0;
  function status(text, forMs) {
    if (!banner) {
      banner = document.createElement('div');
      banner.className = 'wf-web-status';
      document.body.appendChild(banner);
    }
    clearTimeout(bannerTimer);
    DovahHubI18n.setText(banner, DovahHubI18n.ui(text));
    banner.hidden = !text;
    if (text && forMs) bannerTimer = setTimeout(function () { banner.hidden = true; }, forMs);
  }

  (Array.isArray(config.calls) ? config.calls : []).forEach(function (name) {
    window[name] = function (payload) {
      post('/api/call', JSON.stringify({ name: name, payload: typeof payload === 'string' ? payload : '' })).then(function (response) {
        if (response.ok) return;
        if (response.status === 401) { location.reload(); return; }
        // DHUB-101: a device can only look until its Actions are on; said once in a while, not for every call.
        if (response.status === 403) {
          if (Date.now() - readOnlyShown > 30000) status(DovahHubI18n.phrase('This device can only look. Turn on its Actions in DovahHub’s Settings in the game.'), 6000);
          readOnlyShown = Date.now();
          return;
        }
        status(response.status === 404 ? DovahHubI18n.phrase('That only works in the game.') : DovahHubI18n.phrase('Skyrim didn’t accept that.'), 4000);
      }).catch(function () { status(DovahHubI18n.phrase('Can’t reach Skyrim.'), 4000); });
    };
  });

  let source = null;
  let retry = 0;
  function connect() {
    source = new EventSource('/api/events?t=' + encodeURIComponent(config.token));
    source.onopen = function () { status(''); };
    source.onmessage = function (event) {
      try { (0, eval)(event.data); } catch (error) { console.error('DovahHub update failed', error); }
    };
    source.onerror = function () {
      status(DovahHubI18n.phrase('Can’t reach Skyrim. Trying again…'));
      // While the game is down the browser retries by itself. Once the game answers again the old
      // key is refused and the stream is closed for good: load the page again for a new one.
      if (source.readyState !== EventSource.CLOSED) return;
      source.close();
      clearTimeout(retry);
      post('/api/refresh', '{}').then(function (response) {
        if (response.status === 401) location.reload();
        else retry = setTimeout(connect, 3000);
      }).catch(function () { retry = setTimeout(connect, 3000); });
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
