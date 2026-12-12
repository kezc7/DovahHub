// DHUB-99: web access on a phone. In a browser narrower than 760 CSS px the page takes the phone layout (phone.css): one
// column and a bottom tab bar, Now, People, Home and More, where More lists every other tab by its group. A tablet in
// landscape is wider and keeps the full layout. In game this does nothing. Modules' phone.css applies only then
// (modules.js gives it this same media query).
(function () {
  'use strict';
  const P = function (text, values) { return DovahHubI18n.phrase(text, values); };
  const QUERY = '(max-width: 760px)';
  const root = document.documentElement;
  const narrow = window.matchMedia ? window.matchMedia(QUERY) : { matches: false, addEventListener: function () {} };
  window.dovahhubPhoneQuery = QUERY;

  const bar = document.createElement('nav');
  bar.className = 'wf-phone-tabs';
  DovahHubI18n.setAttribute(bar, 'aria-label', P('Sections'));
  const more = document.createElement('div');
  more.className = 'wf-phone-more';
  more.hidden = true;
  const sheet = document.createElement('div');
  sheet.className = 'wf-phone-more__sheet';
  more.appendChild(sheet);
  more.addEventListener('click', function (event) { if (event.target === more) more.hidden = true; });

  function tab(route) { return document.querySelector('.hearth-route-tab[data-route="' + CSS.escape(String(route)) + '"]'); }
  function available(button) { return button && !button.hidden && !button.classList.contains('wf-module-off'); }
  function open(route) {
    const button = tab(route);
    if (available(button)) button.click();
    more.hidden = true;
  }
  const FIXED = [{ route: 'now', label: function () { return P('Now'); } }, { route: 'people', label: function () { return P('People'); } },
    { route: 'homes', label: function () { return P('Home'); } }];
  FIXED.forEach(function (item) {
    const button = document.createElement('button');
    button.type = 'button';
    button.dataset.phoneRoute = item.route;
    DovahHubI18n.setText(button, item.label());
    button.addEventListener('click', function () { open(available(tab(item.route)) ? item.route : 'people'); });
    bar.appendChild(button);
  });
  const moreButton = document.createElement('button');
  moreButton.type = 'button';
  moreButton.dataset.phoneRoute = 'more';
  DovahHubI18n.setText(moreButton, P('More'));
  moreButton.addEventListener('click', function () { fillMore(); more.hidden = false; });
  bar.appendChild(moreButton);

  // Every tab the page has, under its group's name.
  function fillMore() {
    sheet.replaceChildren();
    document.querySelectorAll('.wf-nav-group').forEach(function (group) {
      const tabs = Array.from(document.querySelectorAll('.hearth-route-tab[data-group="' + CSS.escape(String(group.dataset.group || '')) + '"]')).filter(available);
      if (!tabs.length) return;
      const title = document.createElement('div');
      title.className = 'wf-phone-more__group';
      DovahHubI18n.setText(title, group.textContent.trim());
      const grid = document.createElement('div');
      grid.className = 'wf-phone-more__grid';
      tabs.forEach(function (t) {
        const button = document.createElement('button');
        button.type = 'button';
        button.className = t.classList.contains('is-active') ? 'is-on' : '';
        DovahHubI18n.setText(button, t.textContent.trim());
        button.addEventListener('click', function () { open(t.dataset.route); });
        grid.appendChild(button);
      });
      sheet.append(title, grid);
    });
  }

  function mark() {
    const active = document.querySelector('.hearth-route-tab.is-active');
    const route = active ? active.dataset.route : '';
    const fixed = FIXED.some(function (item) { return item.route === route; });
    bar.querySelectorAll('button').forEach(function (button) {
      button.classList.toggle('is-on', button.dataset.phoneRoute === route || (!fixed && button.dataset.phoneRoute === 'more'));
    });
  }

  function apply() {
    const phone = root.classList.contains('is-web') && narrow.matches;
    root.classList.toggle('is-phone', phone);
    if (phone) mark();
    else more.hidden = true;
  }

  document.body.append(bar, more);
  const routes = document.querySelector('.hearth-routes');
  if (routes && typeof MutationObserver === 'function') new MutationObserver(mark).observe(routes, { subtree: true, attributes: true, attributeFilter: ['class'] });
  if (narrow.addEventListener) narrow.addEventListener('change', apply);
  else if (narrow.addListener) narrow.addListener(apply);
  window.dovahhubPhoneApply = apply;
  apply();
}());
