param([Parameter(Mandatory=$true)][string]$OutputFile, [switch]$Update, [string]$SourceTree = 'HEAD')
$ErrorActionPreference='Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$output = [IO.Path]::GetFullPath($OutputFile)
$stage = [IO.Directory]::CreateDirectory((Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString()))).FullName
try {
    $source = Join-Path $stage 'source.zip'
    & git -c core.autocrlf=false -C $repo archive --format=zip "--output=$source" $SourceTree
    if ($LASTEXITCODE) {throw 'git archive failed'}
    $csc = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [IO.Compression.ZipFile]::OpenRead($source)
    try {
        [IO.Compression.ZipFileExtensions]::ExtractToFile($zip.GetEntry('tools/windows-installer/Installer.cs'), (Join-Path $stage 'Installer.cs'))
        [IO.Compression.ZipFileExtensions]::ExtractToFile($zip.GetEntry('tools/windows-installer/SetupWindow.cs'), (Join-Path $stage 'SetupWindow.cs'))
        [IO.Compression.ZipFileExtensions]::ExtractToFile($zip.GetEntry('tools/windows-installer/ReleaseVersion.cs'), (Join-Path $stage 'ReleaseVersion.cs'))
        [IO.Compression.ZipFileExtensions]::ExtractToFile($zip.GetEntry('assets/windows/rua.ico'), (Join-Path $stage 'rua.ico'))
    }
    finally { $zip.Dispose() }
    $defines = @()
    if ($Update) { $defines += '/define:UPDATE_EXISTING' }
    & $csc @defines /nologo /utf8output /platform:x64 /target:winexe "/win32icon:$stage/rua.ico" /optimize+ /debug- /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /reference:System.IO.Compression.dll /reference:System.IO.Compression.FileSystem.dll /reference:Microsoft.CSharp.dll "/resource:$source,source.zip" "/resource:$stage/rua.ico,rua.ico" "/out:$output" (Join-Path $stage 'Installer.cs') (Join-Path $stage 'SetupWindow.cs') (Join-Path $stage 'ReleaseVersion.cs')
    if ($LASTEXITCODE) {throw 'C# compilation failed'}
} finally {
    foreach ($name in 'source.zip','Installer.cs','SetupWindow.cs','ReleaseVersion.cs','rua.ico') {
        $file = Join-Path $stage $name
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
    [IO.Directory]::Delete($stage)
}
