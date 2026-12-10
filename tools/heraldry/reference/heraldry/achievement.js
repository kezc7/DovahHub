// DovahHeraldry: the full achievement round the shield (DHR-50, docs/DESIGN.md §5): the helm and the torse on it, the
// mantling hanging from the helm in the shield's tinctures, the compartment the supporters stand on, and the scroll the
// motto is written on (the text is the page's, never the drawing's). Drawn here from coordinates in a 600 x 560 frame,
// smoothed as the charges are (charges.js); tools/charges/gen-charges.cjs writes them into the C++ renderer's table.
// Where the shield, the crest and the supporters go in the frame is the renderer's (Achievement in Render.cpp).
// Everything is original geometry; nothing is traced.
(function (root) {
  'use strict';
  const H = (root.DovahHeraldry = root.DovahHeraldry || {});
  const { outline } = H.CHARGE_DRAW;
  const f = (n) => String(Math.round(n * 10) / 10);

  // the right half of an outline symmetrical about x = 300, from the top of the centre line down to its bottom
  const mirrored = (half) => outline(half.concat(half.slice(1, -1).reverse().map((p) => [600 - p[0], p[1], p[2]])));
  const lines = (list) => list.map((l) => 'M' + l.map((p) => f(p[0]) + ' ' + f(p[1])).join('L')).join('');
  const poly = (points) => 'M' + points.map((p) => f(p[0]) + ' ' + f(p[1])).join('L') + 'Z';

  // ---- the mantling: cloth cut in leaves, hanging from the helm to either side of the shield ---------------------
  const mantle = [
    [300, 100], [322, 96], [348, 101], [370, 112], [392, 104, 1], [402, 124], [428, 130], [446, 120, 1], [452, 148], [474, 162],
    [490, 152, 1], [488, 188], [500, 212], [510, 204, 1], [502, 240], [510, 272], [520, 268, 1], [504, 300], [506, 334],
    [514, 342, 1], [486, 350], [470, 376, 1], [470, 342], [454, 318], [464, 292], [444, 270], [454, 238], [432, 216], [438, 188],
    [414, 172], [410, 152], [384, 146], [360, 138], [334, 141], [300, 148],
  ];
  // the lining shows under the leaves' edges: the same cloth a little lower and wider
  const lining = mantle.map((p) => [300 + (p[0] - 300) * 1.04, p[1] + 8 + (p[1] - 104) * 0.02, p[2]]);

  // ---- the helm: a barred helm seen from the front, its neck guard below ------------------------------------------
  const helm = [
    { kind: 'body', d: mirrored([[300, 90], [318, 93], [332, 104], [341, 122], [342, 142], [336, 158], [326, 166], [300, 168]]) },
    { kind: 'body', d: mirrored([[300, 162], [326, 164], [344, 172, 1], [350, 182, 1], [300, 184]]) },
    // the visor's opening, then its bars
    { kind: 'dark', d: mirrored([[300, 122], [318, 123], [326, 130], [326, 146], [318, 152], [300, 152]]) },
    { kind: 'body', d: [286, 293, 300, 307, 314].map((x) => poly([[x - 1.6, 121], [x + 1.6, 121], [x + 1.6, 153], [x - 1.6, 153]])).join('') },
    { kind: 'line', d: lines([[[300, 92], [300, 120]], [[272, 116], [328, 116]]]) },
  ];

  // ---- the torse: a twisted wreath of the two tinctures, on the helm's crown -----------------------------------------
  const torse = [];
  for (let i = 0; i < 6; i++) {
    const x0 = 268 + i * 11, x1 = x0 + 11;
    torse.push(poly([[x0 + 3, 84], [x1 + 3, 84], [x1 - 3, 96], [x0 - 3, 96]]));
  }

  // ---- the compartment: a grassy mound under the supporters and the scroll ---------------------------------------------
  const compartment = outline([
    [10, 476, 1], [14, 452], [40, 436], [92, 428], [150, 436], [222, 430], [300, 440], [378, 430], [450, 436], [508, 428], [560, 436],
    [586, 452], [590, 476, 1],
  ]);
  const grass = lines([[[60, 440], [64, 432]], [[120, 436], [125, 428]], [[480, 436], [476, 428]], [[540, 440], [536, 432]], [[200, 438], [204, 431]],
    [[396, 438], [392, 431]]]);

  // ---- the scroll: a ribbon with its ends folded back, under the shield ----------------------------------------------
  const band = outline([[176, 478, 1], [238, 484], [300, 487], [362, 484], [424, 478, 1], [424, 510, 1], [362, 516], [300, 519], [238, 516], [176, 510, 1]]);
  const ends = poly([[176, 478], [144, 472], [158, 495], [144, 520], [176, 510]]) + poly([[424, 478], [456, 472], [442, 495], [456, 520], [424, 510]]);
  const folds = lines([[[176, 478], [184, 494], [176, 510]], [[424, 478], [416, 494], [424, 510]]]);

  H.ACHIEVEMENT_ART = { mantle: mirrored(mantle), lining: mirrored(lining), helm, torse, compartment, grass, band, ends, folds };
})(typeof globalThis !== 'undefined' ? globalThis : this);
