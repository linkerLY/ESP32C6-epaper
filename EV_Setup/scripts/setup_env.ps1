param(
    [string]$ProxyUrl = "",
    [switch]$SkipCoreInstall,
    [switch]$SkipVendorClone
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "env.ps1")

if ($ProxyUrl) {
    $env:HTTP_PROXY = $ProxyUrl
    $env:HTTPS_PROXY = $ProxyUrl
    $env:ARDUINO_NETWORK_PROXY = $ProxyUrl
} else {
    Initialize-EvProxy
}

$evRoot = $EV_ROOT
$arduinoDir = Join-Path $evRoot "arduino"
$dataDir = Join-Path $arduinoDir "data"
$downloadsDir = Join-Path $arduinoDir "downloads"
$userLibDir = Join-Path $arduinoDir "user\libraries"
$toolsDir = Join-Path $evRoot "tools\arduino-cli"
$vendorDir = Join-Path $evRoot "vendor"
$repoDir = Join-Path $vendorDir "ESP32-C6-ePaper-1.54"

foreach ($d in @($toolsDir, $dataDir, $downloadsDir, $userLibDir, $vendorDir, (Join-Path $evRoot "backups"), (Join-Path $evRoot "logs"), (Join-Path $evRoot "build"))) {
    New-Item -ItemType Directory -Force -Path $d | Out-Null
}

# 1. Generate local arduino-cli.yaml from template using current machine path
$tplPath = Join-Path $arduinoDir "arduino-cli.yaml.template"
$cfgPath = Join-Path $arduinoDir "arduino-cli.yaml"
if (Test-Path $tplPath) {
    $cfgContent = (Get-Content -Path $tplPath -Raw).Replace("<EV_SETUP_DIR>", $evRoot)
    Set-Content -Path $cfgPath -Value $cfgContent -Encoding UTF8
    Write-Output "[OK] Generated $cfgPath"
} else {
    throw "Template not found: $tplPath"
}

# 2. Download & verify Arduino CLI 1.5.1
$cliExe = Join-Path $toolsDir "arduino-cli.exe"
$cliZip = Join-Path $downloadsDir "arduino-cli_1.5.1_Windows_64bit.zip"
$cliUrl = "https://github.com/arduino/arduino-cli/releases/download/v1.5.1/arduino-cli_1.5.1_Windows_64bit.zip"
$cliExpectedSha = "fabe42e0eb04d00e776a66178299ff95a46c623dbc260f997e58fd514853dd40"

if (-not (Test-Path $cliExe)) {
    if (-not (Test-Path $cliZip)) {
        Write-Output "[GET] Downloading Arduino CLI 1.5.1..."
        $curlArgs = @("-fL", "--retry", "3", "-o", $cliZip, $cliUrl)
        if ($env:HTTPS_PROXY) { $curlArgs = @("--proxy", $env:HTTPS_PROXY) + $curlArgs }
        & curl.exe @curlArgs
        if ($LASTEXITCODE -ne 0) { throw "Failed to download Arduino CLI 1.5.1" }
    }
    $actualSha = (Get-FileHash -Path $cliZip -Algorithm SHA256).Hash.ToLower()
    if ($actualSha -ne $cliExpectedSha) {
        throw "SHA256 mismatch for arduino-cli zip! Expected $cliExpectedSha, got $actualSha"
    }
    Write-Output "[OK] Arduino CLI 1.5.1 SHA256 verified."
    Expand-Archive -Path $cliZip -DestinationPath $toolsDir -Force
}
& $cliExe --config-file $cfgPath version

# 3. Install ESP32 Arduino Core 3.3.0 sequentially (avoid concurrent index/install)
if (-not $SkipCoreInstall) {
    Write-Output "[RUN] Updating Arduino index..."
    & $cliExe --config-file $cfgPath core update-index
    if ($LASTEXITCODE -ne 0) { throw "core update-index failed ($LASTEXITCODE)" }

    Write-Output "[RUN] Installing esp32:esp32@3.3.0..."
    & $cliExe --config-file $cfgPath core install esp32:esp32@3.3.0
    if ($LASTEXITCODE -ne 0) { throw "core install esp32:esp32@3.3.0 failed ($LASTEXITCODE)" }

    & $cliExe --config-file $cfgPath core list
}

# 4. Clone Waveshare repo at verified commit and install LVGL 9.3.0 + OneButton 2.6.2 (no LVGL 8)
$targetCommit = "c4c47b6a8001f9daa50b38912393c158371e03be"
if (-not $SkipVendorClone) {
    if (-not (Test-Path (Join-Path $repoDir ".git"))) {
        Write-Output "[GET] Cloning waveshareteam/ESP32-C6-ePaper-1.54..."
        $gitArgs = @()
        if ($env:HTTPS_PROXY) {
            $gitArgs += @("-c", "http.proxy=$($env:HTTPS_PROXY)", "-c", "https.proxy=$($env:HTTPS_PROXY)")
        }
        $gitArgs += @("clone", "https://github.com/waveshareteam/ESP32-C6-ePaper-1.54.git", $repoDir)
        & git @gitArgs
        if ($LASTEXITCODE -ne 0) { throw "git clone failed ($LASTEXITCODE)" }
    }
    Push-Location $repoDir
    git checkout $targetCommit
    if ($LASTEXITCODE -ne 0) { Pop-Location; throw "git checkout $targetCommit failed" }
    Pop-Location

    $srcLib = Join-Path $repoDir "01_Arduino_Libraries"
    if (Test-Path (Join-Path $userLibDir "lvgl")) { Remove-Item -Recurse -Force (Join-Path $userLibDir "lvgl") }
    if (Test-Path (Join-Path $userLibDir "OneButton")) { Remove-Item -Recurse -Force (Join-Path $userLibDir "OneButton") }
    Copy-Item -Recurse -Force (Join-Path $srcLib "lvgl9\lvgl") (Join-Path $userLibDir "lvgl")
    Copy-Item -Force (Join-Path $srcLib "lvgl9\lv_conf.h") (Join-Path $userLibDir "lv_conf.h")
    Copy-Item -Recurse -Force (Join-Path $srcLib "OneButton") (Join-Path $userLibDir "OneButton")
    Write-Output "[OK] Installed LVGL 9.3.0 (+ lv_conf.h) and OneButton 2.6.2 (without LVGL 8)."
    & $cliExe --config-file $cfgPath lib list
}

Write-Output "[DONE] EV_Setup environment bootstrap complete."
