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
  let pictureTimer = 0;

  function say(text) { status.textContent = text || ''; }
  function text(id) { const node = $(id); const value = node ? node.textContent.trim() : ''; return value === '—' ? '' : value; }
  function accent() { return getComputedStyle(document.documentElement).getPropertyValue('--accent-bright').trim() || '#ffffff'; }
  function loadImage(src) {
    return new Promise(function (resolve) {
      if (!src) { resolve(null); return; }
      const image = new Image();
      image.onload = function () { resolve(image); };
      image.onerror = function () { resolve(null); };
      image.src = src;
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

  async function draw() {
    try { await document.fonts.load('500 64px "Barlow Condensed"'); } catch (error) { /* the fallback face will do */ }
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
    const font = function (weight, size) { return weight + ' ' + size + 'px "Barlow Condensed", "Arial Narrow", sans-serif'; };
    const spaced = function (value, x, y, spacing) {
      // Letter-spaced capitals, as the menus set them.
      let at = x;
      for (const ch of value) { ctx.fillText(ch, at, y); at += ctx.measureText(ch).width + spacing; }
      return at - x;
    };
    ctx.textBaseline = 'alphabetic';
    ctx.fillStyle = accent();
    ctx.font = font(600, 17);
    spaced('DRAGONBORN', left, 92, 5);

    const name = text('character-name') || 'Dragonborn';
    ctx.fillStyle = '#ffffff';
    ctx.font = font(500, name.length > 14 ? 52 : 68);
    spaced(name.toUpperCase(), left, 160, name.length > 14 ? 8 : 12);

    const sub = text('character-sub');
    const stone = text('character-stone');
    const subline = (hideLevel ? sub.replace(/^Level\s+\d+\s*·\s*/, '') : sub) + (stone && stone !== 'None' ? ' · ' + stone : '');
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
    const counters = [['Days', stat('Days Passed')], ['Places', stat('Locations Discovered')], ['Quests', stat('Quests Completed')], ['Dragon souls', stat('Dragon Souls Collected')]]
      .filter(function (pair) { return Number.isFinite(pair[1]); });
    const column = counters.length ? Math.min(180, (ruleEnd - left) / counters.length) : 0;
    counters.forEach(function (pair, i) {
      const x = left + column * i + column / 2;
      ctx.textAlign = 'center';
      ctx.fillStyle = '#ffffff';
      ctx.font = font(400, 50);
      ctx.fillText(pair[1].toLocaleString('en-US'), x, 312);
      ctx.fillStyle = 'rgba(244,241,234,.5)';
      ctx.font = font(600, 14);
      ctx.fillText(pair[0].toUpperCase(), x, 340);
      if (i) { ctx.fillStyle = 'rgba(244,241,234,.14)'; ctx.fillRect(left + column * i, 270, 1, 76); }
      ctx.textAlign = 'left';
    });

    // Who travels with you.
    const party = companions();
    if (party.length) {
      ctx.fillStyle = 'rgba(244,241,234,.5)';
      ctx.font = font(600, 15);
      const labelWidth = spaced('TRAVELS WITH', left, 418, 4);
      const faces = await Promise.all(party.map(function (c) { return c.portrait ? loadImage(c.portrait) : Promise.resolve(null); }));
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

    ctx.fillStyle = 'rgba(244,241,234,.45)';
    ctx.font = font(600, 14);
    spaced('◇ DOVAHHUB', left, HEIGHT - 44, 4);
    const today = new Date().toLocaleDateString('en-GB', { day: 'numeric', month: 'short', year: 'numeric' });
    ctx.textAlign = 'right';
    ctx.fillText(today.toUpperCase(), WIDTH - 56, HEIGHT - 44);
    ctx.textAlign = 'left';
  }

  function open() {
    modal.hidden = false;
    picture = null;
    say('Taking your picture…');
    if (typeof window.dovahhubGetStats === 'function') window.dovahhubGetStats('');
    draw();
    clearTimeout(pictureTimer);
    if (typeof window.dovahhubCardPicture === 'function') {
      window.dovahhubCardPicture('{}');
      pictureTimer = setTimeout(function () { say('The picture is taking a while: the card is shown without it for now.'); }, 8000);
    } else {
      say('The picture is taken in Skyrim. This preview has none.');
    }
    $('card-save').focus();
  }
  function close() { modal.hidden = true; clearTimeout(pictureTimer); }

  function toBase64(bytes) {
    let binary = '';
    for (let i = 0; i < bytes.length; i += 0x8000) binary += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
    return btoa(binary);
  }

  function save() {
    if (saving) return;
    if (typeof window.dovahhubSaveCard !== 'function') { say('Saving works in Skyrim.'); return; }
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
      } catch (error) { say('This card could not be read back to save it.'); return; }
    }
    saving = true;
    say('Saving…');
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
      loadImage(reply.picture + '?t=' + Date.now()).then(function (image) { picture = image; draw(); say(image ? '' : 'The picture could not be loaded.'); });
    } else {
      picture = null;
      draw();
      say(reply && reply.reason === 'nomodel' ? 'Your 3D model isn’t showing, so the card has no picture. Open Character with your model visible, then make the card.' : 'The picture could not be taken.');
    }
  };
  window.dovahhubCardSaved = function (reply) {
    saving = false;
    say(reply && reply.ok ? 'Saved: ' + reply.text : (reply && reply.text) || 'The card could not be saved.');
  };

  $('character-card-open').addEventListener('click', open);
  $('card-close').addEventListener('click', close);
  $('card-save').addEventListener('click', save);
  $('card-hide-level').addEventListener('click', function () {
    hideLevel = !hideLevel;
    $('card-hide-level').setAttribute('aria-pressed', hideLevel ? 'true' : 'false');
    $('card-hide-level').textContent = hideLevel ? 'Show level' : 'Hide level';
    draw();
  });
  window.dovahhubCardClosed = close;
}());
