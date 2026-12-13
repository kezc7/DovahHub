// node tests/module-host-browser-check.js --check tests/companion-faces-browser-check.js
// DHUB-229: the Companions list's first three rows ask DovahHub for their faces (slots 1 to 3); a face the game draws
// lies over the row's portrait or icon, and a refused one leaves the row as it was. Leaving the tab lets the faces go.
// Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const asked = [];
  window.dovahhubLoadPersonPortrait = () => {};
  window.dovahhubSetPeopleRect = () => {};
  window.dovahhubGetTogether = () => {};
  window.dovahhubSetPersonFace = raw => asked.push(JSON.parse(raw));
  await DovahHubI18n.setLanguage('en', false);
  document.querySelector('.hearth-route-tab[data-route="companions"]').click();
  await wait(100);
  const person = (n, refId) => ({ id: 'Skyrim.esm|0000000' + n, name: 'Follower ' + n, sourcePlugin: 'Skyrim.esm', formId: '0000000' + n,
                                   race: n === 2 ? 'Khajiit' : 'Nord', following: true, refId: refId, loaded: true, level: 10 });
  window.dovahhubSetCompanions({ companions: [person(1, 0x1001), person(2, 0x1002), person(3, 0), person(4, 0x1004), person(5, 0x1005)] });
  await wait(300);
  const last = slot => asked.filter(a => a.slot === slot).pop();
  check(last(1) && last(1).refId === 0x1001 && last(2).refId === 0x1002, 'the first rows with a person ask for slots 1 and 2');
  check(last(3) && last(3).refId === 0x1004, 'a row with no reference is skipped: slot 3 is the fourth row');
  check(!asked.some(a => a.refId === 0x1005), 'no more than three faces');
  check(last(1).width > 4 && last(1).height > 4 && last(1).viewW > 0, 'each face sends its size');
  const rows = Array.from(document.querySelectorAll('#companion-list .hearth-companion-row'));
  check(rows.length === 5 && rows.every(r => r.querySelector('.hearth-companion-face svg')), 'every row keeps its icon under the face');
  check(rows[1].querySelector('.hearth-companion-face svg use').getAttribute('href').includes('comp-paw'), 'a Khajiit row keeps the paw');
  const live = row => row.querySelector('.hearth-companion-live');
  check(rows.every(r => live(r).hidden), 'no face shows before the game draws one');
  window.dovahhubPersonFaceImage({ slot: 1, refId: 0x1001, gpu: true, url: 'data:image/gif;base64,R0lGODlhAQABAAAAACw=' });
  check(!live(rows[0]).hidden && live(rows[0]).src.startsWith('data:image/gif'), 'a drawn face lies over its row');
  window.dovahhubPersonFaceImage({ slot: 2, refId: 0x1002, gpu: false, url: null });
  check(live(rows[1]).hidden, 'a refused face leaves the row as it was');
  const before = asked.length;
  window.dovahhubSetCompanions({ companions: [person(1, 0x1001), person(2, 0x1002), person(3, 0), person(4, 0x1004)] });
  await wait(300);
  const rowsAgain = Array.from(document.querySelectorAll('#companion-list .hearth-companion-row'));
  check(!live(rowsAgain[0]).hidden, 'a face survives the list being drawn again');
  check(asked.slice(before).every(a => a.slot === 2), 'only the refused face is asked for again');
  document.querySelector('.hearth-route-tab[data-route="people"]').click();
  await wait(200);
  check([1, 2, 3].every(slot => last(slot).refId === 0), 'leaving the tab lets every face go');
  return checks;
};
