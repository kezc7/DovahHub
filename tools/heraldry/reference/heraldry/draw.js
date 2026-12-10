// DovahHeraldry: draws arms as SVG. Pure string work, no DOM. Every shape is made here from numbers; the result has
// no text, no scripts and no outside references, so DovahHub and other mods can show it anywhere.
(function (root) {
  'use strict';
  const H = (root.DovahHeraldry = root.DovahHeraldry || {});

  // Painted, not neon: the colours of enamel and dyed cloth.
  H.COLOURS_HEX = {
    or: '#d4a63a',
    argent: '#e9e6dc',
    gules: '#a8282d',
    azure: '#2c5c9b',
    vert: '#2f6e3f',
    sable: '#22201d',
    purpure: '#6a3b78',
  };
  const INK = '#15120f';           // outlines
  const INK_ON_SABLE = '#8d8a84';  // detail lines on a sable charge

  // ---- shields ----------------------------------------------------------------------------------------------------
  // All shapes share one 200 x 240 box. box: [x0, y0, x1, y1]; fess: the fess point; one: where a lone charge sits.
  H.SHAPE_DEFS = {
    heater: {
      d: 'M10 8H190V100C190 168 150 208 100 232C50 208 10 168 10 100Z',
      box: [10, 8, 190, 232], fess: [100, 104], one: [100, 110, 118],
    },
    kite: {
      d: 'M100 6C150 6 188 26 188 66C188 132 142 192 100 236C58 192 12 132 12 66C12 26 50 6 100 6Z',
      box: [12, 6, 188, 236], fess: [100, 92], one: [100, 92, 112],
    },
    round: {
      d: 'M6 120A94 94 0 1 1 194 120A94 94 0 1 1 6 120Z',
      box: [6, 26, 194, 214], fess: [100, 120], one: [100, 120, 116],
    },
    imperial: {
      d: 'M24 10H176L190 24V216L176 230H24L10 216V24Z',
      box: [10, 10, 190, 230], fess: [100, 116], one: [100, 118, 126],
    },
    banner: {
      d: 'M22 6H178V232L100 206L22 232Z',
      box: [22, 6, 178, 232], fess: [100, 106], one: [100, 106, 116],
    },
  };

  const f = (n) => String(Math.round(n * 10) / 10);
  const pts = (list) => 'M' + list.map((p) => f(p[0]) + ' ' + f(p[1])).join('L') + 'Z';
  const rect = (x, y, w, h) => pts([[x, y], [x + w, y], [x + w, y + h], [x, y + h]]);
  const BIG = 600;

  // a band of width w along the line through (cx, cy) in direction (dx, dy)
  function band(cx, cy, dx, dy, w) {
    const l = Math.hypot(dx, dy);
    const ux = dx / l, uy = dy / l, nx = -uy * w / 2, ny = ux * w / 2;
    return pts([
      [cx - ux * BIG + nx, cy - uy * BIG + ny],
      [cx + ux * BIG + nx, cy + uy * BIG + ny],
      [cx + ux * BIG - nx, cy + uy * BIG - ny],
      [cx - ux * BIG - nx, cy - uy * BIG - ny],
    ]);
  }

  function metrics(shape) {
    const s = H.SHAPE_DEFS[shape] || H.SHAPE_DEFS.heater;
    const [x0, y0, x1, y1] = s.box;
    return { s, x0, y0, x1, y1, W: x1 - x0, Ht: y1 - y0, fx: s.fess[0], fy: s.fess[1] };
  }

  // ---- fields -----------------------------------------------------------------------------------------------------
  // The second tincture's part of a divided field, as one path. The first tincture fills the whole shield under it.
  H.fieldRegion = function (division, shape) {
    const m = metrics(shape);
    const { x0, y0, x1, y1, W, Ht, fx, fy } = m;
    switch (division) {
      case 'perPale': return rect(fx, -BIG, BIG, 2 * BIG);
      case 'perFess': return rect(-BIG, fy, 2 * BIG, BIG);
      case 'perBend': return pts([[fx - BIG, fy - BIG], [fx + BIG, fy + BIG], [fx - BIG, fy + BIG]]);
      case 'perBendSinister': return pts([[fx + BIG, fy - BIG], [fx - BIG, fy + BIG], [fx + BIG, fy + BIG]]);
      case 'quarterly': return rect(fx, -BIG, BIG, BIG + fy) + rect(-BIG, fy, BIG + fx, BIG);
      case 'perChevron': {
        const ay = fy - Ht * 0.06;
        return pts([[fx, ay], [fx + BIG, ay + BIG], [fx - BIG, ay + BIG]]);
      }
      case 'gyronny': {
        let d = '';
        for (let k = 1; k < 8; k += 2) {
          const a1 = (k * Math.PI) / 4 - Math.PI / 2, a2 = ((k + 1) * Math.PI) / 4 - Math.PI / 2;
          d += pts([[fx, fy], [fx + Math.cos(a1) * BIG, fy + Math.sin(a1) * BIG], [fx + Math.cos(a2) * BIG, fy + Math.sin(a2) * BIG]]);
        }
        return d;
      }
      case 'paly': {
        let d = '';
        const w = W / 6;
        for (let k = 1; k < 6; k += 2) d += rect(x0 + k * w, -BIG, w, 2 * BIG);
        return d;
      }
      case 'barry': {
        let d = '';
        const h = Ht / 6;
        for (let k = 1; k < 6; k += 2) d += rect(-BIG, y0 + k * h, 2 * BIG, k === 5 ? BIG : h);
        return d;
      }
      case 'chequy': {
        let d = '';
        const c = W / 6;
        const rows = Math.ceil(Ht / c);
        for (let r = 0; r < rows; r++)
          for (let k = 0; k < 6; k++) if ((r + k) % 2 === 1) d += rect(x0 + k * c, y0 + r * c, c, c);
        return d;
      }
      default: return '';
    }
  };

  // ---- ordinaries ---------------------------------------------------------------------------------------------------
  // Returns {d} for a filled piece, or {stroke, width} for the bordure (the shield's own edge, drawn thick and clipped).
  H.ordinaryShape = function (ordinary, shape) {
    const m = metrics(shape);
    const { x0, y0, W, Ht, fx, fy, s } = m;
    switch (ordinary) {
      case 'chief': return { d: rect(-BIG, -BIG, 2 * BIG, BIG + y0 + Ht * 0.28) };
      case 'fess': return { d: rect(-BIG, fy - W * 0.15, 2 * BIG, W * 0.3) };
      case 'pale': return { d: rect(fx - W * 0.15, -BIG, W * 0.3, 2 * BIG) };
      case 'bend': return { d: band(fx, fy, 1, 1, W * 0.26) };
      case 'cross': return { d: rect(fx - W * 0.1, -BIG, W * 0.2, 2 * BIG) + rect(-BIG, fy - W * 0.1, 2 * BIG, W * 0.2) };
      case 'saltire': return { d: band(fx, fy, 1, 1, W * 0.2) + band(fx, fy, 1, -1, W * 0.2) };
      case 'chevron': {
        const ay = fy - Ht * 0.1, t = W * 0.22 * Math.SQRT2;
        return { d: pts([[fx - BIG, ay + BIG], [fx, ay], [fx + BIG, ay + BIG], [fx + BIG, ay + BIG + t], [fx, ay + t], [fx - BIG, ay + BIG + t]]) };
      }
      case 'bordure': return { stroke: s.d, width: W * 0.2 };
      default: return null;
    }
  };

  // ---- what is inside a shield -------------------------------------------------------------------------------------
  // Every shape is symmetrical about x = 100. half(y): the half-width at height y (0 outside), from the same numbers
  // as the outlines above; the curved edges are sampled from their Bezier curves.
  function cubicTable(p0, p1, p2, p3) {
    const out = [];
    for (let i = 0; i <= 48; i++) {
      const t = i / 48, u = 1 - t;
      const x = u * u * u * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t * t * t * p3[0];
      const y = u * u * u * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t * t * t * p3[1];
      out.push([y, Math.abs(x - 100)]);
    }
    return out.sort((a, b) => a[0] - b[0]);
  }
  function lookup(table, y) {
    if (y < table[0][0] || y > table[table.length - 1][0]) return null;
    for (let i = 1; i < table.length; i++) {
      if (y <= table[i][0]) {
        const [ya, ha] = table[i - 1], [yb, hb] = table[i];
        return yb === ya ? hb : ha + ((hb - ha) * (y - ya)) / (yb - ya);
      }
    }
    return table[table.length - 1][1];
  }
  const heaterFoot = cubicTable([190, 100], [190, 168], [150, 208], [100, 232]);
  const kiteTop = cubicTable([100, 6], [150, 6], [188, 26], [188, 66]);
  const kiteFoot = cubicTable([188, 66], [188, 132], [142, 192], [100, 236]);
  const INSIDE = {
    heater: (x, y) => y >= 8 && y <= 232 && Math.abs(x - 100) <= (y <= 100 ? 90 : lookup(heaterFoot, y) || 0),
    kite: (x, y) => Math.abs(x - 100) <= (y < 6 || y > 236 ? -1 : y <= 66 ? lookup(kiteTop, y) || 0 : lookup(kiteFoot, y) || 0),
    round: (x, y) => (x - 100) ** 2 + (y - 120) ** 2 <= 94 * 94,
    imperial: (x, y) => {
      const d = Math.abs(x - 100);
      if (y < 10 || y > 230 || d > 90) return false;
      return y < 24 ? d <= 76 + (y - 10) : y > 216 ? d <= 76 + (230 - y) : true;
    },
    banner: (x, y) => Math.abs(x - 100) <= 78 && y >= 6 && y <= 206 + (Math.abs(x - 100) / 78) * 26,
  };
  H.insideShield = (shape, x, y) => (INSIDE[shape] || INSIDE.heater)(x, y);

  // Shrink a spot, easing it towards the fess point (or the spot's own anchor, spot[3..4]), until the charge's box (inset, since the drawings don't reach
  // their corners) clears the shield's edge by a margin.
  function fit(shape, spot, margin) {
    const m = metrics(shape);
    let [cx, cy, s] = spot;
    const ax = spot.length > 3 ? spot[3] : m.fx, ay = spot.length > 4 ? spot[4] : m.fy;
    for (let i = 0; i < 30; i++) {
      const r = s * 0.43;
      const probes = [[-r, -r], [r, -r], [-r, r], [r, r], [0, -r * 1.08], [0, r * 1.08], [-r * 1.08, 0], [r * 1.08, 0]];
      const ok = probes.every(([dx, dy]) => {
        const k = 1 + margin / Math.max(1, Math.hypot(dx, dy));
        return H.insideShield(shape, cx + dx * k, cy + dy * k);
      });
      if (ok) break;
      s *= 0.96;
      cx += (ax - cx) * 0.04;
      cy += (ay - cy) * 0.04;
    }
    return [cx, cy, s];
  }

  // Where the charges go: [[cx, cy, size], ...] for the arms' ordinary on its shape.
  H.chargeSpots = function (ordinary, shape) {
    const m = metrics(shape);
    const { y0, y1, W, Ht, fx, fy, s } = m;
    const [ox, oy, os] = s.one;
    let spots;
    let margin = 5;
    switch (ordinary) {
      case 'bordure': spots = [[ox, oy, os * 1.04]]; margin = W * 0.2 / 2 + 5; break;
      case 'chief': {
        const top = y0 + Ht * 0.28;
        spots = [[ox, (top + y1) / 2 - Ht * 0.04, os * 0.92]];
        break;
      }
      case 'fess': {
        const a = (y0 + fy - W * 0.15) / 2, b = fy + W * 0.15 + (y1 - fy - W * 0.15) * 0.38, z = W * 0.34;
        spots = [[fx - W * 0.24, a, z], [fx + W * 0.24, a, z], [fx, b, z]];
        break;
      }
      case 'pale': spots = [[fx - W * 0.33, fy, W * 0.32], [fx + W * 0.33, fy, W * 0.32]]; break;
      case 'bend': spots = [[fx + W * 0.25, fy - Ht * 0.21, W * 0.36], [fx - W * 0.25, fy + Ht * 0.2, W * 0.36]]; break;
      case 'chevron': spots = [[fx - W * 0.27, y0 + Ht * 0.18, W * 0.3], [fx + W * 0.27, y0 + Ht * 0.18, W * 0.3], [fx, fy + Ht * 0.32, W * 0.28, fx, y1]]; break;
      case 'cross': {
        const z = W * 0.3, dx = W * 0.27;
        spots = [[fx - dx, fy - Ht * 0.21, z], [fx + dx, fy - Ht * 0.21, z], [fx - dx, fy + Ht * 0.19, z], [fx + dx, fy + Ht * 0.19, z]];
        break;
      }
      case 'saltire': {
        const z = W * 0.25;
        spots = [[fx, y0 + Ht * 0.13, z], [fx - W * 0.36, fy, z], [fx + W * 0.36, fy, z], [fx, fy + Ht * 0.33, z]];
        break;
      }
      default: spots = [[ox, oy, os * 1.3]];
    }
    return spots.map((spot) => fit(shape, spot, margin));
  };

  // ---- charges --------------------------------------------------------------------------------------------------------
  // H.CHARGE_ART (charges.js): id -> [{d, kind}], drawn in a 100 x 100 box. kind: "body" (the tincture, outlined),
  // "dark" (filled with ink: eyes, doors), "line" (ink strokes: feathers, ribs), "armed" and "langued" (claws, teeth and
  // tongues: drawn as the body here; the arms may give them their own tincture, DHR-18).
  function chargeMarkup(id, spots, tincture, pass) {
    const art = (H.CHARGE_ART || {})[id];
    if (!art) return '';
    const fill = H.COLOURS_HEX[tincture] || '#888';
    const line = tincture === 'sable' ? INK_ON_SABLE : INK;
    let out = '';
    for (const [cx, cy, size] of spots) {
      const k = size / 100;
      const sw = f(1.5 / k);
      out += `<g transform="translate(${f(cx - size / 2)} ${f(cy - size / 2)}) scale(${f(k * 1000) / 1000})">`;
      for (const part of art) {
        if (pass === 'outline') {
          if (part.kind === 'body') out += `<path d="${part.d}" fill="none" stroke="${INK}" stroke-width="${sw}" stroke-linejoin="round"/>`;
          continue;
        }
        if (part.kind === 'body') out += `<path d="${part.d}" fill="${fill}" fill-rule="evenodd"/>`;
        else if (part.kind === 'armed' || part.kind === 'langued') out += `<path d="${part.d}" fill="${fill}" fill-rule="evenodd" stroke="${line}" stroke-width="0.45" stroke-linejoin="round"/>`;
        else if (part.kind === 'dark') out += `<path d="${part.d}" fill="${line}"/>`;
        else if (part.kind === 'line') out += `<path d="${part.d}" fill="none" stroke="${line}" stroke-width="${f(1.1 / k)}" stroke-linecap="round" stroke-linejoin="round"/>`;
      }
      out += '</g>';
    }
    return out;
  }

  let counter = 0;

  // The arms as a standalone SVG document. opts: {id (a prefix for the clip ids; one is made when missing), size
  // (pixel width; the height follows), title (false by default: the shield never carries text)}.
  H.render = function (arms, opts) {
    opts = opts || {};
    const id = String(opts.id || 'dh' + (++counter).toString(36)).replace(/[^A-Za-z0-9_-]/g, '');
    const shape = H.SHAPE_DEFS[arms.shape] ? arms.shape : 'heater';
    const sd = H.SHAPE_DEFS[shape];
    const t = arms.tinctures || ['argent'];
    const hex = (x) => H.COLOURS_HEX[x] || '#888';
    const width = opts.size ? ` width="${opts.size}" height="${Math.round(opts.size * 1.2)}"` : '';
    const clip = `${id}-shield`;
    const region = arms.field !== 'plain' ? H.fieldRegion(arms.field, shape) : '';
    let body = '';

    // field
    body += `<rect x="0" y="0" width="200" height="240" fill="${hex(t[0])}"/>`;
    if (region) body += `<path d="${region}" fill="${hex(t[1])}" stroke="${INK}" stroke-width="1"/>`;

    // ordinary
    const o = arms.ordinary !== 'none' ? H.ordinaryShape(arms.ordinary, shape) : null;
    if (o && o.d) body += `<path d="${o.d}" fill="${hex(arms.ordinaryTincture)}" stroke="${INK}" stroke-width="1.6" stroke-linejoin="round"/>`;
    if (o && o.stroke) {
      body += `<path d="${o.stroke}" fill="none" stroke="${INK}" stroke-width="${f(o.width + 3.2)}"/>`;
      body += `<path d="${o.stroke}" fill="none" stroke="${hex(arms.ordinaryTincture)}" stroke-width="${f(o.width)}"/>`;
    }

    // charges
    if (arms.charge && arms.charge !== 'none') {
      const spots = H.chargeSpots(arms.ordinary, shape);
      if (arms.counterchanged && region) {
        // the second tincture over the first part, and the first over the second part
        body += chargeMarkup(arms.charge, spots, t[1], 'fill');
        body += `<g clip-path="url(#${id}-region)">${chargeMarkup(arms.charge, spots, t[0], 'fill')}</g>`;
      } else {
        body += chargeMarkup(arms.charge, spots, arms.chargeTincture, 'fill');
      }
      body += chargeMarkup(arms.charge, spots, null, 'outline');
    }

    const defs = `<defs><clipPath id="${clip}"><path d="${sd.d}"/></clipPath>` + (region ? `<clipPath id="${id}-region"><path d="${region}"/></clipPath>` : '') + '</defs>';
    return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 200 240"${width}>${defs}<g clip-path="url(#${clip})">${body}</g><path d="${sd.d}" fill="none" stroke="${INK}" stroke-width="3" stroke-linejoin="round"/></svg>`;
  };
})(typeof globalThis !== 'undefined' ? globalThis : this);
