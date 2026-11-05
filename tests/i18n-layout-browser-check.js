module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const language = document.documentElement.lang;
  document.querySelector('[data-route="settings"]').click();
  await document.fonts.ready;
  const visible = node => !!node.getClientRects().length && getComputedStyle(node).visibility !== 'hidden';
  check(document.documentElement.scrollWidth <= innerWidth, language + ': page fits the viewport horizontally');
  const picker = document.getElementById('setting-language'), box = picker.getBoundingClientRect();
  check(box.left >= 0 && box.right <= innerWidth && box.top >= 0 && box.bottom <= innerHeight, language + ': language choice is visible without scrolling');
  const groups = [...document.querySelectorAll('.wf-nav-group')].filter(visible);
  let previous;
  groups.forEach(group => {
    const range = document.createRange(); range.selectNodeContents(group);
    const rect = range.getBoundingClientRect();
    check(rect.left >= 0 && rect.right <= innerWidth && (!previous || rect.left >= previous.right - 1), language + ': heading fits: ' + group.textContent.trim());
    previous = rect;
  });
  check(document.querySelector('[data-route-panel="settings"]').getBoundingClientRect().bottom <= innerHeight, language + ': settings panel stays inside the viewport');
  return checks;
};
