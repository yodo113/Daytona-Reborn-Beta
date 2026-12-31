# Run only after the local build and course checks succeed.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string]$Rom,
    [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][string]$Python,
    [string]$DesktopPath = [Environment]::GetFolderPath('Desktop'),
    [string]$Language = (Get-UICulture).TwoLetterISOLanguageName
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$assistant = Join-Path $PSScriptRoot 'Daytona-Assistance.exe'
if ($Version -notmatch '^\d+\.\d+(\.\d+)?$' -or ![IO.Directory]::Exists($DesktopPath)) {
    throw 'Invalid desktop path or version'
}
if (![IO.File]::Exists($Game) -or ![IO.File]::Exists($Rom)) { throw 'Game or archive missing' }
$label = switch ($Language) {
    'fr' { 'Assistance et mode sans échec' }
    'de' { 'Hilfe und abgesicherter Modus' }
    default { 'Support and Safe Mode' }
}
$prefix = "Daytona Reborn $Version"
$gameDir = Split-Path -Parent $Game
& $Python -I -B (Join-Path $root 'scripts\support_manifest.py') $gameDir
if ($LASTEXITCODE) { throw 'Cannot verify local build' }
& (Join-Path $PSScriptRoot 'Compile.ps1')
if (![IO.File]::Exists($assistant)) { throw 'Support executable missing' }

# Stage and read back both links before publishing either. Preserve older versions.
$items = @(
    @{ Name=$prefix; Target=$Game; Args=('--direct-solo --rom "' + $Rom + '"'); Dir=$root },
    @{ Name="$prefix - $label"; Target=$assistant; Args=''; Dir=$PSScriptRoot }
)
$shell = New-Object -ComObject WScript.Shell
function Assert-DaytonaLink($path, $spec) {
    if (![IO.File]::Exists($path)) { throw "Shortcut missing: $path" }
    $saved = $shell.CreateShortcut($path)
    if ($saved.TargetPath -ne $spec.Target -or $saved.Arguments -cne $spec.Args -or
        $saved.WorkingDirectory -ne $spec.Dir -or ![IO.File]::Exists($saved.TargetPath)) {
        throw "Shortcut verification failed: $path"
    }
}
$ok = $false
try {
    foreach ($item in $items) {
        $id = [guid]::NewGuid().ToString('N')
        $item.Path = Join-Path $DesktopPath ($item.Name + '.lnk')
        $item.Stage = Join-Path $DesktopPath ('.daytona-' + $id + '.lnk')
        $item.Backup = Join-Path $DesktopPath ('.daytona-' + $id + '.bak')
        $item.HadLink = [IO.File]::Exists($item.Path)
        if ($item.HadLink) {
            $old = $shell.CreateShortcut($item.Path)
            if ([IO.Path]::GetFileName($old.TargetPath) -ne [IO.Path]::GetFileName($item.Target)) {
                throw "An unrelated shortcut already exists: $($item.Path)"
            }
        }
        $link = $shell.CreateShortcut($item.Stage)
        $link.TargetPath = $item.Target
        $link.WorkingDirectory = $item.Dir
        $link.Arguments = $item.Args
        $link.Description = $item.Name
        $link.Save()
        Assert-DaytonaLink $item.Stage $item
    }
    foreach ($item in $items) {
        if ($item.HadLink) { [IO.File]::Replace($item.Stage, $item.Path, $item.Backup) }
        else { [IO.File]::Move($item.Stage, $item.Path) }
        $item.Published = $true
        Assert-DaytonaLink $item.Path $item
    }
    $ok = $true
} finally {
    foreach ($item in $items) {
        if (!$ok -and $item.Published) {
            if ($item.HadLink) { [IO.File]::Replace($item.Backup, $item.Path, $null) }
            else { [IO.File]::Delete($item.Path) }
        }
        if ($item.Stage -and [IO.File]::Exists($item.Stage)) { [IO.File]::Delete($item.Stage) }
        if ($ok -and $item.HadLink) { [IO.File]::Delete($item.Backup) }
    }
}
Write-Host "== $prefix / $label"
