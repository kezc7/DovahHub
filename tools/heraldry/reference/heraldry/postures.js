// DovahHeraldry: beasts in every posture, built from shared limbs (DHR-21, docs/DESIGN.md §5). A posture is a pose,
// not a new drawing: one skeleton per posture (where the body, the neck, the head, each leg and the tail go) and, per
// beast, its own head, tail, feet and build. Legs and bodies are drawn round their joints; heads are drawn once per
// beast. Each piece is a layer, back to front; a piece's outline stops where a piece in front of it covers it (the
// part's "hide": the pieces in front, drawn into a mask). Rampant keeps the hand-drawn beasts in charges.js.
// Everything is original geometry; nothing is traced.
(function (root) {
  'use strict';
  const H = (root.DovahHeraldry = root.DovahHeraldry || {});
  const { outline, claws, circle } = H.CHARGE_DRAW;

  const POSTURES = ['passant', 'statant', 'sejant', 'couchant'];
  // DHR-50: the elk and the goat have no hand-drawn rampant beast: every posture of theirs, rampant too, is posed limbs,
  // so a new creature costs a head, a tail and a build
  const BEASTS = ['wolf', 'bear', 'horse', 'sabreCat', 'mammoth', 'elk', 'goat'];
  const LIMBS_ONLY = ['elk', 'goat'];

  // ---- heads: facing dexter (left), the neck coming in at (0, 0) -------------------------------------------------------
  const HEADS = {
    wolf: {
      body: [[0, 0], [1, -8], [4, -13], [3, -23, 1], [-1, -15, 1], [-4, -16], [-6, -25, 1], [-9, -16, 1], [-15, -12], [-22, -9], [-28, -7],
        [-31, -5.5, 1], [-30, -2.5, 1], [-22, -1.6], [-15, -1, 1], [-23, 1.6, 1], [-27.5, 3.6, 1], [-19, 5.5], [-10, 6.5], [-4, 5]],
      eye: [-15, -8.6, 1.3],
      tongue: [[-15, -0.9], [-20, 0.3], [-26, 2.6, 1], [-20.5, 1.9], [-15.6, 1.1, 1]],
      crown: [-5, -18], ear: [[3, -19], [1, -15.5]],
    },
    bear: {
      body: [[0, 0], [1, -9], [-2, -15], [-1, -20], [-4.5, -22.5], [-8.5, -20.5], [-10, -17], [-16, -15], [-22, -12], [-27, -9], [-30.5, -6.5, 1],
        [-30, -2.6, 1], [-22, -1.8], [-15, -1.2, 1], [-23, 1.8, 1], [-26.5, 4.4, 1], [-17, 6.5], [-8, 7], [-2, 5]],
      eye: [-17.5, -10.2, 1.4],
      tongue: [[-15, -1.1], [-20, 0.2], [-25, 2.6, 1], [-20, 1.9], [-15.4, 1.0, 1]],
      crown: [-7, -19], ear: [[-3, -20.5], [-6, -18.5]],
    },
    sabreCat: {
      body: [[0, 0], [0.5, -8], [-3, -14.5], [-5, -20, 1], [-9.5, -21, 1], [-10.5, -17], [-16, -17], [-22, -14], [-26, -10], [-28.5, -6.5, 1],
        [-27.5, -3, 1], [-21, -2.2], [-14, -1.4, 1], [-21, 3, 1], [-24.5, 6.4, 1], [-16, 7.5], [-7, 7], [-1.5, 5]],
      eye: [-17, -11.4, 1.2],
      tongue: [[-14.2, -1.2], [-19, 0.4], [-23.5, 3.6, 1], [-19, 2.6], [-14.8, 1.0, 1]],
      fang: [[-26.6, -3.1, 1], [-23.4, -2.8, 1], [-23.8, 2.5], [-24.9, 8.4, 1], [-25.9, 2.5]],
      crown: [-9, -18], ear: [[-6, -19.5], [-8.8, -18.5]],
    },
    horse: {
      body: [[0, 0], [2, -10], [-1, -16], [0, -25, 1], [-4.5, -17.5, 1], [-10, -15.5], [-18, -11.5], [-25, -7], [-30, -3], [-32.5, 0.5, 1],
        [-30, 4.5, 1], [-23, 5], [-15, 4.6], [-7, 3.6]],
      eye: [-13, -10.6, 1.3],
      crown: [-4, -19], ear: [[-1.5, -20], [-3, -17]],
      mane: [[[1, -12], [6, -6]], [[2, -6], [7, 0]], [[3, 0], [7, 6]]],
    },
    // DHR-50: an elk, its antlers branching back, and a goat with curled horns and a beard
    elk: {
      body: [[0, 0], [2, -9], [-2, -15], [-1, -21, 1], [-5, -16, 1], [-10, -15], [-17, -12], [-24, -8], [-29, -4], [-31, 0, 1], [-29, 3.5, 1],
        [-22, 4], [-14, 4], [-6, 3]],
      eye: [-14, -9.5, 1.3],
      horns: [
        [[[-6, -16], [-4, -28], [2, -38], [8, -44]], [3, 2.6, 2.2, 1.6]], [[[-4, -26], [-12, -33]], [2, 1.2]], [[[1, -35], [-4, -45]], [2, 1.2]],
        [[[-9, -15], [-12, -26], [-10, -36], [-6, -43]], [2.6, 2.2, 1.8, 1.4]], [[[-11, -24], [-19, -28]], [1.8, 1.1]],
      ],
      crown: [-8, -18], ear: [[-1.5, -18], [-3, -15.5]],
    },
    goat: {
      body: [[0, 0], [1, -8], [-3, -13], [-8, -15], [-14, -13], [-20, -10], [-24, -6], [-26, -2, 1], [-24, 1, 1], [-18, 2], [-14, 3], [-12, 8],
        [-10, 13, 1], [-8, 7], [-4, 4]],
      eye: [-13, -9, 1.2],
      horns: [[[[-6, -14], [-2, -22], [6, -26], [12, -22], [13, -16]], [3.6, 3.2, 2.6, 2, 1.2]]],
      crown: [-6, -16], ear: [[-2, -11], [3, -8]],
    },
    mammoth: {
      body: [[0, 0], [3, -10], [-1, -19], [-9, -24], [-17, -22], [-22, -15], [-24, -7], [-26, 3], [-27, 13], [-24.5, 21], [-20, 24, 1],
        [-22.5, 19], [-21.5, 11], [-18.5, 4], [-13, 2.5], [-6, 4]],
      eye: [-14, -12.5, 1.4],
      tusk: [[-17, 2.5, 1], [-19.5, 6.5], [-25.5, 10.5], [-32, 8.6], [-35.5, 3.4, 1], [-30.5, 6.4], [-24.5, 5.6], [-20, 1.4, 1]],
      crown: [-10, -22], ear: [[-4, -15], [-8, -6], [-14, -4]],
    },
  };

  // ---- each beast's build: how thick its body and legs are, its head's size, its feet and its tail ------------------
  const BUILD = {
    wolf: { torso: 1, legs: 1, head: 1, neck: 13, foot: 'paw', tail: 'brush' },
    bear: { torso: 1.3, legs: 1.35, head: 1.12, neck: 17, foot: 'paw', tail: 'stub' },
    sabreCat: { torso: 1.1, legs: 1.2, head: 1.05, neck: 14, foot: 'paw', tail: 'cat' },
    horse: { torso: 1.02, legs: 0.82, head: 1.15, neck: 14, foot: 'hoof', tail: 'hair' },
    mammoth: { torso: 1.6, legs: 1.85, head: 1.45, neck: 22, foot: 'pad', tail: 'thin' },
    elk: { torso: 1.1, legs: 0.85, head: 1.2, neck: 15, foot: 'hoof', tail: 'stub' },
    goat: { torso: 0.95, legs: 0.85, head: 1.05, neck: 12, foot: 'hoof', tail: 'stub' },
  };

  // the tail from its root: raised over the back ("up"), or lying behind on the ground
  const TAILS = {
    brush: { up: [[[0, 0], [7, -5], [12, -13], [12, -23]], [5, 8, 9, 3]], ground: [[[0, 0], [9, 4], [18, 6], [26, 3]], [5, 8, 8, 3]] },
    stub: { up: [[[0, 0], [5, -3]], [7, 4]], ground: [[[0, 0], [5, 1]], [7, 4]] },
    cat: { up: [[[0, 0], [8, -4], [12, -12], [10, -20]], [5, 5, 4.4, 3.4]], ground: [[[0, 0], [9, 3], [18, 4], [24, 1]], [5, 5, 4, 3]] },
    hair: { up: [[[0, -2], [8, 2], [12, 12], [13, 24]], [6, 9, 9, 5]], ground: [[[0, 0], [9, 3], [18, 6], [26, 6]], [6, 9, 9, 5]] },
    thin: { up: [[[0, 0], [6, 6], [8, 14]], [3, 2.6, 2.2]], ground: [[[0, 0], [7, 4], [13, 6]], [3, 2.6, 2.2]] },
  };

  // ---- the skeletons, the wolf's: the ground at y = 0, facing dexter -------------------------------------------------
  // fore legs: shoulder, elbow, wrist, toe; hind legs: hip, knee, hock, heel, toe
  // the body runs from the head's neck point down the neck and along the back to the hip: one outline, so no seam
  // where the neck meets it. Its first two widths are the neck's (the beast's neck), the rest the body's.
  const WALK = {
    spine: [[[-26, -56], [-22, -48], [-18, -41], [0, -38], [22, -40]], [0.85, 1.15, 24, 20, 21]],
    head: [-5],
    farFore: [[-14, -36], [-15, -20], [-13, -6], [-18, -1]],
    farHind: [[18, -38], [14, -22], [21, -10], [20, -1], [15, -1]],
    nearHind: [[24, -38], [24, -22], [32, -10], [30, -1], [25, -1]],
    tail: [[30, -46], 'up'],
  };
  const SKELETONS = {
    // rearing on the hind legs, the forepaws raised: only for the beasts with no hand-drawn rampant one
    rampant: {
      spine: [[[-14, -82], [-12, -74], [-10, -64], [0, -46], [8, -28]], [0.85, 1.1, 24, 22, 23]],
      head: [-10],
      farFore: [[-12, -62], [-24, -66], [-30, -58], [-36, -60]],
      nearFore: [[-16, -58], [-28, -54], [-32, -44], [-38, -44]],
      farHind: [[10, -28], [2, -18], [-6, -14], [-10, -6], [-14, -6]],
      nearHind: [[12, -26], [16, -14], [10, -6], [10, 0], [4, 0]],
      tail: [[16, -30], 'up'],
      held: -25,
    },
    // walking: the dexter forepaw raised
    passant: { ...WALK, nearFore: [[-22, -38], [-34, -32], [-37, -22], [-43, -19]], held: -25 },
    // standing on all four
    statant: { ...WALK, nearFore: [[-22, -38], [-23, -20], [-21, -6], [-26, -1]], held: 0 },
    // sitting on the haunches, the forelegs straight
    sejant: {
      spine: [[[-17, -66], [-14, -58], [-12, -50], [-2, -36], [10, -22]], [0.85, 1.1, 24, 22, 25]],
      head: [0],
      farFore: [[-8, -46], [-8, -26], [-8, -6], [-13, -1]],
      nearFore: [[-14, -46], [-15, -26], [-15, -6], [-20, -1]],
      farHind: [[14, -24], [4, -14], [12, -5], [6, -1], [0, -1]],
      nearHind: [[10, -24], [0, -12], [8, -4], [2, -1], [-4, -1]],
      tail: [[16, -12], 'ground'],
      held: 0,
    },
    // lying down, the head up, the forelegs stretched out before
    couchant: {
      spine: [[[-26, -32], [-23, -24], [-20, -16], [0, -12], [22, -13]], [0.85, 1.1, 20, 17, 18]],
      head: [-5],
      farFore: [[-16, -10], [-26, -8], [-36, -6], [-42, -4]],
      nearFore: [[-20, -6], [-30, -3], [-40, -2], [-46, -1]],
      // the hind legs folded under: the haunch, and the foot forward along the ground
      farHind: [[18, -15], [12, -9], [6, -5], [0, -4]],
      nearHind: [[20, -12], [14, -5], [8, -1.5], [2, -1]],
      tail: [[28, -12], 'ground'],
      held: 0,
    },
  };
  const FORE = [11, 8, 6, 7.5];
  const HIND = [15, 9, 6, 6, 7.5];
  const HIND_FOLDED = [17, 11, 7, 7.5];  // lying down: the haunch, then the foot

  // ---- geometry ----------------------------------------------------------------------------------------------------------
  const rad = (deg) => (deg * Math.PI) / 180;
  const turn = (p, deg, s = 1) => {
    const c = Math.cos(rad(deg)), n = Math.sin(rad(deg));
    return [(p[0] * c - p[1] * n) * s, (p[0] * n + p[1] * c) * s];
  };

  // an outline round joints, each as wide as its width, the ends rounded
  function limb(joints, widths) {
    const n = joints.length, L = [], R = [];
    const dir = (i) => {
      const a = joints[Math.max(0, i - 1)], b = joints[Math.min(n - 1, i + 1)];
      const l = Math.hypot(b[0] - a[0], b[1] - a[1]) || 1;
      return [(b[0] - a[0]) / l, (b[1] - a[1]) / l];
    };
    for (let i = 0; i < n; i++) {
      const [dx, dy] = dir(i), w = widths[i] / 2;
      L.push([joints[i][0] - dy * w, joints[i][1] + dx * w]);
      R.push([joints[i][0] + dy * w, joints[i][1] - dx * w]);
    }
    const [sx, sy] = dir(0), [ex, ey] = dir(n - 1);
    const start = [joints[0][0] - sx * widths[0] * 0.45, joints[0][1] - sy * widths[0] * 0.45];
    const end = [joints[n - 1][0] + ex * widths[n - 1] * 0.4, joints[n - 1][1] + ey * widths[n - 1] * 0.4];
    return [start, ...L, end, ...R.reverse()];
  }

  // A piece: its parts before fitting into the box. Points are world coordinates.
  //   { kind, pts } an outline; { kind, c, r } a circle; { kind: 'armed', claws: [a, b, out, n, len] }; { kind, segs } lines
  function build(beast, posture) {
    const b = BUILD[beast], k = SKELETONS[posture], head = HEADS[beast];
    const pieces = [];
    const leg = (joints, widths, fore) => {
      const w = widths.map((v) => v * b.legs);
      const parts = [{ kind: 'body', pts: limb(joints, w) }];
      const toe = joints[joints.length - 1], before = joints[joints.length - 2];
      const l = Math.hypot(toe[0] - before[0], toe[1] - before[1]) || 1, ux = (toe[0] - before[0]) / l, uy = (toe[1] - before[1]) / l;
      const half = w[w.length - 1] / 2, tip = [toe[0] + ux * half * 0.4, toe[1] + uy * half * 0.4];
      if (b.foot === 'paw') {
        parts.push({ kind: 'armed', claws: [[tip[0] - uy * half, tip[1] + ux * half], [tip[0] + uy * half, tip[1] - ux * half], [ux, uy], 3, 3.2] });
      } else if (b.foot === 'hoof') {
        const back = [toe[0] - ux * 5, toe[1] - uy * 5];
        parts.push({ kind: 'dark', pts: [[back[0] - uy * half, back[1] + ux * half, 1], [tip[0] - uy * half, tip[1] + ux * half, 1],
          [tip[0] + uy * half, tip[1] - ux * half, 1], [back[0] + uy * half, back[1] - ux * half, 1]] });
      }
      return { parts, fore };
    };
    const [tailRoot, mode] = k.tail;
    const [tj, tw] = TAILS[b.tail][mode];
    const tail = { parts: [{ kind: 'body', pts: limb(tj.map((p) => [tailRoot[0] + p[0], tailRoot[1] + p[1]]), tw) }] };
    const [spine, sw] = k.spine;
    const torso = { parts: [{ kind: 'body', pts: limb(spine, sw.map((v, i) => (i < 2 ? v * b.neck : v * b.torso))) }] };
    // the head, turned and sized, its neck point on the body's first joint
    const at = spine[0], rot = k.head[0], s = b.head;
    const T = (p) => {
      const q = turn(p, rot, s);
      return [at[0] + q[0], at[1] + q[1], p[2]];
    };
    const headParts = [{ kind: 'body', pts: head.body.map(T) }];
    headParts.push({ kind: 'dark', c: T(head.eye), r: head.eye[2] * s });
    if (head.ear) headParts.push({ kind: 'line', segs: [head.ear.map(T)] });
    if (head.mane) headParts.push({ kind: 'line', segs: head.mane.map((seg) => seg.map(T)) });
    if (head.tongue) headParts.push({ kind: 'langued', pts: head.tongue.map(T) });
    if (head.fang) headParts.push({ kind: 'armed', pts: head.fang.map(T) });
    // DHR-50: antlers and horns, drawn round their joints as the limbs are, in front of the head
    for (const [joints, widths] of head.horns || []) headParts.push({ kind: 'body', pts: limb(joints, widths).map(T) });
    const headPiece = { parts: headParts };

    const hind = (j) => (j.length === 4 ? HIND_FOLDED : HIND);
    pieces.push(leg(k.farFore, FORE, true), leg(k.farHind, hind(k.farHind), false), tail, torso, leg(k.nearHind, hind(k.nearHind), false), leg(k.nearFore, FORE, true), headPiece);
    if (head.tusk) pieces.push({ parts: [{ kind: 'body', pts: head.tusk.map(T) }] });
    // where a crown sits and what a forepaw holds, before fitting
    const nf = k.nearFore;
    const anchors = { crown: T(head.crown), crownTurn: rot, paw: nf[nf.length - 2], pawTurn: k.held };
    return { pieces, anchors };
  }

  // ---- into the 100 x 100 box ----------------------------------------------------------------------------------------
  function fit(beast, posture) {
    const { pieces, anchors } = build(beast, posture);
    let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
    const grow = (x, y, r = 0) => { x0 = Math.min(x0, x - r); y0 = Math.min(y0, y - r); x1 = Math.max(x1, x + r); y1 = Math.max(y1, y + r); };
    for (const piece of pieces)
      for (const part of piece.parts) {
        if (part.pts) part.pts.forEach((p) => grow(p[0], p[1]));
        if (part.c) grow(part.c[0], part.c[1], part.r);
      }
    const s = 94 / Math.max(x1 - x0, y1 - y0);
    const ox = 50 - ((x0 + x1) / 2) * s, oy = 50 - ((y0 + y1) / 2) * s;
    const P = (p) => [ox + p[0] * s, oy + p[1] * s, p[2]];
    const drawn = pieces.map((piece) =>
      piece.parts.map((part) => {
        if (part.claws) {
          const [a, b2, out, n, len] = part.claws;
          return { kind: 'armed', d: claws(P(a), P(b2), out, n, len * s) };
        }
        if (part.segs) return { kind: part.kind, d: part.segs.map((seg) => 'M' + seg.map((p) => { const q = P(p); return `${r1(q[0])} ${r1(q[1])}`; }).join('L')).join('') };
        if (part.c) { const q = P(part.c); return { kind: part.kind, d: circle(q[0], q[1], part.r * s) }; }
        return { kind: part.kind, d: outline(part.pts.map(P)) };
      }));
    // each body outline is hidden under the bodies of the pieces in front of it: "hide" lists their places in the
    // drawing ("5,6,9"), which the renderer's mask draws again by reference rather than copying them
    const art = [];
    const piece = [];
    drawn.forEach((parts, i) => parts.forEach((part) => { art.push(part); piece.push(i); }));
    art.forEach((part, n) => {
      if (part.kind !== 'body') return;
      const front = art.map((p, m) => (p.kind === 'body' && piece[m] > piece[n] ? m : -1)).filter((m) => m >= 0);
      if (front.length) art[n] = { ...part, hide: front.join(',') };
    });
    const a = { crown: P(anchors.crown), paw: P(anchors.paw) };
    return { art, hold: { crown: [r1(a.crown[0]), r1(a.crown[1]), anchors.crownTurn, r2(0.2 * BUILD[beast].head * s / 1.3)], paw: [r1(a.paw[0]), r1(a.paw[1]), anchors.pawTurn, 0.42] } };
  }
  const r1 = (n) => Math.round(n * 10) / 10;
  const r2 = (n) => Math.round(n * 100) / 100;

  const art = H.CHARGE_ART;
  const holds = {};
  for (const beast of BEASTS)
    for (const posture of POSTURES) {
      const id = beast + posture[0].toUpperCase() + posture.slice(1);
      const made = fit(beast, posture);
      art[id] = made.art;
      holds[id] = made.hold;
    }
  // the limbs-only beasts' rampant drawing is their charge's own (the charge "elk" is the elk rampant)
  for (const beast of LIMBS_ONLY) art[beast] = fit(beast, 'rampant').art;
  H.POSTURES = POSTURES;
  H.POSTURE_BEASTS = BEASTS;
  // the whole beasts' charges, in Charge's order: the hand-drawn rampant ones, then the limbs-only ones
  H.WHOLE_BEASTS = BEASTS.map((b) => (LIMBS_ONLY.includes(b) ? b : b + 'Rampant'));
  H.POSTURE_HOLDS = holds;
})(typeof globalThis !== 'undefined' ? globalThis : this);
