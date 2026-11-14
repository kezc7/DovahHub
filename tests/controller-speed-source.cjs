// The controller mustn't check every control on the page for each press or change.
const fs=require('node:fs'),assert=require('node:assert/strict');
const pad=fs.readFileSync('web/controller.js','utf8'),page=fs.readFileSync('web/index.html','utf8');
// recover() keeps a still-valid highlight without a full candidates() scan.
const recover=pad.slice(pad.indexOf('function recover('),pad.indexOf('function navigate('));
assert(recover.indexOf('visible(scope.selected)) return;')>=0&&recover.indexOf('visible(scope.selected)) return;')<recover.indexOf('candidates(scope)'));
// focusin checks only its own element.
const focusin=pad.slice(pad.indexOf("addEventListener('focusin'"),pad.indexOf("global.addEventListener('blur'"));
assert(focusin.includes('scope.getCandidates ? candidates(scope).indexOf(el) >= 0 : el.matches(FOCUSABLE) && visible(el)'));
// Up / Down along a list tries the neighbouring rows before the full search.
const nav=page.slice(page.indexOf('function navigateWithinPage('),page.indexOf('function handleControllerAction('));
assert(page.includes('function listNeighbour(current, down)')&&nav.indexOf('listNeighbour(current')<nav.indexOf('navCandidates(container)'));
console.log('PASS controller speed: no full scans for a kept highlight, a focus change, or Up / Down along a list');
// The right stick only scrolls a panel that really scrolls that way, so it can't slide the view sideways.
{
  const pad = require('node:fs').readFileSync('web/controller.js', 'utf8');
  require('node:assert/strict')(pad.includes('function scroller(scope, horizontal)') && !pad.includes('target = target || scope.root;'));
  console.log('PASS right stick: each direction only scrolls panels that scroll that way');
}
