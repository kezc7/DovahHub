// Generates the decorative SVG art in web/art/.
//
//   node scripts/generate-art.js
//
// All procedural (seeded, so the output is reproducible). Scenes are generic moods per
// category or school; the map is a stylised province with the nine hold capitals at
// roughly their real positions. The .svg files are committed; re-run only when the art
// changes. No dependencies beyond Node.

'use strict';

const fs = require('fs');
const path = require('path');

const OUT = path.join(__dirname, '..', 'web', 'art');

// --- utilities --------------------------------------------------------------

function mulberry32(seed) {
  let a = seed >>> 0;
  return function () {
    a = (a + 0x6D2B79F5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

const f = (n) => (Math.round(n * 10) / 10).toString();
const pts = (list) => list.map((p) => f(p[0]) + ',' + f(p[1])).join(' ');
const rnd = (rng, a, b) => a + rng() * (b - a);

function fbm(rng, n, amp, period = 32) {
  const out = new Array(n).fill(0);
  let a = amp;
  let p = period;
  while (p >= 1) {
    const knots = Math.ceil(n / p) + 2;
    const vals = Array.from({ length: knots }, () => rng() * 2 - 1);
    for (let i = 0; i < n; i++) {
      const t = i / p;
      const k = Math.floor(t);
      const u = t - k;
      const s = u * u * (3 - 2 * u);
      out[i] += (vals[k] * (1 - s) + vals[k + 1] * s) * a;
    }
    a *= 0.5;
    p = Math.floor(p / 2);
  }
  return out;
}

function svg(w, h, body, defs = '') {
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${w} ${h}" preserveAspectRatio="xMidYMid slice">` +
    (defs ? `<defs>${defs}</defs>` : '') + body + '</svg>\n';
}

function linear(id, stops, x2 = 0, y2 = 1) {
  return `<linearGradient id="${id}" x1="0" y1="0" x2="${x2}" y2="${y2}">` +
    stops.map(([o, c, op = 1]) => `<stop offset="${o}" stop-color="${c}" stop-opacity="${op}"/>`).join('') +
    '</linearGradient>';
}

function radial(id, stops, cx = 0.5, cy = 0.5, r = 0.5) {
  return `<radialGradient id="${id}" cx="${cx}" cy="${cy}" r="${r}">` +
    stops.map(([o, c, op = 1]) => `<stop offset="${o}" stop-color="${c}" stop-opacity="${op}"/>`).join('') +
    '</radialGradient>';
}

// A mountain range: triangular peaks unioned into one silhouette, roughened
// with fractal noise, then snow caps, shadowed faces and lit ridge lines on
// each peak that actually reaches the silhouette.
function mountains(o) {
  const {
    rng, x0 = 0, x1, bottom, count, minY, maxY,
    slope = [0.55, 1.15], fill, snow = null, snowPx = [18, 40],
    shade = 'rgba(0,0,0,0.28)', ridge = null, noise = 5, step = 3, peaks: fixed = []
  } = o;
  const peaks = fixed.map((p) => ({ ...p }));
  for (let i = 0; i < count; i++) {
    peaks.push({
      px: rnd(rng, x0, x1), py: rnd(rng, minY, maxY),
      sl: rnd(rng, slope[0], slope[1]), sr: rnd(rng, slope[0], slope[1])
    });
  }
  const n = Math.ceil((x1 - x0) / step) + 1;
  const nz = fbm(rng, n, noise, 16);
  const xs = [];
  const ys = [];
  for (let i = 0; i < n; i++) {
    const x = x0 + i * step;
    let y = bottom;
    for (const p of peaks) {
      const d = x - p.px;
      const yy = p.py + (d < 0 ? -d * p.sl : d * p.sr);
      if (yy < y) y = yy;
    }
    xs.push(x);
    ys.push(Math.min(bottom, y + nz[i] * Math.min(1, (bottom - y) / 60)));
  }
  const yAt = (x) => ys[Math.max(0, Math.min(n - 1, Math.round((x - x0) / step)))];
  let out = `<path d="M${f(x0)},${f(bottom)} L${pts(xs.map((x, i) => [x, ys[i]]))} L${f(x1)},${f(bottom)} Z" fill="${fill}"/>`;

  for (const p of peaks) {
    if (p.px < x0 || p.px > x1) continue;
    const tipY = yAt(p.px);
    if (tipY > p.py + noise + 3) continue; // hidden behind a taller neighbour
    const depth = rnd(rng, snowPx[0], snowPx[1]);
    const faceDepth = depth * rnd(rng, 2.2, 3.4);

    // shadowed right face: a wedge that follows the right slope down, then
    // cuts back diagonally toward the fall line under the tip
    const face = [[p.px, tipY]];
    let prevY = tipY;
    for (let x = p.px + step; x < x1; x += step) {
      const y = yAt(x);
      if (y > tipY + faceDepth || y < prevY - 2) break; // stop at a neighbour's upslope
      face.push([x, y]);
      prevY = y;
    }
    face.push([p.px + faceDepth * 0.12, tipY + faceDepth * 1.15]);
    out += `<polygon points="${pts(face)}" fill="${shade}"/>`;

    if (snow) {
      // the snow line is a smooth, streaky curve (continuous noise), never
      // per-sample random -- that reads as vertical stripes
      const xa = p.px - (depth * 1.6) / p.sl;
      const xb = p.px + (depth * 1.6) / p.sr;
      const m = Math.max(3, Math.ceil((xb - xa) / step));
      const streak = fbm(rng, m + 1, 0.35, 6);
      let top = [];
      let low = [];
      const flush = (x, y) => {
        if (top.length > 1) {
          top.push([x, y]); // taper to a point where the snow line meets the slope
          out += `<polygon points="${pts(top.concat(low.reverse()))}" fill="${snow}"/>`;
        }
        top = [];
        low = [];
      };
      for (let k = 0; k <= m; k++) {
        const x = xa + (k / m) * (xb - xa);
        const y = yAt(x);
        const u = Math.abs(x - p.px) / (x < p.px ? (depth * 1.6) / p.sl : (depth * 1.6) / p.sr);
        const edge = tipY + depth * (1 - 0.55 * u + streak[k]);
        if (y >= edge) {
          flush(x, y);
          continue;
        }
        if (top.length === 0 && k > 0) top.push([x - step, yAt(x - step)]), low.push([x - step, yAt(x - step)]);
        top.push([x, y]);
        low.push([x, edge]);
      }
      flush(xb, yAt(xb));
    }

    if (ridge) {
      const line = [[p.px, tipY]];
      let x = p.px;
      let y = tipY;
      for (let k = 0; k < 4; k++) {
        x -= rnd(rng, 0.5, 2.2) * (faceDepth / 40);
        y += faceDepth * rnd(rng, 0.18, 0.28);
        line.push([x, y]);
      }
      out += `<polyline points="${pts(line)}" fill="none" stroke="${ridge}" stroke-width="${f(Math.max(0.6, faceDepth / 90))}" stroke-linejoin="round"/>`;
    }
  }
  return out;
}

function pine(x, base, h, fill) {
  const w = h * 0.34;
  const p = [
    [x, base - h],
    [x + w * 0.42, base - h * 0.64], [x + w * 0.2, base - h * 0.64],
    [x + w * 0.72, base - h * 0.32], [x + w * 0.38, base - h * 0.32],
    [x + w, base - h * 0.05], [x + w * 0.1, base - h * 0.05],
    [x + w * 0.1, base], [x - w * 0.1, base],
    [x - w * 0.1, base - h * 0.05], [x - w, base - h * 0.05],
    [x - w * 0.38, base - h * 0.32], [x - w * 0.72, base - h * 0.32],
    [x - w * 0.2, base - h * 0.64], [x - w * 0.42, base - h * 0.64]
  ];
  return `<polygon points="${pts(p)}" fill="${fill}"/>`;
}

// A rolling hill with a band of pines along its crest.
function forest(o) {
  const { rng, x0 = 0, x1, baseY, amp, bottom, fill, minH, maxH, gap = [4, 11], edgeBoost = 0 } = o;
  const n = Math.ceil((x1 - x0) / 4) + 1;
  const nz = fbm(rng, n, amp, 64);
  const hill = (x) => baseY + nz[Math.max(0, Math.min(n - 1, Math.round((x - x0) / 4)))];
  let out = `<path d="M${f(x0)},${f(bottom)} L${pts(Array.from({ length: n }, (_, i) => [x0 + i * 4, hill(x0 + i * 4)]))} L${f(x1)},${f(bottom)} Z" fill="${fill}"/>`;
  for (let x = x0; x < x1; x += rnd(rng, gap[0], gap[1])) {
    const edge = edgeBoost ? Math.max(0, 1 - Math.min(x - x0, x1 - x) / ((x1 - x0) * 0.22)) : 0;
    const h = rnd(rng, minH, maxH) * (1 + edge * edgeBoost);
    out += pine(x, hill(x) + 3, h, fill);
  }
  return out;
}

function fogBand(id, y, h, w, opacity, color = '#c8d6e0') {
  return {
    defs: linear(id, [[0, color, 0], [0.5, color, opacity], [1, color, 0]]),
    body: `<rect x="0" y="${f(y)}" width="${w}" height="${f(h)}" fill="url(#${id})"/>`
  };
}

function clouds(rng, id, n, box, color, opacity) {
  let body = '';
  for (let i = 0; i < n; i++) {
    const cx = rnd(rng, box[0], box[2]);
    const cy = rnd(rng, box[1], box[3]);
    const rx = rnd(rng, 60, 220);
    body += `<ellipse cx="${f(cx)}" cy="${f(cy)}" rx="${f(rx)}" ry="${f(rx * rnd(rng, 0.18, 0.32))}" fill="url(#${id})" opacity="${f(rnd(rng, 0.5, 1) * 10) / 10}"/>`;
  }
  return { defs: radial(id, [[0, color, opacity], [1, color, 0]]), body };
}

function stars(rng, n, box, color = '#e9eef5') {
  let body = '';
  for (let i = 0; i < n; i++) {
    body += `<circle cx="${f(rnd(rng, box[0], box[2]))}" cy="${f(rnd(rng, box[1], box[3]))}" r="${f(rnd(rng, 0.4, 1.4))}" fill="${color}" opacity="${f(rnd(rng, 0.25, 0.9))}"/>`;
  }
  return body;
}

// --- backdrop: the full-screen misty range behind the whole shell ----------

function backdrop() {
  const rng = mulberry32(11);
  const W = 1920;
  const H = 1080;
  const fog1 = fogBand('fog1', 430, 300, W, 0.16);
  const fog2 = fogBand('fog2', 640, 260, W, 0.12);
  const fog3 = fogBand('fog3', 820, 200, W, 0.08);
  const cl = clouds(rng, 'cl', 14, [0, 120, W, 520], '#b9c8d4', 0.09);
  const defs = linear('sky', [[0, '#1c2835'], [0.45, '#141d27'], [1, '#070b0f']]) +
    radial('glow', [[0, '#9fb3c4', 0.22], [1, '#9fb3c4', 0]]) +
    radial('vig', [[0.55, '#000', 0], [1, '#000', 0.75]], 0.5, 0.45, 0.75) +
    fog1.defs + fog2.defs + fog3.defs + cl.defs;
  let body = `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  body += `<ellipse cx="1180" cy="260" rx="900" ry="420" fill="url(#glow)"/>`;
  body += cl.body;
  body += mountains({ rng, x1: W, bottom: H, count: 22, minY: 300, maxY: 560, fill: '#223040', snow: 'rgba(120,140,158,0.55)', snowPx: [30, 64], shade: 'rgba(8,12,18,0.32)', ridge: 'rgba(170,190,205,0.18)', noise: 8 });
  body += fog1.body;
  body += mountains({ rng, x1: W, bottom: H, count: 16, minY: 470, maxY: 700, fill: '#18222c', snow: 'rgba(95,112,126,0.5)', snowPx: [20, 42], shade: 'rgba(5,9,13,0.35)', ridge: 'rgba(150,170,185,0.12)', noise: 10 });
  body += fog2.body;
  body += forest({ rng, x1: W, baseY: 860, amp: 40, bottom: H, fill: '#0d1318', minH: 40, maxH: 110, edgeBoost: 1.6 });
  body += fog3.body;
  body += forest({ rng, x1: W, baseY: 985, amp: 30, bottom: H, fill: '#080c10', minH: 50, maxH: 140, gap: [6, 16], edgeBoost: 2.2 });
  body += `<rect width="${W}" height="${H}" fill="url(#vig)"/>`;
  return svg(W, H, body, defs);
}

// --- landscape: a snowy peak for the Inventory preview card -----------------

function landscape() {
  const rng = mulberry32(23);
  const W = 680;
  const H = 340;
  const cl = clouds(rng, 'cl', 9, [0, 20, W, 170], '#dfe7ee', 0.16);
  const fog = fogBand('fog', 170, 120, W, 0.22, '#dbe4ea');
  const defs = linear('sky', [[0, '#4a5b6b'], [0.6, '#2a3642'], [1, '#1a232c']]) +
    radial('sun', [[0, '#f2e6cf', 0.35], [1, '#f2e6cf', 0]]) + cl.defs + fog.defs;
  let body = `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  body += `<ellipse cx="520" cy="70" rx="260" ry="140" fill="url(#sun)"/>`;
  body += cl.body;
  body += mountains({ rng, x1: W, bottom: H, count: 6, minY: 120, maxY: 170, fill: '#3a4a58', snow: 'rgba(196,208,218,0.7)', snowPx: [12, 24], shade: 'rgba(20,28,36,0.3)', noise: 4 });
  body += mountains({
    rng, x1: W, bottom: H, count: 3, minY: 150, maxY: 190, fill: '#2b3945',
    snow: '#d6dfe6', snowPx: [58, 80], shade: 'rgba(16,22,30,0.45)', ridge: 'rgba(255,255,255,0.35)', noise: 5,
    peaks: [{ px: 330, py: 38, sl: 0.72, sr: 0.9 }]
  });
  body += fog.body;
  body += forest({ rng, x1: W, baseY: 285, amp: 16, bottom: H, fill: '#141c22', minH: 26, maxH: 60, edgeBoost: 1.8 });
  body += forest({ rng, x1: W, baseY: 318, amp: 10, bottom: H, fill: '#0b1015', minH: 30, maxH: 80, gap: [5, 13], edgeBoost: 2.4 });
  return svg(W, H, body, defs);
}

// --- empty inventory: a pack, sword, flask and book -------------------------

function emptyPack() {
  const W = 420;
  const H = 280;
  const line = '#8a929a';
  const dim = '#5f676f';
  const defs = linear('packFill', [[0, '#2e353d'], [1, '#191e24']]) +
    linear('bladeFill', [[0, '#c9d0d6'], [1, '#6f7880']], 1, 0) +
    linear('glass', [[0, '#40505c'], [1, '#1b242b']]) +
    radial('ground', [[0, '#000', 0.55], [1, '#000', 0]]);
  let b = `<ellipse cx="210" cy="252" rx="190" ry="22" fill="url(#ground)"/>`;
  // sword leaning behind the pack
  b += `<g transform="rotate(24 250 150)">` +
    `<circle cx="250" cy="10" r="7" fill="#3a3129" stroke="${line}" stroke-width="1.2"/>` +
    `<rect x="245" y="16" width="10" height="34" rx="3" fill="#2a2420" stroke="${dim}" stroke-width="1"/>` +
    `<rect x="224" y="50" width="52" height="9" rx="3" fill="#3a3129" stroke="${line}" stroke-width="1.2"/>` +
    `<path d="M243,59 L257,59 L258,210 L250,230 L242,210 Z" fill="url(#bladeFill)" stroke="${line}" stroke-width="1.2"/>` +
    `<line x1="250" y1="62" x2="250" y2="212" stroke="#eef2f5" stroke-opacity=".35" stroke-width="1"/></g>`;
  // bedroll on top
  b += `<rect x="118" y="58" width="150" height="34" rx="17" fill="#2a2e33" stroke="${line}" stroke-width="1.3"/>` +
    `<ellipse cx="135" cy="75" rx="10" ry="16" fill="#1f2328" stroke="${line}" stroke-width="1.2"/>` +
    `<path d="M138,63 C160,70 150,82 138,87" fill="none" stroke="${dim}" stroke-width="1"/>` +
    `<rect x="170" y="56" width="7" height="38" fill="#4a3d31" stroke="${dim}" stroke-width="1"/>` +
    `<rect x="220" y="56" width="7" height="38" fill="#4a3d31" stroke="${dim}" stroke-width="1"/>`;
  // pack body, flap and pocket
  b += `<path d="M108,98 C108,88 118,84 128,84 L262,84 C272,84 282,88 282,98 L290,226 C290,238 280,244 268,244 L122,244 C110,244 100,238 100,226 Z" fill="url(#packFill)" stroke="${line}" stroke-width="1.5"/>` +
    `<path d="M112,96 C150,82 240,82 278,96 L272,150 C230,166 160,166 118,150 Z" fill="#262c33" stroke="${line}" stroke-width="1.4"/>` +
    `<path d="M120,104 C160,94 230,94 270,104" fill="none" stroke="${dim}" stroke-width="1" stroke-dasharray="3 3"/>` +
    `<rect x="186" y="140" width="18" height="24" rx="3" fill="#5a4a36" stroke="#a3947c" stroke-width="1.2"/>` +
    `<rect x="191" y="146" width="8" height="10" rx="1.5" fill="none" stroke="#c4b596" stroke-width="1"/>` +
    `<path d="M136,178 L254,178 L250,232 L140,232 Z" fill="#20262c" stroke="${line}" stroke-width="1.3"/>` +
    `<path d="M136,178 C170,190 220,190 254,178" fill="none" stroke="${dim}" stroke-width="1"/>` +
    `<line x1="112" y1="120" x2="104" y2="220" stroke="${dim}" stroke-width="1"/>` +
    `<line x1="278" y1="120" x2="286" y2="220" stroke="${dim}" stroke-width="1"/>`;
  // flask
  b += `<rect x="309" y="140" width="14" height="10" rx="2" fill="#6b5640" stroke="${line}" stroke-width="1.1"/>` +
    `<path d="M311,150 L321,150 L321,166 C340,172 346,190 344,206 C341,228 324,238 316,238 C306,238 290,228 288,206 C286,190 292,172 311,166 Z" fill="url(#glass)" stroke="${line}" stroke-width="1.4"/>` +
    `<path d="M292,206 C296,222 306,232 316,232 C328,232 338,222 340,206 Z" fill="#6b2f33" opacity=".75"/>` +
    `<path d="M298,186 C300,178 306,174 310,173" fill="none" stroke="#dfe6ec" stroke-opacity=".45" stroke-width="2" stroke-linecap="round"/>`;
  // book
  b += `<path d="M268,238 L378,226 L388,246 L278,258 Z" fill="#2c2621" stroke="${line}" stroke-width="1.3"/>` +
    `<path d="M278,258 L388,246 L388,252 L279,264 Z" fill="#cfc4ad" opacity=".7" stroke="${dim}" stroke-width="1"/>` +
    `<path d="M300,242 L360,235" stroke="#a3947c" stroke-width="1.1"/>`;
  return svg(W, H, b, defs).replace('xMidYMid slice', 'xMidYMid meet');
}

// --- spell cards: a backlit hand cradling school-coloured flame ------------

const SCHOOLS = {
  alteration: { core: '#e4fbff', mid: '#7fd0e8', outer: '#2d7fa3', tint: '#12303c' },
  conjuration: { core: '#f1e6ff', mid: '#b48cff', outer: '#5a2fb0', tint: '#231637' },
  destruction: { core: '#fff3cf', mid: '#ff9a3c', outer: '#c2380f', tint: '#3a1a0e' },
  illusion: { core: '#fbe7ff', mid: '#dd7cf0', outer: '#8a2fa8', tint: '#2e1436' },
  restoration: { core: '#fffbe6', mid: '#ffd66b', outer: '#b8862a', tint: '#33290f' },
  shouts: { core: '#f2f7ff', mid: '#a9c6ea', outer: '#4f6f96', tint: '#18222f' },
  powers: { core: '#fffaf0', mid: '#e8cf8f', outer: '#8a6f3a', tint: '#28220f' },
  'active-effects': { core: '#effff4', mid: '#86e3a7', outer: '#2c8a57', tint: '#10291c' }
};

function capsule(x, y, angle, length, width) {
  return `<rect x="${f(-width / 2)}" y="${f(-length)}" width="${f(width)}" height="${f(length)}" rx="${f(width / 2)}" transform="translate(${f(x)} ${f(y)}) rotate(${f(angle)})"/>`;
}

function hand() {
  // A palm-up, cupped hand reaching in from the lower right, built from
  // overlapping primitives: stroked first (rim light), filled second, so
  // only the outer rim of the union shows. Each finger is two jointed
  // segments -- a knuckle segment pointing left, a tip curling upward.
  const shapes = [
    '<polygon points="500,318 700,378 700,470 574,470 488,356"/>',
    '<ellipse cx="462" cy="332" rx="64" ry="30" transform="rotate(-10 462 332)"/>'
  ];
  const fingers = [
    { x: 420, y: 316, l: 46, w: 21 },
    { x: 414, y: 328, l: 50, w: 21 },
    { x: 414, y: 341, l: 46, w: 20 },
    { x: 420, y: 353, l: 38, w: 18 }
  ];
  fingers.forEach((g, i) => {
    const a1 = -96 + i * 7;
    const r1 = (a1 * Math.PI) / 180;
    const ex = g.x + Math.sin(r1) * g.l;
    const ey = g.y - Math.cos(r1) * g.l;
    shapes.push(capsule(g.x, g.y, a1, g.l + g.w * 0.3, g.w));
    shapes.push(capsule(ex, ey, a1 + 58 - i * 4, g.l * 0.72, g.w * 0.92));
  });
  shapes.push(capsule(458, 312, -22, 48, 21));
  return shapes;
}

function flame(cx, base, h, w, lean, fill) {
  const tipX = cx + lean;
  const tipY = base - h;
  return `<path d="M${f(cx - w)},${f(base)} C${f(cx - w * 1.1)},${f(base - h * 0.45)} ${f(tipX - w * 0.2)},${f(base - h * 0.62)} ${f(tipX)},${f(tipY)} ` +
    `C${f(tipX + w * 0.15)},${f(base - h * 0.55)} ${f(cx + w * 1.15)},${f(base - h * 0.42)} ${f(cx + w)},${f(base)} ` +
    `Q${f(cx)},${f(base + w * 0.9)} ${f(cx - w)},${f(base)} Z" fill="${fill}"/>`;
}

function spell(school) {
  const c = SCHOOLS[school];
  const rng = mulberry32(school.length * 97 + 5);
  const W = 680;
  const H = 460;
  const defs = linear('bg', [[0, '#101820'], [1, '#07090c']]) +
    radial('tint', [[0, c.tint, 0.95], [1, c.tint, 0]]) +
    radial('glow', [[0, c.mid, 0.75], [0.35, c.outer, 0.35], [1, c.outer, 0]]) +
    linear('fOuter', [[0, c.outer, 0], [0.55, c.outer, 0.7], [1, c.mid, 0.9]]) +
    linear('fMid', [[0, c.mid, 0], [0.5, c.mid, 0.85], [1, c.core, 1]]) +
    linear('fCore', [[0, c.core, 0], [0.6, c.core, 0.9], [1, '#ffffff', 1]]);
  let b = `<rect width="${W}" height="${H}" fill="url(#bg)"/>`;
  b += `<ellipse cx="400" cy="200" rx="420" ry="300" fill="url(#tint)"/>`;
  b += mountains({ rng, x1: W, bottom: H, count: 7, minY: 250, maxY: 330, fill: '#0c1117', snow: 'rgba(90,104,116,0.35)', snowPx: [8, 16], shade: 'rgba(0,0,0,0.3)', noise: 5 });
  b += `<ellipse cx="400" cy="210" rx="280" ry="220" fill="url(#glow)"/>`;
  // flames rise out of the cupped palm and lean away from the wrist
  const fl = [
    [412, 318, 250, 70, -46, 'url(#fOuter)'], [372, 312, 170, 44, -34, 'url(#fOuter)'], [452, 314, 190, 46, -20, 'url(#fOuter)'],
    [414, 318, 190, 46, -32, 'url(#fMid)'], [388, 314, 128, 30, -22, 'url(#fMid)'], [440, 316, 138, 30, -14, 'url(#fMid)'],
    [414, 318, 118, 22, -18, 'url(#fCore)']
  ];
  for (let i = 0; i < 90; i++) {
    const a = rnd(rng, -2.7, -0.5);
    const r = rnd(rng, 40, 320);
    const x = 410 + Math.cos(a) * r;
    const y = 250 + Math.sin(a) * r * 0.85;
    b += `<circle cx="${f(x)}" cy="${f(y)}" r="${f(rnd(rng, 0.8, 3.2))}" fill="${rng() < 0.5 ? c.core : c.mid}" opacity="${f(rnd(rng, 0.35, 0.95))}"/>`;
  }
  const shapes = hand();
  b += `<g fill="none" stroke="${c.mid}" stroke-opacity=".55" stroke-width="4">${shapes.join('')}</g>`;
  b += `<g fill="#0b0e12">${shapes.join('')}</g>`;
  // light spilling onto the palm and fingertips from the flame above
  b += `<ellipse cx="430" cy="318" rx="80" ry="26" fill="url(#glow)" opacity=".8"/>`;
  for (const [x, y, h, w, lean, fill] of fl) {
    b += flame(x, y, h, w, lean, fill);
  }
  return svg(W, H, b, defs);
}

// --- quest scene: a lone figure watching a lit castle across a lake --------

// A cloaked figure seen from behind, fur-mantled, a sword across the back,
// standing on the foreground ledge of every quest scene.
function watcher(fill = '#04070a', fold = '#1b2733', at = 'translate(246 206) scale(0.94)') {
  return `<g transform="${at}" fill="${fill}">` +
    '<path d="M86,56 L112,-4 L117,-2 L93,60 Z"/>' +
    '<rect x="100" y="0" width="26" height="6" rx="2" transform="rotate(22 113 3)"/>' +
    '<circle cx="118" cy="-9" r="5"/>' +
    '<path d="M60,6 C73,6 81,17 81,31 C81,41 77,49 71,54 L49,54 C43,49 39,41 39,31 C39,17 47,6 60,6 Z"/>' +
    '<path d="M24,72 L32,58 C40,50 50,48 60,48 C70,48 80,50 88,58 L96,72 L104,76 L96,80 L102,90 L90,88 L30,88 L18,90 L24,80 L16,76 Z"/>' +
    '<path d="M26,84 L94,84 C98,130 104,190 110,236 L100,232 L92,242 L80,234 L68,244 L56,235 L46,243 L34,234 L22,242 L10,236 C16,190 22,130 26,84 Z"/>' +
    '<path d="M44,238 L56,238 L56,262 L42,262 Z M64,238 L76,238 L78,262 L64,262 Z"/>' +
    '</g>' +
    `<g stroke="${fold}" stroke-width="1.2" fill="none" opacity=".7" transform="${at}">` +
    '<path d="M44,96 C42,140 40,190 38,232 M60,96 L60,236 M76,96 C78,140 80,190 82,232"/>' +
    '<path d="M28,84 C48,92 72,92 92,84"/></g>';
}


function questScene() {
  const rng = mulberry32(41);
  const W = 1200;
  const H = 520;
  const fog = fogBand('fog', 250, 120, W, 0.14, '#a9bccc');
  const cl = clouds(rng, 'cl', 10, [0, 30, W, 200], '#8ea3b6', 0.12);
  const defs = linear('sky', [[0, '#0a121c'], [0.55, '#15212e'], [1, '#1e2b3a']]) +
    radial('moon', [[0, '#e6eef6', 0.5], [0.2, '#c7d4e0', 0.18], [1, '#c7d4e0', 0]]) +
    linear('lake', [[0, '#162330'], [1, '#070b10']]) +
    radial('win', [[0, '#ffcf7a', 0.95], [1, '#ff9a3c', 0]]) +
    linear('fade', [[0, '#05080b', 0], [1, '#05080b', 0.9]]) + fog.defs + cl.defs;
  let b = `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  b += stars(rng, 140, [0, 0, W, 220]);
  b += `<circle cx="930" cy="80" r="160" fill="url(#moon)"/><circle cx="930" cy="80" r="16" fill="#e8eef4" opacity=".85"/>`;
  b += cl.body;
  b += mountains({ rng, x1: W, bottom: 340, count: 14, minY: 110, maxY: 230, fill: '#1a2532', snow: 'rgba(150,168,184,0.55)', snowPx: [14, 30], shade: 'rgba(5,9,14,0.38)', ridge: 'rgba(200,215,228,0.16)', noise: 6 });
  b += fog.body;
  b += mountains({ rng, x1: W, bottom: 360, count: 10, minY: 230, maxY: 300, fill: '#111a23', snow: 'rgba(100,116,130,0.35)', snowPx: [8, 16], noise: 5 });

  // castle on its rock
  const castle = [];
  castle.push('<path d="M560,360 L610,300 L650,290 L700,250 L760,244 L830,262 L880,290 L930,300 L990,360 Z" fill="#0d141b"/>');
  const towers = [
    [690, 176, 26, 80], [730, 150, 30, 104], [772, 190, 22, 66], [808, 170, 28, 88], [850, 204, 22, 64],
    [640, 226, 22, 48], [900, 232, 20, 44], [760, 120, 16, 60]
  ];
  for (const [x, y, w, h] of towers) {
    castle.push(`<rect x="${x}" y="${y}" width="${w}" height="${h + 80}" fill="#0f171f"/>`);
    castle.push(`<polygon points="${x - 4},${y} ${x + w / 2},${y - w * 1.3} ${x + w + 4},${y}" fill="#0c1319"/>`);
  }
  castle.push('<rect x="650" y="236" width="260" height="70" fill="#0f171f"/>');
  for (let x = 650; x < 910; x += 12) castle.push(`<rect x="${x}" y="230" width="7" height="8" fill="#0f171f"/>`);
  let windows = '';
  const lit = (x, y, s) => `<circle cx="${f(x)}" cy="${f(y)}" r="${f(5 * s)}" fill="url(#win)" opacity=".45"/><rect x="${f(x - 1.3 * s)}" y="${f(y - 2.4 * s)}" width="${f(2.6 * s)}" height="${f(4.8 * s)}" fill="#ffd58a"/>`;
  for (const [x, y, w, h] of towers) {
    const rows = Math.max(1, Math.floor(h / 28));
    for (let r = 0; r < rows; r++) {
      if (rng() < 0.35) continue;
      windows += lit(x + w / 2, y + 14 + r * 26, 1);
    }
  }
  for (let x = 664; x < 900; x += 22) {
    if (rng() < 0.45) windows += lit(x, 262, 0.9);
    if (rng() < 0.3) windows += lit(x + 8, 284, 0.9);
  }
  for (let i = 0; i < 12; i++) windows += lit(rnd(rng, 620, 950), rnd(rng, 318, 348), 0.75);
  const castleSvg = castle.join('') + windows;
  b += castleSvg;

  // lake with a faint reflection
  b += '<rect x="0" y="352" width="1200" height="168" fill="url(#lake)"/>';
  b += `<g transform="translate(0 712) scale(1 -1)" opacity=".18">${castleSvg}</g>`;
  b += '<rect x="0" y="352" width="1200" height="168" fill="url(#lake)" opacity=".55"/>';
  for (let i = 0; i < 40; i++) {
    const y = rnd(rng, 360, 500);
    const x = rnd(rng, 860, 1000) + (y - 360) * 0.1;
    b += `<rect x="${f(x)}" y="${f(y)}" width="${f(rnd(rng, 10, 60))}" height="1.3" fill="#dfe8f0" opacity="${f(rnd(rng, 0.08, 0.3))}"/>`;
  }
  b += '<path d="M1010,430 L1070,430 L1060,442 L1022,442 Z" fill="#070b0f"/><line x1="1040" y1="430" x2="1040" y2="396" stroke="#070b0f" stroke-width="2"/><path d="M1041,398 L1041,428 L1062,428 Z" fill="#0c1218"/>';

  // foreground ledge, pines and the watcher
  b += forest({ rng, x0: 0, x1: 260, baseY: 300, amp: 30, bottom: H, fill: '#070a0d', minH: 70, maxH: 190, gap: [10, 22] });
  b += '<path d="M0,452 C120,440 250,438 350,452 C410,462 460,486 500,520 L0,520 Z" fill="#06090c"/>';
  b += '<path d="M70,452 L140,444 L210,448" fill="none" stroke="#1d2730" stroke-width="2"/>';
  b += watcher();
  b += `<rect x="0" y="360" width="${W}" height="160" fill="url(#fade)"/>`;
  return svg(W, H, b, defs);
}

// --- location cards: a generic scene per location category -----------------

function sceneBase(rng, W, H, warm) {
  const fog = fogBand('fog', 190, 110, W, 0.2, warm ? '#e8d9bf' : '#c9d6e0');
  const cl = clouds(rng, 'cl', 8, [0, 20, W, 160], warm ? '#f3dcb0' : '#cfdbe5', 0.18);
  const defs = (warm
    ? linear('sky', [[0, '#465463'], [0.55, '#7b6f60'], [1, '#c3945a']])
    : linear('sky', [[0, '#34424f'], [0.6, '#27323c'], [1, '#1a2229']])) +
    radial('sun', [[0, warm ? '#ffe3a8' : '#dfe7ee', 0.5], [1, '#ffe3a8', 0]]) +
    radial('win', [[0, '#ffcf7a', 0.95], [1, '#ff9a3c', 0]]) + fog.defs + cl.defs;
  let b = `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  b += `<ellipse cx="${W * 0.72}" cy="${H * 0.42}" rx="260" ry="150" fill="url(#sun)"/>`;
  b += cl.body;
  b += mountains({ rng, x1: W, bottom: H, count: 8, minY: 90, maxY: 180, fill: warm ? '#4a5260' : '#33414e', snow: 'rgba(214,222,229,0.75)', snowPx: [14, 28], shade: 'rgba(15,20,28,0.35)', ridge: 'rgba(255,255,255,0.22)', noise: 4 });
  b += fog.body;
  return { defs, body: b };
}

function houses(rng, x0, x1, groundY, n, scale, fill, roof) {
  let b = '';
  for (let i = 0; i < n; i++) {
    const w = rnd(rng, 26, 48) * scale;
    const h = rnd(rng, 18, 30) * scale;
    const x = rnd(rng, x0, x1 - w);
    const y = groundY(x + w / 2) - h;
    b += `<rect x="${f(x)}" y="${f(y)}" width="${f(w)}" height="${f(h + 6)}" fill="${fill}"/>`;
    b += `<polygon points="${f(x - 4 * scale)},${f(y)} ${f(x + w / 2)},${f(y - h * 0.8)} ${f(x + w + 4 * scale)},${f(y)}" fill="${roof}"/>`;
    if (rng() < 0.7) {
      const wx = x + rnd(rng, 0.2, 0.7) * w;
      const wy = y + h * 0.35;
      b += `<circle cx="${f(wx)}" cy="${f(wy)}" r="${f(6 * scale)}" fill="url(#win)" opacity=".55"/><rect x="${f(wx - 2 * scale)}" y="${f(wy - 3 * scale)}" width="${f(4 * scale)}" height="${f(6 * scale)}" fill="#ffd28a"/>`;
    }
  }
  return b;
}

function location(kind) {
  const rng = mulberry32(kind.length * 131 + kind.charCodeAt(0));
  const W = 680;
  const H = 400;
  const warm = kind === 'city' || kind === 'town' || kind === 'settlement';
  const base = sceneBase(rng, W, H, warm);
  let b = base.body;
  const dark = '#141a20';
  const darker = '#0c1115';
  const roof = '#1d242b';

  if (kind === 'city') {
    b += '<path d="M40,400 C120,330 200,300 260,250 C300,215 380,212 420,250 C480,300 560,330 660,400 Z" fill="#1a2027"/>';
    b += '<path d="M130,340 L200,300 L260,270 L300,262 L400,262 L440,272 L500,300 L570,340" fill="none" stroke="#2b333b" stroke-width="6"/>';
    b += houses(rng, 130, 560, (x) => 262 + Math.abs(x - 350) * 0.32 + 30, 26, 0.8, dark, roof);
    b += '<rect x="300" y="170" width="100" height="84" fill="#161c22"/><polygon points="290,172 350,120 410,172" fill="#1d242b"/>';
    b += '<rect x="330" y="120" width="40" height="52" fill="#161c22"/><polygon points="324,122 350,84 376,122" fill="#1f262d"/>';
    b += '<circle cx="350" cy="206" r="10" fill="url(#win)" opacity=".7"/><rect x="346" y="198" width="8" height="16" fill="#ffd28a"/>';
    b += '<path d="M150,400 C220,366 300,350 350,350 C400,350 480,366 550,400 Z" fill="#11161b"/>';
  } else if (kind === 'town' || kind === 'settlement') {
    b += forest({ rng, x1: W, baseY: 285, amp: 12, bottom: H, fill: '#1a2128', minH: 30, maxH: 60 });
    const ground = (x) => 300 + Math.sin(x / 90) * 6;
    b += `<path d="M0,${H} L0,300 C200,292 480,308 ${W},296 L${W},${H} Z" fill="#171d23"/>`;
    b += houses(rng, 80, 600, ground, kind === 'town' ? 9 : 5, 1.4, dark, roof);
    for (let i = 0; i < 4; i++) {
      const x = rnd(rng, 120, 560);
      b += `<path d="M${f(x)},250 C${f(x - 10)},230 ${f(x + 14)},215 ${f(x + 4)},190 C${f(x - 6)},170 ${f(x + 12)},160 ${f(x + 6)},140" fill="none" stroke="#d9dfe4" stroke-opacity=".12" stroke-width="7" stroke-linecap="round"/>`;
    }
    b += `<path d="M0,${H} L0,350 C220,340 460,356 ${W},344 L${W},${H} Z" fill="#0f1418"/>`;
  } else if (kind === 'camp') {
    b += forest({ rng, x1: W, baseY: 280, amp: 14, bottom: H, fill: '#161d23', minH: 40, maxH: 90, edgeBoost: 1.5 });
    b += `<path d="M0,${H} L0,310 C220,300 460,316 ${W},304 L${W},${H} Z" fill="#12181d"/>`;
    b += '<polygon points="170,330 240,230 310,330" fill="#2a2621"/><polygon points="240,230 255,330 310,330" fill="#1c1916"/>';
    b += '<polygon points="380,326 430,256 480,326" fill="#26221d"/><polygon points="430,256 440,326 480,326" fill="#1a1714"/>';
    b += '<circle cx="340" cy="332" r="70" fill="url(#win)" opacity=".45"/>';
    b += flame(340, 336, 42, 12, -3, '#ffb347') + flame(340, 336, 26, 7, 2, '#fff0c2');
    b += '<path d="M318,340 L362,332 M320,332 L360,340" stroke="#3a2a1c" stroke-width="5" stroke-linecap="round"/>';
  } else if (kind === 'dungeon') {
    b += '<path d="M0,400 L0,190 C60,170 120,120 200,140 C260,150 300,110 380,120 C460,130 520,170 580,160 C630,150 660,180 680,190 L680,400 Z" fill="#1a2027"/>';
    b += mountains({ rng, x0: 120, x1: 580, bottom: 400, count: 6, minY: 130, maxY: 190, fill: '#161b21', shade: 'rgba(0,0,0,0.35)', noise: 6 });
    b += '<path d="M270,360 L270,262 C270,226 300,204 340,204 C380,204 410,226 410,262 L410,360 Z" fill="#050709"/>';
    b += '<path d="M252,362 L252,258 C252,210 292,184 340,184 C388,184 428,210 428,258 L428,362 L410,362 L410,262 C410,226 380,204 340,204 C300,204 270,226 270,262 L270,362 Z" fill="#2a3139"/>';
    b += '<rect x="226" y="228" width="22" height="134" fill="#262c33"/><rect x="432" y="228" width="22" height="134" fill="#262c33"/>';
    b += '<polygon points="216,232 237,196 258,232" fill="#20262c"/><polygon points="422,232 443,196 464,232" fill="#20262c"/>';
    b += '<ellipse cx="340" cy="330" rx="50" ry="30" fill="#7fb3d6" opacity=".08"/>';
    b += '<path d="M180,400 L230,362 L450,362 L500,400 Z" fill="#12171c"/>';
  } else if (kind === 'fortress') {
    b += '<path d="M60,400 C140,320 220,300 300,286 L420,286 C500,300 580,330 640,400 Z" fill="#1a2027"/>';
    const wallY = 250;
    b += `<rect x="190" y="${wallY}" width="300" height="60" fill="${dark}"/>`;
    for (let x = 190; x < 490; x += 14) b += `<rect x="${x}" y="${wallY - 8}" width="8" height="9" fill="${dark}"/>`;
    for (const [x, w, h] of [[170, 44, 110], [330, 50, 150], [470, 44, 110]]) {
      b += `<rect x="${x}" y="${310 - h}" width="${w}" height="${h}" fill="#171d23"/>`;
      for (let k = x; k < x + w; k += 11) b += `<rect x="${k}" y="${302 - h}" width="7" height="9" fill="#171d23"/>`;
    }
    b += '<path d="M330,310 L330,282 C330,270 380,270 380,282 L380,310 Z" fill="#050709"/>';
    b += '<circle cx="355" cy="200" r="8" fill="url(#win)" opacity=".6"/><rect x="352" y="194" width="6" height="12" fill="#ffd28a"/>';
    b += '<path d="M0,400 L0,360 C200,340 480,350 680,362 L680,400 Z" fill="#0f1418"/>';
  } else {
    b += forest({ rng, x1: W, baseY: 300, amp: 10, bottom: H, fill: '#151b21', minH: 26, maxH: 58, edgeBoost: 2 });
    b += `<path d="M0,${H} L0,318 C240,306 440,322 ${W},312 L${W},${H} Z" fill="#11161b"/>`;
    b += '<path d="M310,320 L318,170 L340,150 L362,172 L368,320 Z" fill="#20262d"/>';
    b += '<path d="M318,170 L340,150 L362,172 L348,178 Z" fill="#2c343c"/>';
    b += '<circle cx="341" cy="226" r="30" fill="#8fc6ff" opacity=".12"/>';
    b += '<path d="M341,208 L353,226 L341,244 L329,226 Z M341,214 L341,238 M333,226 L349,226" fill="none" stroke="#a8d4ff" stroke-opacity=".7" stroke-width="2"/>';
    b += '<path d="M260,326 C300,318 380,318 420,326 L430,336 L250,336 Z" fill="#0c1014"/>';
  }
  return svg(W, H, b, base.defs);
}

// --- map: a stylized province, sea to the north, peaks everywhere else ------

// Approximate positions of the nine hold capitals on a 1000x560 canvas,
// matching the vanilla province layout. Shared with web/index.html's pins.
const CAPITALS = {
  Solitude: [300, 90], Dawnstar: [530, 80], Winterhold: [752, 96], Morthal: [388, 170],
  Markarth: [96, 262], Whiterun: [470, 292], Windhelm: [760, 226], Falkreath: [362, 448], Riften: [800, 460]
};

function map() {
  const rng = mulberry32(73);
  const W = 1000;
  const H = 560;
  const defs = linear('land', [[0, '#27313a'], [0.55, '#212a32'], [1, '#1a2128']]) +
    linear('sea', [[0, '#0b1116'], [1, '#141d24']]) +
    radial('plain', [[0, '#39433f', 0.9], [1, '#39433f', 0]]) +
    radial('cloud', [[0, '#c9d4dc', 0.5], [1, '#c9d4dc', 0]]) +
    radial('vig', [[0.6, '#000', 0], [1, '#05080b', 0.85]], 0.5, 0.5, 0.72) +
    linear('peakLit', [[0, '#b9c6cf'], [1, '#6f7c86']], 1, 1);

  let b = `<rect width="${W}" height="${H}" fill="url(#land)"/>`;

  // northern coastline (Sea of Ghosts) with a few islands and floes
  const n = 101;
  const cn = fbm(rng, n, 14, 16);
  const coast = [];
  for (let i = 0; i < n; i++) {
    const x = (i / (n - 1)) * W;
    const bay = 40 * Math.sin(x / 90) + 24 * Math.sin(x / 37 + 1.3);
    coast.push([x, 58 + bay * 0.5 + cn[i] + (x > 640 ? 18 : 0) - (x < 200 ? 6 : 0)]);
  }
  b += `<path d="M0,0 L${W},0 L${pts(coast.slice().reverse())} Z" fill="url(#sea)"/>`;
  b += `<polyline points="${pts(coast)}" fill="none" stroke="#56636d" stroke-opacity=".55" stroke-width="1.4"/>`;
  for (let i = 0; i < 26; i++) {
    const x = rnd(rng, 20, 980);
    const y = rnd(rng, 6, 44);
    const s = rnd(rng, 3, 11);
    b += `<polygon points="${pts([[x - s, y], [x - s * 0.3, y - s * 0.5], [x + s, y - s * 0.2], [x + s * 0.6, y + s * 0.4]])}" fill="#8796a1" opacity="${f(rnd(rng, 0.25, 0.6))}"/>`;
  }

  // the tundra around Whiterun is flat and pale
  b += '<ellipse cx="470" cy="300" rx="200" ry="110" fill="url(#plain)"/>';
  b += '<ellipse cx="620" cy="260" rx="120" ry="90" fill="url(#plain)" opacity=".6"/>';

  // lakes and rivers
  const lakes = [[330, 408, 46, 14, -12], [812, 418, 38, 16, 8], [230, 300, 16, 7, 0], [600, 150, 18, 8, 20], [690, 340, 14, 6, 0]];
  for (const [x, y, rx, ry, a] of lakes) {
    b += `<ellipse cx="${x}" cy="${y}" rx="${rx}" ry="${ry}" transform="rotate(${a} ${x} ${y})" fill="#101a21" stroke="#4b5a64" stroke-opacity=".6"/>`;
  }
  const river = (d) => `<path d="${d}" fill="none" stroke="#3f5260" stroke-opacity=".75" stroke-width="2.2" stroke-linecap="round"/>`;
  b += river('M372,404 C420,380 440,340 468,320 C500,296 540,250 560,200 C580,150 560,110 540,78');
  b += river('M806,420 C780,380 760,330 770,290 C780,250 770,230 760,226 C748,200 760,160 780,120');
  b += river('M468,320 C400,300 330,300 240,300 C180,300 140,280 100,262');
  b += river('M388,172 C360,140 340,120 310,96');

  // roads between the capitals
  const road = (a, c, via) => {
    const p = CAPITALS[a];
    const q = CAPITALS[c];
    const mx = (p[0] + q[0]) / 2 + (via || 0);
    const my = (p[1] + q[1]) / 2 - (via || 0) * 0.3;
    return `<path d="M${p[0]},${p[1]} Q${f(mx)},${f(my)} ${q[0]},${q[1]}" fill="none" stroke="#d9c9a3" stroke-opacity=".22" stroke-width="1.4" stroke-dasharray="5 4"/>`;
  };
  b += road('Whiterun', 'Morthal', 20) + road('Morthal', 'Solitude', -10) + road('Whiterun', 'Windhelm', -30) +
    road('Whiterun', 'Riften', 30) + road('Whiterun', 'Falkreath', -20) + road('Whiterun', 'Markarth', 30) +
    road('Windhelm', 'Winterhold', 10) + road('Windhelm', 'Dawnstar', -20) + road('Windhelm', 'Riften', 20);

  // Elevation field: mountain walls around the borders and in the Reach,
  // broken up by 2D value noise; carved flat for the plains, lakes, marsh
  // and the towns themselves. Peaks are placed where it's high, sized by
  // how high, and drawn back-to-front so they mass into ranges.
  const gridN = 24;
  const grid = Array.from({ length: (gridN + 2) * (gridN + 2) }, () => rng());
  const vnoise = (x, y, scale) => {
    const gx = (x / W) * scale;
    const gy = (y / H) * scale;
    const ix = Math.floor(gx);
    const iy = Math.floor(gy);
    const sx = gx - ix;
    const sy = gy - iy;
    const wrap = (v) => ((v % gridN) + gridN) % gridN;
    const g = (a, c) => grid[(wrap(c) + 1) * (gridN + 2) + wrap(a) + 1];
    const lerp = (a, c, t) => a + (c - a) * (t * t * (3 - 2 * t));
    return lerp(lerp(g(ix, iy), g(ix + 1, iy), sx), lerp(g(ix, iy + 1), g(ix + 1, iy + 1), sx), sy);
  };
  const bump = (x, y, cx, cy, rx, ry) => Math.exp(-(((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2));
  const elevation = (x, y) => {
    const edge = Math.max(0, 1 - Math.min(x, W - x, H - y) / 230);
    let e = 0.58 * vnoise(x, y, 7) + 0.32 * vnoise(x, y, 16) + 0.42 * edge;
    e += 0.35 * bump(x, y, 110, 300, 150, 230); // the Reach
    e += 0.2 * bump(x, y, 600, 470, 260, 90); // southern ranges
    e += 0.6 * bump(x, y, 552, 318, 34, 26); // the great peak
    e -= 0.75 * bump(x, y, 470, 300, 175, 95); // the tundra
    e -= 0.35 * bump(x, y, 640, 270, 90, 70); // eastern flats
    e -= 0.45 * bump(x, y, 380, 150, 90, 38); // the marsh
    e -= 0.6 * bump(x, y, 330, 408, 70, 30) + 0.6 * bump(x, y, 812, 418, 60, 30);
    for (const [name, [cx, cy]] of Object.entries(CAPITALS)) {
      if (name !== 'Whiterun') e -= 0.55 * bump(x, y, cx, cy, 34, 26);
    }
    return e;
  };

  // Polygons are batched into one <path> per fill (per row of peaks, so
  // back-to-front overlap still holds) -- thousands of separate elements
  // made the file several times larger for no visual difference.
  const sub = (list) => 'M' + list.map((p) => f(p[0]) + ',' + f(p[1])).join('L') + 'Z';

  // forests: little pines in the south and west, the Rift in autumn gold
  const pine = { '#1b271f': '', '#5a4a2a': '', '#6b5731': '' };
  for (let y = 120; y < H; y += 8) {
    for (let x = 0; x < W; x += 8) {
      const px = x + rnd(rng, -4, 4);
      const py = y + rnd(rng, -4, 4);
      const e = elevation(px, py);
      const woods = bump(px, py, 380, 470, 210, 90) * 1.2 + bump(px, py, 790, 470, 160, 80) * 1.2 + bump(px, py, 230, 230, 120, 80) * 0.7;
      if (e > 0.6 || woods * rng() < 0.3) continue;
      const rift = bump(px, py, 790, 470, 160, 90);
      const col = rift > 0.4 && rng() < 0.7 ? (rng() < 0.5 ? '#5a4a2a' : '#6b5731') : '#1b271f';
      const s = rnd(rng, 2.6, 4);
      pine[col] += sub([[px, py - s * 2.3], [px + s, py], [px - s, py]]);
    }
  }
  for (const [col, d] of Object.entries(pine)) b += `<path d="${d}" fill="${col}"/>`;

  const rows = new Map();
  for (let y = 40; y < H + 10; y += 10) {
    for (let x = -10; x < W + 10; x += 10) {
      const px = x + rnd(rng, -5, 5);
      const py = y + rnd(rng, -5, 5);
      const ci = Math.max(0, Math.min(n - 1, Math.round((px / W) * (n - 1))));
      if (py < coast[ci][1] + 14) continue;
      const e = elevation(px, py);
      if (e < 0.44 + rng() * 0.1) continue;
      const s = Math.min(28, 4.5 + (e - 0.48) * 28 + rnd(rng, 0, 2.5));
      const lean = rnd(rng, -0.3, 0.3) * s;
      const tip = [px + lean, py - s * 1.25];
      const l = [px - s * 1.15, py];
      const r = [px + s * 1.15, py];
      const shoulderL = [px - s * 0.55, py - s * rnd(rng, 0.45, 0.7)];
      const shoulderR = [px + s * 0.6, py - s * rnd(rng, 0.4, 0.65)];
      const foot = [px + lean * 0.3 + s * 0.1, py];
      if (!rows.has(y)) rows.set(y, { base: '', shade: '', lit: '', snow: '' });
      const row = rows.get(y);
      row.base += sub([l, shoulderL, tip, shoulderR, r]);
      row.shade += sub([tip, shoulderR, r, foot]);
      row.lit += sub([l, shoulderL, tip, foot]);
      if (e > 0.86 || s > 17) {
        const a = [tip[0] + (shoulderL[0] - tip[0]) * 0.55, tip[1] + (shoulderL[1] - tip[1]) * 0.55];
        const c = [tip[0] + (shoulderR[0] - tip[0]) * 0.42, tip[1] + (shoulderR[1] - tip[1]) * 0.42];
        row.snow += sub([a, tip, c, [tip[0] + s * 0.05, tip[1] + s * 0.5]]);
      }
    }
  }
  for (const y of [...rows.keys()].sort((a, c) => a - c)) {
    const row = rows.get(y);
    b += `<path d="${row.base}" fill="#2a343d"/><path d="${row.shade}" fill="#121920"/><path d="${row.lit}" fill="#4a5763" opacity=".55"/>`;
    if (row.snow) b += `<path d="${row.snow}" fill="url(#peakLit)" opacity=".85"/>`;
  }

  // drifting cloud cover around the edges
  for (let i = 0; i < 26; i++) {
    const side = i % 4;
    const x = side === 0 ? rnd(rng, -60, 120) : side === 1 ? rnd(rng, 880, 1060) : rnd(rng, 0, W);
    const y = side === 2 ? rnd(rng, 500, 620) : side === 3 ? rnd(rng, -40, 30) : rnd(rng, 0, H);
    const rx = rnd(rng, 90, 220);
    b += `<ellipse cx="${f(x)}" cy="${f(y)}" rx="${f(rx)}" ry="${f(rx * 0.42)}" fill="url(#cloud)" opacity="${f(rnd(rng, 0.35, 0.8))}"/>`;
  }
  b += `<rect width="${W}" height="${H}" fill="url(#vig)"/>`;
  return svg(W, H, b, defs);
}

// --- skills sky: the night sky the perk constellations are drawn on --------

function skillsSky() {
  const rng = mulberry32(29);
  const W = 1920;
  const H = 1080;
  const defs = linear('sky', [[0, '#03060c'], [0.55, '#07101c'], [1, '#0e1a28']]) +
    radial('neb1', [[0, '#5b7fae', 0.2], [1, '#5b7fae', 0]]) +
    radial('neb2', [[0, '#7a5c9e', 0.13], [1, '#7a5c9e', 0]]) +
    radial('band', [[0, '#c9d6e6', 0.055], [1, '#c9d6e6', 0]]) +
    radial('flare', [[0, '#ffffff', 0.45], [0.25, '#cfe0ff', 0.14], [1, '#cfe0ff', 0]]) +
    radial('vig', [[0.5, '#000', 0], [1, '#000', 0.7]], 0.5, 0.45, 0.8);
  let b = `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  // nebula haze
  for (let i = 0; i < 7; i++) {
    const rx = rnd(rng, 260, 620);
    b += `<ellipse cx="${f(rnd(rng, 0, W))}" cy="${f(rnd(rng, 60, 760))}" rx="${f(rx)}" ry="${f(rx * rnd(rng, 0.3, 0.6))}" fill="url(#${i % 3 ? 'neb1' : 'neb2'})"/>`;
  }
  // a milky band from lower left to upper right: soft glows and dense faint stars
  const along = (t) => [-100 + t * (W + 200), 900 - t * 820];
  for (let i = 0; i < 18; i++) {
    const [x, y] = along(i / 17);
    const rx = rnd(rng, 180, 320);
    b += `<ellipse cx="${f(x + rnd(rng, -40, 40))}" cy="${f(y + rnd(rng, -40, 40))}" rx="${f(rx)}" ry="${f(rx * 0.38)}" transform="rotate(-23 ${f(x)} ${f(y)})" fill="url(#band)"/>`;
  }
  for (let i = 0; i < 900; i++) {
    const [x, y] = along(rng());
    const off = (rng() + rng() + rng() - 1.5) * 150;
    b += `<circle cx="${f(x + off * 0.39)}" cy="${f(y + off * 0.92)}" r="${f(rnd(rng, 0.3, 0.9))}" fill="#dfe8f5" opacity="${f(rnd(rng, 0.15, 0.6))}"/>`;
  }
  b += stars(rng, 650, [0, 0, W, H]);
  // a few bright stars with a soft glow and a faint cross flare
  for (let i = 0; i < 14; i++) {
    const x = rnd(rng, 0, W);
    const y = rnd(rng, 0, H * 0.85);
    const r = rnd(rng, 5, 11);
    b += `<circle cx="${f(x)}" cy="${f(y)}" r="${f(r)}" fill="url(#flare)"/>`;
    b += `<path d="M${f(x - r * 1.6)} ${f(y)}H${f(x + r * 1.6)}M${f(x)} ${f(y - r * 1.6)}V${f(y + r * 1.6)}" stroke="#dbe7ff" stroke-width=".5" opacity=".22"/>`;
    b += `<circle cx="${f(x)}" cy="${f(y)}" r="${f(rnd(rng, 1, 1.6))}" fill="#fff" opacity=".8"/>`;
  }
  // a low, dark ridge along the bottom edge
  b += mountains({ rng, x1: W, bottom: H, count: 14, minY: 930, maxY: 1010, fill: '#05080c', snow: 'rgba(90,110,130,0.25)', snowPx: [6, 14], shade: 'rgba(0,0,0,0.3)', noise: 5 });
  b += `<rect width="${W}" height="${H}" fill="url(#vig)"/>`;
  return svg(W, H, b, defs);
}

function write(name, content) {
  fs.writeFileSync(path.join(OUT, name), content);
  console.log(`${name.padEnd(28)} ${(content.length / 1024).toFixed(1)} KB`);
}

fs.mkdirSync(OUT, { recursive: true });
write('backdrop.svg', backdrop());
write('landscape.svg', landscape());
write('empty-pack.svg', emptyPack());
write('quest-scene.svg', questScene());
write('map.svg', map());
write('skills-sky.svg', skillsSky());
for (const school of Object.keys(SCHOOLS)) write(`spell-${school}.svg`, spell(school));
for (const kind of ['city', 'town', 'settlement', 'camp', 'dungeon', 'fortress', 'other']) write(`location-${kind}.svg`, location(kind));
