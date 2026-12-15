// node tests/module-host-browser-check.js --check tests/module-page-fixes-browser-check.js
// DHUB-272: a module's phone.css never applies in the game's view, however narrow (only a browser has the phone layout);
// one key capture at a time (a second binding pressed ends the first, which used to take the next key); and a row
// button's late answer, after the tab stopped showing anyone, doesn't ask for that person's rows again. Simulated
// native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (test, what) => { for (let i = 0; i < 150; ++i) { if (test()) return; await wait(20); } throw Error('timed out: ' + what); };

  // phone.css in the game's view (no is-web).
  check(!document.documentElement.classList.contains('is-web'), 'this is the game\'s view');
  const realFiles = window.dovahhubModuleFiles;
  window.dovahhubModuleFiles = () => {};  // native's answer is the one below
  window.dovahhubSetModules(['pocket'], [{ id: 'pocket', tab: 'Pocket', pageDir: 'modules/pocket/', version: '1.0.0', registered: true, pageOnly: true }]);
  document.querySelector('.hearth-route-tab[data-route="module-pocket"]').click();
  await wait(30);
  window.dovahhubModuleFilesLoaded('pocket', { html: '<p class="pocket">x</p>', css: [{ name: 'pocket.css', text: '.pocket{color:red}' }, { name: 'phone.css', text: '.pocket{font-size:40px}' }], js: [] });
  window.dovahhubModuleFiles = realFiles;
  const styles = Array.from(document.querySelectorAll('style[data-module-files="pocket"]'));
  check(styles.length === 1 && !styles[0].media, 'phone.css never applies in the game: ' + styles.map(s => s.media || '-').join('|'));

  // One key capture at a time.
  const got = { a: [], b: [] };
  const realOwner = window.dovahhubAskKeyOwner;
  window.dovahhubAskKeyOwner = () => Promise.resolve({});
  const a = window.dovahhubBindingControl('First', { allow: 'keyboard' }, value => got.a.push(value));
  const b = window.dovahhubBindingControl('Second', { allow: 'keyboard' }, value => got.b.push(value));
  document.body.append(a.el, b.el);
  try {
    a.el.querySelector('button').click();
    b.el.querySelector('button').click();
    check(!a.el.classList.contains('is-capturing') && b.el.classList.contains('is-capturing'), 'pressing the second ends the first');
    window.dispatchEvent(new KeyboardEvent('keydown', { key: 'k', code: 'KeyK', bubbles: true, cancelable: true }));
    await wait(10);
    check(got.a.length === 0 && got.b.length === 1 && got.b[0] && got.b[0].code === 37, 'the next key goes to the second: ' + JSON.stringify(got));
    check(!a.el.classList.contains('is-capturing') && !b.el.classList.contains('is-capturing'), 'and neither is still waiting');
  } finally {
    a.el.remove(); b.el.remove();
    window.dovahhubAskKeyOwner = realOwner;
  }

  // A row button's late answer after the tab stopped showing anyone.
  const asks = [];
  let held = null;
  window.dovahhubModuleSections = raw => {
    const ask = JSON.parse(raw); asks.push(ask);
    setTimeout(() => window.dovahhubModuleSectionsReply(ask.token, ask.tab, [{ module: 'heraldry', title: 'Coat of arms', actor: 'Skyrim.esm|0x13BAB',
      rows: [{ label: 'Their arms', value: 'Edit their arms', action: 'edit' }] }]), 5);
  };
  window.dovahhubModuleCall = raw => { const call = JSON.parse(raw); held = () => window.dovahhubModuleReply(call.token, { message: 'Done.' }); };
  window.dovahhubSetModules(['heraldry'], [{ id: 'heraldry', tab: '', pageDir: '', version: '0.4.28', registered: true, pageOnly: false, sections: { family: 'Coat of arms' } }]);
  document.querySelector('.hearth-route-tab[data-route="family"]').click();
  window.dovahhubSetFamily({ available: true, epoch: 5, player: { name: 'Cerberus' }, providers: [], members: [
    { id: 1, actor: 0x13BAB, name: 'Ysolda', role: 'spouse', stage: 'adult', source: 'Marriage' },
    { id: 2, actor: 0x201, name: 'Lucia', role: 'child', stage: 'child', parentage: 'adopted', otherParent: 0x13BAB, otherParentName: 'Ysolda', source: 'Hearthfire' }] });
  document.querySelector('#family-tree [data-meridian-id="family-parent-' + 0x13BAB + '"]').click();
  const host = () => document.querySelector('[data-module-sections="family"]');
  await until(() => host() && !host().hidden && host().querySelector('.wf-module-section-action'), 'the row button');
  host().querySelector('.wf-module-section-action').click();
  await until(() => held, 'the module call');
  window.dovahhubModuleSectionsFor('family', null);  // the tab shows no one now
  const before = asks.length;
  held();
  await wait(60);
  check(asks.length === before && host().hidden && !host().textContent, 'the late answer asks for nothing and draws nothing: ' + (asks.length - before) + ' ask(s)');
  return checks;
};
