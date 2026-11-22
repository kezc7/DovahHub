// node tests/module-host-browser-check.js --check tests/overlays-browser-check.js
// DHUB-194: Escape goes to the overlay opened last, alone; one that waits for its own buttons holds Escape; a list keeps its
// own keys; closing DovahHub closes the overlays that ask, top first. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  // From the document, as a key press is: through window's capture listeners first, then the page's own.
  const escape = () => document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true, cancelable: true }));
  const O = window.DovahHubOverlays;
  check(O && typeof O.register === 'function' && typeof O.push === 'function', 'DovahHubOverlays is there');
  check(O.top() === '', 'nothing open at the start: ' + JSON.stringify(O.list()));

  // DovahHub's own Escape (close the hub) must not run while an overlay takes it.
  let hubCloses = 0;
  const realClose = window.dovahhubClose;
  window.dovahhubClose = function () { ++hubCloses; };

  // Two shown elements: the one shown last is on top and Escape closes it alone.
  const make = name => { const el = document.createElement('div'); el.hidden = true; document.body.appendChild(el); return el; };
  const lower = make('lower'), upper = make('upper');
  const closed = [];
  O.register({ name: 'lower', root: lower, close: () => { closed.push('lower'); lower.hidden = true; } });
  O.register({ name: 'upper', root: upper, close: () => { closed.push('upper'); upper.hidden = true; } });
  lower.hidden = false; await wait(0);
  upper.hidden = false; await wait(0);
  check(O.top() === 'upper' && O.list().join() === 'lower,upper', 'the last shown is on top: ' + O.list().join());
  escape(); await wait(0);
  check(closed.join() === 'upper' && !lower.hidden, 'Escape closes only the top one');
  escape(); await wait(0);
  check(closed.join() === 'upper,lower' && O.top() === '', 'then the one under it');
  check(hubCloses === 0, 'and never DovahHub behind them');
  escape(); await wait(0);
  check(hubCloses === 1, 'with none open, Escape is DovahHub\'s again');

  // The game's question waits for its own buttons: Escape is held, nothing behind it acts.
  window.dovahhubGameQuestion({ text: 'Really?', buttons: ['Yes', 'No'] });
  await wait(0);
  check(O.top() === 'game question', 'the game question is an overlay');
  escape(); await wait(0);
  check(!document.getElementById('game-question').hidden && hubCloses === 1, 'Escape is held behind the game question');
  window.dovahhubGameQuestion(null); await wait(0);
  check(O.top() === '', 'answered: gone from the stack');

  // A list keeps its own keys: Escape closes the list (its own handler), not what it opened over.
  lower.hidden = false; await wait(0);
  const owner = document.createElement('button'); owner.textContent = 'Pick'; document.body.appendChild(owner);
  window.DovahHubChoices.open(owner, [{ value: 1, label: 'One' }, { value: 2, label: 'Two' }], 1, () => {});
  check(window.DovahHubChoices.isOpen() && O.top() === 'dropdown', 'an open list is on top');
  escape(); await wait(0);
  check(!window.DovahHubChoices.isOpen() && !lower.hidden && O.top() === 'lower', 'Escape closes the list, and what it opened over stays');
  escape(); await wait(0);
  check(lower.hidden, 'then that one');

  // Closing DovahHub closes what asks to (a list, a module's question), top first, and leaves the rest.
  const order = [];
  lower.hidden = false; await wait(0);
  const popQuestion = O.push({ name: 'question', close: () => order.push('question'), closeOnHubClose: true });
  window.DovahHubChoices.open(owner, [{ value: 1, label: 'One' }], 1, () => {}, { onClose: () => order.push('dropdown') });
  window.dovahhubClosed();
  await wait(0);
  check(!window.DovahHubChoices.isOpen() && order.join() === 'dropdown,question', 'a DovahHub close closes the list, then the question: ' + order.join());
  check(O.list().join() === 'lower', 'one that doesn\'t ask stays: ' + O.list().join());
  popQuestion();  // already gone: nothing happens
  lower.hidden = true; await wait(0);

  // The rank order dialog, one of the page's own: Escape closes it when it's on top.
  document.getElementById('rank-order').hidden = false; await wait(0);
  check(O.top() === 'rank order', 'the rank order dialog is an overlay');
  escape(); await wait(0);
  check(document.getElementById('rank-order').hidden && hubCloses === 1, 'Escape closes it, and only it');

  window.dovahhubClose = realClose;
  lower.remove(); upper.remove(); owner.remove();
  return checks;
};
