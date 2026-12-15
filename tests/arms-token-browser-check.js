// node tests/module-host-browser-check.js --check tests/arms-token-browser-check.js
// DHUB-270: native sends each arms reply to the game's page and to every browser page, and each page counted its tokens
// from 1, so another page's reply could put the wrong arms on this page's image. A page's tokens are its own now.
// Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const asked = [];
  const real = window.dovahhubGetArms;
  window.dovahhubGetArms = raw => asked.push(JSON.parse(raw));
  const svg = '<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="10"/></svg>';
  try {
    const image = document.createElement('img');
    image.hidden = true;
    document.body.appendChild(image);
    window.dovahhubShowArms(image, 'player');
    check(asked.length === 1 && typeof asked[0].token === 'string', 'the page asks for the player\'s arms');
    const token = asked[0].token;
    check(!/^\d+$/.test(token) && token.length <= 80, 'the token is not a bare count, and native takes it (80 at most): ' + token);
    // Another page's first request had token "1" (or its own prefix): its reply leaves this image alone.
    window.dovahhubArmsReply('1', svg);
    window.dovahhubArmsReply('zzzzzzzz-1', svg);
    check(image.hidden && !image.getAttribute('src'), 'another page\'s reply leaves this page\'s image alone');
    window.dovahhubArmsReply(token, svg);
    check(!image.hidden && image.getAttribute('src').startsWith('data:image/svg+xml'), 'this page\'s own reply shows the arms');
    image.remove();
  } finally {
    window.dovahhubGetArms = real;
  }
  return checks;
};
