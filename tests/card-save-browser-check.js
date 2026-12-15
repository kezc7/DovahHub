// node tests/module-host-browser-check.js --check tests/card-save-browser-check.js
// DHUB-261: the character card's Save works again after the card closes mid-save (a save change closes it, and native
// drops a save for the last save without answering), a reply for a closed card writes nothing on it, and a save never
// answered gives up with "couldn't save". Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const waitFor = async (test, ms = 3000) => { const end = Date.now() + ms; while (Date.now() < end) { if (test()) return true; await wait(20); } return test(); };
  const sent = [];
  const real = { save: window.dovahhubSaveCard, picture: window.dovahhubCardPicture };
  window.dovahhubSaveCard = function (json) { sent.push(JSON.parse(json)); };
  window.dovahhubCardPicture = function () {};
  const modal = document.getElementById('card-modal'), status = document.getElementById('card-status');
  const saves = () => new Set(sent.map(row => row.id)).size;
  try {
    document.getElementById('character-card-open').click();
    check(!modal.hidden, 'the card opens');
    document.getElementById('card-save').click();
    check(await waitFor(() => saves() === 1), 'Save sends the card');
    // The save changes while native writes it: the page closes the card; native never answers that save.
    window.dovahhubCardClosed();
    check(modal.hidden, 'the card closed');
    document.getElementById('character-card-open').click();
    await wait(5);  // a new save id (Date.now) for the second save
    document.getElementById('card-save').click();
    check(await waitFor(() => saves() === 2), 'opened again, Save sends the card again');
    // A reply for a card already closed writes nothing on it.
    window.dovahhubCardClosed();
    const before = status.textContent;
    window.dovahhubCardSaved({ ok: true, text: 'C:\\Cards\\Old.png' });
    check(status.textContent === before, 'a reply for a closed card is not shown');
  } finally {
    window.dovahhubSaveCard = real.save;
    window.dovahhubCardPicture = real.picture;
    window.dovahhubCardClosed();
  }
  // The give-up timer, in the source: cleared by the reply and by close.
  const source = await fetch('card.js').then(r => r.text());
  check(/saveTimer = setTimeout\(function \(\) \{ if \(saving\) \{ saving = false;/.test(source) &&
    (source.match(/clearTimeout\(saveTimer\)/g) || []).length >= 3, 'a save never answered gives up');
  return checks;
};
