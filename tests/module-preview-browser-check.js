// node tests/module-host-browser-check.js --check tests/module-preview-browser-check.js [shot.png]
// DHUB-51: a module's own previews on the page. mod.requestPreview, mod.showPreview (turning with drag, wheel and
// stick), mod.capturePreview, and native's ShowPreview / HidePreview, with simulated native replies. Never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 100; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };
  const requests = [], loads = [], person = [], cameras = [], captures = [];
  let status = 'Ready';
  window.dovahhubRequestModulePreview = raw => requests.push(JSON.parse(raw));
  window.dovahhubLoadModulePreview = raw => loads.push(JSON.parse(raw));
  window.dovahhubCaptureModulePreview = raw => captures.push(JSON.parse(raw));
  window.dovahhubLoadPersonPortrait = raw => person.push(JSON.parse(raw));
  window.dovahhubSetPeopleRect = () => {};
  window.dovahhubSetPeopleCamera = raw => cameras.push(JSON.parse(raw));
  window.dovahhubGetPeopleStatus = raw => setTimeout(() => window.dovahhubPeopleStatus({ generation: JSON.parse(raw).generation, status }), 10);
  const page = '<div class="cards"><div id="card-a" style="width:200px;height:150px"></div><div id="card-b" style="width:200px;height:150px"></div></div>';
  window.dovahhubModuleFiles = raw => {
    const id = JSON.parse(raw).module;
    setTimeout(() => window.dovahhubModuleFilesLoaded(id, { html: id === 'cards' ? page : '<p>' + id + '</p>', css: [], js: [] }), 10);
  };
  window.dovahhubModuleCall = raw => { const call = JSON.parse(raw); setTimeout(() => window.dovahhubModuleReply(call.token, {}), 10); };
  window.dovahhubSetModules(['cards', 'other'], ['cards', 'other'].map(id => ({ id, tab: id, pageDir: 'modules/' + id + '/', version: '1', registered: true, pageOnly: true, settings: null })));
  const tab = document.querySelector('.hearth-route-tab[data-route="module-cards"]');
  tab.click();
  const panel = document.querySelector('[data-route-panel="module-cards"]');
  await until(() => panel.querySelector('#card-a'), 'the module page');
  const mod = window.dovahhubModule('cards');
  verify(typeof mod.requestPreview === 'function' && typeof mod.showPreview === 'function' && typeof mod.capturePreview === 'function', 'the module object has requestPreview, showPreview and capturePreview');

  // Request: the spec goes to native with the module's id; the reply comes back by token, results by name.
  const spec = { base: 'Skyrim.esm|0x68D6E', overrides: [{ match: 'horse', diffuse: 'textures\\coat.dds' }] };
  const asked = mod.requestPreview(spec);
  await until(() => requests.length === 1, 'the request');
  verify(requests[0].module === 'cards' && JSON.stringify(requests[0].spec) === JSON.stringify(spec) && requests[0].token, 'requestPreview sends the module, its spec and a token');
  window.dovahhubModulePreviewReply('someone-else', { handle: 99, result: 0 });
  window.dovahhubModulePreviewReply(requests[0].token, { handle: 7, result: 0 });
  const granted = await asked;
  verify(granted.handle === 7 && granted.result === 'Ok', 'the reply gives the handle, and another call\'s reply is ignored');
  const refusedCall = mod.requestPreview({ actor: 'Skyrim.esm|0x1' });
  await until(() => requests.length === 2, 'the second request');
  window.dovahhubModulePreviewReply(requests[1].token, { handle: 0, result: 9 });
  const refused = await refusedCall;
  verify(refused.handle === 0 && refused.result === 'Refused', 'a refusal comes back by name');

  // Show: native is asked for that handle; the frame goes live; onStatus hears Ready.
  const frameA = panel.querySelector('#card-a');
  const heard = [];
  const stop = mod.showPreview(frameA, 7, { onStatus: s => heard.push(s) });
  verify(loads.at(-1).handle === 7 && frameA.classList.contains('is-live'), 'showPreview asks native for that handle and the frame goes live');
  await until(() => heard.includes('Ready'), 'Ready');
  verify(!frameA.classList.contains('is-loading'), 'Ready ends loading');

  // Turning: a drag turns, the wheel zooms.
  const before = cameras.length, rect = frameA.getBoundingClientRect();
  const at = (type, x) => frameA.dispatchEvent(new PointerEvent(type, { pointerId: 1, clientX: rect.left + x, clientY: rect.top + 50, bubbles: true }));
  at('pointerdown', 50); at('pointermove', 110); at('pointerup', 110);
  await wait(80);
  const turned = cameras.slice(before).at(-1);
  verify(turned && turned.yawDegrees !== 90, 'dragging the frame turns the preview');
  frameA.dispatchEvent(new WheelEvent('wheel', { deltaY: 100, bubbles: true, cancelable: true }));
  await wait(80);
  verify(cameras.at(-1).distanceScale > 1, 'the wheel zooms it');

  // Capture: the size goes to native; the reply resolves with the path.
  const shot = mod.capturePreview(7, { width: 128, height: 96 });
  await until(() => captures.length === 1, 'the capture');
  verify(captures[0].handle === 7 && captures[0].width === 128 && captures[0].height === 96, 'capturePreview sends the handle and size');
  window.dovahhubModuleCaptureReply(captures[0].token, { status: 'saved', ticket: '1', path: 'modules/cards/captures/1.png' });
  const saved = await shot;
  verify(saved.status === 'saved' && saved.path === 'modules/cards/captures/1.png', 'a saved capture gives its path');
  const bad = mod.capturePreview(7, { width: -5, height: 'x' });
  await until(() => captures.length === 2, 'the second capture');
  verify(captures[1].width === 0 && captures[1].height === 0, 'a bad size is sent as 0 x 0 (as shown)');
  window.dovahhubModuleCaptureReply(captures[1].token, { status: 'failed', reason: 'NotReady' });
  verify((await bad).reason === 'NotReady', 'a refused capture gives the reason');

  // DHUB-240: an API 1.1 capture is outside the page folder; showPicture asks native for it, like a portrait. An API 1.0
  // path native doesn't have is used as it is (the page folder); anything else is missing without asking native.
  const asks = [];
  window.dovahhubGetImage = raw => asks.push(JSON.parse(raw).path);
  verify(typeof mod.showPicture === 'function' && typeof mod.loadPicture === 'function', 'the module object has showPicture and loadPicture');
  const img = document.createElement('img');
  mod.showPicture(img, 'modules/cards/7452338700288001.png');
  await until(() => asks.length === 1, 'the picture request');
  verify(asks[0] === 'modules/cards/7452338700288001.png', 'showPicture asks native for modules/<id>/<ticket>.png');
  window.dovahhubImageData({ path: asks[0], dataUrl: 'data:image/png;base64,iVBORw0KGgo=' });
  await until(() => img.src.startsWith('blob:') || img.src.startsWith('data:'), 'the picture');
  verify(img.src.startsWith('blob:') || img.src.startsWith('data:image/png'), 'the capture shows from native\'s reply');
  const loaded = mod.loadPicture('modules/cards/captures/9.png');
  await until(() => asks.length === 2, 'the old path\'s request');
  verify(asks[1] === 'modules/cards/captures/9.png', 'an old captures/ path is asked of native first (DovahHub may have moved it)');
  window.dovahhubImageData({ path: asks[1], dataUrl: null });
  verify((await loaded) === 'modules/cards/captures/9.png', 'not in the pictures folder: the page-folder path is used as it is');
  let missing = false;
  const odd = document.createElement('img');
  mod.showPicture(odd, '../escape.png', () => { missing = true; });
  await until(() => missing, 'the refusal');
  verify(asks.length === 2 && !odd.getAttribute('src'), 'a path that isn\'t a capture is missing, and native isn\'t asked');

  // Native's ShowPreview: another element, closer in for "head"; the first preview ends.
  stop();
  const loadsBefore = loads.length;
  window.dovahhubModulePreviewShow('cards', 8, 'card-b', true);
  const frameB = panel.querySelector('#card-b');
  verify(loads.length === loadsBefore + 1 && loads.at(-1).handle === 8 && frameB.classList.contains('is-live') && !frameA.classList.contains('is-live'),
    'native ShowPreview draws in the element with that id');
  verify(cameras.some(c => c.distanceScale === 0.6), '"frame": "head" starts closer in');
  window.dovahhubModulePreviewShow('cards', 9, 'not-there', false);
  window.dovahhubModulePreviewShow('cards', 9, 'card-a"]', false);
  window.dovahhubModulePreviewShow('other', 9, 'card-a', false);
  verify(loads.length === loadsBefore + 1 && frameB.classList.contains('is-live'), 'a missing element, a bad id or another module\'s tab draws nothing');
  window.dovahhubModulePreviewHide('cards', 9);
  verify(frameB.classList.contains('is-live'), 'HidePreview of another handle leaves it');
  const personBefore = person.length;
  window.dovahhubModulePreviewHide('cards', 8);
  verify(!frameB.classList.contains('is-live') && person.slice(personBefore).some(p => p.refId === 0), 'HidePreview takes it off the surface');

  // Leaving the tab ends it; ShowPreview while the tab is hidden draws nothing.
  window.dovahhubModulePreviewShow('cards', 8, 'card-b', false);
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  await wait(60);
  verify(!frameB.classList.contains('is-live'), 'leaving the tab ends the preview');
  const hiddenLoads = loads.length;
  window.dovahhubModulePreviewShow('cards', 8, 'card-b', false);
  verify(loads.length === hiddenLoads, 'ShowPreview is skipped while the tab isn\'t open');
  return checks;
};
