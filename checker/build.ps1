# Direct g++ C++20 build script for Windows (MSYS2 UCRT64 / MinGW-w64)
# Produces: <repo_root>\build\checker_bin.exe

$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$repoRoot  = Split-Path -Parent $scriptDir
$buildDir  = Join-Path $repoRoot "build"
$outBin    = Join-Path $buildDir "checker_bin.exe"
$srcMain   = Join-Path $scriptDir "cpp\main.cpp"
$incDir    = Join-Path $scriptDir "cpp"

New-Item -ItemType Directory -Force -Path $buildDir | Out-Null

$gpp = Get-Command g++ -ErrorAction SilentlyContinue
if (-not $gpp) {
    if (Test-Path "C:\msys64\ucrt64\bin\g++.exe") {
        $gppPath = "C:\msys64\ucrt64\bin\g++.exe"
    } else {
        throw "g++ not found on PATH or at C:\msys64\ucrt64\bin\g++.exe"
    }
} else {
    $gppPath = $gpp.Source
}

Write-Host "Building $outBin with $gppPath ..."
& $gppPath -O3 -std=c++20 -Wall -Wextra -Wpedantic -static -I "$incDir" "$srcMain" -o "$outBin"
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
Write-Host "Built successfully: $outBin"
