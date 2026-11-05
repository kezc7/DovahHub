// node tests/module-host-browser-check.js --check tests/player-auto-browser-check.js
module.exports = async function () {
  const checks=[], check=(ok,label)=>{if(!ok)throw Error(label);checks.push(label);};
  const calls=[];
  const state={available:true,epoch:19,inventoryVersion:2,working:false,inventory:[],
    player:{name:'Test player',refId:20,loaded:false},
    presets:[{id:1,name:'Armour',pieces:[]},{id:2,name:'Home clothes',pieces:[]},{id:3,name:'Bed clothes',pieces:[]}],
    auto:{enabled:false,slots:[1,0,2,3],situation:2}};
  const send=()=>window.dovahhubSetPlayerOutfits(state);
  window.dovahhubPlayerOutfitsGet=send;
  window.dovahhubWardrobeGet=()=>{};
  window.dovahhubPlayerOutfitChange=raw=>{
    const request=JSON.parse(raw);calls.push(request);
    if(request.action==='auto')state.auto={...state.auto,enabled:request.enabled,slots:request.slots};
    window.dovahhubPlayerOutfitResult({epoch:state.epoch,ok:true,message:'Saved'});
    send();
  };
  window.dovahhubSetModules(['inventory']);
  send();
  document.querySelector('.hearth-route-tab[data-route="wardrobe"]').click();
  document.getElementById('wardrobe-mode-player').click();
  const status=()=>document.getElementById('player-outfit-auto-status').textContent;
  check(status().includes('Automatic changes are off'), 'assigned presets explicitly say when automatic changes are off');
  const toggle=document.getElementById('player-outfit-auto-on');
  check(!toggle.checked, 'choosing presets alone does not silently enable automatic changes');
  toggle.click();
  check(calls.at(-1).enabled && calls.at(-1).slots.join(',')==='1,0,2,3', 'enabling automatic changes preserves Everyday, Home and Bed assignments');
  check(status().includes('Detected: Home'), 'current Home detection is visible');
  check(status().includes('after you close DovahHub'), 'page explains when the change will run');
  state.auto.situation=3;send();
  check(status().includes('Detected: Bed'), 'current Bed detection is visible');
  state.auto.message='Last attempt: Not carried or changed: Home boots';send();
  check(status().includes('Home boots'), 'failed change remains visible on reopening the wardrobe');
  state.auto.message='Sheathe your weapon before changing outfits.';send();
  check(status().includes('Sheathe'), 'weapon blocker is visible');
  state.auto.message='';state.inCombat=true;send();
  check(status().includes('Leave combat'), 'combat blocker is visible');
  state.inCombat=false;state.auto.enabled=false;send();
  check(status().includes('Automatic changes are off'), 'disabled automatic changes take precedence over context');
  return checks;
};
