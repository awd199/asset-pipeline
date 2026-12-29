#requires -Version 5.1
[CmdletBinding(DefaultParameterSetName='Build')]
param(
    [string] $Bin = 'C:\msys64\mingw64\bin',
    [Parameter(ParameterSetName='Package', Mandatory)][switch] $Package,
    [Parameter(ParameterSetName='Package')][string] $Licenses
)
$ErrorActionPreference = 'Stop'
$Bin = (Resolve-Path -LiteralPath $Bin).Path
if ($Package) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    if (!$Licenses) { $Licenses = Join-Path (Split-Path -Parent $Bin) 'share/licenses' }
    $Licenses = (Resolve-Path -LiteralPath $Licenses).Path
}

$temp = $null
Push-Location -LiteralPath $PSScriptRoot
try {
    node --test tests/geometry.test.cjs tests/off.test.cjs tests/glb.test.cjs tests/cli.test.cjs
    if ($LASTEXITCODE -ne 0) { throw "Tests failed (exit $LASTEXITCODE)." }
    & ./renderer/build-renderer.ps1 -Cxx (Join-Path $Bin 'g++.exe')
    if (!$Package) { return }

    $meta = Get-Content -Raw -Encoding UTF8 -LiteralPath 'package.json' | ConvertFrom-Json
    $name = "asset-pipeline-$($meta.version)-windows-x64"
    $dist = (New-Item -ItemType Directory -Force -Path 'dist').FullName
    $target = Join-Path $dist "$name.zip"
    $temp = Join-Path $dist ([IO.Path]::GetRandomFileName())

    $files = [ordered]@{}
    foreach ($file in @(
        'LICENSE', 'README.md', 'docs/radio.png', 'pipeline.cmd', 'pipeline.cjs', 'bin/preview.exe',
        'src/geometry.js', 'src/glb.js', 'src/limits.js', 'src/off.js',
        'src/project.js', 'src/openscad.js', 'src/render.js',
        'examples/stool.json', 'examples/radio.json', 'examples/robot.json',
        'examples/star.json', 'examples/star.scad'
    )) {
        $files[$file] = Join-Path $PSScriptRoot $file
    }
    foreach ($notice in @(
        'gcc-libs/README', 'gcc-libs/COPYING3', 'gcc-libs/COPYING.RUNTIME', 'gcc-libs/COPYING.LIB',
        'crt/COPYING', 'crt/COPYING.MinGW-w64-runtime.txt', 'crt/COPYING.MinGW-w64.txt',
        'libwinpthread/COPYING', 'zlib/LICENSE'
    )) {
        $files["licenses/$notice"] = Join-Path $Licenses $notice
    }

    # Keep CommonJS resolution when unpacked inside an ES module project.
    $metadata = Join-Path $PSScriptRoot 'bin/package.json'
    $json = $meta | Select-Object name,version,private,engines,license,type | ConvertTo-Json -Compress
    [IO.File]::WriteAllText($metadata, $json + [Environment]::NewLine)
    $files['package.json'] = $metadata
    $zip = [IO.Compression.ZipFile]::Open($temp, 'Create')
    try {
        foreach ($file in $files.GetEnumerator()) {
            $item = $zip.CreateEntry("$name/$($file.Key)", [IO.Compression.CompressionLevel]::Optimal)
            $item.LastWriteTime = [DateTimeOffset]::new(1980,1,1,0,0,0,[TimeSpan]::Zero)
            $source = [IO.File]::OpenRead($file.Value)
            try {
                $output = $item.Open()
                try { $source.CopyTo($output) } finally { $output.Dispose() }
            } finally { $source.Dispose() }
        }
    } finally { $zip.Dispose() }
    if ([IO.File]::Exists($target)) {
        [IO.File]::Replace($temp, $target, [NullString]::Value)
    } else {
        [IO.File]::Move($temp, $target)
    }
    Write-Output $target
} finally {
    if ($temp -and [IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
    Pop-Location
}
