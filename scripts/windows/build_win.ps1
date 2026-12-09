param(
    [string]$QtPrefix = $env:Qt5_DIR,
    [string]$Version = "1.2.0"
)

$ErrorActionPreference = "Stop"
$RootDir = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$BuildDir = Join-Path $RootDir "build-win64"
$StageDir = Join-Path $RootDir "dist\StockBar_${Version}_win64_portable"
$ZipPath  = Join-Path $RootDir "dist\StockBar_${Version}_win64_portable.zip"

$cmakeArgs = @(
    "-S", $RootDir,
    "-B", $BuildDir,
    "-G", "Visual Studio 17 2022",
    "-A", "x64",
    "-DBUILD_QT_TARGETS=ON",
    "-DBUILD_TESTS=ON"
)
if ($QtPrefix) {
    $cmakeArgs += "-DCMAKE_PREFIX_PATH=$QtPrefix"
}

cmake @cmakeArgs
cmake --build $BuildDir --config Release --parallel
ctest --test-dir $BuildDir -C Release --output-on-failure

if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
New-Item -ItemType Directory -Force -Path $StageDir | Out-Null
Copy-Item (Join-Path $BuildDir "Release\StockBar.exe") $StageDir -Force
Copy-Item (Join-Path $RootDir "README.md") $StageDir -Force

$windeployqt = Get-Command windeployqt.exe -ErrorAction SilentlyContinue
if (-not $windeployqt -and $QtPrefix) {
    $cand = Join-Path $QtPrefix "bin\windeployqt.exe"
    if (Test-Path $cand) { $windeployqt = $cand }
}
if ($windeployqt) {
    & $windeployqt --release --no-translations --no-compiler-runtime --no-opengl-sw (Join-Path $StageDir "StockBar.exe")
} else {
    Write-Warning "windeployqt.exe not found in PATH; please bundle Qt5 runtime DLLs manually."
}

if (Test-Path $ZipPath) { Remove-Item -Force $ZipPath }
Compress-Archive -Path (Join-Path $StageDir "*") -DestinationPath $ZipPath -Force
Write-Output "[OK] Built Windows portable package: $ZipPath"
