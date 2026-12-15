// node tests/module-host-browser-check.js --check tests/hotkeys-overlay-browser-check.js
// DHUB-257: Inventory's keys (E, Q, R, F, S) do nothing while a dialog or list of DovahHub's is open over the tab:
// R behind the share card dropped the selected item. Magic's and Crafting's keys are held the same way (source below).
// Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const press = key => document.dispatchEvent(new KeyboardEvent('keydown', { key, bubbles: true, cancelable: true }));
  const O = window.DovahHubOverlays;
  const sent = [];
  const realAction = window.dovahhubInventoryAction;
  window.dovahhubInventoryAction = function (payload) { sent.push(payload); };
  try {
    document.querySelector('.hearth-route-tab[data-route="inventory"]').click();
    await wait(0);
    window.dovahhubSetInventory([{ name: 'Iron Sword', count: 2, formId: '0x00012EB7', category: 'Weapons', actions: ['equip', 'drop'] }]);
    await wait(0);
    check(O.top() === '', 'nothing open at the start: ' + JSON.stringify(O.list()));

    const pop = O.push({ name: 'test dialog', close: () => {} });
    check(O.top() === 'test dialog', 'a dialog is on top');
    press('r'); press('e'); await wait(0);
    check(sent.length === 0, 'R and E behind the dialog send nothing: ' + JSON.stringify(sent));
    pop();
    await wait(0);
    check(O.top() === '', 'the dialog is gone');
    press('r'); await wait(0);
    check(sent.length === 1 && JSON.stringify(sent[0]).includes('drop'), 'with nothing open, R drops as before: ' + JSON.stringify(sent));
  } finally {
    window.dovahhubInventoryAction = realAction;
  }

  // Magic and Crafting: the same check, before the key does anything.
  const page = await fetch('index.html').then(r => r.text());
  const crafting = await fetch('crafting.js').then(r => r.text());
  const held = "if (window.DovahHubOverlays && window.DovahHubOverlays.top()) return;";
  const after = (text, route) => { const at = text.indexOf("if (activeRoute() !== '" + route + "'"); return at >= 0 && text.indexOf(held, at) > at && text.indexOf(held, at) < at + 400; };
  check(after(page, 'inventory') && after(page, 'magic') && after(crafting, 'crafting'), 'Magic and Crafting keys are held behind a dialog too');
  return checks;
};
