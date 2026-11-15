// DHUB-113: Settings goes by rows with the D-pad. Up / Down reach the nearest row whatever column the
// highlight is in; Left / Right stay in the row; after A, Left / Right change a dropdown or number.
// The pad itself is walked in tests/settings-pad-browser-check.js.
const fs = require('node:fs'), assert = require('node:assert/strict');
const page = fs.readFileSync('web/index.html', 'utf8'), pad = fs.readFileSync('web/controller.js', 'utf8');

// The Settings panel opts in.
assert(/<section class="hearth-panel hearth-settings-panel"[^>]*\sdata-pad-rows>/.test(page), 'the Settings panel has data-pad-rows');

const rows = page.slice(page.indexOf('function rowPick('), page.indexOf('function navigateWithinPage('));
assert(rows.length > 0 && rows.includes('function navigateRows('), 'rowPick and navigateRows are there');
// Up / Down: whatever lies past the current control's edge, its nearest row, the closest across.
assert(rows.includes('item.r.top >= rect.bottom - 2') && rows.includes('item.r.bottom <= rect.top + 2'), 'Up / Down look past the edge');
assert(!rows.includes('gapAcross'), 'no column rule: a row further left is still the next row');
// Left / Right stay in the row.
assert(rows.includes('item.r.top < rect.bottom - 2 && item.r.bottom > rect.top + 2'), 'Left / Right keep to the row');

const nav = page.slice(page.indexOf('function navigateWithinPage('), page.indexOf('function handleControllerAction('));
// Rows come before the editing hand-off, so Up / Down leave a dropdown being changed; Left / Right go
// to the controller, which changes it.
const rowsAt = nav.indexOf("current.closest('[data-pad-rows]')");
assert(rowsAt > 0 && rowsAt < nav.indexOf('if (current === pageEditing) return false;'), 'rows are decided before the editing hand-off');
assert(nav.includes("if (current === pageEditing && (direction === 'left' || direction === 'right')) return false;"), 'Left / Right while editing change the value');
// A game question or dialog keeps its own buttons.
assert(nav.includes("const rowsRoot = !(question && !question.hidden) && current.closest('[data-pad-rows]');"), 'an open question wins over rows');

// The controller steps a number after A, as it does a slider.
assert(pad.includes("el.matches('input[type=range],input[type=number]')"), 'a number steps');
assert(pad.includes("if (!isText(editing) || editing.matches('input[type=number]')) adjust(editing, action);"), 'editing a number takes the D-pad');
// A stepped number is sent once, on leaving it; a slider still sends each step.
assert(pad.includes('var later = number && commitOnLeave(el);') && pad.includes("if (!later) el.dispatchEvent(new Event('change'"), 'a number commits on leave');
assert(/function commitOnLeave\(el\)[\s\S]*?addEventListener\('blur'/.test(pad), 'leaving is its blur');
// DHUB-122: everywhere else Up / Down go by rows too, within the control's panel: lists first, then rowPick; they leave a
// dropdown being edited; real 2D layouts keep the column rule.
assert(nav.includes("const rowsPanel = vertical && !(question && !question.hidden) && !current.closest('[data-pad-grid]') && current.closest('.hearth-panel');"), 'rows in every panel, not grids or questions');
assert(nav.includes("const next = neighbour && rowsPanel.contains(neighbour) ? neighbour : rowPick(rowsPanel, current, direction === 'down');"), 'lists, then the row rule');
const panelAt = nav.indexOf('if (rowsPanel) {');
assert(panelAt > 0 && panelAt < nav.lastIndexOf('if (current === pageEditing) return false;'), 'Up / Down leave an edited dropdown before the editing hand-off');
for (const id of ['relationships-root', 'skill-stage', 'family-tree']) assert(new RegExp('id="' + id + '"[^>]*data-pad-grid').test(page), id + ' keeps the column rule');
console.log('PASS settings pad: rows for Up / Down on every page (grids keep columns), Left / Right in the row or on the value after A');
