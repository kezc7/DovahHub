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
  // DHUB-183: this script runs at the top of <head>, so an early call can fail before the page's body and its
  // translations exist: the line waits for the body, and shows its English until the translations are there.
  let banner = null;
  let readOnlyShown = 0;
  let bannerTimer = 0;
  function P(text) {
    return window.DovahHubI18n ? window.DovahHubI18n.phrase(text) : text;
  }
  function status(text, forMs) {
    if (!document.body) {
      document.addEventListener('DOMContentLoaded', function () { status(text, forMs); }, { once: true });
      return;
    }
    if (!banner) {
      banner = document.createElement('div');
      banner.className = 'wf-web-status';
      document.body.appendChild(banner);
    }
    clearTimeout(bannerTimer);
    if (window.DovahHubI18n) window.DovahHubI18n.setText(banner, window.DovahHubI18n.ui(text));
    else banner.textContent = text;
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
          if (Date.now() - readOnlyShown > 30000) {
            readOnlyShown = Date.now();
            status(P('This device can only look. Turn on its Actions in DovahHub’s Settings in the game.'), 6000);
          }
          return;
        }
        status(response.status === 404 ? P('That only works in the game.') : P('Skyrim didn’t accept that.'), 4000);
      }).catch(function () { status(P('Can’t reach Skyrim.'), 4000); });
    };
  });

  let source = null;
  let retry = 0;
  let wait = 3000;  // DHUB-183: longer each time the game stays away, up to a minute
  function connect() {
    if (source) source.close();  // never two streams open
    source = new EventSource('/api/events?t=' + encodeURIComponent(config.token));
    source.onopen = function () { status(''); wait = 3000; };
    source.onmessage = function (event) {
      try { (0, eval)(event.data); } catch (error) { console.error('DovahHub update failed', error); }
    };
    source.onerror = function () {
      status(P('Can’t reach Skyrim. Trying again…'));
      // While the game is down the browser retries by itself. Once the game answers again the old
      // key is refused and the stream is closed for good: load the page again for a new one.
      if (source.readyState !== EventSource.CLOSED) return;
      source.close();
      clearTimeout(retry);
      const again = function () { retry = setTimeout(connect, wait); wait = Math.min(wait * 2, 60000); };
      post('/api/refresh', '{}').then(function (response) {
        if (response.status === 401) location.reload();
        // DHUB-183: 403 is the game turning this device away (its home network is off): no more tries until reloaded.
        else if (response.status === 403) status(P('Can’t reach Skyrim.'));
        else again();
      }).catch(again);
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
