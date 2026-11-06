// node tests/module-host-browser-check.js --check tests/module-settings-redraw-browser-check.js
// DHUB-65: a module that sends its settings again while DovahHub is open (a language change) has them
// redrawn at once, its values asked again; another module's settings are left alone, and the same
// schema again changes nothing. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const calls = [];
  window.dovahhubModuleCall = raw => { const call = JSON.parse(raw); calls.push(call); setTimeout(() => window.dovahhubModuleReply(call.token, { size: 2 }), 5); };
  window.dovahhubModuleSections = () => {};
  window.dovahhubModuleFiles = raw => { const id = JSON.parse(raw).module; setTimeout(() => window.dovahhubModuleFilesLoaded(id, { html: '<p>' + id + '</p>', css: [], js: [] }), 5); };
  await DovahHubI18n.setLanguage('en', false);
  const damage = label => ({ title: 'DovahDamage', settings: [{ key: 'size', label: label, type: 'choice', options: ['1', '2', '3'], value: '1' }] });
  const wheel = { title: 'DovahWheel', settings: [{ key: 'show', label: 'Show the wheel', type: 'toggle', value: true }] };
  window.dovahhubSetModules(['dovahdamage', 'dovahwheel'], [
    { id: 'dovahdamage', tab: '', version: '1', registered: true, settings: damage('Number size') },
    { id: 'dovahwheel', tab: '', version: '1', registered: true, settings: wheel }]);
  await wait(80);
  const tab = document.querySelector('.hearth-route-tab[data-route="module-dovahdamage"]');
  check(!!tab, 'the settings-only module has its own tab');
  tab.click();
  await wait(80);
  const box = () => document.querySelector('[data-route-panel="module-dovahdamage"] .wf-module-settings');
  const wheelBox = document.querySelector('[data-route-panel="module-dovahwheel"] .wf-module-settings');
  check(/Number size/.test(box().textContent), 'its settings show: ' + box().textContent.slice(0, 60));
  const wheelNode = wheelBox.firstElementChild;
  const asked = calls.filter(c => c.module === 'dovahdamage' && c.request === 'settings').length;
  window.dovahhubModuleSettingsChanged('dovahdamage', damage('Taille des chiffres'));
  await wait(50);
  check(/Taille des chiffres/.test(box().textContent) && !/Number size/.test(box().textContent), 'redrawn at once in the new language: ' + box().textContent.slice(0, 60));
  check(calls.filter(c => c.module === 'dovahdamage' && c.request === 'settings').length === asked + 1, 'its values are asked again');
  check(wheelBox.firstElementChild === wheelNode, 'another module\'s settings are left as they were');
  const node = box().firstElementChild;
  window.dovahhubModuleSettingsChanged('dovahdamage', damage('Taille des chiffres'));
  await wait(30);
  check(box().firstElementChild === node, 'the same settings again change nothing');
  window.dovahhubModuleSettingsChanged('nobody', damage('x'));
  check(true, 'an unknown module is ignored');
  return checks;
};
