// DHUB_TEST_WIDTH=1920 DHUB_TEST_HEIGHT=1080 node tests/module-host-browser-check.js --check tests/companion-together-model-browser-check.js [shot.png]
// DHUB-54: on Companions the full-body model stays on screen on Together as on Profile. Switching views
// loads nothing new (no second load request, so native keeps the same preview copy) and the page keeps
// sending the frame as visible. Simulated native only. Run at 1920x1080 and 1280x720.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const frame = () => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const loads = [], rects = [];
  window.dovahhubLoadPersonPortrait = raw => loads.push(JSON.parse(raw));
  window.dovahhubSetPeopleRect = raw => rects.push(JSON.parse(raw));
  window.dovahhubSetPeopleCamera = () => {};
  window.dovahhubGetPeopleStatus = raw => { const g = JSON.parse(raw).generation; setTimeout(() => window.dovahhubPeopleStatus({ generation: g, status: 'Ready' }), 0); };
  window.dovahhubGetTogether = () => {};
  await DovahHubI18n.setLanguage('en', false);
  document.querySelector('.hearth-route-tab[data-route="companions"]').click();
  window.dovahhubSetCompanions({ companions: [{ id: 'Sally.esp|000801', name: 'Sally', race: 'Nord', following: true, refId: 0x801, loaded: true, level: 30 }] });
  await wait(600);
  await frame();
  const bodyLoads = () => loads.filter(l => l.refId === 0x801).length;
  const last = () => rects[rects.length - 1] || {};
  check(bodyLoads() === 1 && last().visible === true, 'Profile: one load and the model shows (' + bodyLoads() + ' loads)');
  const moments = [];
  for (let i = 0; i < 40; ++i) moments.push({ days: 100 + i, date: 'Day ' + i, kind: i % 3 ? 'discovery' : 'quest', text: 'Moment ' + i, place: 'Riften', first: i === 0 });
  const together = document.querySelector('[data-companion-view="together"]');
  const profile = document.querySelector('[data-companion-view="profile"]');
  for (let round = 1; round <= 10; ++round) {
    together.click();
    window.dovahhubSetTogether({ key: 'Sally.esp|000801', available: true, companion: { name: 'Sally', since: { date: 'Day 1', place: 'Riften' }, daysTogether: 12, foes: 30, dragons: 1, places: 9, quests: 4, gifts: 2, withYou: true, moments } });
    await frame(); await frame();
    check(last().visible === true, 'Together ' + round + ': the model is still shown');
    profile.click();
    await frame(); await frame();
    check(last().visible === true, 'Profile ' + round + ': the model is shown');
  }
  check(bodyLoads() === 1, 'ten round trips load nothing new (' + bodyLoads() + ' loads)');
  together.click();
  await frame(); await frame();
  return checks;
};
