/* Themed drop-down lists. The game UI draws a <select>'s list as a plain system pop-up, so
   single-choice selects open this list instead. The <select> itself stays, so its value,
   change events, labels and controller handling (A, then left/right) are unchanged.
   Text goes in with textContent. */
(function () {
  'use strict';
  let menu = null;      // the open list
  let owner = null;     // the <select> it belongs to
  let active = -1;      // highlighted option index

  function usable(select) {
    return select && select.tagName === 'SELECT' && !select.multiple && !(select.size > 1) && !select.disabled;
  }
  function options() { return owner ? Array.from(owner.options) : []; }
  function rows() { return menu ? Array.from(menu.children) : []; }

  function highlight(index, dir) {
    const list = rows();
    if (!list.length) return;
    index = Math.max(0, Math.min(list.length - 1, index));
    let step = dir || (index >= active ? 1 : -1);
    while (list[index] && (list[index].classList.contains('is-disabled') || list[index].hidden)) index += step;
    if (!list[index]) return;
    if (list[active]) list[active].classList.remove('is-active');
    active = index;
    list[active].classList.add('is-active');
    list[active].scrollIntoView({ block: 'nearest' });
  }

  function choose(index) {
    const select = owner;
    const option = options()[index];
    close(true);
    if (!select || !option || option.disabled) return;
    if (select.selectedIndex !== index) {
      select.selectedIndex = index;
      select.dispatchEvent(new Event('input', { bubbles: true }));
      select.dispatchEvent(new Event('change', { bubbles: true }));
    }
  }

  function close(refocus) {
    if (!menu) return;
    const select = owner;
    menu.remove();
    menu = null; owner = null; active = -1;
    if (select) select.classList.remove('is-open');
    if (refocus && select && document.contains(select)) select.focus({ preventScroll: true });
  }

  function place() {
    if (!menu || !owner) return;
    const rect = owner.getBoundingClientRect();
    const gap = 2, margin = 8;
    menu.style.minWidth = rect.width + 'px';
    menu.style.left = Math.max(margin, Math.min(rect.left, window.innerWidth - menu.offsetWidth - margin)) + 'px';
    const below = window.innerHeight - rect.bottom - margin;
    const above = rect.top - margin;
    const height = menu.scrollHeight;
    if (height <= below || below >= above) {
      menu.style.maxHeight = Math.max(120, below - gap) + 'px';
      menu.style.top = (rect.bottom + gap) + 'px';
    } else {
      menu.style.maxHeight = Math.max(120, above - gap) + 'px';
      menu.style.top = Math.max(margin, rect.top - gap - Math.min(height, above - gap)) + 'px';
    }
  }

  function open(select) {
    close(false);
    owner = select;
    menu = document.createElement('div');
    menu.className = 'wf-select-menu';
    menu.setAttribute('role', 'listbox');
    if (select.getAttribute('aria-label')) DovahHubI18n.setAttribute(menu, 'aria-label', select.getAttribute('aria-label'));
    options().forEach(function (option, index) {
      const row = document.createElement('div');
      row.className = 'wf-select-option' + (option.disabled ? ' is-disabled' : '') + (index === select.selectedIndex ? ' is-selected' : '');
      row.setAttribute('role', 'option');
      row.setAttribute('aria-selected', index === select.selectedIndex ? 'true' : 'false');
      DovahHubI18n.setText(row, option.textContent);
      row.hidden = option.hidden;
      row.addEventListener('mousemove', function () { if (active !== index && !option.disabled) highlight(index); });
      row.addEventListener('mousedown', function (event) { event.preventDefault(); });
      row.addEventListener('click', function () { if (!option.disabled) choose(index); });
      menu.appendChild(row);
    });
    document.body.appendChild(menu);
    select.classList.add('is-open');
    place();
    highlight(Math.max(0, select.selectedIndex));
  }

  // Mouse: the list opens on press, as a system one would.
  document.addEventListener('mousedown', function (event) {
    const select = event.target.closest && event.target.closest('select');
    if (menu && !menu.contains(event.target) && select !== owner) close(false);
    if (!usable(select)) return;
    event.preventDefault();
    if (owner === select) { close(true); return; }
    select.focus({ preventScroll: true });
    open(select);
  }, true);

  // Keyboard: Enter, Space or Alt+Down opens it; arrows, Home/End, Enter and Escape work in it.
  // On window, so Escape here closes the list and not DovahHub.
  window.addEventListener('keydown', function (event) {
    if (menu) {
      const keys = { ArrowDown: 1, ArrowUp: -1, PageDown: 8, PageUp: -8 };
      if (keys[event.key]) highlight(active + keys[event.key]);
      else if (event.key === 'Home') highlight(0, 1);
      else if (event.key === 'End') highlight(rows().length - 1, -1);
      else if (event.key === 'Enter' || event.key === ' ') choose(active);
      else if (event.key === 'Escape' || event.key === 'Tab') close(true);
      else return;
      event.preventDefault();
      event.stopImmediatePropagation();
      return;
    }
    const select = document.activeElement;
    if (!usable(select)) return;
    if (event.key === 'Enter' || event.key === ' ' || (event.altKey && event.key === 'ArrowDown') || event.key === 'F4') {
      event.preventDefault();
      event.stopImmediatePropagation();
      open(select);
    }
  }, true);

  // The list goes when the page moves under it, or its <select> is redrawn away.
  window.addEventListener('resize', function () { close(false); });
  document.addEventListener('scroll', function (event) { if (menu && !menu.contains(event.target)) close(false); }, true);
  document.addEventListener('wheel', function (event) { if (menu && !menu.contains(event.target)) close(false); }, { capture: true, passive: true });
  new MutationObserver(function () { if (owner && (!document.contains(owner) || owner.disabled)) close(false); })
    .observe(document.body, { childList: true, subtree: true, attributes: true, attributeFilter: ['disabled', 'hidden'] });
  // A controller press closes it; the controller changes a <select> with left/right instead.
  window.addEventListener('gamepadconnected', function () { close(false); });
  if (window.MeridianInput && typeof window.MeridianInput.onAction === 'function') {
    window.MeridianInput.onAction(function () { if (menu) close(false); });
  }

  window.dovahhubCloseDropdown = function () { close(false); };
}());
