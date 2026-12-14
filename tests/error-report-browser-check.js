// node tests/module-host-browser-check.js --check tests/error-report-browser-check.js
// DHUB-243: a script error or an unhandled rejection in the page is still logged in DovahHub.log, but the line goes to
// native (window.dovahhubLog) on a later task, never from inside the error event. Magelight 1.11 ended the game with a
// stack overflow when the page's error listener called native while the engine was reporting Heraldry's start error.
// The events here are dispatched as the engine would, without a real uncaught error (which the harness would count).
// Simulated native; never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const logged = [];
  const before = window.dovahhubLog;
  window.dovahhubLog = line => logged.push(String(line));
  try {
    window.dispatchEvent(new ErrorEvent('error', { message: 'Uncaught TypeError: a test error', lineno: 2034, colno: 18 }));
    verify(logged.length === 0, 'nothing reaches native while the error event is being dispatched');
    window.dispatchEvent(new PromiseRejectionEvent('unhandledrejection', { promise: Promise.resolve(), reason: 'a test rejection' }));
    window.dispatchEvent(new PromiseRejectionEvent('unhandledrejection', { promise: Promise.resolve(), reason: { toString() { throw new Error('no text'); } } }));
    verify(logged.length === 0, 'nor while an unhandled rejection is, even one whose reason can\'t be shown');
    await wait(50);
    verify(logged[0] === '[wf] error: Uncaught TypeError: a test error at line 2034:18', 'the error\'s line reaches DovahHub.log on a later task, as it read before (' + logged[0] + ')');
    verify(logged[1] === '[wf] unhandled rejection: a test rejection' && logged[2] === '[wf] unhandled rejection: ?', 'so do the rejections, in order');
    verify(logged.length === 3, 'each once');
    window.dispatchEvent(new ErrorEvent('error', { message: 'a second one' }));
    await wait(50);
    verify(logged.length === 4 && logged[3] === '[wf] error: a second one at line ?:?', 'a later error is logged the same way');
  } finally {
    window.dovahhubLog = before;
  }
  return checks;
};
