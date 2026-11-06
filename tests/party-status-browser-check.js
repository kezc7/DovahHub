// node tests/module-host-browser-check.js --check tests/party-status-browser-check.js [shot.png]
// DHUB-53: People > Interactions says "In your party" for anyone following the player (a recruitable
// follower or an own-AI teammate), and "Recruitable: Yes" only for someone who could join and hasn't.
// Simulated snapshots only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  await DovahHubI18n.setLanguage('en', false);
  document.querySelector('.hearth-route-tab[data-route="people"]').click();
  const shown = fields => {
    window.dovahhubSetPeople({ people: [{ id: 'Test.esp|000123', name: 'Sally', race: 'Nord', female: true, refId: 0x123, ...fields }] });
    const row = document.querySelector('#person-interactions .hearth-stat');
    const spans = row ? row.querySelectorAll(':scope > span, :scope > strong') : [];
    return { text: Array.from(spans).map(s => s.textContent.trim()).join(': '), off: !!row && row.classList.contains('is-unavailable') };
  };
  let r = shown({ following: true, recruitable: true });
  check(r.text === 'In your party: Yes' && !r.off, 'a recruitable follower is in the party: ' + r.text);
  r = shown({ following: true, recruitable: false });
  check(r.text === 'In your party: Yes' && !r.off, 'an own-AI teammate is in the party too: ' + r.text);
  r = shown({ following: false, recruitable: true });
  check(r.text === 'Recruitable: Yes' && !r.off, 'someone dismissed can be recruited: ' + r.text);
  r = shown({ following: false, recruitable: false });
  check(r.text === 'Recruitable: No' && r.off, 'someone who cannot join: ' + r.text);
  r = shown({ following: true, recruitable: true, dead: true });
  check(r.text === 'Recruitable: No' && r.off, 'the dead are neither: ' + r.text);
  return checks;
};
