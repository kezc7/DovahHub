// Loads the Herald page's generator scripts as DovahHub's page would (classic scripts that set
// globalThis.DovahHeraldry), for the Node tests and the gallery.
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const DIR = path.resolve(__dirname, '../reference/heraldry');  // DHUB-215: tools/heraldry/reference
const FILES = ['arms.js', 'blazon.js', 'charges.js', 'postures.js', 'achievement.js', 'draw.js'];

module.exports = function load() {
  delete globalThis.DovahHeraldry;
  for (const name of FILES) vm.runInThisContext(fs.readFileSync(path.join(DIR, name), 'utf8'), { filename: name });
  return globalThis.DovahHeraldry;
};
module.exports.DIR = DIR;
module.exports.FILES = FILES;
