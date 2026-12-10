// DovahHeraldry: the charges. Each is drawn here from coordinates in a 100 x 100 box: outlines smoothed by a
// Catmull-Rom spline, symmetrical ones mirrored about x = 50. No artwork is traced or copied from anywhere.
(function (root) {
  'use strict';
  const H = (root.DovahHeraldry = root.DovahHeraldry || {});

  const f = (n) => String(Math.round(n * 10) / 10);

  // A closed outline through the points. A point [x, y, 1] is a corner; the others are passed through smoothly.
  function outline(points) {
    const n = points.length;
    const P = (i) => points[(i + n) % n];
    let d = `M${f(P(0)[0])} ${f(P(0)[1])}`;
    for (let i = 0; i < n; i++) {
      const p0 = P(i - 1), p1 = P(i), p2 = P(i + 1), p3 = P(i + 2);
      if (p1[2] && p2[2]) {
        d += `L${f(p2[0])} ${f(p2[1])}`;
        continue;
      }
      const c1 = p1[2] ? p1 : [p1[0] + (p2[0] - p0[0]) / 6, p1[1] + (p2[1] - p0[1]) / 6];
      const c2 = p2[2] ? p2 : [p2[0] - (p3[0] - p1[0]) / 6, p2[1] - (p3[1] - p1[1]) / 6];
      d += `C${f(c1[0])} ${f(c1[1])} ${f(c2[0])} ${f(c2[1])} ${f(p2[0])} ${f(p2[1])}`;
    }
    return d + 'Z';
  }

  // The right half of a symmetrical outline, from the top of the centre line down to the bottom of it; the left half
  // is its mirror image.
  function mirrored(half) {
    const left = half.slice(1, -1).reverse().map((p) => [100 - p[0], p[1], p[2]]);
    return outline(half.concat(left));
  }

  const poly = (points) => 'M' + points.map((p) => f(p[0]) + ' ' + f(p[1])).join('L') + 'Z';
  const circle = (cx, cy, r) => `M${f(cx - r)} ${f(cy)}A${f(r)} ${f(r)} 0 1 0 ${f(cx + r)} ${f(cy)}A${f(r)} ${f(r)} 0 1 0 ${f(cx - r)} ${f(cy)}Z`;
  const ellipse = (cx, cy, rx, ry) => `M${f(cx - rx)} ${f(cy)}A${f(rx)} ${f(ry)} 0 1 0 ${f(cx + rx)} ${f(cy)}A${f(rx)} ${f(ry)} 0 1 0 ${f(cx - rx)} ${f(cy)}Z`;
  const lines = (list) => list.map((l) => 'M' + l.map((p) => f(p[0]) + ' ' + f(p[1])).join('L')).join('');
  const curve = (a, c, b) => `M${f(a[0])} ${f(a[1])}Q${f(c[0])} ${f(c[1])} ${f(b[0])} ${f(b[1])}`;

  const body = (d) => ({ d, kind: 'body' });
  const dark = (d) => ({ d, kind: 'dark' });
  const line = (d) => ({ d, kind: 'line' });
  // DHR-18: claws, teeth and tongues are their own parts, drawn in the charge's tincture unless the arms are "armed" or
  // "langued" in another
  const armed = (d) => ({ d, kind: 'armed' });
  const langued = (d) => ({ d, kind: 'langued' });

  // n claws along a paw's edge from a to b, each a small hooked point reaching len along out (a unit-ish direction)
  function claws(a, b, out, n = 3, len = 4.4) {
    const ex = b[0] - a[0], ey = b[1] - a[1], el = Math.hypot(ex, ey), ux = ex / el, uy = ey / el;
    const ol = Math.hypot(out[0], out[1]), ox = out[0] / ol, oy = out[1] / ol;
    const half = (el / n) * 0.56;
    let d = '';
    for (let i = 0; i < n; i++) {
      const t = (i + 0.5) / n, mx = a[0] + ex * t, my = a[1] + ey * t;
      const p0 = [mx - ux * half - ox * 0.6, my - uy * half - oy * 0.6], p1 = [mx + ux * half - ox * 0.6, my + uy * half - oy * 0.6];
      const tip = [mx + ox * len + ux * half * 0.9, my + oy * len + uy * half * 0.9];
      const bend = [mx + ox * len * 0.6 - ux * half * 0.3, my + oy * len * 0.6 - uy * half * 0.3];
      d += `M${f(p0[0])} ${f(p0[1])}Q${f(bend[0])} ${f(bend[1])} ${f(tip[0])} ${f(tip[1])}L${f(p1[0])} ${f(p1[1])}Z`;
    }
    return d;
  }

  const art = {};

  // ---- weapons and things -------------------------------------------------------------------------------------------
  art.sword = [
    body(mirrored([[50, 3, 1], [55, 13, 1], [55, 64, 1], [72, 61, 1], [76, 63, 1], [75, 69, 1], [57, 70, 1], [57, 84, 1], [59, 86], [61, 91], [58, 96], [50, 98, 1]])),
    line(lines([[[50, 16], [50, 60]], [[45, 75], [55, 75]], [[45, 79], [55, 79]], [[45, 83], [55, 83]]])),
  ];

  art.axe = [
    body(outline([[45, 8, 1], [51, 6, 1], [52, 96, 1], [46, 97, 1]])),
    body(outline([[51, 13, 1], [64, 13], [78, 7, 1], [86, 20], [89, 35], [83, 52], [77, 63, 1], [70, 50], [60, 41], [51, 38, 1]])),
    body(outline([[45, 15, 1], [37, 17, 1], [35, 25], [37, 33, 1], [45, 35, 1]])),
    line(curve([79, 12], [86, 34], [78, 56])),
  ];

  art.crown = [
    body(mirrored([[50, 24, 1], [57, 54, 1], [68, 34, 1], [75, 56, 1], [88, 28, 1], [84, 66, 1], [86, 82, 1], [50, 82, 1]])),
    body(circle(50, 20, 4.5)),
    body(circle(68, 30, 4)),
    body(circle(32, 30, 4)),
    body(circle(88, 24, 3.5)),
    body(circle(12, 24, 3.5)),
    line(lines([[[15, 68], [85, 68]]])),
    dark(circle(32, 75, 3) + circle(50, 75, 3.4) + circle(68, 75, 3)),
  ];

  // a crescent, horns up: the outer circle (50,56) r38 less the inner (50,40) r30
  art.moon = [body('M21.4 31A38 38 0 1 0 78.6 31A30 30 0 1 1 21.4 31Z')];

  // the sun in splendour: sixteen rays, long and short in turn, round a plain disc
  art.sun = (function () {
    const rays = [];
    for (let k = 0; k < 32; k++) {
      const a = (k * Math.PI) / 16 - Math.PI / 2;
      const r = k % 2 === 1 ? 24 : k % 4 === 0 ? 48 : 38;
      rays.push([50 + Math.cos(a) * r, 50 + Math.sin(a) * r]);
    }
    return [body(poly(rays)), body(circle(50, 50, 21))];
  })();

  art.tower = [
    body(mirrored([[50, 12, 1], [57, 12, 1], [57, 23, 1], [66, 23, 1], [66, 12, 1], [80, 12, 1], [80, 32, 1], [74, 37, 1], [74, 94, 1], [50, 94, 1]])),
    line(lines([[[26, 37], [74, 37]], [[20, 32], [80, 32]]])),
    dark('M42 94V78A8 8 0 0 1 58 78V94Z'),
    dark('M46 62V50A4 4 0 0 1 54 50V62Z'),
  ];

  // DHR-43: a smith's anvil side on, in a profile nothing else has: the long horn to the left, well past the foot, the
  // flat face and square heel, a narrow waist and a spreading foot under the body
  art.anvil = [
    body(outline([[2, 27, 1], [12, 23], [24, 20], [34, 19, 1], [96, 19, 1], [96, 37, 1], [80, 38, 1], [72, 44], [70, 54, 1], [78, 62], [86, 70], [88, 81, 1],
      [34, 81, 1], [36, 70], [44, 62], [50, 54, 1], [49, 46], [44, 40, 1], [30, 37], [16, 32], [8, 29]])),
    line(lines([[[34, 25], [96, 25]]])),
  ];

  // DHR-43: a ship under sail: a deep hull rising to a post at each end, the mast clear between hull and sail, a
  // square sail bellied by the wind and a pennant at the masthead
  art.ship = [
    body(outline([[48.5, 3, 1], [51.5, 3, 1], [51.5, 64, 1], [48.5, 64, 1]])),
    body(poly([[51.5, 3], [68, 7], [51.5, 11]])),
    body(outline([[21, 13, 1], [79, 13, 1], [84, 30], [81, 47], [77, 50, 1], [23, 50, 1], [19, 47], [16, 30]])),
    body(outline([[2, 38, 1], [6, 38, 1], [9, 50], [18, 59], [30, 62, 1], [70, 62, 1], [82, 59], [91, 50], [94, 38, 1], [98, 38, 1], [97, 54], [90, 68], [76, 78], [50, 81], [24, 78], [10, 68], [3, 54]])),
    line(lines([[[22, 31], [78, 31]]])),
    line(curve([30, 70], [50, 74], [70, 70])),
  ];

  // DHR-43: a tree eradicated: a broad round crown of leaf in rounded lobes, a stout trunk and the roots spread below,
  // so it reads as a tree even small (the old crown's points read as a burst)
  art.tree = (function () {
    // one outline, so no seam shows where the trunk meets the crown: from where the trunk leaves the crown on the
    // left, round the crown's lobes (bulging out between points on an ellipse round (50, 33)) to the trunk's right
    // side, then down the trunk and along the roots
    const cx = 50, cy = 33, rx = 41, ry = 29;
    const at = (deg) => [cx + Math.cos((deg * Math.PI) / 180) * rx, cy + Math.sin((deg * Math.PI) / 180) * ry];
    const points = [[41, 60]].concat([130, 170, 210, 250, 290, 330, 370, 410].map(at), [[59, 60]]);
    let d = `M${f(points[0][0])} ${f(points[0][1])}`;
    for (let k = 1; k < points.length; k++) {
      const [x, y] = points[k], [px, py] = points[k - 1];
      const r = Math.hypot(x - px, y - py) * 0.62;
      d += `A${f(r)} ${f(r)} 0 0 1 ${f(x)} ${f(y)}`;
    }
    d += 'L59 72Q60 80 70 86L88 92L84 97Q70 94 60 90L57 97L43 97L40 90Q30 94 16 97L12 92L30 86Q40 80 41 72Z';
    return [body(d)];
  })();

  // ---- beasts ----------------------------------------------------------------------------------------------------------
  // a dragon displayed: facing out, wings spread, the tail ending in a barb
  art.dragon = [
    body(mirrored([
      [50, 10, 1], [53, 10], [57, 2, 1], [59, 11], [61, 17], [59, 24], [58, 30], [64, 33], [73, 22], [85, 10], [97, 3, 1],
      [96, 20, 1], [90, 24, 1], [92, 36, 1], [84, 38, 1], [84, 50, 1], [75, 48, 1], [67, 52], [66, 58], [74, 62], [80, 70],
      [85, 77, 1], [76, 78, 1], [70, 73], [62, 72], [58, 77], [56, 85], [56, 90], [62, 93, 1], [50, 99, 1],
    ])),
    line(lines([[[64, 34], [90, 24]], [[64, 37], [84, 38]], [[65, 41], [75, 48]], [[36, 34], [10, 24]], [[36, 37], [16, 38]], [[35, 41], [25, 48]]])),
    line(lines([[[46, 40], [54, 40]], [[45, 46], [55, 46]], [[46, 52], [54, 52]], [[47, 58], [53, 58]]])),
    dark(ellipse(46, 17, 1.6, 2.2) + ellipse(54, 17, 1.6, 2.2)),
  ];

  // a hawk displayed: wings spread, head turned to the left (dexter)
  art.hawk = [
    body(mirrored([
      [50, 22, 1], [56, 28], [66, 21], [79, 14], [92, 9, 1], [97, 21, 1], [89, 25, 1], [97, 33, 1], [87, 37, 1], [94, 46, 1],
      [82, 48, 1], [87, 58, 1], [73, 55, 1], [63, 56], [62, 64], [69, 71, 1], [62, 74, 1], [58, 70], [57, 77], [63, 92, 1],
      [56, 90, 1], [50, 96, 1],
    ])),
    body(outline([[55, 27], [57, 18], [52, 11], [45, 10], [39, 12], [35, 16], [28, 19, 1], [32, 22, 1], [36, 24], [42, 27]])),
    line(lines([[[62, 30], [86, 22]], [[62, 34], [85, 35]], [[63, 38], [80, 46]], [[38, 30], [14, 22]], [[38, 34], [15, 35]], [[37, 38], [20, 46]]])),
    dark(circle(43, 16, 1.8)),
  ];

  // a wolf's head erased (torn off, the ragged edge below), facing left
  art.wolf = [
    body(outline([
      [62, 5, 1], [70, 21], [77, 30], [81, 44], [83, 60], [85, 78, 1], [78, 73, 1], [76, 84, 1], [70, 77, 1], [64, 88, 1],
      [60, 79, 1], [53, 86, 1], [50, 75, 1], [45, 66], [35, 60], [18, 59, 1], [26, 54, 1], [12, 49, 1], [12, 46], [20, 42],
      [35, 34], [40, 26], [46, 6, 1], [54, 19, 1],
    ])),
    dark('M34 41C36 38 41 38 43 40C40 42 37 42 34 41Z'),
    dark(circle(13.5, 46.5, 1.8)),
    line(lines([[[66, 40], [72, 52]], [[62, 48], [68, 62]], [[57, 56], [62, 68]]])),
  ];

  // a sabre cat's head erased, jaw open, the long fang hanging down
  art.sabreCat = [
    body(outline([
      [57, 13, 1], [67, 20], [77, 28], [84, 44], [86, 62], [88, 84, 1], [81, 78, 1], [78, 88, 1], [72, 80, 1], [66, 90, 1],
      [61, 81, 1], [54, 88, 1], [50, 74, 1], [46, 70], [36, 70], [28, 66, 1], [33, 61, 1], [25, 56, 1], [17, 52], [16, 46, 1],
      [21, 40], [34, 32], [42, 24], [46, 12, 1], [53, 20, 1],
    ])),
    body(outline([[25, 55, 1], [33, 57, 1], [30, 79, 1]])),
    dark('M33 40C36 37 41 37 43 39C40 42 36 42 33 40Z'),
    dark(circle(18, 46, 1.8)),
    line(lines([[[62, 28], [56, 37]], [[71, 33], [63, 43]], [[78, 44], [70, 52]], [[80, 58], [72, 64]]])),
  ];

  // a horse's head couped (cut straight across), facing left, with its mane
  art.horse = [
    body(outline([
      [54, 4, 1], [62, 16], [72, 22], [82, 36], [88, 56], [90, 78], [91, 94, 1], [60, 94, 1], [56, 80], [50, 67], [40, 59],
      [29, 66], [21, 65], [13, 61], [11, 53], [24, 38], [40, 22], [44, 14], [48, 4, 1], [51, 12, 1],
    ])),
    dark(ellipse(40, 33, 2.4, 1.8)),
    dark(ellipse(16, 55, 1.6, 2.2)),
    line(curve([20, 64], [26, 61], [31, 64])),
    line(lines([[[66, 22], [62, 34]], [[74, 30], [68, 44]], [[80, 42], [73, 56]], [[85, 56], [78, 70]], [[88, 70], [82, 84]]])),
  ];

  // a bear passant, walking left
  art.bear = [
    body(outline([
      [6, 50, 1], [9, 43], [17, 38], [21, 32], [25, 27, 1], [30, 31], [40, 29], [54, 24], [71, 26], [86, 32], [93, 37, 1],
      [90, 44], [92, 58], [91, 76], [95, 84, 1], [74, 84, 1], [73, 68], [64, 64], [54, 64], [50, 68], [50, 80], [53, 86, 1],
      [31, 86, 1], [30, 70], [24, 62], [17, 57], [10, 54],
    ])),
    dark(circle(17, 44, 1.8)),
    dark(circle(7.5, 49.5, 1.6)),
    line(lines([[[80, 66], [82, 80]], [[40, 68], [40, 82]]])),
  ];

  // a mammoth statant, facing left: domed head, trunk down, a curved tusk
  art.mammoth = [
    body(outline([
      [34, 12], [54, 14], [74, 24], [88, 36], [92, 50], [96, 55, 1], [90, 58], [90, 72], [90, 92, 1], [76, 92, 1], [76, 74],
      [62, 70], [50, 70], [48, 92, 1], [34, 92, 1], [34, 72], [30, 62], [26, 57], [20, 63], [16, 76], [16, 88, 1], [10, 88, 1],
      [8, 74], [12, 56], [17, 36], [24, 20],
    ])),
    body('M29 53C17 61 13 74 23 81C30 84 37 78 38 72C31 77 24 73 26 66C28 60 32 57 33 55Z'),
    dark(circle(27, 33, 1.9)),
    line(curve([40, 26], [52, 36], [42, 50])),
    line(lines([[[58, 22], [56, 30]], [[68, 28], [66, 36]], [[78, 36], [76, 44]]])),
  ];

  // ---- beasts rampant (DHR-15): reared on one hind leg, forepaws raised, facing dexter, beside the heads and the
  // passant bear above
  // a wolf rampant: upright on one hind leg, the other raised, forepaws high, jaw open, the brush curled up behind
  art.wolfRampant = [
    body(outline([
      [12, 20, 1], [18, 15], [27, 12], [30, 3, 1], [35, 10, 1], [41, 3, 1], [45, 13], [50, 22], [56, 34], [61, 46], [65, 58],
      [70, 60], [78, 56], [86, 46], [90, 32], [87, 17, 1], [84, 30], [80, 44], [74, 58], [72, 67], [71, 79], [68, 89], [72, 94, 1],
      [73, 98, 1], [58, 98, 1], [61, 92], [60, 82], [57, 72], [51, 74], [43, 80], [35, 82, 1], [37, 76, 1], [46, 69], [48, 58],
      [42, 46], [32, 50], [21, 53, 1], [23, 46, 1], [33, 41], [30, 35], [20, 30, 1], [23, 24, 1], [33, 27], [31, 24], [20, 25],
      [15, 24, 1],
    ])),
    dark(outline([[26, 17], [30, 15], [33, 17], [29, 19]])),
    dark(circle(12.8, 19.8, 1.4)),
    line(lines([[[51, 30], [55, 40]], [[57, 38], [60, 48]], [[55, 52], [59, 62]]])),
    langued(outline([[31, 25.3], [24, 25.2], [17, 25], [12.4, 26.2], [9.6, 29.6, 1], [13.4, 28.6], [18, 27], [24, 26.4]])),
    armed(claws([20, 30], [21.6, 26.8], [-1, 0.5], 2, 3) + claws([21, 53], [23, 46], [-1, -0.1]) + claws([35, 82], [37, 76], [-1, 0.2]) + claws([72.6, 95], [73, 98], [1, 0.1], 2, 3)),
  ];

  // a bear rampant: heavy, round ears, big forepaws, a stub of a tail
  art.bearRampant = [
    body(outline([
      [8, 27, 1], [12, 21], [22, 15], [25, 7], [31, 6], [33, 11], [42, 13], [52, 21], [64, 31], [74, 45], [79, 57], [84, 59, 1],
      [82, 64, 1], [79, 66], [78, 78], [75, 88], [79, 94, 1], [80, 98, 1], [61, 98, 1], [63, 91], [62, 81], [57, 74], [51, 77],
      [43, 84], [33, 86, 1], [35, 77, 1], [44, 70], [47, 60], [40, 50], [29, 55], [17, 56, 1], [19, 47, 1], [30, 43], [28, 38],
      [16, 37, 1], [18, 29, 1], [30, 30], [26, 29], [17, 31],
    ])),
    dark(circle(22, 20, 1.8)),
    dark(circle(9, 26.5, 1.6)),
    line(lines([[[15, 36], [17, 38]], [[16, 31], [18, 33]], [[16, 54], [18, 56]], [[17, 49], [19, 51]], [[33, 84], [35, 85]], [[34, 79], [36, 80]]])),
    line(lines([[[50, 36], [57, 48]], [[60, 48], [64, 60]]])),
    langued(outline([[24, 29.8], [18, 30.4], [12.5, 31.2], [8.6, 33.6, 1], [12, 34], [17.5, 32.6], [23, 31.4]])),
    armed(claws([16, 37], [17, 33], [-1, 0.4], 2, 3) + claws([17, 56], [19, 47], [-1, -0.1]) + claws([33, 86], [35, 77], [-1, 0.2]) + claws([79.6, 95], [80, 98], [1, 0.1], 2, 3)),
  ];

  // a horse rampant (rearing): a long narrow face, an arched neck, the body rising to the upper left, slim forelegs
  // folded at the knee, both hind hooves on the ground, the tail falling behind
  art.horseRampant = [
    body(outline([
      [9, 24, 1], [15, 16], [22, 9], [30, 4], [33, 1, 1], [36, 6], [42, 10], [48, 17], [53, 25], [62, 35], [72, 45], [82, 52],
      [86, 55], [92, 64], [94, 78], [90, 92, 1], [88, 80], [85, 70], [81, 66], [82, 78], [80, 88], [84, 96, 1], [74, 97, 1],
      [74, 90], [73, 80], [69, 74], [65, 79], [63, 89], [66, 97, 1], [56, 97, 1], [57, 89], [58, 79], [56, 70], [48, 63],
      [40, 57], [34, 58], [28, 60, 1], [29, 68], [32, 72, 1], [27, 74, 1], [23, 68], [24, 59, 1], [31, 53], [34, 49], [30, 47],
      [22, 42, 1], [21, 50], [24, 54, 1], [19, 56, 1], [16, 49], [17, 41, 1], [27, 39], [31, 30], [32, 21], [26, 22], [19, 26],
      [12, 29, 1],
    ])),
    dark(outline([[22, 11], [26, 10], [27, 12], [23, 13]])),
    dark(circle(12, 25, 1.3)),
    line(lines([[[37, 9], [34, 17]], [[43, 13], [39, 22]], [[48, 19], [44, 28]], [[52, 26], [48, 34]], [[89, 70], [84, 77]], [[91, 80], [86, 86]]])),
  ];

  // a sabre cat rampant: a round head with a small round ear, the jaw open wide under one long fang, long heavy
  // forelegs reaching out, a short tail
  art.sabreCatRampant = [
    body(outline([
      [8, 18, 1], [11, 13], [17, 8], [22, 6], [24, 1.5], [28.5, 1], [31, 4.5], [30, 8], [36, 8], [44, 15], [52, 26], [58, 38],
      [63, 50], [67, 60], [73, 58], [79, 53, 1], [81, 58, 1], [75, 66], [74, 77], [71, 88], [75, 94, 1], [76, 98, 1], [60, 98, 1],
      [63, 92], [62, 82], [58, 73], [52, 76], [44, 82], [35, 84, 1], [37, 78, 1], [46, 70], [49, 62], [45, 54], [38, 58], [29, 58],
      [21, 55], [16, 54, 1], [17, 48, 1], [24, 49], [32, 50], [38, 48], [40, 44], [33, 44], [25, 42], [18, 40], [14, 38, 1],
      [15, 33, 1], [22, 35], [30, 36], [35, 34], [33, 29], [27, 31], [19, 32, 1], [18, 27], [22, 22, 1], [14, 20],
    ])),
    // the fang, hanging from the upper jaw into the open mouth: armed with the claws (DHR-18)
    armed(outline([[10, 18.6, 1], [13.6, 19.6, 1], [13.2, 24], [11.8, 29.5, 1], [10.8, 24]])),
    langued(outline([[22.5, 23], [19, 24], [16, 26], [15, 29, 1], [18, 28.4], [21.4, 25.6]])),
    dark(outline([[15, 11], [19, 10], [20.4, 11.8], [16.4, 12.8]])),
    dark(circle(9.4, 16.4, 0.9)),
    line(lines([[[26, 4.5], [28.5, 6.5]], [[50, 30], [54, 40]], [[56, 42], [59, 52]], [[61, 64], [65, 73]], [[15, 35.6], [18, 36.4]], [[17.4, 51], [20.4, 51.8]]])),
    armed(claws([14, 38], [15, 33], [-1, -0.1]) + claws([16, 54], [17, 48], [-1, -0.1]) + claws([35, 84], [37, 78], [-1, 0.2]) + claws([75.6, 95], [76, 98], [1, 0.1], 2, 3)),
  ];

  // a mammoth rampant: a high domed head, the trunk raised and curled, a long tusk sweeping forward, a shaggy fringe under
  // the belly, thick legs
  art.mammothRampant = [
    body(outline([
      [30, 4], [38, 3], [44, 8], [50, 10], [58, 18], [64, 30], [68, 44], [70, 56], [74, 58], [77, 63, 1], [73, 64, 1], [74, 72],
      [74, 86], [77, 97, 1], [60, 97, 1], [62, 86], [61, 74], [54, 78], [46, 84], [40, 86, 1], [40, 79, 1], [48, 72], [51, 65, 1],
      [48, 63, 1], [47, 60, 1], [44, 63], [34, 67], [26, 66], [21, 65, 1], [22, 59, 1], [28, 59], [34, 59], [37, 56], [30, 53],
      [23, 50], [18, 49, 1], [19, 43, 1], [25, 44], [32, 45], [38, 43], [36, 37], [32, 31], [26, 32], [19, 32], [12, 28], [8, 21], [7, 14], [9, 8, 1], [13, 8, 1], [12, 15],
      [14, 21], [19, 25], [24, 24], [26, 17], [27, 10],
    ])),
    // the tusk, from the mouth forward and down, its point turned up
    body(outline([[30, 31, 1], [32, 35], [27, 40], [19, 41.5], [13, 39], [10, 34, 1], [15, 36], [21, 37], [26, 34], [28.5, 33, 1]])),
    dark(circle(29, 14, 1.3)),
    line(lines([[[34, 12], [37.5, 17], [35.5, 22]], [[8.5, 18], [12, 17.4]], [[10, 24], [13.4, 22.6]], [[52, 20], [54, 28]], [[58, 30], [60, 38]],
      [[63, 42], [64.5, 50]], [[66, 70], [66.5, 78]]])),
  ];

  // ---- DHR-20: the guilds' offices: common heraldic things, each in the spirit of its guild's sign, drawn here afresh -
  // an eye irradiated: an almond eye with its iris and pupil, in a ring of sixteen rays, long and short by turns, the
  // field showing between the eye and the ring
  art.eye = (function () {
    const star = [];
    for (let k = 0; k < 32; k++) {
      const a = (k * Math.PI) / 16 - Math.PI / 2;
      const r = k % 2 ? 34 : k % 4 ? 42 : 48;
      star.push([50 + Math.cos(a) * r, 50 + Math.sin(a) * r, 1]);
    }
    return [
      body(outline(star) + circle(50, 50, 30)),
      body(mirrored([[50, 37], [63, 39.5], [77, 50, 1], [63, 60.5], [50, 63]])),
      line(circle(50, 50, 10)),
      dark(circle(50, 50, 5)),
    ];
  })();

  // a battle-axe: two crescent blades either side of a long haft, a spike above, the haft bound below the head and
  // ending in a knob
  art.battleAxe = (function () {
    const head = mirrored([[50, 20, 1], [62, 18.5], [74, 13], [83, 8, 1], [88.5, 20], [91, 34], [88.5, 47], [83, 59, 1], [74, 53], [62, 47.5], [50, 46, 1]]);
    return [
      { d: outline([[47.5, 13, 1], [52.5, 13, 1], [52.5, 90, 1], [47.5, 90, 1]]), kind: 'body', hide: '3' },  // its outline hidden under the head
      body(mirrored([[50, 2, 1], [53.5, 14, 1], [50, 14, 1]])),
      body(circle(50, 93, 4.2)),
      body(head),
      line(curve([81, 14], [87, 34], [81, 54]) + curve([19, 14], [13, 34], [19, 54])),
      dark(poly([[47.5, 58], [52.5, 58], [52.5, 61], [47.5, 61]]) + poly([[47.5, 66], [52.5, 66], [52.5, 69], [47.5, 69]]) + poly([[47.5, 74], [52.5, 74], [52.5, 77], [47.5, 77]])),
    ];
  })();

  // a lozenge over an annulet: a tall lozenge, a line within its edge, in front of a ring that shows either side of it
  art.lozenge = (function () {
    const lozenge = poly([[50, 4], [68, 50], [50, 96], [32, 50]]);
    return [
      { d: circle(50, 50, 33) + circle(50, 50, 27), kind: 'body', hide: '1' },  // its outline hidden under the lozenge
      body(lozenge),
      line(poly([[50, 15], [63.7, 50], [50, 85], [36.3, 50]])),
    ];
  })();

  // a hand appaumée as a handprint (DHR-54): a right hand's print, the palm towards us, the palm one shape and each
  // finger and the thumb a shape of its own, none of them touching the palm, so the field shows between. The fingers
  // fan out from the middle one; the thumb is splayed well out to the dexter from the lower half of the palm's side,
  // some 45 degrees from the middle finger. The gaps are wide enough to read in threes on a chief.
  art.hand = (function () {
    // a digit: straight sides, rounded at both ends, from its base (bx, by) to its tip (tx, ty), a little narrower at
    // the tip
    const digit = (bx, by, tx, ty, rb, rt) => {
      const len = Math.hypot(tx - bx, ty - by), nx = -(ty - by) / len, ny = (tx - bx) / len;
      const at = (x, y, r, side) => f(x + nx * r * side) + ' ' + f(y + ny * r * side);
      return `M${at(bx, by, rb, 1)}L${at(tx, ty, rt, 1)}A${f(rt)} ${f(rt)} 0 0 0 ${at(tx, ty, rt, -1)}` +
        `L${at(bx, by, rb, -1)}A${f(rb)} ${f(rb)} 0 0 0 ${at(bx, by, rb, 1)}Z`;
    };
    return [
      // the palm: broad, its top following the fingers' bases, rounding to the heel of the hand
      body(outline([
        [36, 53], [43.5, 49], [53, 47.5], [63, 48], [72, 50.5], [77.5, 56], [78.5, 66], [76.5, 78], [71, 89], [63, 95],
        [52, 95.5], [44, 91], [38.5, 82], [35.5, 70], [35, 60],
      ])),
      // the four fingers, fanned, the outer ones leaning away from the middle one, which is longest
      body(digit(41.5, 37.5, 33.5, 15, 4.5, 4) + digit(52.5, 36, 51.5, 6, 4.7, 4.2) + digit(63.5, 36.5, 67.5, 10, 4.5, 4) +
        digit(74, 39.5, 82.5, 23, 4, 3.5)),
      // the thumb, on the lower half of the palm's side, splayed out and up to the dexter at some 45 degrees from
      // upright (a little more as drawn, the charge being drawn a little wider than its box)
      body(digit(25.8, 76, 9.6, 59.7, 5.4, 4.6)),
    ];
  })();

  // DHR-20, sibling deeds: a cogwheel of twelve square-cut teeth, a rim, six spokes and a hub, the first Reclamator's
  art.cogwheel = (function () {
    const teeth = 12, outer = 47, root = 38, pts = [];
    for (let k = 0; k < teeth; k++) {
      const a = (k * 2 * Math.PI) / teeth - Math.PI / 2, w = Math.PI / teeth;
      const at = (r, t) => [50 + Math.cos(t) * r, 50 + Math.sin(t) * r, 1];
      pts.push(at(root, a - w * 0.55), at(outer, a - w * 0.38), at(outer, a + w * 0.38), at(root, a + w * 0.55));
    }
    const spokes = [];
    for (let k = 0; k < 6; k++) {
      const a = (k * Math.PI) / 3;
      spokes.push([[50 + Math.cos(a) * 11, 50 + Math.sin(a) * 11], [50 + Math.cos(a) * 27, 50 + Math.sin(a) * 27]]);
    }
    return [body(outline(pts)), line(circle(50, 50, 28)), line(lines(spokes)), body(circle(50, 50, 11)), dark(circle(50, 50, 5))];
  })();

  // DHR-20, augmentations: a dragon's head erased, facing left, jaws open, a horn swept back and spines down the neck;
  // the dragon's canton of honour may bear it instead of the whole dragon. Not a charge of its own.
  art.dragonHead = [
    body(outline([
      [7, 41, 1], [15, 37], [25, 33], [33, 27], [38, 21, 1], [47, 13], [59, 6], [75, 2, 1], [65, 11], [56, 19], [51, 25, 1],
      [60, 29, 1], [68, 25, 1], [67, 34, 1], [76, 33, 1], [72, 42, 1], [82, 43, 1], [77, 51, 1], [87, 54, 1], [80, 61, 1],
      [89, 67, 1], [83, 72], [85, 81], [89, 92, 1], [80, 86, 1], [76, 95, 1], [68, 88, 1], [62, 96, 1], [56, 87, 1], [50, 94, 1],
      [46, 85, 1], [44, 75], [40, 67], [33, 62], [23, 62], [9, 60, 1], [15, 55], [23, 52], [31, 50, 1], [22, 47], [13, 46], [7, 45, 1],
    ])),
    armed(poly([[12, 45.6], [14, 49], [16, 46]]) + poly([[19, 46.6], [21, 50], [23, 47.2]]) + poly([[14, 58.4], [16, 55], [18, 57.8]])),
    dark(ellipse(30, 35, 2.6, 1.7)),
    dark(circle(11, 40, 1)),
    line(curve([24, 34], [30, 29.6], [38, 30]) + curve([44, 36], [56, 50], [56, 72]) + curve([52, 42], [64, 56], [66, 78])),
  ];

  H.CHARGE_ART = art;
  // the drawing helpers, for the beasts built from shared limbs (postures.js)
  H.CHARGE_DRAW = { outline, claws, circle };
})(typeof globalThis !== 'undefined' ? globalThis : this);
