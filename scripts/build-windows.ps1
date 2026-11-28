$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root

function Require-Command([string]$Name) {
    if (-not (Get-Command $Name -ErrorAction SilentlyContinue)) {
        throw "Required command '$Name' was not found. Install Visual Studio C++ tools, CMake 3.28+, and Rust 1.100.1 x64 MSVC."
    }
}

Require-Command cmake
Require-Command cargo
Require-Command rustc

& (Join-Path $PSScriptRoot 'Fetch-Zadig.ps1')

$CMakeVersionText = (& cmake --version | Select-Object -First 1)
if ($CMakeVersionText -notmatch 'version\s+(\d+)\.(\d+)') { throw "Could not parse CMake version: $CMakeVersionText" }
if ([int]$Matches[1] -lt 3 -or ([int]$Matches[1] -eq 3 -and [int]$Matches[2] -lt 28)) {
    throw "CMake 3.28 or newer is required. Found: $CMakeVersionText"
}

$RustVersion = (& rustc --version)
if ($RustVersion -notmatch '1\.100\.1') {
    throw "Expected Rust 1.100.1 from rust-toolchain.toml. Found: $RustVersion"
}

$BuildDir = Join-Path $Root 'build\windows-x64'
cmake -S $Root -B $BuildDir -A x64 -DCMAKE_BUILD_TYPE=Release -DPOWERMATE_BUILD_TESTS=ON
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
cmake --build $BuildDir --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw 'C++ build failed.' }
ctest --test-dir $BuildDir -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'C++ regression tests failed.' }

$EngineSource = Join-Path $BuildDir 'Release\powermate-engine.exe'
if (-not (Test-Path $EngineSource)) { throw "Native engine binary not found: $EngineSource" }
$Dumpbin = Get-Command dumpbin -ErrorAction SilentlyContinue
if (-not $Dumpbin) { throw 'dumpbin was not found. Run this script from a Visual Studio Developer PowerShell so native DLL dependencies can be audited.' }
$EngineDependencies = (& dumpbin /dependents $EngineSource | Out-String)
if ($LASTEXITCODE -ne 0) { throw 'dumpbin dependency inspection failed.' }
$ForbiddenDependencyPatterns = @('libusb', 'libgcc', 'libstdc\+\+', 'msvcr100', 'python[0-9]*', 'qt[0-9]')
foreach ($pattern in $ForbiddenDependencyPatterns) {
    if ($EngineDependencies -match $pattern) { throw "Unexpected third-party runtime dependency matched '$pattern'." }
}
$Sidecar = Join-Path $Root 'src-tauri\binaries\powermate-engine-x86_64-pc-windows-msvc.exe'
New-Item -ItemType Directory -Force -Path (Split-Path $Sidecar) | Out-Null
Copy-Item -Force $EngineSource $Sidecar

$TauriCliText = (& cargo tauri --version 2>$null)
if ($LASTEXITCODE -ne 0 -or $TauriCliText -notmatch '2\.12\.6') {
    Write-Host 'Installing pinned Tauri CLI 2.12.6...'
    cargo install tauri-cli --version 2.12.6 --locked
    if ($LASTEXITCODE -ne 0) { throw 'Tauri CLI installation failed.' }
}

Push-Location (Join-Path $Root 'src-tauri')
try {
    if (-not (Test-Path 'Cargo.lock')) {
        cargo generate-lockfile
        if ($LASTEXITCODE -ne 0) { throw 'Cargo lockfile generation failed.' }
    }
    cargo metadata --format-version 1 --locked | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Cargo.lock is missing or out of date; regenerate, review and commit it.' }

    $AuditVersion = (& cargo audit --version 2>$null | Select-Object -First 1)
    if ($LASTEXITCODE -ne 0 -or $AuditVersion -notmatch '0\.23\.0') {
        Write-Host 'Installing pinned cargo-audit 0.23.0...'
        cargo install cargo-audit --version 0.23.0 --locked --force
        if ($LASTEXITCODE -ne 0) { throw 'cargo-audit installation failed.' }
    }
    cargo audit --file Cargo.lock
    if ($LASTEXITCODE -ne 0) { throw 'Rust dependency audit failed.' }

    $DenyVersion = (& cargo deny --version 2>$null | Select-Object -First 1)
    if ($LASTEXITCODE -ne 0 -or $DenyVersion -notmatch '0\.22\.1') {
        Write-Host 'Installing pinned cargo-deny 0.22.1...'
        cargo install cargo-deny --version 0.22.1 --locked --force
        if ($LASTEXITCODE -ne 0) { throw 'cargo-deny installation failed.' }
    }
    cargo deny check
    if ($LASTEXITCODE -ne 0) { throw 'Cargo dependency policy check failed.' }

    cargo tauri build --bundles nsis
    if ($LASTEXITCODE -ne 0) { throw 'Tauri installer build failed.' }
}
finally {
    Pop-Location
}

$InstallerDir = Join-Path $Root 'src-tauri\target\release\bundle\nsis'
$Installer = Get-ChildItem $InstallerDir -Filter '*.exe' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (-not $Installer) { throw "NSIS installer was not created in $InstallerDir" }
$OutDir = Join-Path $Root 'release'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Copy-Item -Force $Installer.FullName (Join-Path $OutDir 'GriffinPowerMate-Setup-x64.exe')
Get-FileHash (Join-Path $OutDir 'GriffinPowerMate-Setup-x64.exe') -Algorithm SHA256 |
    Format-List | Out-File (Join-Path $OutDir 'SHA256.txt') -Encoding utf8
$EngineDependencies | Out-File (Join-Path $OutDir 'engine-dependencies.txt') -Encoding utf8
Copy-Item -Force (Join-Path $Root 'src-tauri\Cargo.lock') (Join-Path $OutDir 'Cargo.lock')
Push-Location (Join-Path $Root 'src-tauri')
try { cargo metadata --format-version 1 --locked | Out-File (Join-Path $OutDir 'cargo-metadata.json') -Encoding utf8 } finally { Pop-Location }
Write-Host "BUILD COMPLETE: $OutDir\GriffinPowerMate-Setup-x64.exe" -ForegroundColor Green
Write-Host 'Review release/SHA256.txt, Cargo.lock, cargo metadata and dependency audit before publishing.' -ForegroundColor Yellow
