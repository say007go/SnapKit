# SnapKit v2 Build Script (C++17 + Direct2D/DirectWrite + QuickJS-NG)
# Usage: pwsh -ExecutionPolicy Bypass -File build.ps1 [-Clean] [-SkipTests]
param(
    [switch]$Clean,
    [switch]$SkipTests
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Root

# Locate LLVM-MinGW toolchain
$BinDir = $null
if (Get-Command clang++ -ErrorAction SilentlyContinue) {
    $BinDir = Split-Path -Parent (Get-Command clang++).Source
} elseif ($env:LLVM_MINGW_BIN -and (Test-Path (Join-Path $env:LLVM_MINGW_BIN "clang++.exe"))) {
    $BinDir = $env:LLVM_MINGW_BIN
} elseif (Test-Path "D:\Workspace\Others\llvm-mingw-20260602-ucrt-x86_64\bin\clang++.exe") {
    $BinDir = "D:\Workspace\Others\llvm-mingw-20260602-ucrt-x86_64\bin"
} else {
    throw "未找到 LLVM-MinGW clang++，请将其加入 PATH 或设置 LLVM_MINGW_BIN 环境变量。"
}

$Clang   = Join-Path $BinDir "clang.exe"
$ClangPP = Join-Path $BinDir "clang++.exe"
$Windres = Join-Path $BinDir "windres.exe"
$LlvmAr  = Join-Path $BinDir "llvm-ar.exe"

$CacheDir = Join-Path $Root "build_cache"
if ($Clean -and (Test-Path $CacheDir)) {
    Remove-Item -Recurse -Force $CacheDir
}
New-Item -ItemType Directory -Force -Path $CacheDir | Out-Null

# 1. Build QuickJS-NG static library (cached)
$QjsLib = Join-Path $CacheDir "libquickjs.a"
if (-not (Test-Path $QjsLib)) {
    Write-Host "[1/3] Compiling QuickJS-NG static library..." -ForegroundColor Cyan
    $QjsDir = Join-Path $Root "src\vendor\quickjs"
    $QjsFiles = @("quickjs.c", "dtoa.c", "libregexp.c", "libunicode.c", "cutils.c", "libbf.c") |
        Where-Object { Test-Path (Join-Path $QjsDir $_) }
    $ObjFiles = @()
    foreach ($f in $QjsFiles) {
        $src = Join-Path $QjsDir $f
        $obj = Join-Path $CacheDir ($f -replace '\.c$', '.o')
        & $Clang -c $src -o $obj -Os -std=c11 -D_WIN32_WINNT=0x0A00 -DCONFIG_VERSION='"0.9.0"' -I $QjsDir -w
        if ($LASTEXITCODE -ne 0) { throw "Failed to compile $f" }
        $ObjFiles += $obj
    }
    & $LlvmAr rcs $QjsLib @ObjFiles
    if ($LASTEXITCODE -ne 0) { throw "Failed to archive libquickjs.a" }
} else {
    Write-Host "[1/3] Using cached build_cache\libquickjs.a" -ForegroundColor DarkGray
}

# 2. Compile Windows resources (icon + DPI/VisualStyles manifest)
Write-Host "[2/3] Compiling resources (src\app.rc)..." -ForegroundColor Cyan
$ResObj = Join-Path $CacheDir "app.res.o"
& $Windres (Join-Path $Root "src\app.rc") -O coff -o $ResObj
if ($LASTEXITCODE -ne 0) { throw "windres failed" }

# 3. Compile & link SnapKit.exe
Write-Host "[3/3] Compiling SnapKit.exe (C++17 + Direct2D + QuickJS-NG)..." -ForegroundColor Cyan
$OutExe = Join-Path $Root "SnapKit.exe"
$Flags = @(
    "-D_WIN32_WINNT=0x0A00",
    "-DUNICODE", "-D_UNICODE",
    "-std=c++17", "-Os", "-static", "-s",
    "-municode", "-mwindows",
    "-I", (Join-Path $Root "src"),
    "-I", (Join-Path $Root "src\vendor\quickjs"),
    "-Wno-unused-function"
)
$Libs = @(
    "-lwinhttp", "-ld2d1", "-ldwrite", "-lgdi32", "-lshlwapi",
    "-lshell32", "-ldwmapi", "-lcomctl32", "-lcomdlg32",
    "-lole32", "-loleaut32", "-luuid", "-lpsapi", "-luser32", "-lversion"
)

& $ClangPP @Flags (Join-Path $Root "src\app.cpp") $ResObj $QjsLib -o $OutExe @Libs
if ($LASTEXITCODE -ne 0) { throw "clang++ link failed" }

$sizeMB = [Math]::Round((Get-Item $OutExe).Length / 1MB, 2)
Write-Host "Build succeeded: $OutExe ($sizeMB MB)" -ForegroundColor Green

if (-not $SkipTests) {
    Write-Host "`nRunning --test..." -ForegroundColor Cyan
    $pTest = Start-Process -FilePath $OutExe -ArgumentList "--test" -WindowStyle Hidden -Wait -PassThru
    $testLog = Join-Path $CacheDir "test-result.txt"
    if (Test-Path $testLog) { Get-Content $testLog -Encoding UTF8 | Write-Host }
    if ($pTest.ExitCode -ne 0) { throw "--test failed with exit code $($pTest.ExitCode)" }

    Write-Host "Running --smoke..." -ForegroundColor Cyan
    $pSmoke = Start-Process -FilePath $OutExe -ArgumentList "--smoke" -WindowStyle Hidden -Wait -PassThru
    if ($pSmoke.ExitCode -ne 0) { throw "--smoke failed with exit code $($pSmoke.ExitCode)" }
    Write-Host "Smoke test passed!" -ForegroundColor Green
}
