// DHUB-19: the light people previews are drawn in. Only DovahHub's own Render of a person sees neutral daylight: the
// game's menu lights are changed right before it and put back right after, so the game's own item menus never see it;
// item previews keep the game's light; the hair and skin copies are not touched. The rig in use is logged and reported
// by the self-test. tests/preview-light.cpp covers the colour rules.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const surface = read('src/hub/PersonSurface.inc'), item = read('src/hub/ItemPreview.inc'), settings = read('src/hub/Settings.inc'), core = read('src/hub/Core.inc');

assert(/FitNativeItem3D\(\*manager\);\s*Game3DBeforeRender\(\*manager\);\s*PaintItem3DBackdrop\(\);\s*manager->Render\(\);\s*Game3DAfterRender\(\*manager\);/.test(item), 'one Render between before and after');
assert(/void Game3DBeforeRender\([\s\S]{0,120}UpdatePerson\(a_manager\);\s*ApplyPersonLight\(\);/.test(surface), 'daylight right before DovahHub\'s Render');
assert(/void Game3DAfterRender\([\s\S]{0,40}\{\s*RestorePersonLight\(\);/.test(surface), 'and the game\'s lights back first thing after it');
const apply = surface.slice(surface.indexOf('void ApplyPersonLight()'), surface.indexOf('void RestorePersonLight()'));
assert(/g_savedMenuLights\.clear\(\);\s*if \(!g_person\.wanted \|\| !g_person\.attached\) return;/.test(apply), 'only while a person is shown: item previews keep the game\'s light');
assert(/g_savedMenuLights\.push_back\([\s\S]{0,120}data\.diffuse, data\.ambient \}\);[\s\S]{0,200}data\.diffuse = \{ day\.r, day\.g, day\.b \};/.test(apply), 'each light saved before it changes');
assert(!/Geometry|Material|Shader|tint|Hair/.test(apply.replace(/DovahHub::PreviewLight|PreviewLight::|Tint\(/g, '')), 'only the lights: no geometry, material or hair is touched');
assert(/if \(rig != g_personLightInUse\) \{[\s\S]{0,120}logger::info\("DovahHub: person preview light: \{\}/.test(apply), 'the rig in use is logged when it changes');
assert(settings.includes('key == "PersonLight"') && settings.includes('key == "PersonLightBrightness"') && settings.includes('"PersonLight=" << DovahHub::PreviewLight::ModeName(g_settings.personLight)'), 'DovahHub.ini [Preview] PersonLight and PersonLightBrightness, read and written');
assert(settings.includes('DovahHub::PreviewLight::Mode personLight = DovahHub::PreviewLight::Mode::Daylight;'), 'neutral daylight by default');
assert(core.includes('add("preview.light"'), 'the self-test reports the rig in use');
console.log('PASS preview light: daylight only for DovahHub\'s own Render of a person, the game\'s lights back right after, only the lights, logged, in DovahHub.ini, in the self-test');
