param(
    [switch]$UseCMake,
    [switch]$Tests
)

$ErrorActionPreference = "Stop"

$CoreDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = Split-Path -Parent $CoreDir
$BuildDir = Join-Path $RepoRoot "build"
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

$sw = [System.Diagnostics.Stopwatch]::StartNew()

if ($UseCMake) {
    $CmakeDir = Join-Path $BuildDir "cmake_obj"
    cmake -S $CoreDir -B $CmakeDir -G "Ninja" -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    cmake --build $CmakeDir --target solver
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    if ($Tests) {
        cmake --build $CmakeDir --target test_core
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
} else {
    $Inc = Join-Path $CoreDir "include"
    $Sources = @(
        "src/core/json_io.cpp",
        "src/geometry/polygon.cpp",
        "src/geometry/decomposition.cpp",
        "src/geometry/piece.cpp",
        "src/geometry/collision.cpp",
        "src/geometry/verifier.cpp",
        "src/strategies/constructive.cpp",
        "src/strategies/block_tiling.cpp",
        "src/strategies/gls_optimizer.cpp",
        "src/strategies/solver_engine.cpp"
    ) | ForEach-Object { Join-Path $CoreDir $_ }

    $MainSrc = Join-Path $CoreDir "src/main.cpp"
    $SolverOut = Join-Path $BuildDir "solver.exe"

    $Flags = @("-O3", "-std=c++20", "-fopenmp", "-Wall", "-Wextra", "-I$Inc")
    $LinkFlags = @("-static")
    Write-Host "[build.ps1] Compiling $SolverOut ..."
    & g++ @Flags @Sources $MainSrc @LinkFlags -o $SolverOut
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if ($Tests) {
        $TestSrc = Join-Path $CoreDir "tests/test_core.cpp"
        $TestOut = Join-Path $BuildDir "test_core.exe"
        Write-Host "[build.ps1] Compiling $TestOut ..."
        & g++ @Flags @Sources $TestSrc @LinkFlags -o $TestOut
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
}

$sw.Stop()
Write-Host ("[build.ps1] Build succeeded in {0:F2}s -> {1}" -f $sw.Elapsed.TotalSeconds, (Join-Path $BuildDir "solver.exe"))
