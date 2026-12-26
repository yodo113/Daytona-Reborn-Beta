param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string]$Rom
)
$ErrorActionPreference = 'Stop'
$gamePath = (Get-Item -LiteralPath $Game).FullName
$romPath = (Get-Item -LiteralPath $Rom).FullName
$protocol = 'HKCU:\Software\Classes\daytona-reborn'
$command = Join-Path $protocol 'shell\open\command'
New-Item -Path $command -Force | Out-Null
Set-Item -LiteralPath $protocol -Value 'URL:Daytona Reborn'
New-ItemProperty -LiteralPath $protocol -Name 'URL Protocol' -Value '' -Force | Out-Null
Set-Item -LiteralPath $command -Value ('"{0}" --open-invitation "{1}" "%1"' -f $gamePath, $romPath)
$app = Join-Path $protocol 'Application'
New-Item -Path $app -Force | Out-Null
New-ItemProperty -LiteralPath $app -Name 'ApplicationName' -Value 'Daytona Reborn' -Force | Out-Null
