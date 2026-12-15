/* Optional coats of arms supplied by DovahHeraldry. Each image owns its request, so a late reply
   cannot put the previous companion's arms beside a new name. SVGs stay isolated in image documents. */
(function () {
  'use strict';
  let next = 0;
  // DHUB-270: the game's page and every browser page count from 1, and native sends each reply to all of them: a page's
  // tokens carry a prefix of its own, so another page's reply never lands on this page's image.
  const pagePrefix = Math.random().toString(36).slice(2, 10) + '-';
  const pending = new Map();

  function clear(image) {
    image.hidden = true;
    image.removeAttribute('src');
  }

  // view 'impaled' (the player only): the married couple's arms, or the player's own when there are none.
  window.dovahhubShowArms = function (image, actor, view) {
    if (!image) return;
    // DHUB-110: a gallery shield names its actor by its API key ("Skyrim.esm|0xA2C94").
    const byKey = typeof actor === 'string' && /^[^|]{1,100}\|0x[0-9A-F]{1,8}$/.test(actor);
    const key = actor === 'player' ? 'player' : byKey ? actor : Number.isInteger(actor) && actor > 0 ? String(actor) : '';
    const shown = key === 'player' && view === 'impaled' ? 'impaled' : '';
    if (image.dataset.heraldryActor !== key || (image.dataset.heraldryView || '') !== shown) clear(image);
    image.dataset.heraldryActor = key;
    image.dataset.heraldryView = shown;
    const token = pagePrefix + (++next);
    image.dataset.heraldryToken = token;
    if (!key || typeof window.dovahhubGetArms !== 'function') { clear(image); return; }
    // Redrawing the same card must not retain requests for its previous render.
    for (const [old, request] of pending) {
      if (request.image === image) { clearTimeout(request.timer); pending.delete(old); }
    }
    const timer = setTimeout(function () {
      pending.delete(token);
      if (image.dataset.heraldryToken === token) clear(image);
    }, 3000);
    pending.set(token, { image: image, timer: timer });
    window.dovahhubGetArms(JSON.stringify(byKey ? { token: token, player: false, refId: 0, key: key, view: 'shield' }
      : { token: token, player: key === 'player', refId: key === 'player' ? 0 : Number(key), view: shown || 'shield' }));
  };

  window.dovahhubArmsReply = function (token, svg) {
    const request = pending.get(String(token));
    if (!request) return;
    clearTimeout(request.timer);
    pending.delete(String(token));
    const image = request.image;
    if (!image.isConnected || image.dataset.heraldryToken !== String(token)) return;
    if (typeof svg !== 'string' || !svg.startsWith('<svg')) { clear(image); return; }
    image.onerror = function () { clear(image); };
    image.src = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(svg);
    image.hidden = false;
  };

  window.dovahhubRefreshArms = function () {
    document.querySelectorAll('img[data-heraldry-actor]').forEach(function (image) {
      const actor = image.dataset.heraldryActor;
      if (actor) window.dovahhubShowArms(image, actor === 'player' || actor.indexOf('|') >= 0 ? actor : Number(actor), image.dataset.heraldryView);
    });
  };

  const opening = window.dovahhubOpening;
  window.dovahhubOpening = function (screen) {
    if (opening) opening(screen);
    window.dovahhubRefreshArms();
  };
  const changing = window.dovahhubSaveChanging;
  window.dovahhubSaveChanging = function () {
    const args = arguments;  // DHUB-192: the save epoch goes on to the page's own handler
    try {
      for (const request of pending.values()) clearTimeout(request.timer);
      pending.clear();
      document.querySelectorAll('img[data-heraldry-actor]').forEach(function (image) {
        image.dataset.heraldryActor = ''; image.dataset.heraldryToken = ''; clear(image);
      });
    } catch (error) {
      if (window.wfTrace) window.wfTrace('step "heraldry" failed: ' + (error && error.message ? error.message : error));
    }
    // API review L12: the page's own handler runs whatever happened above.
    if (changing) changing.apply(this, args);
  };
})();
