# Build and package the MapLiteQt demo for Windows.
#
# Required environment:
#   QT_ROOT     Qt installation prefix (contains bin\windeployqt.exe)
#   MSVC dev environment must be initialized before running this script
#   (e.g. via ilammy/msvc-dev-cmd).
# Optional environment:
#   ARCH        x64 (default) or arm64
#   QT_MAJOR    5 or 6 (default 6)
#   VERSION     package version (defaults to CMakeLists.txt)
#   BUILD_DIR   CMake build directory (default build-windows-<arch>)
#   DIST_DIR    output directory (default dist)
#   ZLIB_ROOT   zlib installation prefix (include/zlib.h + lib/zlib.lib)
#   OPENSSL_ROOT OpenSSL 1.1.1 install root (x64\bin\libssl-1_1-x64.dll and
#               libcrypto-1_1-x64.dll); downloaded when omitted for Qt 5 builds
#   WIN7_COMPAT "1" to target Windows 7 SP1+ (Qt 5 x64 builds)
param(
    [string]$Arch = $(if ($env:ARCH) { $env:ARCH } else { "x64" }),
    [string]$QtMajor = $(if ($env:QT_MAJOR) { $env:QT_MAJOR } else { "6" }),
    [string]$QtRoot = $env:QT_ROOT,
    [string]$Version = $env:VERSION,
    [string]$BuildDir = $(if ($env:BUILD_DIR) { $env:BUILD_DIR } else { "build-windows-$env:ARCH" }),
    [string]$DistDir = $(if ($env:DIST_DIR) { $env:DIST_DIR } else { "dist" }),
    [string]$ZlibRoot = $env:ZLIB_ROOT,
    [string]$OpenSslRoot = $env:OPENSSL_ROOT,
    [string]$Win7Compat = $env:WIN7_COMPAT
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$Arch = $Arch.ToLowerInvariant()
switch ($Arch) {
    "x64"   { $OutArch = "x86_64"; $CrtArch = "x64" }
    "arm64" { $OutArch = "arm64";  $CrtArch = "arm64" }
    default { throw "Unsupported ARCH: $Arch (expected x64 or arm64)" }
}

if (-not $QtRoot) {
    throw "QT_ROOT must point to the Qt installation prefix"
}
if (-not (Test-Path $QtRoot)) {
    throw "QT_ROOT does not exist: $QtRoot"
}

if (-not $Version) {
    $cmakeLists = Get-Content "CMakeLists.txt" -Raw
    if ($cmakeLists -match 'project\(MapLiteQt VERSION ([0-9A-Za-z._-]+)') {
        $Version = $Matches[1]
    } else {
        throw "Unable to determine project version from CMakeLists.txt"
    }
}
if (-not $BuildDir -or $BuildDir -eq "build-windows-") {
    $BuildDir = "build-windows-$Arch"
}

$cmakeArgs = @(
    "-S", ".",
    "-B", $BuildDir,
    "-G", "Ninja",
    "-DCMAKE_BUILD_TYPE=Release",
    "-DMLQT_QT_VERSION=$QtMajor",
    "-DMLQT_BUILD_TESTS=OFF",
    "-DMLQT_BUILD_DEMO=ON",
    "-DMLQT_ENABLE_DRACO=OFF",
    "-DCMAKE_DISABLE_FIND_PACKAGE_GDAL=ON",
    "-DCMAKE_DISABLE_FIND_PACKAGE_assimp=ON",
    "-DCMAKE_DISABLE_FIND_PACKAGE_PROJ=ON",
    "-DCMAKE_PREFIX_PATH=$QtRoot",
    "-DCMAKE_POLICY_VERSION_MINIMUM=3.5"
)
if ($Win7Compat -eq "1") {
    $cmakeArgs += "-DMLQT_WIN7_COMPAT=ON"
}
if ($ZlibRoot) {
    $cmakeArgs += "-DZLIB_ROOT=$ZlibRoot"
    $cmakeArgs += "-DZLIB_USE_STATIC_LIBS=ON"
}

Write-Host "== Configure MapLiteQt demo ${Version} (windows-${OutArch}, Qt ${QtMajor}) =="
& cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
& cmake --build $BuildDir --parallel
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

$exe = Join-Path $BuildDir "demo-maplite-qt.exe"
if (-not (Test-Path $exe)) {
    throw "Built executable not found: $exe"
}

$stage = Join-Path $BuildDir "dist-stage"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item $exe (Join-Path $stage "demo-maplite-qt.exe")
Copy-Item -Recurse "assets" (Join-Path $stage "assets")
Copy-Item "README.md" (Join-Path $stage "README.md")

$windeployqt = Join-Path $QtRoot "bin\windeployqt.exe"
if (-not (Test-Path $windeployqt)) {
    $windeployqt = Join-Path $QtRoot "bin\windeployqt6.exe"
}
if (-not (Test-Path $windeployqt)) {
    throw "windeployqt not found under $QtRoot\bin"
}
Write-Host "== Deploying Qt runtime with $windeployqt =="
& $windeployqt --release --dir $stage (Join-Path $stage "demo-maplite-qt.exe")
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }

# Qt 5 on Windows loads OpenSSL 1.1 dynamically for HTTPS/TLS. Locate an
# app-local OpenSSL 1.1.1 runtime (from OPENSSL_ROOT or a cached download of
# the FireDaemon OpenSSL 1.1.1w Windows build).
function Resolve-OpenSslRuntime {
    param([string]$ArchName)

    if ($ArchName -ne "x64") {
        throw "OpenSSL 1.1 runtime is only configured for x64 Windows builds"
    }
    if ($OpenSslRoot) {
        foreach ($candidate in @((Join-Path $OpenSslRoot "x64\bin"), (Join-Path $OpenSslRoot "bin"), $OpenSslRoot)) {
            if ((Test-Path (Join-Path $candidate "libssl-1_1-x64.dll")) -and
                (Test-Path (Join-Path $candidate "libcrypto-1_1-x64.dll"))) {
                return $candidate
            }
        }
        throw "OPENSSL_ROOT does not contain libssl-1_1-x64.dll and libcrypto-1_1-x64.dll: $OpenSslRoot"
    }
    $tempRoot = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { [System.IO.Path]::GetTempPath() }
    $cacheRoot = Join-Path $tempRoot "openssl-1.1.1w"
    $extractDir = Join-Path $cacheRoot "extract"
    $cached = Join-Path $extractDir "openssl-1.1\x64\bin"
    if ((Test-Path (Join-Path $cached "libssl-1_1-x64.dll")) -and
        (Test-Path (Join-Path $cached "libcrypto-1_1-x64.dll"))) {
        return $cached
    }
    Write-Host "Downloading OpenSSL 1.1.1w runtime..."
    New-Item -ItemType Directory -Force $cacheRoot | Out-Null
    $zip = Join-Path $cacheRoot "openssl-1.1.1w.zip"
    Invoke-WebRequest -Uri "https://download.firedaemon.com/FireDaemon-OpenSSL/openssl-1.1.1w.zip" -OutFile $zip -UseBasicParsing
    if (Test-Path $extractDir) { Remove-Item -Recurse -Force $extractDir }
    New-Item -ItemType Directory -Force $extractDir | Out-Null
    Expand-Archive -Path $zip -DestinationPath $extractDir -Force
    if (-not ((Test-Path (Join-Path $cached "libssl-1_1-x64.dll")) -and
              (Test-Path (Join-Path $cached "libcrypto-1_1-x64.dll")))) {
        throw "OpenSSL 1.1.1w runtime DLLs not found after extracting $zip"
    }
    return $cached
}

if ($QtMajor -eq "5") {
    $openSslDir = Resolve-OpenSslRuntime -ArchName $CrtArch
    foreach ($sslDll in @("libssl-1_1-x64.dll", "libcrypto-1_1-x64.dll")) {
        Copy-Item (Join-Path $openSslDir $sslDll) $stage -Force
    }
    Write-Host "Copied OpenSSL runtime DLLs from $openSslDir"
}

# Fetch the VS2019 (v142) CRT DLLs for the Windows 7 compatible build when the
# runner image only ships the newer v143 redistributable. The standalone VS2019
# redistributable is a WiX Burn bundle: its payload cabinet is appended to the
# executable, and that cabinet embeds the per-architecture runtime cabinets.
# Both are unpacked with the built-in expand.exe (no system-wide installation).
function Resolve-Vc142Runtime {
    param([string]$ArchName)

    if ($ArchName -ne "x64") {
        throw "v142 Windows 7 runtime is only available for x64 builds"
    }
    $cacheRoot = Join-Path $env:RUNNER_TEMP "vc142-redist"
    New-Item -ItemType Directory -Force $cacheRoot | Out-Null
    $cached = Join-Path $cacheRoot "x64"
    if (Test-Path (Join-Path $cached "vcruntime140.dll")) {
        return $cached
    }
    $installer = Join-Path $cacheRoot "vc_redist.x64.exe"
    if (-not (Test-Path $installer)) {
        Write-Host "Downloading VS2019 v142 redistributable..."
        Invoke-WebRequest -Uri "https://aka.ms/vs/16/release/vc_redist.x64.exe" -OutFile $installer -UseBasicParsing
    }
    $bytes = [System.IO.File]::ReadAllBytes($installer)
    $text = [System.Text.Encoding]::Latin1.GetString($bytes)
    $start = $text.Length - 4
    $cabOffset = -1
    [uint32]$cabSize = 0
    while ($start -ge 0) {
        $idx = $text.LastIndexOf("MSCF", $start)
        if ($idx -lt 0) { break }
        if ($idx + 12 -le $bytes.Length) {
            $size = [BitConverter]::ToUInt32($bytes, $idx + 8)
            if ($size -gt 1048576 -and ($idx + $size) -le $bytes.Length) {
                $cabOffset = $idx
                $cabSize = $size
                break
            }
        }
        $start = $idx - 1
    }
    if ($cabOffset -lt 0) {
        throw "Unable to locate the appended payload cabinet in $installer"
    }
    Write-Host "Extracting v142 runtime payload from offset $cabOffset ($cabSize bytes)"
    $payloadCab = Join-Path $cacheRoot "payload.cab"
    $cabBytes = New-Object byte[] $cabSize
    [Array]::Copy($bytes, $cabOffset, $cabBytes, 0, [int]$cabSize)
    [System.IO.File]::WriteAllBytes($payloadCab, $cabBytes)
    $payloadDir = Join-Path $cacheRoot "payload"
    if (Test-Path $payloadDir) { Remove-Item -Recurse -Force $payloadDir }
    New-Item -ItemType Directory -Force $payloadDir | Out-Null
    & expand.exe '-F:*' $payloadCab $payloadDir | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "expand.exe failed to unpack the vc_redist payload cabinet" }
    foreach ($entry in Get-ChildItem -Path $payloadDir -File) {
        $stream = [System.IO.File]::OpenRead($entry.FullName)
        try {
            $magic = New-Object byte[] 4
            $read = $stream.Read($magic, 0, 4)
        } finally {
            $stream.Dispose()
        }
        if ($read -lt 4 -or $magic[0] -ne 0x4D -or $magic[1] -ne 0x53 -or $magic[2] -ne 0x43 -or $magic[3] -ne 0x46) {
            continue
        }
        $listing = (& expand.exe -D $entry.FullName 2>$null) -join "`n"
        if ($LASTEXITCODE -ne 0) { continue }
        if ($listing -notmatch 'msvcp140\.dll' -or $listing -notmatch 'vcruntime140\.dll') { continue }
        $target = Join-Path $cacheRoot ("nested-" + $entry.Name)
        if (Test-Path $target) { Remove-Item -Recurse -Force $target }
        New-Item -ItemType Directory -Force $target | Out-Null
        & expand.exe '-F:*' $entry.FullName $target | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "expand.exe failed to unpack nested cabinet $($entry.Name)"
        }
        $vcruntime = Join-Path $target "vcruntime140.dll"
        if (-not (Test-Path $vcruntime)) { continue }
        $fileVersion = (Get-Item $vcruntime).VersionInfo.FileVersion
        if (-not ($fileVersion -and $fileVersion.StartsWith("14.29."))) { continue }
        $peData = [System.IO.File]::ReadAllBytes($vcruntime)
        $peOffset = [BitConverter]::ToInt32($peData, 0x3C)
        if ([BitConverter]::ToUInt16($peData, $peOffset + 4) -ne 0x8664) {
            continue
        }
        if (Test-Path $cached) { Remove-Item -Recurse -Force $cached }
        New-Item -ItemType Directory -Force $cached | Out-Null
        Get-ChildItem -Path $target -Filter "*.dll" | ForEach-Object { Copy-Item $_.FullName $cached -Force }
        Write-Host "Extracted v142 runtime ($fileVersion) from nested cabinet $($entry.Name)"
        return $cached
    }
    throw "Unable to locate x64 14.29 (v142) runtime DLLs in vc_redist payloads"
}

# Deploy the MSVC runtime from the active toolset so no redistributable
# installer is required (v142 runtime is used for the Windows 7 compatible build).
$crtFiles = @()
$crtSource = ""
if ($Win7Compat -eq "1" -and $env:VCToolsInstallDir) {
    # Prefer the v142 (14.29) redistributable, which supports Windows 7 SP1.
    $vcRoot = Split-Path (Split-Path (Split-Path (Split-Path $env:VCToolsInstallDir -Parent) -Parent) -Parent) -Parent
    $redistBase = Join-Path $vcRoot "Redist\MSVC"
    if (Test-Path $redistBase) {
        $v142Roots = Get-ChildItem -Path $redistBase -Directory | Where-Object { $_.Name -like "14.29.*" } | Sort-Object Name -Descending
        foreach ($root in $v142Roots) {
            $candidate = Join-Path $root.FullName "$CrtArch\Microsoft.VC142.CRT"
            if (Test-Path (Join-Path $candidate "vcruntime140.dll")) {
                $crtFiles = @(Get-ChildItem -Path $candidate -Filter "*.dll")
                $crtSource = $candidate
                break
            }
        }
    }
}
if ($Win7Compat -eq "1" -and $crtFiles.Count -eq 0) {
    $v142Dir = Resolve-Vc142Runtime -ArchName $CrtArch
    $crtFiles = @(Get-ChildItem -Path $v142Dir -Filter "*.dll")
    $crtSource = "$v142Dir (VS2019 v142 redistributable)"
}
if ($crtFiles.Count -eq 0 -and $env:VCToolsRedistDir) {
    $redistRoot = $env:VCToolsRedistDir
    $crtDir = Get-ChildItem -Path (Join-Path $redistRoot $CrtArch) -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($crtDir) {
        $crtFiles = @(Get-ChildItem -Path $crtDir.FullName -Filter "*.dll")
        $crtSource = $crtDir.FullName
    }
}
if ($crtFiles.Count -eq 0) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products * -property installationPath
        if ($vsPath) {
            $redistBase = Join-Path $vsPath "VC\Redist\MSVC"
            if (Test-Path $redistBase) {
                $crtDir = Get-ChildItem -Path (Get-ChildItem $redistBase -Directory | Sort-Object Name -Descending | ForEach-Object { Join-Path $_.FullName $CrtArch }) -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue | Select-Object -First 1
                if ($crtDir) {
                    $crtFiles = @(Get-ChildItem -Path $crtDir.FullName -Filter "*.dll")
                    $crtSource = $crtDir.FullName
                }
            }
        }
    }
}
if ($crtFiles.Count -eq 0) {
    throw "Unable to locate the MSVC CRT redistributable DLLs; initialize the MSVC environment first"
}
foreach ($dll in $crtFiles) {
    Copy-Item $dll.FullName $stage -Force
}
Write-Host "Copied MSVC runtime DLLs from ${crtSource}: $($crtFiles.Name -join ', ')"

# Windows 7 SP1 needs the Universal CRT available app-locally (unless KB2999226
# is installed). Copy the UCRT redistributable DLLs when present in the SDK.
if ($Win7Compat -eq "1") {
    $sdkRedistRoot = Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10\Redist"
    if (Test-Path $sdkRedistRoot) {
        $ucrtDir = Get-ChildItem -Path $sdkRedistRoot -Directory |
            Sort-Object Name -Descending |
            ForEach-Object { Join-Path $_.FullName "ucrt\DLLs\$CrtArch" } |
            Where-Object { Test-Path (Join-Path $_ "ucrtbase.dll") } |
            Select-Object -First 1
        if ($ucrtDir) {
            $ucrtFiles = @(Get-ChildItem -Path $ucrtDir -Filter "*.dll")
            foreach ($dll in $ucrtFiles) {
                Copy-Item $dll.FullName $stage -Force
            }
            Write-Host "Copied $($ucrtFiles.Count) Universal CRT DLLs from $ucrtDir"
        } else {
            Write-Warning "Universal CRT redistributable DLLs not found; Windows 7 requires KB2999226"
        }
    }
}

# Make the offscreen platform plugin available for the headless smoke test.
$offscreen = Join-Path $QtRoot "plugins\platforms\qoffscreen.dll"
if (Test-Path $offscreen) {
    $platforms = Join-Path $stage "platforms"
    New-Item -ItemType Directory -Force $platforms | Out-Null
    Copy-Item $offscreen $platforms -Force
}

Write-Host "== Smoke test =="
if (Test-Path $offscreen) {
    $env:QT_QPA_PLATFORM = "offscreen"
} else {
    Remove-Item Env:QT_QPA_PLATFORM -ErrorAction SilentlyContinue
}
$smokeOut = Join-Path $stage "smoke.out.log"
$smokeErr = Join-Path $stage "smoke.err.log"
$proc = Start-Process -FilePath (Join-Path $stage "demo-maplite-qt.exe") -PassThru -RedirectStandardOutput $smokeOut -RedirectStandardError $smokeErr
Start-Sleep -Seconds 5
if ($proc.HasExited) {
    $errText = if (Test-Path $smokeErr) { Get-Content $smokeErr -Raw } else { "" }
    throw "Demo exited during smoke test with code $($proc.ExitCode): $errText"
}
Stop-Process -Id $proc.Id -Force
Remove-Item Env:QT_QPA_PLATFORM -ErrorAction SilentlyContinue
Remove-Item $smokeOut, $smokeErr -ErrorAction SilentlyContinue
Write-Host "Smoke test OK"

if (Test-Path $DistDir) { Remove-Item -Recurse -Force $DistDir }
New-Item -ItemType Directory -Force $DistDir | Out-Null
$zipName = "MapLiteQtDemo-${Version}-windows-${OutArch}.zip"
$zipPath = Join-Path $DistDir $zipName
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zipPath -Force
$hash = (Get-FileHash -Algorithm SHA256 $zipPath).Hash.ToLowerInvariant()
"${hash}  ${zipName}" | Set-Content -Encoding ascii (Join-Path $DistDir "${zipName}.sha256")
Write-Host "Created $zipPath"
Get-ChildItem $DistDir | Format-Table Name, Length
