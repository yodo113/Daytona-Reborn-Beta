# Windows URL handler installed by setup.ps1. Only a race invitation is accepted.
if ($args.Count -ne 1 -or $args[0] -cnotmatch '\Adaytona-reborn://room/[a-f0-9]{96}/?\z') { exit 2 }
$invite = $args[0].TrimEnd('/')
$root = Split-Path $PSScriptRoot -Parent
$game = @('build-daytona\Release\daytona.exe', 'build-daytona\daytona.exe') |
    ForEach-Object { Join-Path $root $_ } | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
$rom = @('roms\daytona.zip', 'roms\daytona.7z') |
    ForEach-Object { Join-Path $root $_ } | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
if (!$game -or !$rom) { exit 3 }
Start-Process -FilePath $game -WorkingDirectory $root -ArgumentList @('--rom', ('"{0}"' -f $rom), $invite)
