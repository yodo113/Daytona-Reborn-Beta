# One-step setup for Windows 10/11: installs the build prerequisites with
# winget, then fetches the pinned dependencies and builds (scripts/setup.py).
#
#   setup.cmd [--msvc] [--full] [--test-extras] [--with-mame]   (double-click works too)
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

$daytonaVersion = if ($env:DAYTONA_VERSION) { $env:DAYTONA_VERSION } else { '0.18.3' }
try { $Host.UI.RawUI.WindowTitle = "Daytona Reborn $daytonaVersion" } catch { }
$french = (Get-UICulture).TwoLetterISOLanguageName -eq 'fr'
function T([string]$Fr, [string]$En) { if ($french) { $Fr } else { $En } }

# This installer builds the user's copy but never starts a race.
Write-Host (T '== Installation : vérification des prérequis Windows' '== Installation: checking Windows prerequisites')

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

# Step shown by the installer window (scripts/setup_progress.py has the format)
function Set-Step([string]$Step, [int]$Done = 0, [int]$Total = 0) {
    if ($env:DAYTONA_PROGRESS -ne '1') { return }
    try { [IO.File]::WriteAllText((Join-Path $PSScriptRoot 'setup-progress.txt'), "$Step;$Done;$Total`n") } catch {}
}

# Tools installed by winget become visible without opening a new terminal.
function Update-Path {
    $env:Path = (@($env:Path) + [Environment]::GetEnvironmentVariable('Path', 'Machine') +
                 [Environment]::GetEnvironmentVariable('Path', 'User') | Where-Object { $_ }) -join ';'
}

# A long step (Visual Studio Build Tools: several GB, 20 minutes to hours):
# without a word for that long, players think setup froze and close it. A
# line every minute says it still runs; its output goes to setup.log after.
# With -VsStall, give up (-2) once neither the Visual Studio Installer logs
# nor the Windows SDK sub-installer logs have moved for $vsStallMinutes: a
# stuck resume used to wait here forever.
function Wait-Long([System.Diagnostics.Process]$Process, [string]$Label, [switch]$VsStall) {
    $null = $Process.Handle # else ExitCode can stay empty (Start-Process)
    $start = Get-Date
    while (-not $Process.WaitForExit(60000)) {
        $min = [int]((Get-Date) - $start).TotalMinutes
        if ($VsStall -and (Test-VsStalled $start)) {
            Write-Warning (T "${Label} ne progresse plus depuis $vsStallMinutes min : arrêt." "${Label} made no progress for $vsStallMinutes min: stopping it.")
            return -2
        }
        Write-Host (T "   ... ${Label} : toujours en cours ($min min). Ne fermez pas cette fenêtre." `
                      "   ... ${Label}: still running ($min min). Do not close this window.")
    }
    $Process.WaitForExit()
    return $Process.ExitCode
}

function Install-Package([string]$Id, [string]$Override = '', [switch]$Long) {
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
    if ($Long) {
        $out = Join-Path $env:TEMP "daytona-winget-$PID.txt"
        $quoted = $wingetArgs | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } }
        $p = Start-Process -FilePath (Get-Command winget).Source -ArgumentList $quoted -NoNewWindow -PassThru `
                           -RedirectStandardOutput $out
        $LASTEXITCODE = Wait-Long $p $Id -VsStall
        if ($LASTEXITCODE -eq -2) { $p | Stop-Process -Force -ErrorAction SilentlyContinue; Stop-VsInstaller }
        Get-Content -LiteralPath $out -ErrorAction SilentlyContinue | Where-Object { $_ -match '\w' } | Out-Host
        Remove-Item -LiteralPath $out -ErrorAction SilentlyContinue
    } else {
        Invoke-Quiet { & winget @wingetArgs } | Out-Host
    }
    # -1978335189: already installed. 3010, -1978334967 (0x8A150109): installed,
    # restart needed to finish (Visual Studio Build Tools often says so).
    # -1978334966 (0x8A15010A): NOT installed, restart Windows then retry.
    if ($LASTEXITCODE -eq -1978334966) {
        Stop-Setup (T "$Id demande de redémarrer Windows avant de pouvoir s'installer. Redémarrez, puis relancez." `
                      "$Id needs Windows to restart before it can install. Restart, then run setup again.") 12
    }
    if ($LASTEXITCODE -notin @(0, 3010, -1978335189, -1978334967)) {
        # a long install cut short: the caller may resume it
        if ($Long) { throw "winget could not install $Id (exit $LASTEXITCODE)" }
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

Set-Step 'tools' 0 4
if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Install-Package 'Git.Git' }
Set-Step 'tools' 1 4
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) { Install-Package 'Kitware.CMake' }
Set-Step 'tools' 2 4
if (-not (Get-Command ninja -ErrorAction SilentlyContinue)) { Install-Package 'Ninja-build.Ninja' }
Set-Step 'tools' 3 4
if (-not (Find-Python)) { Install-Package 'Python.Python.3.12' }
# --msvc: Microsoft's compiler instead of Clang. The rest goes to setup.py.
$useMsvc = $args -contains '--msvc'
$setupArgs = @($args | Where-Object { $_ -notin @('--msvc', '--full') })
# A player's install builds the game only. --full (or any other option) also
# builds the check tools and runs the tests, as without a ROM set.
if ($setupArgs.Count -eq 0 -and $args -notcontains '--full') { $setupArgs = @('--game-only') }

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

# A Build Tools install cut short (window closed, Internet lost, error 1603)
# leaves an incomplete instance: vswhere -latest no longer lists it, winget
# tries a new install on top and fails again. The installer resumes it.
function Get-PartialBuildTools {
    if (-not (Test-Path $vswhere)) { return $null }
    $json = Invoke-Quiet { & $vswhere -all -prerelease -version '[17,18)' -products * -format json } | Out-String
    # Windows PowerShell 5.1: ConvertFrom-Json gives the whole array as one
    # item through a pipeline, so walk it here
    try { $all = ConvertFrom-Json $json } catch { return $null }
    foreach ($i in @($all)) { if ($i.installationPath -and -not $i.isComplete) { return $i } }
    return $null
}
# The Visual Studio Installer can update itself and carry on in a new
# process: the one started here may end first. Wait for all of them.
# No log written for this long = stuck (a slow download still writes its log).
# The Windows SDK sub-installer keeps writing under %TEMP%\windowssdk while
# the parent dd_*.log in TEMP stays quiet. That quiet parent is not a stall.
$vsStallMinutes = 30
function Get-VsBusy {
    Get-Process vs_installer, vs_installershell, vs_setup_bootstrapper, vs_BuildTools*, setup -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -ne 'setup' -or -not $_.Path -or $_.Path -like "$installerDir*" }
}
# Newest write among the Visual Studio Installer logs (dd_*.log in TEMP)
# and the Windows SDK sub-installer logs (dd_*.log in %TEMP%\windowssdk).
function Get-VsLogTime {
    $newest = [datetime]::MinValue
    foreach ($dir in @($env:TEMP, (Join-Path $env:TEMP 'windowssdk'))) {
        if (-not $dir -or -not (Test-Path -LiteralPath $dir)) { continue }
        $found = Get-ChildItem -LiteralPath $dir -Filter 'dd_*.log' -File -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if ($found -and $found.LastWriteTime -gt $newest) { $newest = $found.LastWriteTime }
    }
    return $newest
}
function Test-VsStalled([datetime]$Since) {
    $last = Get-VsLogTime
    if ($last -lt $Since) { $last = $Since }
    return ((Get-Date) - $last).TotalMinutes -ge $vsStallMinutes
}
# Stop a stuck Visual Studio Installer, elevated if needed (it runs as admin)
# What a stopped Visual Studio Installer leaves behind: the Windows SDK
# installer and the msiexec it started. They keep Windows Installer busy,
# so a repair right after fails with 1618. The msiexec service itself
# (started by services.exe) is left alone.
function Get-MsiLeftovers {
    $svc = @(Get-CimInstance Win32_Process -Filter "Name='services.exe'" -ErrorAction SilentlyContinue | ForEach-Object ProcessId)
    $ids = @(Get-CimInstance Win32_Process -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -like 'winsdksetup*' -or $_.Name -like 'winsdkinstaller*' -or
                       ($_.Name -eq 'msiexec.exe' -and $svc -notcontains $_.ParentProcessId) } |
        ForEach-Object ProcessId)
    if ($ids) { Get-Process -Id $ids -ErrorAction SilentlyContinue }
}
function Get-VsLeftovers { @(Get-VsBusy) + @(Get-MsiLeftovers) }
# Windows Installer is free when nobody holds its execution mutex
function Wait-MsiFree([int]$MaxMinutes = 10) {
    $start = Get-Date
    $tick = 0
    while ($true) {
        $m = $null
        if (-not [System.Threading.Mutex]::TryOpenExisting('Global\_MSIExecute', [ref]$m)) { return $true }
        $m.Dispose()
        $min = [int]((Get-Date) - $start).TotalMinutes
        if ($min -ge $MaxMinutes) {
            Write-Warning (T "Windows Installer est toujours occupé après $min min." "Windows Installer is still busy after $min min.")
            return $false
        }
        Start-Sleep 10
        if ((++$tick % 6) -eq 0) {
            Write-Host (T "   ... Windows Installer : annulation en cours ($min min)" "   ... Windows Installer: cancelling ($min min)")
        }
    }
}
function Stop-VsInstaller {
    Write-Host (T "== Arrêt du Visual Studio Installer bloqué" "== Stopping the stuck Visual Studio Installer")
    $busy = @(Get-VsLeftovers)
    if ($busy) {
        $busy | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep 5
        $busy = @(Get-VsLeftovers)
    }
    if ($busy) {
        $ids = ($busy | ForEach-Object { "/PID $($_.Id)" }) -join ' '
        try {
            Start-Process taskkill.exe -ArgumentList "/F /T $ids" -Verb RunAs -WindowStyle Hidden -Wait -ErrorAction Stop
        } catch {
            Write-Warning "Could not stop the Visual Studio Installer: $($_.Exception.Message)"
        }
        Start-Sleep 5
    }
    $null = Wait-MsiFree
}
# Returns $true when the installer is done, $false when it was stuck and stopped
function Wait-Installer {
    $start = Get-Date
    $tick = 0
    while ($true) {
        if (-not (Get-VsBusy)) { return $true }
        $min = [int]((Get-Date) - $start).TotalMinutes
        if ($min -ge 240 -or (Test-VsStalled $start)) {
            Write-Warning (T "Visual Studio Installer ne progresse plus ($min min)." "Visual Studio Installer made no progress ($min min).")
            Stop-VsInstaller
            return $false
        }
        Start-Sleep 30
        if ((++$tick % 2) -eq 0) {
            Write-Host (T "   ... Visual Studio Installer : toujours en cours ($min min). Ne fermez pas cette fenêtre." `
                          "   ... Visual Studio Installer: still running ($min min). Do not close this window.")
        }
    }
}
# 0 done; 3010, 1641, 862968: done, restart suggested
$vsDone = @(0, 3010, 1641, 862968)
function Invoke-VsInstaller([string]$Verb, [string]$Path) {
    $vsArgs = @($Verb, '--installPath', "`"$Path`"", '--passive', '--norestart')
    $code = -1
    $null = Wait-MsiFree
    try {
        $p = Start-Process -FilePath (Join-Path $installerDir 'setup.exe') -ArgumentList $vsArgs -Verb RunAs -PassThru
        $code = Wait-Long $p 'Visual Studio Build Tools' -VsStall
        if ($code -eq -2) { Stop-VsInstaller }
    } catch {
        Write-Warning "The Visual Studio Installer did not run: $($_.Exception.Message)"
    }
    if (-not (Wait-Installer) -and $code -in $vsDone) { $code = -2 }
    Write-Host "== Visual Studio Installer $Verb : exit $code"
    return $code
}
# Resume, then repair if that fails; the last code when both fail, else 0
function Resume-BuildTools($Instance) {
    $path = $Instance.installationPath
    Write-Host (T "== Reprise de l'installation de Visual Studio interrompue : $path" "== Resuming the interrupted Visual Studio install: $path")
    $code = Invoke-VsInstaller 'resume' $path
    if ($code -in $vsDone -and -not (Get-PartialBuildTools)) { return 0 }
    if ($code -eq -1) { return -1 } # permission refused: repair would ask the same
    Write-Host (T "== La reprise n'a pas suffi : réparation de Visual Studio Build Tools" "== Resume was not enough: repairing Visual Studio Build Tools")
    $code = Invoke-VsInstaller 'repair' $path
    if ($code -in $vsDone -and -not (Get-PartialBuildTools)) { return 0 }
    if ($code -in $vsDone) { $code = 1 }
    return $code
}
# An install cut short can leave Windows Installer held until Windows
# restarts (seen 06/12/2026: sandbox stuck, Hyper-V VM fine after a restart).
# Relaunch setup.cmd once at the next sign-in, then ask for the restart (12).
function Stop-ForRestart([string]$Why) {
    try {
        $cmd = Join-Path $PSScriptRoot 'setup.cmd'
        New-ItemProperty -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\RunOnce' -Name 'DaytonaRebornSetup' `
            -Value "cmd.exe /c `"`"$cmd`"`"" -PropertyType String -Force | Out-Null
        $next = T " Après le redémarrage, l'installation reprendra toute seule." " After the restart, the install resumes by itself."
    } catch { $next = T " Puis relancez setup.cmd." " Then run setup.cmd again." }
    Stop-Setup ($Why + (T " Redémarrez Windows." " Restart Windows.") + $next) 12
}
# Before a resume: leftovers of the cut install still holding Windows Installer
function Assert-MsiFree {
    if (Get-VsBusy) { return }
    if (Wait-MsiFree 3) { return }
    Stop-ForRestart (T "Une installation interrompue bloque encore Windows Installer." "An interrupted install still holds Windows Installer.")
}
function Stop-BuildTools([int]$Code) {
    if ($Code -eq -1) {
        Stop-Setup (T "Visual Studio Installer n'a pas obtenu l'autorisation de Windows. Relancez setup.cmd et acceptez la demande d'autorisation : l'installation reprendra où elle s'est arrêtée." `
                      "Visual Studio Installer did not get Windows' permission. Run setup.cmd again and accept the permission prompt: the install picks up where it stopped.") 11
    }
    if ($Code -eq -2) {
        Stop-ForRestart (T "Visual Studio Installer est resté bloqué sans progresser, même après une réparation ; il a été arrêté." `
                           "Visual Studio Installer got stuck with no progress, even after a repair; it was stopped.")
    }
    if ($Code -in @(1001, 1618)) {
        Stop-ForRestart (T "Une autre installation occupe Windows Installer." "Another installation holds Windows Installer.")
    }
    Stop-Setup (T "Visual Studio Build Tools n'a pas pu reprendre ni se réparer (code $Code). Ouvrez « Visual Studio Installer », choisissez Réparer (ou Désinstaller) sur Build Tools 2022, puis relancez setup.cmd." `
                  "Visual Studio Build Tools could neither resume nor repair (exit $Code). Open 'Visual Studio Installer', choose Repair (or Uninstall) on Build Tools 2022, then run setup.cmd again.") 11
}

Set-Step 'vs'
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
    Write-Host ''
    Write-Host (T "== Visual Studio Build Tools : étape longue (plusieurs Go, de 20 minutes à plus d'une heure, davantage sur un PC lent). Ne fermez pas cette fenêtre : la progression détaillée est dans la fenêtre « Visual Studio Installer »." `
                  "== Visual Studio Build Tools: a long step (several GB, 20 minutes to over an hour, more on a slow PC). Do not close this window: detailed progress shows in the 'Visual Studio Installer' window.") -ForegroundColor Yellow
    Write-Host ''
    $partial = Get-PartialBuildTools
    if ($partial) {
        Assert-MsiFree
        $code = Resume-BuildTools $partial
        if ($code -ne 0) { Stop-BuildTools $code }
    } else {
        try {
            Install-Package 'Microsoft.VisualStudio.2022.BuildTools' "--wait --passive --norestart $vsAdd --includeRecommended" -Long
            if (-not (Wait-Installer)) { throw 'Visual Studio Installer stuck' }
        } catch {
            $failure = $_.Exception.Message
            Wait-Installer # a cancelled install may still be rolling back
            # Cut short during this run: resume once before giving up
            $partial = Get-PartialBuildTools
            if (-not $partial) {
                Stop-Setup (T "winget n'a pas pu installer Visual Studio Build Tools ($failure). Vérifiez la connexion Internet, puis relancez setup.cmd." `
                              "winget could not install Visual Studio Build Tools ($failure). Check the Internet connection, then run setup.cmd again.") 11
            }
            Assert-MsiFree
            $code = Resume-BuildTools $partial
            if ($code -ne 0) { Stop-BuildTools $code }
        }
    }
    # Resumed or installed: the tools are there now
    $vsPath = if (Test-Path $vswhere) { & $vswhere -latest -version '[17,18)' -products * -property installationPath } else { $null }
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
# Keep the phase and first diagnostic for the dialog after the console closes.
$phase = T 'Préparation des dépendances' 'Dependency setup'
$diagnostic = ''
& $python.Source scripts\setup.py @setupArgs 2>&1 | ForEach-Object {
    $line = "$_"
    if ($line -like '== Configuring*') {
        $phase = T 'Configuration et compilation' 'Configuration and build'
    } elseif ($line -like '== Recompiling *') {
        $phase = T 'Compilation du jeu' 'Game build'
    } elseif ($line -eq '== Running the tests') {
        $phase = T 'Tests après compilation' 'Post-build tests'
    }
    # The patcher also writes non-fatal 'setup: warning:' lines to stderr.
    if ($line -match '^\s*== ') { $diagnostic = '' }
    if (!$diagnostic -and $line -notmatch '^\s*(setup|m2import):\s*warning:' -and
        $line -match '\b(fatal\s+error|CMake Error|error\s+[A-Z]+\d+|erreur\s+[A-Z]+\d+)\b|^\s*(setup|m2import):|\berror\s*:|\*\*\*Failed') {
        $diagnostic = $line.Trim()
        # An older compiler can print escaped ANSI bytes inside a UTF-8 path.
        # The transcript keeps the raw line. Avoid a garbled path in the dialog.
        if ($line -match "(cmake_pch\.hxx\(\d+,\d+\)):\s*fatal\s+error\s*:\s*cannot open file '[^']*<[0-9a-f]{2}>[^']*[/\\]([^/\\']+)'") {
            $diagnostic = T "$($Matches[1]) : chemin illisible pour $($Matches[2]). Vérifiez les caractères du chemin." "$($Matches[1]): unreadable path to $($Matches[2]). Check the path encoding."
        }
        if ($diagnostic.Length -gt 480) { $diagnostic = $diagnostic.Substring(0, 477) + '...' }
    }
    $line
} | Out-Host
$code = $LASTEXITCODE
if ($code -eq 11) { Stop-Setup (T "Téléchargement interrompu après trois tentatives. Vérifiez la connexion et réessayez. Les composants déjà récupérés seront réutilisés." "Download interrupted after three attempts. Check your connection and retry. Completed downloads will be reused.") 11 }
if ($code -eq 13) { Stop-Setup (T "Import Dreamcast interrompu. Relancez l'installateur pour choisir un autre disque ou les trois circuits d'origine." "Dreamcast import stopped. Run setup again to choose another disc or the three original tracks.") 13 }
if ($code -ne 0) {
    $why = T "Échec de l'étape « $phase ». Consultez setup.log pour le détail." "$phase stopped. See setup.log for details."
    if ($diagnostic) { $why += [Environment]::NewLine + $diagnostic }
    Stop-Setup $why $code
}

Set-Step 'finish'
# With a Revision A ROM, finish the install here, so that setup.cmd alone
# also ends with a working shortcut. An earlier shortcut stays untouched
# until this point.
$rom = @('roms\daytona.zip', 'roms\daytona.7z') | ForEach-Object { Join-Path $PSScriptRoot $_ } |
       Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($rom) {
    $ErrorActionPreference = 'Stop'
    Write-Host (T '== Installation : vérification du jeu et création du raccourci' '== Installation: checking the game and creating the shortcut')
    $game = @('build-daytona\Release\daytona.exe', 'build-daytona\daytona.exe') | ForEach-Object { Join-Path $PSScriptRoot $_ } |
            Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $game) { Stop-Setup (T 'Jeu introuvable après la compilation.' 'Game missing after build.') }
    $gameDir = Split-Path -Parent $game
    if (-not (Test-Path -LiteralPath (Join-Path $gameDir 'lang\de.po') -PathType Leaf)) {
        Stop-Setup (T 'Fichiers de langue incomplets.' 'Language files are incomplete.')
    }
    if (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'roms\dreamcast-source.txt')) {
        foreach ($id in 3..7) {
            foreach ($region in 'program','main_data','copro_data','polygons','textures') {
                if (-not (Test-Path -LiteralPath (Join-Path $gameDir "courses\cs$id\$region.bin") -PathType Leaf)) {
                    Stop-Setup (T 'Import des circuits incomplet.' 'Course import is incomplete.') 13
                }
            }
        }
    }
    $shortcutPath = Join-Path ([Environment]::GetFolderPath('Desktop')) "Daytona Reborn $daytonaVersion.lnk"
    $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcutPath)
    $shortcut.TargetPath = $game
    $shortcut.Arguments = "--direct-solo --rom `"$rom`""
    $shortcut.WorkingDirectory = $PSScriptRoot
    $shortcut.Save()
    # Register the browser invitation for the current Windows user.
    & (Join-Path $PSScriptRoot 'scripts\register-race-invitations.ps1') -Game $game -Rom $rom
    Set-Content -LiteralPath (Join-Path $PSScriptRoot 'install-complete.txt') -Value "$daytonaVersion $game" -Encoding UTF8
    Remove-ItemProperty -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\RunOnce' -Name 'DaytonaRebornSetup' -ErrorAction SilentlyContinue
    Write-Host (T "== Installation terminée. Pour lancer le jeu, ouvrez le raccourci $shortcutPath" "== Installation complete. To start the game, open the shortcut $shortcutPath")
}
try { Stop-Transcript | Out-Null } catch {}
exit 0
