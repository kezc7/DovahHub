// node tests/module-host-browser-check.js --check tests/phone-layout-browser-check.js
// DHUB-99: web access on a phone. The page in a 390 px frame, as a browser (is-web), takes the phone layout: one column,
// the top navigation and controller prompts hidden, touch-sized controls, and the bottom tab bar (Now, People, Home,
// More) whose More lists every tab under its group. The same page wider than 760 px (a tablet in landscape) keeps the
// full layout, and the in-game page never changes. A module's phone.css applies only in the phone layout. The page
// links the manifest. Simulated native; never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 200; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };

  verify(!document.documentElement.classList.contains('is-phone'), 'the in-game page (no is-web) is never the phone layout');
  verify(document.querySelector('link[rel="manifest"]').getAttribute('href') === 'manifest.webmanifest', 'the page links its web manifest');
  const manifest = await (await fetch('/manifest.webmanifest')).json();
  verify(manifest.display === 'standalone' && manifest.start_url === '/' && manifest.icons.length === 2, 'the manifest opens full screen, with its icons');

  const frame = async (width) => {
    const iframe = document.createElement('iframe');
    iframe.style.cssText = 'position:fixed;left:0;top:0;border:0;height:844px;width:' + width + 'px;z-index:99999';
    iframe.src = '/index.html';
    document.body.appendChild(iframe);
    await until(() => iframe.contentWindow && iframe.contentWindow.dovahhubPhoneApply, 'the framed page');
    const w = iframe.contentWindow;
    w.document.documentElement.classList.add('is-web');
    w.dovahhubPhoneApply();
    return iframe;
  };

  const phone = await frame(390);
  const w = phone.contentWindow, d = w.document;
  verify(d.documentElement.classList.contains('is-phone'), 'a browser 390 px wide takes the phone layout');
  verify(w.getComputedStyle(d.querySelector('.wf-nav')).display === 'none' && w.getComputedStyle(d.querySelector('.hearth-footer-prompts')).display === 'none', 'the top navigation and the controller prompts are hidden');
  const bar = Array.from(d.querySelectorAll('.wf-phone-tabs button'));
  verify(bar.length === 4 && w.getComputedStyle(d.querySelector('.wf-phone-tabs')).position === 'fixed', 'a bottom tab bar of four');
  verify(bar.map(b => b.textContent).join(',') === 'Now,People,Home,More', 'Now, People, Home and More');
  bar[2].click();
  await wait(50);
  verify(d.querySelector('.hearth-route-tab[data-route="homes"]').classList.contains('is-active') && bar[2].classList.contains('is-on'), 'Home opens Homes and shows as the tab you are on');
  verify(w.getComputedStyle(d.querySelector('[data-route-panel="homes"] .hearth-workspace')).flexDirection === 'column', 'one column');
  verify(d.querySelector('.wf-phone-tabs button').getBoundingClientRect().height >= 44, 'touch-sized');
  bar[3].click();
  await wait(50);
  const groups = Array.from(d.querySelectorAll('.wf-phone-more__group')).map(g => g.textContent);
  verify(!d.querySelector('.wf-phone-more').hidden && groups.includes('Character') && groups.includes('Settings'), 'More lists every tab under its group');
  Array.from(d.querySelectorAll('.wf-phone-more__grid button')).find(b => b.textContent === 'Wardrobe').click();
  await wait(50);
  verify(d.querySelector('.wf-phone-more').hidden && d.querySelector('.hearth-route-tab[data-route="wardrobe"]').classList.contains('is-active') && bar[3].classList.contains('is-on'),
    'a tab from More opens it, and More shows as the tab you are on');
  // A module's phone.css: only in the phone layout.
  w.dovahhubSetModules(['pocket'], [{ id: 'pocket', tab: 'Pocket', pageDir: 'modules/pocket/', version: '1.0.0', registered: true, pageOnly: true }]);
  w.dovahhubModuleFilesLoaded && d.querySelector('.hearth-route-tab[data-route="module-pocket"]').click();
  await wait(50);
  w.dovahhubModuleFilesLoaded('pocket', { html: '<p class="pocket">x</p>', css: [{ name: 'pocket.css', text: '.pocket{color:red}' }, { name: 'phone.css', text: '.pocket{font-size:40px}' }], js: [] });
  const styles = Array.from(d.querySelectorAll('style[data-module-files="pocket"]'));
  verify(styles.length === 2 && styles[1].media === '(max-width: 760px)' && !styles[0].media, 'a module\'s phone.css applies only in the phone layout');
  phone.remove();

  const tablet = await frame(1024);
  verify(!tablet.contentWindow.document.documentElement.classList.contains('is-phone'), 'a tablet in landscape (1024 px) keeps the full layout');
  tablet.remove();
  return checks;
};
