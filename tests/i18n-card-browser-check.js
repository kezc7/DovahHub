module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const api = window.DovahHubI18n, calls = [];
  const original = CanvasRenderingContext2D.prototype.fillText;
  CanvasRenderingContext2D.prototype.fillText = function (text, ...args) { calls.push({text:String(text),font:this.font}); return original.call(this, text, ...args); };
  const waitFor = async fn => { for (let i=0; i<100; i++) { if (fn()) return true; await new Promise(resolve => setTimeout(resolve,20)); } return false; };
  try {
    window.dovahhubGetStats = () => {};
    window.dovahhubCardPicture = () => window.dovahhubCardPictureSaved({reason:'nomodel'});
    window.dovahhubSetModules([]);
    window.dovahhubSetCharacter({available:true,name:'Settings',race:'Home',level:42});
    await api.setLanguage('en', false);
    document.getElementById('character-card-open').click();
    check(await waitFor(() => calls.some(row => row.text === 'Level 42 · Home')), 'card draws the level and opaque race name');
    for (const [code, font] of [['de','Barlow Condensed'],['ja','DovahHub Japanese'],['ko','DovahHub Korean']]) {
      calls.length = 0; await api.setLanguage(code, false);
      const sub = document.getElementById('character-sub').textContent;
      check(await waitFor(() => calls.some(row => row.text === sub && row.font.includes(font))), code + ': an open card redraws in the selected language and font');
      calls.length = 0; document.getElementById('card-hide-level').click();
      check(await waitFor(() => calls.some(row => row.text === 'Home')), code + ': hide level keeps only the original race, with no empty stone label');
      document.getElementById('card-hide-level').click();
    }
    document.getElementById('card-close').click();
    check(document.getElementById('card-modal').hidden, 'translated card closes normally');
    return checks;
  } finally { CanvasRenderingContext2D.prototype.fillText = original; }
};
