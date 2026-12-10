// The C++ renderer's charge table (src/core/heraldry/Charges.inc) matches the reference drawings it is made from.
const test = require('node:test');
const assert = require('node:assert/strict');
const { execFileSync } = require('node:child_process');
const path = require('node:path');

test('Charges.inc is generated from the current drawings', () => {
  const script = path.resolve(__dirname, '../../../tools/heraldry/charges/gen-charges.cjs');
  assert.doesNotThrow(() => execFileSync(process.execPath, [script, '--check'], { stdio: 'pipe' }), 'run node tools/heraldry/charges/gen-charges.cjs');
});
