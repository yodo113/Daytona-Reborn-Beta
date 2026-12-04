# One-step setup for Windows 10/11: installs the build prerequisites with
# winget, then fetches the pinned dependencies and builds (scripts/setup.py).
#
#   setup.cmd [--msvc] [--test-extras] [--with-mame]   (double-click works too)
#   or: powershell -ExecutionPolicy Bypass -File setup.ps1 [same options]
#
# Installs (skipping what is already there): Git, CMake, Ninja, Python 3 and
# Visual Studio 2022 Build Tools with the C++ workload and its Clang tools
# (clang-cl and the ClangCL toolset, MSVC and the Windows SDK, which has
# Direct3D 12). The game is built with Clang: if the Clang tools cannot be
# added, setup stops and says how. --msvc builds with Microsoft's compiler
# instead. SDL 3 is fetched and built with the project; Vulkan comes with the
# GPU driver. Put your own ROM set at roms\daytona93.zip (Deluxe '93) and/or
# roms\daytona.zip (Revision A, 1994) to have the game recompiled too.

$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot

# Everything shown here also goes to setup.log, so a failed setup can be
# reported even after this window is closed.
$logFile = Join-Path $PSScriptRoot 'setup.log'
try { Start-Transcript -LiteralPath $logFile -Append | Out-Null } catch { $logFile = $null }

$daytonaVersion = if ($env:DAYTONA_VERSION) { $env:DAYTONA_VERSION } else { '0.16.1' }
$french = (Get-UICulture).TwoLetterISOLanguageName -eq 'fr'
function T([string]$Fr, [string]$En) { if ($french) { $Fr } else { $En } }

# Exit codes read by the installer: 10 WinGet missing, 11 a tool could not be
# downloaded or installed, 12 Windows must restart first. Other: build error.
# One clean message instead of a PowerShell error dump, then exit. The reason
# also goes to setup-result.txt for the installer.
# DAYTONA_SETUP_PAUSE=1 (set by setup.cmd) keeps the window open.
function Stop-Setup([string]$Message, [int]$Code = 1) {
    Write-Host ''
    Write-Host "setup failed: $Message" -ForegroundColor Red
    try { Set-Content -LiteralPath (Join-Path $PSScriptRoot 'setup-result.txt') -Value $Message -Encoding UTF8 } catch {}
    if ($logFile) { Write-Host "Details: $logFile" }
    Write-Host "To retry: double-click setup.cmd in $PSScriptRoot"
    try { Stop-Transcript | Out-Null } catch {}
    if ($env:DAYTONA_SETUP_PAUSE -eq '1') { Read-Host 'Press Enter to close' | Out-Null }
    exit $Code
}
trap { Stop-Setup $_.Exception.Message }

# Windows PowerShell 5.1 turns any stderr line of a program into a
# terminating error under 'Stop', even with 2>$null. Probes of external
# programs run through this so their stderr is just ignored.
function Invoke-Quiet([scriptblock]$Command) {
    $ErrorActionPreference = 'Continue'
    & $Command 2>$null
}

# Tools installed by winget become visible without opening a new terminal.
function Update-Path {
    $env:Path = (@($env:Path) + [Environment]::GetEnvironmentVariable('Path', 'Machine') +
                 [Environment]::GetEnvironmentVariable('Path', 'User') | Where-Object { $_ }) -join ';'
}

function Install-Package([string]$Id, [string]$Override = '') {
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        Stop-Setup (T "WinGet manque pour installer $Id. Installez le « Programme d'installation d'application » de Microsoft (Microsoft Store, ou https://aka.ms/getwinget), puis relancez." `
                      "WinGet is missing to install $Id. Install Microsoft App Installer (Microsoft Store, or https://aka.ms/getwinget), then run setup again.") 10
    }
    $listed = Invoke-Quiet { winget list --id $Id --exact --source winget --accept-source-agreements } | Select-String -SimpleMatch $Id
    if ($listed) { Write-Host "== $Id already installed"; return }
    Write-Host "== Installing $Id"
    # --source winget: on a fresh Windows the msstore source can fail (0x8A15003B)
    # and then winget refuses to choose, even for packages only in winget.
    $wingetArgs = @('install', '--id', $Id, '--exact', '--source', 'winget', '--silent', '--accept-package-agreements', '--accept-source-agreements')
    if ($Override) { $wingetArgs += @('--override', $Override) }
    Invoke-Quiet { & winget @wingetArgs } | Out-Host
    # -1978335189: already installed. 3010, -1978334967 (0x8A150109): installed,
    # restart needed to finish (Visual Studio Build Tools often says so).
    # -1978334966 (0x8A15010A): NOT installed, restart Windows then retry.
    if ($LASTEXITCODE -eq -1978334966) {
        Stop-Setup (T "$Id demande de redémarrer Windows avant de pouvoir s'installer. Redémarrez, puis relancez." `
                      "$Id needs Windows to restart before it can install. Restart, then run setup again.") 12
    }
    if ($LASTEXITCODE -notin @(0, 3010, -1978335189, -1978334967)) {
        Stop-Setup (T "winget n'a pas pu installer $Id (code $LASTEXITCODE). Vérifiez la connexion Internet, puis réessayez." `
                      "winget could not install $Id (exit $LASTEXITCODE). Check the Internet connection, then try again.") 11
    }
    Update-Path
}

function Find-Python {
    foreach ($name in @('py', 'python')) {
        $candidate = Get-Command $name -ErrorAction SilentlyContinue
        if ($candidate) {
            # Windows can expose a Store alias even without Python installed.
            try {
                Invoke-Quiet { & $candidate.Source -c "import sys; sys.exit(sys.version_info < (3, 12))" } | Out-Null
                if ($LASTEXITCODE -eq 0) { return $candidate }
            } catch {}
        }
    }
}

if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Install-Package 'Git.Git' }
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) { Install-Package 'Kitware.CMake' }
if (-not (Get-Command ninja -ErrorAction SilentlyContinue)) { Install-Package 'Ninja-build.Ninja' }
if (-not (Find-Python)) { Install-Package 'Python.Python.3.12' }
# --msvc: Microsoft's compiler instead of Clang. The rest goes to setup.py.
$useMsvc = $args -contains '--msvc'
$setupArgs = @($args | Where-Object { $_ -ne '--msvc' })

# The C++ tools, with Clang (clang-cl and the ClangCL toolset).
$vsComponents = @('Microsoft.VisualStudio.Workload.VCTools',
                  'Microsoft.VisualStudio.Component.VC.Llvm.Clang',
                  'Microsoft.VisualStudio.Component.VC.Llvm.ClangToolset')

$installerDir = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
$vswhere = Join-Path $installerDir 'vswhere.exe'
function Test-VsClang {
    if (-not (Test-Path $vswhere)) { return $false }
    $found = & $vswhere -latest -version '[17,18)' -products * -requires Microsoft.VisualStudio.Component.VC.Llvm.Clang `
        Microsoft.VisualStudio.Component.VC.Llvm.ClangToolset -property installationPath
    return [bool]$found
}

$vsPath = if (Test-Path $vswhere) { & $vswhere -latest -version '[17,18)' -products * -property installationPath } else { $null }
$clangReady = $false
$msvcPath = $null
if ($useMsvc) {
    $msvcPath = if ($vsPath) {
        & $vswhere -latest -version '[17,18)' -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    }
} elseif (Test-VsClang) {
    $clangReady = $true
}
if ($msvcPath -or $clangReady) {
    Write-Host '== Reusing the Visual Studio 2022 C++ tools already installed'
} elseif ($useMsvc -or -not $vsPath) {
    $vsAdd = ($vsComponents | ForEach-Object { "--add $_" }) -join ' '
    Install-Package 'Microsoft.VisualStudio.2022.BuildTools' "--wait --passive --norestart $vsAdd --includeRecommended"
}

if (-not $useMsvc -and -not (Test-VsClang)) {
    # Add Clang to the existing Visual Studio 2022 installation if needed.
    # The Visual Studio Installer asks for administrator permission.
    if ($vsPath) {
        Write-Host "== Adding the C++ and Clang tools to $vsPath (Windows will ask for permission)"
        $modify = @('modify', '--installPath', "`"$vsPath`"", '--passive', '--norestart', '--includeRecommended') +
                  ($vsComponents | ForEach-Object { @('--add', $_) })
        try {
            $p = Start-Process -FilePath (Join-Path $installerDir 'setup.exe') -ArgumentList $modify -Verb RunAs -Wait -PassThru
            if ($p.ExitCode -ne 0 -and $p.ExitCode -ne 3010) {  # 3010: done, restart suggested
                Write-Warning "The Visual Studio Installer finished with exit code $($p.ExitCode)."
            }
        } catch {
            Write-Warning "The Visual Studio Installer did not run: $($_.Exception.Message)"
        }
    }
    if (-not (Test-VsClang)) {
        Stop-Setup ("The Clang tools for Visual Studio 2022 are not installed, and setup builds with Clang.`n" +
            "Add them to Visual Studio 2022 in the Visual Studio Installer: Modify > Individual components > " +
            "'C++ Clang Compiler for Windows' and 'MSBuild support for LLVM (clang-cl) toolset', " +
            "then run setup.cmd again. Or run setup.cmd --msvc to build with Microsoft's compiler.")
    }
}
# setup.py: build with this compiler (and reconfigure a build made with the other).
$env:M2_COMPILER = if ($useMsvc) { 'msvc' } else { 'clang' }

# Pick up the new tools without opening a new terminal.
Update-Path

$python = Find-Python
if (-not $python) { Stop-Setup "Python was installed but is not on PATH yet; close this window and run setup.cmd again." }

# setup.py and the tools it runs print progress on stderr: not errors.
$ErrorActionPreference = 'Continue'
# Through the pipeline so that setup.log gets the build output too.
$env:PYTHONUNBUFFERED = '1'
& $python.Source scripts\setup.py @setupArgs 2>&1 | ForEach-Object { "$_" } | Out-Host
$code = $LASTEXITCODE
if ($code -ne 0) { Stop-Setup "the build stopped (exit $code). The lines above say why." $code }

# With a Revision A ROM, finish the install here, so that setup.cmd alone
# also ends with a working shortcut. An earlier shortcut stays untouched
# until this point.
$rom = @('roms\daytona.zip', 'roms\daytona.7z') | ForEach-Object { Join-Path $PSScriptRoot $_ } |
       Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($rom) {
    $ErrorActionPreference = 'Stop'
    $game = @('build-daytona\Release\daytona.exe', 'build-daytona\daytona.exe') | ForEach-Object { Join-Path $PSScriptRoot $_ } |
            Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $game) { Stop-Setup (T 'Jeu introuvable après la compilation.' 'Game missing after build.') }
    $shortcutPath = Join-Path ([Environment]::GetFolderPath('Desktop')) "Daytona Reborn $daytonaVersion.lnk"
    $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcutPath)
    $shortcut.TargetPath = $game
    $shortcut.Arguments = "--rom `"$rom`""
    $shortcut.WorkingDirectory = $PSScriptRoot
    $shortcut.Save()
    Set-Content -LiteralPath (Join-Path $PSScriptRoot 'install-complete.txt') -Value "$daytonaVersion $game" -Encoding UTF8
    Write-Host (T "== Jeu prêt : raccourci $shortcutPath" "== Game ready: shortcut $shortcutPath")
}
try { Stop-Transcript | Out-Null } catch {}
exit 0
