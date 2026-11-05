// node tests/module-host-browser-check.js --check tests/people-portrait-browser-check.js [shot.png]
module.exports = async function () {
  const checks = [];
  const check = (ok, name) => { if (!ok) throw new Error('FAILED: ' + name); checks.push(name); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async fn => { for (let i = 0; i < 50; ++i) { if (fn()) return true; await wait(50); } return false; };
  const image = 'art/location-other.svg';
  const loads = [], picks = [], removes = [], saves = [];
  window.dovahhubLoadPersonPortrait = raw => loads.push(JSON.parse(raw));
  window.dovahhubSetPortrait = raw => picks.push(JSON.parse(raw));
  window.dovahhubRemovePortrait = raw => removes.push(JSON.parse(raw));
  window.dovahhubSavePersonPortrait = raw => saves.push(JSON.parse(raw));
  window.dovahhubGetPeopleStatus = raw => window.dovahhubPeopleStatus({ generation: JSON.parse(raw).generation, status: 'Ready' });
  window.dovahhubSetModules([]);
  window.dovahhubSetSettings({ modules: [], nativeItem3D: true, autoPortraits: false });
  document.querySelector('.hearth-route-tab[data-route="people"]').click();
  const frame = document.getElementById('person-portrait-frame');
  const img = document.getElementById('person-portrait-img');
  const placeholder = document.getElementById('person-portrait-placeholder');
  const update = fields => {
    loads.length = 0;
    window.dovahhubSetPeople({ people: [{ id: 'Test.esp|0000007B', name: 'Sally', refId: 123, loaded: true, race: 'Nord', ...fields }] });
  };
  const positiveLoads = () => loads.filter(load => load.refId > 0);

  update({ portrait: image, portraitAuto: false });
  check(await until(() => img.complete && img.naturalWidth > 0), 'chosen portrait loads');
  check(!img.hidden && placeholder.hidden && !frame.classList.contains('is-live'), 'chosen portrait is the only visible portrait');
  check(positiveLoads().length === 0, 'chosen portrait does not also request a live head or body');
  check(!document.querySelector('#person-carousel,#person-portrait-prev,#person-portrait-next,#person-portrait-counter'), 'portrait carousel and controls are absent');
  check(document.getElementById('person-set-portrait').hidden && !document.getElementById('person-replace-portrait').hidden, 'chosen portrait keeps Replace and Remove');
  document.getElementById('person-replace-portrait').click();
  check(picks.at(-1).id === 'Test.esp|0000007B', 'Replace targets the selected character');
  document.getElementById('person-remove-portrait').click();
  check(removes.at(-1).id === 'Test.esp|0000007B', 'Remove targets the selected character');

  update({ portrait: image, portraitAuto: true });
  check(!img.hidden && positiveLoads().length === 0, 'saved automatic portrait is shown without alternate live views');
  check(!document.getElementById('person-set-portrait').hidden, 'saved automatic portrait can be replaced with a chosen picture');

  update({ portrait: null });
  check(positiveLoads().length === 1 && positiveLoads()[0].mode === 'head', 'nearby person without a saved portrait gets one head preview');
  check(img.hidden && frame.classList.contains('is-live'), 'head preview replaces the image');
  check(await until(() => placeholder.hidden), 'head preview reaches Ready');
  img.dispatchEvent(new Event('error'));
  await wait(50);
  check(placeholder.hidden && frame.classList.contains('is-live'), 'late image failure cannot cover the selected live preview');
  check(saves.some(save => save.refId === 123), 'automatic portrait capture still runs');
  window.dovahhubPortraitSaved({ refId: 123, portrait: image });
  update({ portrait: image, portraitAuto: true });
  check(!img.hidden && !frame.classList.contains('is-live') && positiveLoads().length === 0, 'saved head replaces the preview on refresh');

  update({ loaded: false, portrait: null });
  check(positiveLoads().length === 1 && positiveLoads()[0].mode === 'head', 'distant person still gets one head preview');
  update({ creature: true, portrait: null });
  check(positiveLoads().length === 1 && positiveLoads()[0].mode === 'model', 'creature gets one model portrait');
  update({ refId: 0, loaded: false, portrait: null });
  check(img.hidden && !placeholder.hidden && positiveLoads().length === 0, 'unavailable person has a single placeholder');

  update({ portrait: 'portraits/not-present.png', portraitAuto: true });
  check(await until(() => positiveLoads().some(load => load.mode === 'head')), 'missing saved image falls back to a head preview');
  check(img.hidden && frame.classList.contains('is-live'), 'missing-image fallback does not leave a second image visible');
  update({ portrait: image, portraitAuto: false });
  check(!img.hidden && !frame.classList.contains('is-live'), 'selecting a saved portrait clears the old live view');
  return checks;
};
