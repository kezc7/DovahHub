// TEAM-RULES (16 Nov): a clean build never deletes a git worktree. scripts/worktree-guard.ps1 refuses any recursive
// delete that holds a worktree (listed by git worktree list --porcelain, or any folder with its own .git) or sits
// inside a linked one, and the release and package scripts ask it before every recursive delete. Checked here against
// this repository's real worktrees, read only, and on folders made for the test in build\. Nothing is pruned.
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path');
const { spawnSync } = require('node:child_process');
const read = f => fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
const guard = read('scripts/worktree-guard.ps1'), release = read('scripts/release.ps1'), pack = read('scripts/package.ps1');

assert(/git -C \$Repo worktree list --porcelain/.test(guard) && /-Filter '\.git'/.test(guard), 'it reads the worktree list and looks for any .git');
assert(!/worktree (prune|remove)|Remove-Item/.test(guard), 'the guard itself never prunes or removes anything');
for (const [name, text] of [['release.ps1', release], ['package.ps1', pack]]) {
  for (const m of text.matchAll(/Remove-Item -LiteralPath (\$\w+) -Recurse/g)) {
    const before = text.slice(0, m.index);
    assert(before.lastIndexOf('Assert-NoWorktree -Path ' + m[1]) > before.lastIndexOf('\n}'), name + ': ' + m[1] + ' is checked before it is deleted');
  }
  assert(!/worktree (prune|remove)/.test(text), name + ' never prunes or removes a worktree');
  assert(!/Remove-Item[^\n]*output/i.test(text), name + ' never deletes output\\');
}
assert(/Assert-NoWorktree -Path \(Join-Path \$root 'build'\) -Repo \$root\s*Push-Location \$buildRoot\s*xmake clean -P \$buildRoot/.test(release), 'build\\ is checked before xmake clean');

const ask = target => {
  const script = ". './scripts/worktree-guard.ps1'; try { Assert-NoWorktree -Path '" + target.replace(/'/g, "''") + "' -Repo '.'; 'OK' } catch { 'REFUSED: ' + $_.Exception.Message }";
  const r = spawnSync('pwsh', ['-NoProfile', '-NonInteractive', '-Command', script], { encoding: 'utf8' });
  assert.equal(r.status, 0, r.stderr);
  return r.stdout.trim();
};
// This repository's own linked worktrees (output\integration-polish holds some): the folders holding them, and
// anything inside them, are refused. Read only.
const listed = spawnSync('git', ['worktree', 'list', '--porcelain'], { encoding: 'utf8' }).stdout.split('\n')
  .filter(l => l.startsWith('worktree ')).map(l => path.resolve(l.slice(9)));
const linked = listed.filter(p => p.toLowerCase() !== path.resolve('.').toLowerCase() && fs.existsSync(p));
if (linked.length) {
  const tree = linked[0], parent = path.dirname(tree);
  assert(ask(parent).startsWith('REFUSED') && ask(parent).includes('holds the git worktree'), 'a folder holding a worktree is refused: ' + parent);
  assert(ask(tree).startsWith('REFUSED'), 'the worktree itself is refused');
  const inside = fs.readdirSync(tree).map(n => path.join(tree, n)).find(p => fs.statSync(p).isDirectory() && !p.endsWith('.git'));
  if (inside) assert(ask(inside).includes('inside the git worktree'), 'a folder inside a linked worktree is refused');
}
// Folders made here: a plain one passes; one holding another repository's .git (a worktree's .git file) is refused.
fs.mkdirSync('build', { recursive: true });
const dir = fs.mkdtempSync(path.join('build', 'worktree-guard-test-'));
try {
  fs.mkdirSync(path.join(dir, 'plain', 'deep'), { recursive: true });
  fs.writeFileSync(path.join(dir, 'plain', 'deep', 'file.txt'), 'x');
  // DHUB-213: also when this checkout is a worktree nested in another's folder (output\merge in the main checkout).
  assert.equal(ask(path.join(dir, 'plain')), 'OK', 'a folder with no worktree may be deleted');
  fs.mkdirSync(path.join(dir, 'other', 'Repo'), { recursive: true });
  fs.writeFileSync(path.join(dir, 'other', 'Repo', '.git'), 'gitdir: X:/Somewhere/.git/worktrees/Repo\n');
  const refused = ask(path.join(dir, 'other'));
  assert(refused.startsWith('REFUSED') && refused.includes('belongs to a git worktree'), 'a folder holding another repository\'s worktree is refused: ' + refused);
  assert.equal(ask(path.join(dir, 'missing')), 'OK', 'a folder that isn\'t there is nothing to check');
} finally {
  fs.rmSync(dir, { recursive: true, force: true });
}
console.log('PASS worktree guard: every recursive delete in the release asks first; a folder holding or inside a worktree, or holding any .git, is refused; nothing is pruned');
