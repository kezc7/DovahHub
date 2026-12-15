/* Character card: a shareable picture drawn on a canvas from what the menu already shows
   (live model picture, name, level, race, standing stone, game counters, companion
   portraits). Native saves it as a PNG under the SKSE log folder's DovahHub\Cards. */
(function () {
  'use strict';
  const $ = function (id) { return document.getElementById(id); };
  const WIDTH = 1280, HEIGHT = 670;
  const modal = $('card-modal');
  const canvas = $('card-canvas');
  const status = $('card-status');
  let picture = null;
  let hideLevel = false;
  let saving = false;
  let saveTimer = 0;     // DHUB-261: a save native never answers (the save changed under it) gives up
  let pictureTimer = 0;
  let withArms = true;   // DHR-16: off only for a save this engine couldn't make with them
  let armsDrawn = false;

  function say(text) { DovahHubI18n.setText(status, ((text || ''))); }
  function text(id) { const node = $(id); const value = node ? node.textContent.trim() : ''; return value === '—' ? '' : value; }
  function accent() { return getComputedStyle(document.documentElement).getPropertyValue('--accent-bright').trim() || '#ffffff'; }
  // DHUB-239: portraits are in SKSE/Plugins/DovahHub/pictures, so native sends each one; fresh: saved again under
  // the same name, so the copy the page kept is dropped first. Anything else (the arms' data: URL) loads as it is.
  function loadImage(src, fresh) {
    return new Promise(function (resolve) {
      if (!src) { resolve(null); return; }
      const decode = function (url) {
        if (!url) { resolve(null); return; }
        const image = new Image();
        image.onload = function () { resolve(image); };
        image.onerror = function () { resolve(null); };
        image.src = url;
      };
      const pictures = window.DovahHubPictures;
      if (pictures && pictures.isPicture(src)) pictures.load(src, decode, fresh);
      else decode(src);
    });
  }
  function stat(name) {
    const list = typeof vanillaStats !== 'undefined' && Array.isArray(vanillaStats) ? vanillaStats : [];
    const found = list.find(function (s) { return s.name === name; });
    return found ? found.value : null;
  }
  function companions() {
    const list = typeof latestCompanions !== 'undefined' && Array.isArray(latestCompanions) ? latestCompanions : [];
    return list.filter(function (c) { return c && c.following !== false; }).slice(0, 6);
  }
  function cover(ctx, image, x, y, w, h) {
    const scale = Math.max(w / image.width, h / image.height);
    const sw = w / scale, sh = h / scale;
    ctx.drawImage(image, (image.width - sw) / 2, (image.height - sh) * 0.3, sw, sh, x, y, w, h);
  }
  function knot(ctx, x, y, size) {
    ctx.save();
    ctx.translate(x, y);
    ctx.rotate(Math.PI / 4);
    ctx.fillStyle = '#08080a';
    ctx.strokeStyle = 'rgba(244,241,234,.6)';
    ctx.fillRect(-size / 2, -size / 2, size, size);
    ctx.strokeRect(-size / 2, -size / 2, size, size);
    ctx.restore();
  }

  // API review L10: draws overlap (opening, the picture arriving, a language change, the arms loading). Each has a number;
  // after every wait one that a newer draw has overtaken stops, so faces and arms are never painted twice, and only the
  // newest decides armsDrawn. True when this draw finished. options.withArms false: the card without the arms.
  let drawSerial = 0;
  async function draw(options) {
    const serial = ++drawSerial;
    const arms = !(options && options.withArms === false) && withArms;
    try { await document.fonts.load('500 64px ' + getComputedStyle(document.documentElement).getPropertyValue('--font-body').trim()); } catch (error) { /* the fallback face will do */ }
    if (serial !== drawSerial) return false;
    const ctx = canvas.getContext('2d');
    ctx.clearRect(0, 0, WIDTH, HEIGHT);
    ctx.fillStyle = '#08080a';
    ctx.fillRect(0, 0, WIDTH, HEIGHT);
    // The character, fading into the card from the left.
    if (picture) {
      cover(ctx, picture, 0, 0, 560, HEIGHT);
      const fade = ctx.createLinearGradient(300, 0, 560, 0);
      fade.addColorStop(0, 'rgba(8,8,10,0)');
      fade.addColorStop(1, 'rgba(8,8,10,1)');
      ctx.fillStyle = fade;
      ctx.fillRect(300, 0, 262, HEIGHT);
    }
    const shade = ctx.createLinearGradient(0, 0, 0, HEIGHT);
    shade.addColorStop(0, 'rgba(0,0,0,.35)');
    shade.addColorStop(0.2, 'rgba(0,0,0,0)');
    shade.addColorStop(0.8, 'rgba(0,0,0,0)');
    shade.addColorStop(1, 'rgba(0,0,0,.45)');
    ctx.fillStyle = shade;
    ctx.fillRect(0, 0, WIDTH, HEIGHT);
    ctx.strokeStyle = 'rgba(244,241,234,.45)';
    ctx.lineWidth = 1;
    ctx.strokeRect(0.5, 0.5, WIDTH - 1, HEIGHT - 1);

    const left = picture ? 520 : 90;
    const font = function (weight, size) { return weight + ' ' + size + 'px ' + getComputedStyle(document.documentElement).getPropertyValue('--font-body').trim(); };
    const spaced = function (value, x, y, spacing) {
      // Letter-spaced capitals, as the menus set them.
      let at = x;
      for (const ch of value) { ctx.fillText(ch, at, y); at += ctx.measureText(ch).width + spacing; }
      return at - x;
    };
    ctx.textBaseline = 'alphabetic';
    ctx.fillStyle = accent();
    ctx.font = font(600, 17);
    spaced(String(DovahHubI18n.ui('DRAGONBORN')), left, 92, 5);

    const name = text('character-name') || String(DovahHubI18n.phrase('Dragonborn'));
    ctx.fillStyle = '#ffffff';
    ctx.font = font(500, name.length > 14 ? 52 : 68);
    spaced(name.toUpperCase(), left, 160, name.length > 14 ? 8 : 12);

    const sub = text('character-sub');
    const stone = $('character-stone').dataset.cardStone === undefined ? text('character-stone') : $('character-stone').dataset.cardStone;
    const race = $('character-sub').dataset.cardRace;
    const subline = (hideLevel ? race === undefined ? sub.replace(/^Level\s+\d+\s*·\s*/, '') : race : sub) + (stone && stone !== 'None' ? ' · ' + stone : '');
    ctx.fillStyle = 'rgba(244,241,234,.76)';
    ctx.font = font(400, 24);
    ctx.fillText(subline, left, 200);

    // A hairline with a knot.
    const ruleEnd = Math.min(WIDTH - 60, left + 640);
    const line = ctx.createLinearGradient(left, 0, ruleEnd, 0);
    line.addColorStop(0, 'rgba(244,241,234,0)');
    line.addColorStop(0.15, 'rgba(244,241,234,.45)');
    line.addColorStop(0.85, 'rgba(244,241,234,.45)');
    line.addColorStop(1, 'rgba(244,241,234,0)');
    ctx.fillStyle = line;
    ctx.fillRect(left, 232, ruleEnd - left, 1);
    knot(ctx, (left + ruleEnd) / 2, 232.5, 9);

    // The game's own counters.
    const counters = [[DovahHubI18n.phrase('Days'), stat('Days Passed')], [DovahHubI18n.phrase('Places'), stat('Locations Discovered')], [DovahHubI18n.phrase('Quests'), stat('Quests Completed')], [DovahHubI18n.phrase('Dragon souls'), stat('Dragon Souls Collected')]]
      .filter(function (pair) { return Number.isFinite(pair[1]); });
    const column = counters.length ? Math.min(180, (ruleEnd - left) / counters.length) : 0;
    counters.forEach(function (pair, i) {
      const x = left + column * i + column / 2;
      ctx.textAlign = 'center';
      ctx.fillStyle = '#ffffff';
      ctx.font = font(400, 50);
      ctx.fillText(pair[1].toLocaleString(DovahHubI18n.getLanguage()), x, 312);
      ctx.fillStyle = 'rgba(244,241,234,.5)';
      ctx.font = font(600, 14);
      ctx.fillText(String(pair[0]).toUpperCase(), x, 340);
      if (i) { ctx.fillStyle = 'rgba(244,241,234,.14)'; ctx.fillRect(left + column * i, 270, 1, 76); }
      ctx.textAlign = 'left';
    });

    // Who travels with you.
    const party = companions();
    if (party.length) {
      ctx.fillStyle = 'rgba(244,241,234,.5)';
      ctx.font = font(600, 15);
      const labelWidth = spaced(String(DovahHubI18n.ui('TRAVELS WITH')), left, 418, 4);
      const faces = await Promise.all(party.map(function (c) { return c.portrait ? loadImage(c.portrait) : Promise.resolve(null); }));
      if (serial !== drawSerial) return false;
      faces.forEach(function (face, i) {
        const cx = left + labelWidth + 44 + i * 62, cy = 412, r = 25;
        ctx.save();
        ctx.beginPath();
        ctx.arc(cx, cy, r, 0, Math.PI * 2);
        ctx.closePath();
        ctx.fillStyle = '#141416';
        ctx.fill();
        ctx.clip();
        if (face) cover(ctx, face, cx - r, cy - r, r * 2, r * 2);
        else {
          ctx.fillStyle = 'rgba(244,241,234,.5)';
          ctx.font = font(500, 22);
          ctx.textAlign = 'center';
          ctx.fillText((party[i].name || '?').charAt(0), cx, cy + 8);
          ctx.textAlign = 'left';
        }
        ctx.restore();
        ctx.beginPath();
        ctx.arc(cx, cy, r, 0, Math.PI * 2);
        ctx.strokeStyle = 'rgba(244,241,234,.42)';
        ctx.stroke();
      });
    }

    // DHR-16: the player's coat of arms from DovahHeraldry in the bottom corner, the one the Character page shows
    // (refreshed when the arms change). Without DovahHeraldry, or with no arms, the corner stays empty.
    let drewArms = false;
    const armsSource = $('character-arms');
    if (arms && armsSource && !armsSource.hidden && armsSource.getAttribute('src')) {
      const armsImage = await loadImage(armsSource.getAttribute('src'));
      if (serial !== drawSerial) return false;
      if (armsImage) { ctx.drawImage(armsImage, WIDTH - 156, HEIGHT - 202, 100, 120); drewArms = true; }
    }
    armsDrawn = drewArms;

    ctx.fillStyle = 'rgba(244,241,234,.45)';
    ctx.font = font(600, 14);
    spaced('◇ DOVAHHUB', left, HEIGHT - 44, 4);
    const today = new Date().toLocaleDateString(DovahHubI18n.getLanguage(), { day: 'numeric', month: 'short', year: 'numeric' });
    ctx.textAlign = 'right';
    ctx.fillText(today.toUpperCase(), WIDTH - 56, HEIGHT - 44);
    ctx.textAlign = 'left';
    return true;
  }

  // DHUB-181: while open, the card has the controller (B closes it). DHUB-194: an overlay, so Escape closes it when it's on
  // top (DovahHubOverlays); the page closes it with DovahHub (dovahhubCardClosed).
  let disposeScope = null;
  if (window.DovahHubOverlays) window.DovahHubOverlays.register({ name: 'card', root: modal, close: function () { close(); } });
  function open() {
    modal.hidden = false;
    if (!disposeScope && window.MeridianInput && typeof window.MeridianInput.attachNavigation === 'function') {
      disposeScope = window.MeridianInput.attachNavigation({ root: modal, initialFocus: $('card-save'), onBack: function () { close(); return true; } });
    }
    picture = null;
    say(DovahHubI18n.message("s_907753320b3a"));
    if (typeof window.dovahhubGetStats === 'function') window.dovahhubGetStats('');
    draw();
    clearTimeout(pictureTimer);
    if (typeof window.dovahhubCardPicture === 'function') {
      window.dovahhubCardPicture('{}');
      pictureTimer = setTimeout(function () { say(DovahHubI18n.message("s_827acfa1e054")); }, 8000);
    } else {
      say(DovahHubI18n.message("s_74e60926cf8e"));
    }
    $('card-save').focus();
  }
  function close() {
    modal.hidden = true;
    clearTimeout(pictureTimer);
    // DHUB-261: closed mid-save (or the save changed, which closes the card), Save works again when it opens.
    saving = false;
    clearTimeout(saveTimer);
    if (disposeScope) { const dispose = disposeScope; disposeScope = null; dispose(); }
  }

  function toBase64(bytes) {
    let binary = '';
    for (let i = 0; i < bytes.length; i += 0x8000) binary += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
    return btoa(binary);
  }

  function cardData() {
    let format = 'png', data = '';
    try {
      const url = canvas.toDataURL('image/png');
      if (url.startsWith('data:image/png;base64,') && url.length > 1000) data = url.slice(22);
    } catch (error) { data = ''; }
    if (!data) {
      // This engine's canvas can't make a PNG: send the pixels, native encodes them.
      try {
        data = toBase64(canvas.getContext('2d').getImageData(0, 0, WIDTH, HEIGHT).data);
        format = 'rgba';
      } catch (error) { return null; }
    }
    return { format: format, data: data };
  }

  async function save() {
    if (saving) return;
    if (typeof window.dovahhubSaveCard !== 'function') { say(DovahHubI18n.message("s_bec2e3e295c7")); return; }
    let made = cardData();
    if (!made && armsDrawn) {
      // An engine that won't read back a canvas with a drawn SVG: the card is saved without the arms.
      // Drawn again until a draw without them finishes (another draw, with them, may overtake one).
      made = null;
      for (let tries = 0; tries < 3 && !made; ++tries) {
        if (await draw({ withArms: false })) made = cardData();
      }
    }
    if (!made) { say(DovahHubI18n.message("s_990335a90c3c")); return; }
    const format = made.format, data = made.data;
    saving = true;
    say(DovahHubI18n.message("s_56a2285c5b11"));
    clearTimeout(saveTimer);
    saveTimer = setTimeout(function () { if (saving) { saving = false; say(DovahHubI18n.message("s_fd4371bdde3b")); } }, 30000);
    const id = String(Date.now());
    const size = 256 * 1024;
    const total = Math.ceil(data.length / size);
    for (let i = 0; i < total; i += 1) {
      window.dovahhubSaveCard(JSON.stringify({ id: id, index: i, total: total, format: format, width: WIDTH, height: HEIGHT,
        name: text('character-name') || 'Dragonborn', data: data.slice(i * size, (i + 1) * size) }));
    }
  }

  // Native: the picture was saved, or why not.
  window.dovahhubCardPictureSaved = function (reply) {
    clearTimeout(pictureTimer);
    if (reply && typeof reply.picture === 'string') {
      loadImage(reply.picture, true).then(function (image) { picture = image; draw(); say(image ? '' : DovahHubI18n.message("s_7a48c3e20ad6")); });
    } else {
      picture = null;
      draw();
      say(reply && reply.reason === 'nomodel' ? DovahHubI18n.message("s_0f9ee0f41a0a") : DovahHubI18n.message("s_e747016a4798"));
    }
  };
  window.dovahhubCardSaved = function (reply) {
    saving = false;
    clearTimeout(saveTimer);
    if (modal.hidden) return;  // a reply for a card already closed
    say(reply && reply.ok ? DovahHubI18n.message("s_7810f2d3f6a2", [reply.text]) : (reply && reply.text || DovahHubI18n.message("s_fd4371bdde3b")));
  };

  $('character-card-open').addEventListener('click', open);
  $('card-close').addEventListener('click', close);
  $('card-save').addEventListener('click', save);
  $('card-hide-level').addEventListener('click', function () {
    hideLevel = !hideLevel;
    $('card-hide-level').setAttribute('aria-pressed', hideLevel ? 'true' : 'false');
    DovahHubI18n.setText($('card-hide-level'), (hideLevel ? DovahHubI18n.message("s_2ead4fe5f581") : DovahHubI18n.message("s_ae3d78c554a9")));
    draw();
  });
  window.dovahhubCardClosed = close;
  window.addEventListener('dovahhubLanguageChanged', function () { if (!modal.hidden) draw(); });
  // New arms (or the first reply) while the card is open.
  const characterArms = $('character-arms');
  if (characterArms) characterArms.addEventListener('load', function () { if (!modal.hidden) draw(); });
}());
