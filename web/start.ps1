#!/usr/bin/env pwsh
<#
.SYNOPSIS
    One-command offline launcher for MarkerFlow Studio (http://localhost:8000)
#>
param(
    [int]$Port = 8000,
    [switch]$RebuildFrontend
)

$ErrorActionPreference = "Stop"
$WebDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = Split-Path -Parent $WebDir
$FrontendDir = Join-Path $WebDir "frontend"
$DistDir = Join-Path $FrontendDir "dist"

function Resolve-PythonExe {
    $candidates = @()
    $venvPy = Join-Path $WebDir ".venv\Scripts\python.exe"
    if (Test-Path $venvPy) { $candidates += $venvPy }

    # Real Python installations in LocalAppData / Program Files (avoids WindowsApps Store stub)
    $localPythons = Get-ChildItem -Path "$env:LOCALAPPDATA\Programs\Python\Python3*\python.exe" -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -ExpandProperty FullName
    if ($localPythons) { $candidates += $localPythons }

    foreach ($cmd in @("python", "python3", "py")) {
        $found = Get-Command $cmd -ErrorAction SilentlyContinue
        if ($found -and $found.Source -notlike "*WindowsApps*") {
            $candidates += $found.Source
        }
    }

    foreach ($exe in $candidates) {
        try {
            $ver = & $exe --version 2>&1
            if ($LASTEXITCODE -eq 0 -and $ver -match "Python 3\.") {
                return $exe
            }
        } catch {}
    }
    throw "Python 3.10+ not found. Please install Python 3 and run: pip install -r web/backend/requirements.txt"
}

$PythonExe = Resolve-PythonExe
Write-Host "[MarkerFlow Studio] Using Python: $PythonExe" -ForegroundColor Cyan

# Check backend dependencies
& $PythonExe -c "import fastapi, uvicorn, numpy" 2>$null
if ($LASTEXITCODE -ne 0) {
    Write-Host "[MarkerFlow Studio] Installing backend dependencies..." -ForegroundColor Yellow
    & $PythonExe -m pip install -r (Join-Path $WebDir "backend\requirements.txt")
}

# Build frontend dist if missing or explicitly requested
if ($RebuildFrontend -or -not (Test-Path (Join-Path $DistDir "index.html"))) {
    Write-Host "[MarkerFlow Studio] Building offline frontend bundle..." -ForegroundColor Yellow
    Push-Location $FrontendDir
    try {
        if (-not (Test-Path "node_modules")) {
            npm install
        }
        npm run build
    } finally {
        Pop-Location
    }
}

$env:PORT = "$Port"
Write-Host "[MarkerFlow Studio] Starting 100% offline server at http://localhost:$Port" -ForegroundColor Green
Write-Host "                    Press Ctrl+C to stop." -ForegroundColor DarkGray

Push-Location $RepoRoot
try {
    & $PythonExe (Join-Path $WebDir "backend\main.py")
} finally {
    Pop-Location
}
