// node tests/module-host-browser-check.js --check tests/module-language-browser-check.js
// DHUB-58: when the player changes DovahHub's language, every module with settings is asked for them
// again and the open tab's sections are asked again (native puts "language" in both requests), so the
// replies come in the new language. The same language asks nothing; DovahHubI18n.getLanguage() tells a
// module page the code. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const calls = [], asks = [];
  window.dovahhubModuleCall = raw => { const call = JSON.parse(raw); calls.push(call); setTimeout(() => window.dovahhubModuleReply(call.token, {}), 5); };
  window.dovahhubModuleSections = raw => asks.push(JSON.parse(raw));
  window.dovahhubModuleFiles = raw => { const id = JSON.parse(raw).module; setTimeout(() => window.dovahhubModuleFilesLoaded(id, { html: '<p>' + id + '</p>', css: [], js: [] }), 5); };
  await DovahHubI18n.setLanguage('en', false);
  const schema = { title: 'Heraldry', settings: [{ key: 'language', label: 'Language', type: 'choice', options: ['follow', 'en', 'de'], value: 'follow' }] };
  window.dovahhubSetModules(['heraldry'], [{ id: 'heraldry', tab: 'Heraldry', version: '1', registered: true, settings: schema, sections: { companions: 'Arms' } }]);
  await wait(50);
  window.dovahhubModuleSectionsFor('companions', { refId: 0x801 });
  await wait(20);
  const before = { calls: calls.length, asks: asks.length };
  check(asks.length === 1 && asks[0].tab === 'companions', 'the companions tab asked for its sections');
  await DovahHubI18n.setLanguage('de', false);
  await wait(50);
  const settingsAsks = calls.slice(before.calls).filter(c => c.module === 'heraldry' && c.request === 'settings');
  check(settingsAsks.length === 1, 'a language change asks the module for its settings again (' + settingsAsks.length + ')');
  check(asks.length === before.asks + 1 && asks[asks.length - 1].tab === 'companions' && asks[asks.length - 1].refId === 0x801, 'and asks the open tab’s sections again, for the same person');
  check(DovahHubI18n.getLanguage() === 'de', 'a module page reads the code from DovahHubI18n.getLanguage()');
  const count = { calls: calls.length, asks: asks.length };
  await DovahHubI18n.setLanguage('de', false);
  await wait(50);
  check(calls.length === count.calls && asks.length === count.asks, 'choosing the same language asks nothing');
  await DovahHubI18n.setLanguage('en', false);
  await wait(50);
  return checks;
};
