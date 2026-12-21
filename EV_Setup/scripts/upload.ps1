param(
    [Parameter(Mandatory = $true)]
    [string]$SketchPath,
    [string]$Port = "",
    [string]$UploadSpeed = "921600",
    [string]$LogName = ""
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "env.ps1")
Initialize-EvProxy

$resolvedSketch = (Resolve-Path $SketchPath).Path
$sketchName = Split-Path $resolvedSketch -Leaf
$buildDir = Join-Path $EV_ROOT "build\$sketchName"
$comPort = Get-Esp32C6Port -PreferredPort $Port
New-Item -ItemType Directory -Force -Path $LOGS_DIR | Out-Null

$fqbnUse = "esp32:esp32:esp32c6:CDCOnBoot=cdc,CPUFreq=160,FlashFreq=80,FlashMode=qio,FlashSize=16M,PartitionScheme=huge_app,UploadSpeed=$UploadSpeed"
if (-not $LogName) {
    $LogName = "upload_${sketchName}_$(Get-Date -Format 'yyyyMMdd_HHmmss').log"
}
$logPath = Join-Path $LOGS_DIR $LogName

"=== [$(Get-Date -Format o)] Uploading $resolvedSketch to $comPort ===" | Tee-Object -FilePath $logPath
"FQBN: $fqbnUse" | Tee-Object -FilePath $logPath -Append
$prevEap = $ErrorActionPreference
$ErrorActionPreference = "Continue"
& $ARDUINO_CLI --config-file $ARDUINO_CFG upload `
    --fqbn $fqbnUse `
    --port $comPort `
    --input-dir $buildDir `
    --verify `
    $resolvedSketch 2>&1 | Tee-Object -FilePath $logPath -Append
$rc = $LASTEXITCODE
$ErrorActionPreference = $prevEap

if ($rc -ne 0) {
    throw "Upload failed with exit code $rc. Try -UploadSpeed 115200. See $logPath"
}
Write-Output "Upload + verify succeeded on $comPort. Log: $logPath"
