$ErrorActionPreference = 'Stop'
$net = Join-Path $env:windir 'Microsoft.NET\Framework64\v4.0.30319'
$refs = @('System.dll','System.Core.dll','System.IO.Compression.dll','System.Management.dll','System.Windows.Forms.dll','System.Drawing.dll','System.Xaml.dll','System.Web.Extensions.dll','WPF\WindowsBase.dll','WPF\PresentationCore.dll','WPF\PresentationFramework.dll') | ForEach-Object { '/r:'+(Join-Path $net $_) }
Push-Location -LiteralPath $PSScriptRoot
try {
    $sources = @('Core.cs','Hdr.cs','DriverDv.cs','Diagnostic.cs','International.cs','Menu.cs','FixUI.cs')
    & "$net\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ /utf8output /codepage:65001 /resource:tools.sha256 /resource:locales.txt /resource:drivers.tsv /win32icon:Support.ico /out:Daytona-Assistance.exe @refs @sources
    if ($LASTEXITCODE -ne 0) { throw "Support build failed ($LASTEXITCODE)" }
} finally { Pop-Location }
