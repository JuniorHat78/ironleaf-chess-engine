param(
    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
$repoRoot = $PSScriptRoot
$buildDir = Join-Path $repoRoot "build"
$output = Join-Path $buildDir "ironleaf.exe"

New-Item -ItemType Directory -Force -Path $buildDir | Out-Null

$common = @(
    "-std=c++20",
    "-Wall",
    "-Wextra",
    "-Wpedantic",
    "-pthread",
    "-Isrc"
)

if ($Configuration -eq "Release") {
    $flags = $common + @("-O3", "-DNDEBUG", "-march=native", "-flto")
} else {
    $flags = $common + @("-O0", "-g3")
}

$sources = @("src/chess.cpp", "src/engine.cpp", "src/main.cpp")
& g++ @flags @sources "-o" $output
if ($LASTEXITCODE -ne 0) { throw "Compilation failed with exit code $LASTEXITCODE" }

Write-Host "Built $output ($Configuration)"

