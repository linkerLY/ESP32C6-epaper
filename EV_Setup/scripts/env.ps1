# Common environment setup for ESP32-C6-ePaper-1.54 under EV_Setup
$script:EV_ROOT = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$script:ARDUINO_CLI = Join-Path $EV_ROOT "tools\arduino-cli\arduino-cli.exe"
$script:ARDUINO_CFG = Join-Path $EV_ROOT "arduino\arduino-cli.yaml"
$script:LOGS_DIR = Join-Path $EV_ROOT "logs"
$script:BACKUPS_DIR = Join-Path $EV_ROOT "backups"
$script:FQBN = "esp32:esp32:esp32c6:CDCOnBoot=cdc,CPUFreq=160,FlashFreq=80,FlashMode=qio,FlashSize=16M,PartitionScheme=huge_app,UploadSpeed=921600"

function Initialize-EvProxy {
    if (-not $env:HTTPS_PROXY) {
        try {
            $reg = Get-ItemProperty -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Internet Settings' -ErrorAction SilentlyContinue
            if ($reg -and $reg.ProxyEnable -eq 1 -and $reg.ProxyServer) {
                $proxyUrl = $reg.ProxyServer
                if ($proxyUrl -notmatch '^https?://') {
                    $proxyUrl = "http://$proxyUrl"
                }
                $env:HTTP_PROXY = $proxyUrl
                $env:HTTPS_PROXY = $proxyUrl
            }
        } catch {}
    }
    if ($env:HTTPS_PROXY -and -not $env:ARDUINO_NETWORK_PROXY) {
        $env:ARDUINO_NETWORK_PROXY = $env:HTTPS_PROXY
    }
}

function Get-Esp32C6Port {
    param([string]$PreferredPort = "")
    if ($PreferredPort) { return $PreferredPort }
    $devs = Get-CimInstance Win32_PnPEntity -ErrorAction SilentlyContinue | Where-Object {
        $_.PNPDeviceID -match 'VID_303A&PID_1001' -and $_.Name -match '\((COM\d+)\)'
    }
    foreach ($d in $devs) {
        if ($d.Name -match '\((COM\d+)\)') {
            return $Matches[1]
        }
    }
    throw "ESP32-C6 native USB-Serial/JTAG port (VID_303A&PID_1001) not found. Specify -Port COMx explicitly."
}

function Get-EsptoolPath {
    $toolsRoot = Join-Path $EV_ROOT "arduino\data\packages\esp32\tools\esptool_py"
    if (Test-Path $toolsRoot) {
        $exe = Get-ChildItem -Path $toolsRoot -Recurse -Filter "esptool.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($exe) { return $exe.FullName }
    }
    throw "Bundled esptool.exe not found under $toolsRoot. Ensure esp32:esp32@3.3.0 is installed."
}
