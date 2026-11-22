// DHUB-132: the DLL's FileVersion text is numbers only (0.94.0.0), never set_version's "0.94.0-beta" with ".0" after
// it. CommonLibSSE-NG's rule (the submodule, unchanged) writes the text; DovahHub's own on_config, which runs after it,
// replaces that one value, and release.ps1 checks the text as well as the numbers.
const assert = require('node:assert/strict');
const fs = require('node:fs');

const xmake = fs.readFileSync('xmake.lua', 'utf8');
const release = fs.readFileSync('scripts/release.ps1', 'utf8');
const template = fs.readFileSync('lib/commonlibsse-ng/res/commonlib-plugin.rc.in', 'utf8');

// What the submodule's template does with the value replaced here.
assert(template.includes('VALUE "FileVersion", "${COMMONLIB_PLUGIN_VERSION}.0"'), 'the template\'s FileVersion text is COMMONLIB_PLUGIN_VERSION with ".0" after it');

const hub = xmake.slice(xmake.indexOf("target('DovahHub')"), xmake.indexOf("target('DovahHubPrismaProbe')"));
const config = hub.match(/on_config\(function\(target\)([\s\S]*?)\n    end\)/);
assert(config, 'DovahHub has its own on_config');
assert(/target:set\('configvar', 'COMMONLIB_PLUGIN_VERSION', format\('%d\.%d\.%d', version:major\(\), version:minor\(\), version:patch\(\)\)\)/.test(config[1]), 'which sets the plugin version to major.minor.patch');

// The same reduction, on the versions DovahHub has used: what ends up in the FileVersion text.
const numeric = text => text.match(/^(\d+)\.(\d+)\.(\d+)/).slice(1).map(Number).join('.') + '.0';
assert.equal(numeric('0.99.10-beta'), '0.99.10.0');
assert.equal(numeric('1.0.0'), '1.0.0.0');

// release.ps1 stops on any other text.
// DHUB-189: and deletes the zip first, so no zip with the wrong version is left behind.
assert(/if \(\$info\.FileVersion -ne \$expected\) \{\s*Remove-Item -LiteralPath \$zip -Force\s*throw/.test(release), 'the release checks the FileVersion text');
assert(/if \(\$file -ne \$expected -or \$product -ne \$expected\) \{\s*Remove-Item -LiteralPath \$zip -Force\s*throw/.test(release), 'the release checks the version numbers');
assert(release.indexOf('$info.FileVersion -ne $expected') > release.indexOf("$expected = '{0}.{1}.{2}.0'"), 'against major.minor.patch.0');
console.log('PASS file version: the DLL\'s FileVersion text is major.minor.patch.0, set after CommonLibSSE-NG\'s rule, and the release checks it');
