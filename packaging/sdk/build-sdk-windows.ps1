# Build and package the MapLiteQt static SDK for Windows.
#
# Required environment (or params):
#   QT_ROOT      Qt installation prefix
#   QT_VERSION   Qt version string for package naming (e.g. 5.15.2, 6.2.4, 6.8.3)
#   COMPILER_TAG vs2019, vs2022, or vs2026
#   MSVC developer environment must already be initialized (e.g. ilammy/msvc-dev-cmd).
# Optional environment:
#   ARCH         x64 (default) or arm64
#   QT_MAJOR     5 or 6 (inferred from QT_VERSION if omitted)
#   VERSION      SDK version (defaults to CMakeLists.txt)
#   BUILD_DIR    CMake build directory
#   DIST_DIR     Output directory (default dist)
#   ZLIB_ROOT    zlib installation prefix (bundled into the SDK package when provided)
#   WIN7_COMPAT  "1" to target Windows 7 SP1+ (Qt 5 x64 builds)
param(
    [string]$Arch = $(if ($env:ARCH) { $env:ARCH } else { "x64" }),
    [string]$QtVersion = $env:QT_VERSION,
    [string]$QtMajor = $env:QT_MAJOR,
    [string]$QtRoot = $env:QT_ROOT,
    [string]$CompilerTag = $env:COMPILER_TAG,
    [string]$Version = $env:VERSION,
    [string]$BuildDir = $env:BUILD_DIR,
    [string]$DistDir = $(if ($env:DIST_DIR) { $env:DIST_DIR } else { "dist" }),
    [string]$ZlibRoot = $env:ZLIB_ROOT,
    [string]$QtHostPath = $env:QT_HOST_PATH,
    [string]$Win7Compat = $env:WIN7_COMPAT
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$Arch = $Arch.ToLowerInvariant()
switch ($Arch) {
    "x64"   { $OutArch = "x86_64" }
    "arm64" { $OutArch = "arm64" }
    default { throw "Unsupported ARCH: $Arch (expected x64 or arm64)" }
}

if (-not $QtRoot -or -not (Test-Path $QtRoot)) {
    throw "QT_ROOT must point to an existing Qt installation prefix: $QtRoot"
}
if (-not $QtVersion) {
    throw "QT_VERSION must be set (e.g. 5.15.2, 6.8.3)"
}
if (-not $QtMajor) {
    $QtMajor = ($QtVersion -split '\.')[0]
}
if (-not $CompilerTag) {
    throw "COMPILER_TAG must be set (vs2019, vs2022, or vs2026)"
}
if (-not $Version) {
    $cmakeLists = Get-Content "CMakeLists.txt" -Raw
    if ($cmakeLists -match 'project\(MapLiteQt VERSION ([0-9A-Za-z._-]+)') {
        $Version = $Matches[1]
    } else {
        throw "Unable to determine project version from CMakeLists.txt"
    }
}

$PkgName = "MapLiteQt-SDK-${Version}-windows-${OutArch}-${CompilerTag}-qt${QtVersion}"
if (-not $BuildDir) {
    $BuildDir = "build-sdk-windows-${OutArch}-${CompilerTag}-qt${QtVersion}"
}
$StageDir = Join-Path (Resolve-Path ".").Path (Join-Path $BuildDir "install\$PkgName")
if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }

$cmakeArgs = @(
    "-S", ".",
    "-B", $BuildDir,
    "-G", "Ninja",
    "-DCMAKE_BUILD_TYPE=Release",
    "-DCMAKE_POSITION_INDEPENDENT_CODE=ON",
    "-DMLQT_QT_VERSION=$QtMajor",
    "-DMLQT_BUILD_TESTS=OFF",
    "-DMLQT_BUILD_DEMO=OFF",
    "-DMLQT_BUILD_EXAMPLES=OFF",
    "-DMLQT_ENABLE_DRACO=OFF",
    "-DCMAKE_DISABLE_FIND_PACKAGE_GDAL=ON",
    "-DCMAKE_DISABLE_FIND_PACKAGE_assimp=ON",
    "-DCMAKE_DISABLE_FIND_PACKAGE_PROJ=ON",
    "-DCMAKE_PREFIX_PATH=$QtRoot",
    "-DCMAKE_INSTALL_PREFIX=$StageDir",
    "-DCMAKE_INSTALL_LIBDIR=lib",
    "-DCMAKE_POLICY_VERSION_MINIMUM=3.5"
)
if ($Win7Compat -eq "1") {
    $cmakeArgs += "-DMLQT_WIN7_COMPAT=ON"
}
if ($ZlibRoot) {
    $cmakeArgs += "-DZLIB_ROOT=$ZlibRoot"
    $cmakeArgs += "-DZLIB_USE_STATIC_LIBS=ON"
}
if ($QtHostPath) {
    $cmakeArgs += "-DQT_HOST_PATH=$QtHostPath"
}

Write-Host "== Configuring $PkgName =="
& cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
& cmake --build $BuildDir --target MapLiteQt --parallel
if ($LASTEXITCODE -ne 0) { throw "Build failed" }
& cmake --install $BuildDir --prefix $StageDir
if ($LASTEXITCODE -ne 0) { throw "Install failed" }

# Bundle static zlib headers and libraries so downstream consumers work out of the box.
if ($ZlibRoot -and (Test-Path $ZlibRoot)) {
    $zlibInc = Join-Path $ZlibRoot "include"
    $zlibLib = Join-Path $ZlibRoot "lib"
    if (Test-Path $zlibInc) {
        Copy-Item -Path (Join-Path $zlibInc "*") -Destination (Join-Path $StageDir "include") -Force
    }
    if (Test-Path $zlibLib) {
        Copy-Item -Path (Join-Path $zlibLib "*.lib") -Destination (Join-Path $StageDir "lib") -Force
    }
}

Copy-Item "README.md" (Join-Path $StageDir "README.md") -Force
$compilerInfo = (& cl 2>&1 | Select-Object -First 1)
$commit = (& git rev-parse --short HEAD 2>$null)
if (-not $commit) { $commit = "unknown" }
$info = @(
    "Package: $PkgName"
    "Version: $Version"
    "OS: windows"
    "Arch: $OutArch"
    "Compiler: $CompilerTag ($compilerInfo)"
    "Qt: $QtVersion"
    "Commit: $commit"
    "Built: $([DateTime]::UtcNow.ToString('yyyy-MM-ddTHH:mm:ssZ'))"
) -join "`n"
Set-Content -Path (Join-Path $StageDir "SDK_INFO.txt") -Value $info -Encoding utf8

New-Item -ItemType Directory -Force $DistDir | Out-Null
$OutZip = Join-Path $DistDir "${PkgName}.zip"
if (Test-Path $OutZip) { Remove-Item -Force $OutZip }
Compress-Archive -Path $StageDir -DestinationPath $OutZip -CompressionLevel Optimal
Write-Host "Created $OutZip"
