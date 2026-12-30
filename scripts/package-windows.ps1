param(
    [string]$BuildDir = "build-release",
    [string]$OutDir = "dist",
    [int]$Jobs = 2,
    [switch]$SkipStrip,
    [switch]$Smoke
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$Build = Join-Path $Root $BuildDir
$Out = Join-Path $Root $OutDir

cmake -S $Root -B $Build -DCMAKE_BUILD_TYPE=Release
cmake --build $Build --config Release --parallel $Jobs --target cosine

$cache = Join-Path $Build "CMakeCache.txt"
$version = (Select-String -Path $cache -Pattern '^CMAKE_PROJECT_VERSION:\w+=(.+)$').Matches.Groups[1].Value
if (-not $version) {
    throw "failed to read project version from $cache"
}

$name = "cosine-$version-windows-x64"
$stage = Join-Path $Out $name

if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Path $stage | Out-Null

$exeCandidates = @(
    (Join-Path $Build "src/cosine/Release/cosine.exe"),
    (Join-Path $Build "src/cosine/cosine.exe"),
    (Join-Path $Build "src/cosine/Debug/cosine.exe")
)
$exe = $exeCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $exe) {
    throw "cosine.exe not found under $Build/src/cosine"
}

Copy-Item $exe (Join-Path $stage "cosine.exe")
if (-not (Test-Path (Join-Path $Build "src/assets"))) {
    throw "assets directory not found under $Build/src/assets"
}
Copy-Item -Recurse (Join-Path $Build "src/assets") (Join-Path $stage "assets")

# MinGW 构建需要随身携带运行库 DLL；MSVC 构建跳过
$compiler = (Select-String -Path $cache -Pattern '^CMAKE_CXX_COMPILER:\w+=(.+)$').Matches.Groups[1].Value
if ($compiler -and ($compiler -match 'g\+\+.exe$' -or $compiler -match 'clang\+\+\.exe$')) {
    foreach ($dll in @("libstdc++-6.dll", "libgcc_s_seh-1.dll", "libwinpthread-1.dll")) {
        $resolved = (& $compiler "-print-file-name=$dll") 2>$null
        if ($LASTEXITCODE -eq 0 -and $resolved -and (Test-Path $resolved)) {
            $targetDll = Join-Path $stage $dll
            if (-not (Test-Path $targetDll)) { Copy-Item $resolved $targetDll }
        }
    }
}
Copy-Item (Join-Path $Root "README.md") (Join-Path $stage "README.md")
Set-Content -Path (Join-Path $stage "VERSION") -Value $version -NoNewline

@'
@echo off
cd /d "%~dp0"
cosine.exe %*
'@ | Set-Content -Path (Join-Path $stage "run.cmd") -Encoding ASCII

if (-not $SkipStrip) {
    # MSVC 没有 strip；用 /DEBUG:NONE 构建即可 这里保留分支便于后续替换符号发布策略
    Write-Host "skip strip: MSVC binaries are not stripped"
}

& (Join-Path $stage "cosine.exe") --version

$archive = Join-Path $Out "$name.zip"
if (Test-Path $archive) { Remove-Item -Force $archive }
Compress-Archive -Path $stage -DestinationPath $archive

Write-Host "packaged: $stage"
Write-Host "archive:  $archive"

if ($Smoke) {
    & (Join-Path $Root "scripts/smoke-windows.ps1") -PackageDir $stage
}
