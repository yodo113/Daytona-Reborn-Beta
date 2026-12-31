param([Parameter(Mandatory=$true)][string]$OutputFile, [switch]$Update, [string]$SourceTree = 'HEAD', [string]$AssistanceTools)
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
    Add-Type -AssemblyName System.IO.Compression
    # Optional support tools. Read the exact allow-list from the selected
    # source archive. Never collect an entire developer directory.
    if ($AssistanceTools) {
        $zip = [IO.Compression.ZipFile]::Open($source, [IO.Compression.ZipArchiveMode]::Update)
        try {
            $reader = New-Object IO.StreamReader($zip.GetEntry('tools/windows-assistance/tools.sha256').Open())
            try { $entries = $reader.ReadToEnd() -split '\r?\n' } finally { $reader.Dispose() }
            foreach ($line in $entries) {
                if (!$line) { continue }
                $file, $expected = $line.Split('|')
                if ($file -notmatch '^(Daytona-DV\.exe|(Probe|D3d12info)\\(D3D12\\)?[\w.-]+\.(exe|dll|config|txt))$' -or $expected -notmatch '^[0-9A-F]{64}$') { throw 'Invalid support manifest' }
                # The vendor's complete D3d12info bundle is opt-in after setup.
                if ($file.StartsWith('D3d12info\')) { continue }
                $path = Join-Path $AssistanceTools $file
                $bytes = [IO.File]::ReadAllBytes($path)
                $sha = [Security.Cryptography.SHA256]::Create()
                try { $hash = [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-','') } finally { $sha.Dispose() }
                if ($hash -ne $expected) { throw "Support tool mismatch: $file" }
                $entry = $zip.CreateEntry('tools/windows-assistance/' + $file.Replace('\','/'))
                $outStream = $entry.Open()
                try { $outStream.Write($bytes,0,$bytes.Length) } finally { $outStream.Dispose() }
            }
        } finally { $zip.Dispose() }
    }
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
