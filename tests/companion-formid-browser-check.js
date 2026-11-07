// node tests/module-host-browser-check.js --check tests/companion-formid-browser-check.js
// DHUB-66: Companions > Profile shows a follower's full reference ID (FEB29001 for an ESL follower), not
// the record's local part (00000001). Without a reference ID the record's ID still shows. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  window.dovahhubLoadPersonPortrait = () => {};
  window.dovahhubSetPeopleRect = () => {};
  window.dovahhubGetTogether = () => {};
  await DovahHubI18n.setLanguage('en', false);
  document.querySelector('.hearth-route-tab[data-route="companions"]').click();
  const fact = () => document.getElementById('companion-fact-formid').textContent;
  window.dovahhubSetCompanions({ companions: [{ id: 'LU_Sally.esp|00000001', name: 'Sally', sourcePlugin: 'LU_Sally.esp', formId: '00000001', race: 'Nord', following: true, refId: 0xFEB29001, loaded: true, level: 30 }] });
  await wait(300);
  check(fact() === '0xFEB29001', 'an ESL follower shows her reference ID: ' + fact());
  window.dovahhubSetCompanions({ companions: [{ id: 'Skyrim.esm|000A2C94', name: 'Lydia', sourcePlugin: 'Skyrim.esm', formId: '000A2C94', race: 'Nord', following: true, refId: 0, loaded: false, level: 20 }] });
  await wait(300);
  check(fact() === '0x000A2C94', 'without a reference ID, the record ID: ' + fact());
  return checks;
};
