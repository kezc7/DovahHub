// Real page controls with simulated game snapshots. No game execution.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const api = window.DovahHubI18n, catalog = window.DovahHubTranslations;
  const translated = (english, values = []) => {
    const key = Object.keys(catalog.source).find(k => catalog.source[k] === english);
    if (!key) throw Error('Missing catalog message: ' + english);
    return (api.getLanguage() === 'en' ? english : catalog.locales[api.getLanguage()][key]).replace(/\{(\d+)\}/g, (_, i) => values[i]);
  };
  const calls = [];
  window.dovahhubPlayerOutfitChange = raw => calls.push(JSON.parse(raw));
  window.dovahhubWardrobeGet = () => {};
  const state = {available:true,epoch:71,inventoryVersion:1,working:false,player:{name:'Settings',refId:20,loaded:false},
    inventory:[{token:0,name:'Home',worn:true,blocked:false}],
    presets:[{id:1,name:'Cancel',pieces:[]},{id:2,name:'Settings',pieces:[]}],
    auto:{enabled:true,slots:[1,0,2,0],situation:2,message:'Last attempt: Not carried or changed: Home'}};
  window.dovahhubPlayerOutfitsGet = () => window.dovahhubSetPlayerOutfits(state);
  window.dovahhubSetModules(['inventory','story','sample'], [{id:'sample',tab:'Sample',pageDir:'modules/sample',version:'1',registered:true}]);
  window.dovahhubSetPlayerOutfits(state);
  document.querySelector('[data-route="wardrobe"]').click();
  document.getElementById('wardrobe-mode-player').click();
  for (const [code] of api.languages) {
    await api.setLanguage(code, false);
    const expected = translated('Detected: {0}. ', [translated('Home')]) + translated('Last attempt: {0}', [translated('Not carried or changed: {0}', ['Home'])]);
    check(document.getElementById('player-outfit-auto-status').textContent === expected, code + ': nested wardrobe result changes live and preserves item name');
    const selected = document.querySelector('#player-outfit-auto-slots [data-choice][data-slot="2"]');
    check(selected.value === '2' && selected.options[selected.selectedIndex].textContent === 'Settings', code + ': selected user outfit is preserved');
    check(selected.parentElement.firstChild.firstChild.textContent === translated('Home'), code + ': current situation label updates beside its badge');
  }
  check(calls.length === 0, 'language changes never equip, capture or reassign outfits');
  document.getElementById('player-outfit-new').click();
  const name = document.getElementById('player-outfit-name'); name.value = 'Settings'; name.dispatchEvent(new Event('input'));
  await api.setLanguage('de', false);
  const draftText = document.querySelector('#player-outfit-inventory label span').textContent;
  check(draftText === 'Home' + translated(' · worn'), 'inventory suffix translates while the item name remains opaque');
  check(name.value === 'Settings', 'switching language keeps an unsaved draft name');
  window.dovahhubSetPlayerOutfits({...state,available:false,message:'A native availability explanation',reason:'lock'});
  check(document.getElementById('player-outfit-status').textContent === 'A native availability explanation', 'native availability message takes precedence over generic lock fallback');
  window.dovahhubSetPlayerOutfits(state);
  const mod = window.dovahhubModule('sample');
  const answer = mod.confirm({text:'Home'});
  const dialog = document.querySelector('.wf-module-confirm');
  check(dialog.querySelector('p').textContent === 'Home', 'module-authored confirmation text is preserved');
  check(dialog.querySelectorAll('button')[0].textContent === translated('Yes') && dialog.querySelectorAll('button')[1].textContent === translated('Cancel'), 'default confirmation actions use the interface language');
  await api.setLanguage('ja', false);
  check(dialog.querySelectorAll('button')[1].textContent === translated('Cancel'), 'an open confirmation updates without replacing its controls');
  dialog.querySelectorAll('button')[1].click(); check(await answer === false, 'translated Cancel still cancels');
  const foreign = document.createElement('p'); foreign.dataset.i18n = 'another-module-key'; foreign.textContent = 'Other module'; document.body.appendChild(foreign);
  api.applyStatic(document);
  check(foreign.textContent === 'Other module' && foreign.dataset.i18n === 'another-module-key', 'foreign translation markers remain owned by their module'); foreign.remove();
  window.dovahhubSetQuests({quests:[{id:'Test|1',name:'Settings',journal:'Home: a custom quest journal.',objectives:[{text:'A different objective'}]}]});
  document.querySelector('[data-route="quests"]').click();
  document.querySelector('#quest-list .hearth-quest-row').click();
  check(document.getElementById('quest-detail-journal').textContent === 'Home: a custom quest journal.', 'a provided quest journal wins over its objective fallback');
  let storyRequest;
  window.dovahhubGetStory = raw => { storyRequest = JSON.parse(raw); };
  document.querySelector('[data-route="story"]').click();
  window.dovahhubSetStory({available:true,epoch:1,generation:storyRequest.generation,character:{name:'Home'},options:{},message:'A native story explanation',dropped:1});
  check(document.getElementById('story-status').textContent === 'A native story explanation', 'native story explanation wins over the dropped-events fallback');
  await api.setLanguage('en', false);
  document.querySelector('[data-route="settings"]').click();
  return checks;
};
