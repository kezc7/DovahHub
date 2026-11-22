// node tests/module-host-browser-check.js --check tests/save-epoch-browser-check.js
// DHUB-192: the page keeps the save epoch DovahHub sends with each save change, and DovahHubSave.forSave drops a callback
// made for the last save. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  check(window.DovahHubSave && typeof window.DovahHubSave.forSave === 'function', 'DovahHubSave is there');

  window.dovahhubSaveChanging(7);
  check(window.DovahHubSave.epoch() === 7, 'the epoch native sent: ' + window.DovahHubSave.epoch());

  let calls = 0, got = null;
  const forThisSave = window.DovahHubSave.forSave(function (value) { ++calls; got = value; return 'done'; });
  check(forThisSave('a') === 'done' && calls === 1 && got === 'a', 'a callback for this save runs, with its arguments and result');

  window.dovahhubSaveChanging(8);
  check(forThisSave('b') === undefined && calls === 1, 'after a save change it does nothing');
  const forNext = window.DovahHubSave.forSave(function () { ++calls; });
  forNext();
  check(calls === 2, 'one made for the new save runs');

  window.dovahhubSaveChanging();  // an older native sends no epoch: the page counts on its own
  check(window.DovahHubSave.epoch() === 9, 'no epoch sent: the page moves it on by one');
  window.dovahhubSaveChanging('x');
  check(window.DovahHubSave.epoch() === 10, 'a bad epoch: moved on by one');
  forNext();
  check(calls === 2, 'and the last save\'s callback stays quiet');
  return checks;
};
