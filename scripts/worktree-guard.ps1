# TEAM-RULES (16 Nov): a clean build never deletes a git worktree. Other tools keep live worktrees inside this
# repository (output\integration-polish holds them for several repositories), so before anything is deleted
# recursively, Assert-NoWorktree checks the folder holds none: neither a worktree this repository lists
# (git worktree list --porcelain) nor any folder with its own .git (another repository's worktree or clone), and
# that it isn't inside a linked worktree either. It never prunes, moves or removes a worktree; it only refuses.
function Assert-NoWorktree {
    param([Parameter(Mandatory)][string]$Path, [Parameter(Mandatory)][string]$Repo)
    if (-not (Test-Path -LiteralPath $Path)) { return }
    $target = [IO.Path]::GetFullPath($Path).TrimEnd('\') + '\'
    $root = [IO.Path]::GetFullPath($Repo).TrimEnd('\') + '\'
    $inOwn = $target.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)
    $lines = @(git -C $Repo worktree list --porcelain 2>$null)
    if ($LASTEXITCODE -ne 0) { throw "git worktree list failed in $Repo; nothing was deleted" }
    foreach ($line in $lines) {
        if (-not $line.StartsWith('worktree ')) { continue }
        $tree = [IO.Path]::GetFullPath($line.Substring(9).Replace('/', '\')).TrimEnd('\') + '\'
        if ($tree.StartsWith($target, [StringComparison]::OrdinalIgnoreCase)) {
            throw "Refusing to delete ${Path}: it holds the git worktree $tree"
        }
        if ($tree -ne $root -and $target.StartsWith($tree, [StringComparison]::OrdinalIgnoreCase)) {
            # DHUB-213: this repository may itself be a worktree nested in another one's folder (output\merge in the main
            # checkout). A folder inside this worktree is this worktree's, so the one around it doesn't refuse it; anything
            # holding a worktree, inside a different one or holding a .git is still refused.
            if ($inOwn -and $root.StartsWith($tree, [StringComparison]::OrdinalIgnoreCase)) { continue }
            throw "Refusing to delete ${Path}: it is inside the git worktree $tree"
        }
    }
    $nested = Get-ChildItem -LiteralPath $Path -Recurse -Force -Filter '.git' -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($nested) {
        throw "Refusing to delete ${Path}: $($nested.FullName) belongs to a git worktree or repository"
    }
}
