// node tests/module-host-browser-check.js --check tests/card-arms-browser-check.js [shot.png]
// DHR-16: the player's coat of arms on the Character page and in the character card's corner, from DovahHeraldry,
// with simulated native replies. The card still saves; without arms the corner stays empty. Never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 150; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };
  // A plain red shield, as DovahHeraldry's GetArmsSvg answers (viewBox 0 0 200 240, nothing outside).
  const red = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 200 240"><path d="M0 0h200v140q0 80-100 100Q0 220 0 140Z" fill="#c8102e"/></svg>';
  let svg = red;
  const asks = [], saves = [];
  window.dovahhubGetArms = raw => { const ask = JSON.parse(raw); asks.push(ask); setTimeout(() => window.dovahhubArmsReply(ask.token, svg), 10); };
  window.dovahhubCardPicture = () => {};
  window.dovahhubSaveCard = raw => saves.push(JSON.parse(raw));
  document.querySelector('.hearth-route-tab[data-route="character"]').click();
  window.dovahhubSetCharacter({ available: true, name: 'Lydia Stormblade', race: 'Nord', refId: 0x14 });
  const arms = document.getElementById('character-arms');
  await until(() => !arms.hidden && arms.complete && arms.naturalWidth > 0, 'the Character page arms');
  verify(asks.some(a => a.player === true), 'the Character page asks DovahHeraldry for the player\'s arms');

  const pixel = (x, y) => Array.from(document.getElementById('card-canvas').getContext('2d').getImageData(x, y, 1, 1).data);
  document.getElementById('character-card-open').click();
  // The shield's middle sits at about (WIDTH - 106, HEIGHT - 142) on the 1280 x 670 card.
  await until(() => { const p = pixel(1174, 520); return p[0] > 150 && p[1] < 60; }, 'the arms in the card corner');
  verify(true, 'the card draws the arms in its bottom corner');
  verify(pixel(1174, 300)[0] < 60, 'the corner above stays clear (nothing overlaps the name or counters)');
  document.getElementById('card-save').click();
  await until(() => saves.length > 0 && saves.length === saves[0].total, 'the save');
  verify(saves[0].width === 1280 && saves[0].height === 670 && saves[0].data.length > 1000, 'the card with arms still saves');

  // New arms while the card is open: it redraws.
  svg = red.replace('#c8102e', '#1f5fbf');
  window.dovahhubRefreshArms();
  await until(() => { const p = pixel(1174, 520); return p[2] > 150 && p[0] < 80; }, 'the new arms');
  verify(true, 'changed arms redraw the open card');

  // No DovahHeraldry (or no arms): no badge, and an empty corner.
  svg = '';
  window.dovahhubRefreshArms();
  await until(() => arms.hidden, 'the badge to go');
  document.getElementById('card-close').click();
  document.getElementById('character-card-open').click();
  await wait(400);
  const empty = pixel(1174, 520);
  verify(empty[0] < 40 && empty[1] < 40 && empty[2] < 40, 'without arms the corner stays empty');
  document.getElementById('card-close').click();
  return checks;
};
