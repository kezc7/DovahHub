// node tests/module-host-browser-check.js --check tests/picture-request-browser-check.js
// DHUB-239: the pictures DovahHub makes are in SKSE/Plugins/DovahHub/pictures, outside the page folder, so the page and
// the modules' pages get each one from native through window.DovahHubPictures. The four folders and nothing else are
// asked for, an answer lands only on the element that still wants it, a fresh load drops the kept copy, and a picture
// native can't send calls the page's fallback. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const PNG = 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNkYAAAAAYAAjCB0C8AAAAASUVORK5CYII=';
  const asked = [];
  const answers = {};
  window.dovahhubGetImage = raw => {
    const path = JSON.parse(raw).path;
    asked.push(path);
    setTimeout(() => window.dovahhubImageData({ path, dataUrl: path in answers ? answers[path] : PNG }), 10);
  };
  const pictures = window.DovahHubPictures;
  check(pictures && typeof pictures.load === 'function' && typeof pictures.show === 'function' && Object.isFrozen(pictures), 'the helper is on window');

  for (const path of ['portraits/Skyrim.esm_00013BBF.png', 'maps/Skyrim.esm_0000003C.png', 'story-photos/0123456789abcdef-4.jpg', 'keepsakes/poster-7-1.png', 'portraits/a.png?t=5']) {
    check(pictures.isPicture(path), path + ' is one of DovahHub\'s pictures');
  }
  for (const path of ['modules/keepsakes/made/poster-7-1.png', 'portraits/../a.png', 'portraits/a/b.png', 'art/logo.png', 'story-photos/', '']) {
    check(!pictures.isPicture(path), (path || 'nothing') + ' is not asked for');
  }

  // A refused path answers null at once and never reaches native.
  let refused = 'waiting';
  pictures.load('modules/keepsakes/made/poster-7-1.png', url => { refused = url; });
  check(refused === null && asked.length === 0, 'a path outside the four folders is never asked for');

  // An <img>: native is asked for the path without its ?t=, and the picture lands as a blob URL.
  const img = document.createElement('img');
  document.body.appendChild(img);
  pictures.show(img, 'portraits/lydia.png?t=123', () => check(false, 'not missing'));
  check(img.dataset.pictureFor === 'portraits/lydia.png' && !img.getAttribute('src'), 'nothing is loaded from the page folder while native is asked');
  await wait(60);
  check(asked.at(-1) === 'portraits/lydia.png', 'native is asked: ' + asked.at(-1));
  check(/^blob:/.test(img.getAttribute('src') || ''), 'the portrait shows: ' + img.getAttribute('src'));

  // Kept: asking again doesn't go to native; fresh does.
  const before = asked.length;
  let again = '';
  pictures.load('portraits/lydia.png', url => { again = url; });
  check(asked.length === before && again === img.getAttribute('src'), 'a picture already sent is used again');
  pictures.load('portraits/lydia.png', url => { again = url; }, true);
  await wait(60);
  check(asked.length === before + 1 && /^blob:/.test(again), 'a fresh load asks native again (a picture saved again under its name)');

  // An SVG <image> (the map) gets its href.
  const image = document.createElementNS('http://www.w3.org/2000/svg', 'image');
  pictures.show(image, 'maps/Skyrim.esm_0000003C.png');
  await wait(60);
  check((image.getAttribute('href') || '').startsWith('data:image/png'), 'the map picture lands on an SVG image');

  // The element was given another picture meanwhile: the late answer doesn't replace it.
  const swap = document.createElement('img');
  answers['story-photos/0123456789abcdef-1.jpg'] = 'data:image/jpeg;base64,' + PNG.split(',')[1];
  pictures.show(swap, 'story-photos/0123456789abcdef-1.jpg');
  pictures.show(swap, 'keepsakes/poster-7-1.png');
  await wait(60);
  check(swap.dataset.pictureFor === 'keepsakes/poster-7-1.png' && /^blob:/.test(swap.getAttribute('src') || ''), 'only the picture still wanted lands');
  check(asked.includes('story-photos/0123456789abcdef-1.jpg') && asked.includes('keepsakes/poster-7-1.png'), 'story photos and kept posters are asked for too');

  // Missing: native has nothing, so the page's fallback runs.
  answers['portraits/gone.png'] = null;
  let missing = 0;
  const gone = document.createElement('img');
  pictures.show(gone, 'portraits/gone.png', () => { missing += 1; });
  await wait(60);
  check(missing === 1 && !gone.getAttribute('src'), 'a picture native can\'t send calls the fallback once');

  img.remove();
  return checks;
};
