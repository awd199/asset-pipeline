#requires -Version 5.1
[CmdletBinding()]
param([string] $Cxx = 'g++.exe')
$ErrorActionPreference = 'Stop'

$gcc = Get-Command -Name $Cxx -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
if (!$gcc -and $Cxx -eq 'g++.exe') {
    $gcc = Get-Command 'C:\msys64\mingw64\bin\g++.exe' -CommandType Application -ErrorAction SilentlyContinue
}
if (!$gcc) { throw 'Install MinGW-w64 with g++, OpenMP and zlib or pass the compiler path with -Cxx.' }

$root = Split-Path -Parent $PSScriptRoot
$destination = Join-Path $root 'bin'
$null = New-Item -ItemType Directory -Force -Path $destination
$executable = Join-Path $destination 'preview.exe'
$previous = $env:PATH
try {
    $env:PATH = (Split-Path -Parent $gcc.Source) + ';' + $env:PATH
    $target = & $gcc.Source -dumpmachine
    if ($LASTEXITCODE -ne 0) { throw "Cannot query the compiler target (exit $LASTEXITCODE)." }
    if ($target -ne 'x86_64-w64-mingw32') { throw "Expected a Windows x64 compiler ($target)." }
    & $gcc.Source -std=c++20 -O3 -Wall -Wextra -static -fopenmp -municode -s '-Wl,--no-insert-timestamp' `
        "-ffile-prefix-map=$root=." (Join-Path $PSScriptRoot 'main.cpp') -o $executable -lz
    if ($LASTEXITCODE -ne 0) { throw "Renderer build failed (exit $LASTEXITCODE)." }
    Write-Output $executable
} finally {
    $env:PATH = $previous
}
