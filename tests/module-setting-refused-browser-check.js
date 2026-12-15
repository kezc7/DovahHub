// node tests/module-host-browser-check.js --check tests/module-setting-refused-browser-check.js
// DHUB-253: a module setting the module refuses (DovahMenu's LB+X while DovahHub's own chord is LB + X) says why under
// its row, in the page's language, and the choice goes back to the value the module kept; the next good choice clears
// the note and becomes the value a later refusal goes back to. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const refusal = 'DovahHub already opens with LB + X. Choose another combo, or give DovahHub another first.';
  const sent = [];
  window.dovahhubModuleCall = raw => {
    const call = JSON.parse(raw);
    let reply = { controllerCombo: 'Back+Start' };
    if (call.request === 'setting') {
      const value = call.payload.value;
      sent.push(value);
      reply = value === 'LB+X' ? { ok: false, code: 'error.comboClash', error: refusal } : { ok: true, code: 'saved' };
    }
    setTimeout(() => window.dovahhubModuleReply(call.token, reply), 5);
  };
  window.dovahhubModuleSections = () => {};
  window.dovahhubModuleFiles = raw => { const id = JSON.parse(raw).module; setTimeout(() => window.dovahhubModuleFilesLoaded(id, { html: '<p>' + id + '</p>', css: [], js: [] }), 5); };
  await DovahHubI18n.setLanguage('en', false);
  const options = [{ value: 'LB+X', label: 'LB + X' }, { value: 'Back+Start', label: 'Back + Start' }, { value: 'Back+Y', label: 'Back + Y' }, { value: 'Off', label: 'Off' }];
  const schema = { title: 'DovahMenu', settings: [{ key: 'controllerCombo', label: 'Controller opening shortcut', type: 'choice', options: options, value: 'Back+Start', note: 'Hold the first button and press the second.' }] };
  window.dovahhubSetModules(['dovahmenu'], [{ id: 'dovahmenu', tab: '', version: '1', registered: true, settings: schema }]);
  await wait(80);
  const tab = document.querySelector('.hearth-route-tab[data-route="module-dovahmenu"]');
  check(!!tab, 'the module has its settings tab');
  tab.click();
  await wait(80);
  const box = document.querySelector('[data-route-panel="module-dovahmenu"] .wf-module-settings');
  const select = box && box.querySelector('[data-choice]');
  check(!!select, 'its choice is drawn');
  const shown = () => options[Number(select.value)] && options[Number(select.value)].value;
  const note = () => box.querySelector('.wf-module-refusal');
  check(shown() === 'Back+Start', 'it shows the value the module sent: ' + shown());
  const choose = async value => {
    select.value = String(options.findIndex(o => o.value === value));
    select.dispatchEvent(new Event('change', { bubbles: true }));
    await wait(60);
  };

  await choose('LB+X');
  check(sent[sent.length - 1] === 'LB+X', 'LB+X is sent to the module');
  check(note() && note().textContent === refusal, 'the refusal shows under the row: ' + (note() ? note().textContent : 'none'));
  check(note().getAttribute('role') === 'alert' && note().closest('.hearth-setting-label'), 'as an alert in the row\'s label');
  check(shown() === 'Back+Start', 'and the choice goes back to the value kept: ' + shown());

  await choose('Back+Y');
  check(sent[sent.length - 1] === 'Back+Y' && note().textContent === '', 'a good choice is sent and clears the note');
  check(shown() === 'Back+Y', 'and stays chosen');

  await choose('LB+X');
  check(note().textContent === refusal && shown() === 'Back+Y', 'a later refusal goes back to the last saved value: ' + shown());
  check(box.querySelectorAll('.wf-module-refusal').length === 1, 'one note, reused');

  // In another language the module's own text is shown as it sent it (the module translates its replies).
  await DovahHubI18n.setLanguage('fr', false);
  await wait(30);
  check(note().textContent === refusal, 'the module\'s text is kept as sent');
  await DovahHubI18n.setLanguage('en', false);
  return checks;
};
