param(
    [Parameter(Mandatory = $true)]
    [string]$PackageDir,
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"
$stage = (Resolve-Path $PackageDir).Path
$exe = Join-Path $stage "cosine.exe"
$assets = Join-Path $stage "assets"
$versionFile = Join-Path $stage "VERSION"
if (-not (Test-Path $exe)) { throw "cosine.exe not found: $exe" }
if (-not (Test-Path $assets)) { throw "assets directory not found: $assets" }
if (-not (Test-Path $versionFile)) { throw "VERSION file not found: $versionFile" }

$root = Split-Path -Parent $PSScriptRoot
if (-not $OutDir) { $OutDir = Join-Path $root "build/release_smoke" }
if (-not [System.IO.Path]::IsPathRooted($OutDir)) { $OutDir = Join-Path $root $OutDir }
$stamp = Get-Date -Format "yyyyMMdd_HHmmss_fff"
$work = Join-Path $OutDir $stamp
$configDir = Join-Path $work "config"
$exportDir = Join-Path $work "export"
$cwdDir = Join-Path $work "cwd"
New-Item -ItemType Directory -Path $configDir, $exportDir, $cwdDir -Force | Out-Null

$version = (Get-Content -Raw $versionFile).Trim()
$versionOutput = (& $exe --version) -join "`n"
if ($versionOutput.Trim() -ne "cosine $version") {
    throw "version mismatch: expected 'cosine $version', got '$versionOutput'"
}

$settingsPath = Join-Path $configDir "settings.txt"
@(
    "# smoke settings",
    "rounded=1",
    "light=0",
    "text_size=17",
    "density=2",
    "transition=0",
    "scroll_mode=0",
    "pixel_snap=1",
    "show_ruler=1",
    "export_directory=$exportDir",
    "tree_width=300",
    "property_width=400",
    "timeline_ratio=0.3"
) | Set-Content -Path $settingsPath -Encoding ASCII

function Invoke-Cosine {
    param([string]$Label, [hashtable]$ExtraEnv)
    $logOut = Join-Path $work "$Label.out.log"
    $logErr = Join-Path $work "$Label.err.log"
    $saved = @{}
    $envNames = @(
        "COSINE_CONFIG_DIR", "COSINE_ASSET_DIR", "COSINE_CJK_FONT", "COSINE_CJK_FONT_FACE",
        "COSINE_EXIT_AFTER", "COSINE_EXPORT_PROJECT", "COSINE_EXPORT_PNG"
    )
    foreach ($envName in $envNames) {
        $saved[$envName] = [Environment]::GetEnvironmentVariable($envName, "Process")
        [Environment]::SetEnvironmentVariable($envName, $null, "Process")
    }
    try {
        $env:COSINE_CONFIG_DIR = $configDir
        foreach ($key in $ExtraEnv.Keys) {
            [Environment]::SetEnvironmentVariable($key, [string]$ExtraEnv[$key], "Process")
        }
        $process = Start-Process -FilePath $exe -WorkingDirectory $cwdDir -PassThru -Wait `
            -RedirectStandardOutput $logOut -RedirectStandardError $logErr
        $exitCode = $process.ExitCode
        $text = ""
        if (Test-Path $logOut) { $text += (Get-Content -Raw $logOut) }
        if (Test-Path $logErr) { $text += "`n" + (Get-Content -Raw $logErr) }
        if ($exitCode -ne 0) {
            throw "$Label exited with code $exitCode`n$text"
        }
        if ($text -match "VUID-|validation error|validation warning|fatal:") {
            throw "$Label reported Vulkan/fatal errors:`n$text"
        }
        return $text
    }
    finally {
        foreach ($envName in $envNames) {
            [Environment]::SetEnvironmentVariable($envName, $saved[$envName], "Process")
        }
    }
}

$startupLog = Invoke-Cosine -Label "startup" -ExtraEnv @{
    "COSINE_EXIT_AFTER" = "0.5"
    "COSINE_EXPORT_PROJECT" = "1"
}
if ($startupLog -match "falling back to default8") {
    throw "CJK font fallback occurred on this machine: $startupLog"
}
$exported = Join-Path $exportDir "untitled.png"
if (-not (Test-Path $exported)) {
    throw "export_directory setting was not applied; missing $exported"
}
$exportInfo = Get-Item $exported
if ($exportInfo.Length -lt 100) { throw "exported PNG is too small: $($exportInfo.Length)" }

$persisted = Get-Content -Raw $settingsPath
if ($persisted -notmatch "density=2" -or $persisted -notmatch [regex]::Escape("export_directory=$exportDir")) {
    throw "settings were not preserved after startup/restart: $persisted"
}

$fontLog = Invoke-Cosine -Label "font_failure" -ExtraEnv @{
    "COSINE_CJK_FONT" = (Join-Path $stage "missing-font.ttf")
    "COSINE_EXPORT_PNG" = (Join-Path $work "font_failure.png")
}
if ($fontLog -notmatch "COSINE_CJK_FONT not found") {
    throw "font load failure did not report an explicit warning: $fontLog"
}
if (-not (Test-Path (Join-Path $work "font_failure.png"))) {
    throw "font failure offscreen export did not produce a PNG"
}

$fontRestartLog = Invoke-Cosine -Label "restart" -ExtraEnv @{
    "COSINE_EXIT_AFTER" = "0.3"
}
if ($fontRestartLog -match "falling back to default8") {
    throw "restart unexpectedly fell back to default8: $fontRestartLog"
}
$persistedAgain = Get-Content -Raw $settingsPath
if ($persistedAgain -notmatch "text_size=17" -or $persistedAgain -notmatch "density=2") {
    throw "settings recovery failed after restart: $persistedAgain"
}

Write-Host "release smoke passed"
Write-Host "  version: $version"
Write-Host "  work:    $work"
Write-Host "  export:  $exported"
