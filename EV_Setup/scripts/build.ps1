param(
    [Parameter(Mandatory = $true)]
    [string]$SketchPath,
    [string]$UploadSpeed = "921600",
    [string]$LogName = ""
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "env.ps1")
Initialize-EvProxy

$resolvedSketch = (Resolve-Path $SketchPath).Path
$sketchName = Split-Path $resolvedSketch -Leaf
$buildDir = Join-Path $EV_ROOT "build\$sketchName"
New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
New-Item -ItemType Directory -Force -Path $LOGS_DIR | Out-Null

$fqbnUse = "esp32:esp32:esp32c6:CDCOnBoot=cdc,CPUFreq=160,FlashFreq=80,FlashMode=qio,FlashSize=16M,PartitionScheme=huge_app,UploadSpeed=$UploadSpeed"
if (-not $LogName) {
    $LogName = "build_${sketchName}_$(Get-Date -Format 'yyyyMMdd_HHmmss').log"
}
$logPath = Join-Path $LOGS_DIR $LogName

"=== [$(Get-Date -Format o)] Compiling $resolvedSketch ===" | Tee-Object -FilePath $logPath
"FQBN: $fqbnUse" | Tee-Object -FilePath $logPath -Append
$prevEap = $ErrorActionPreference
$ErrorActionPreference = "Continue"
& $ARDUINO_CLI --config-file $ARDUINO_CFG compile `
    --fqbn $fqbnUse `
    --build-path $buildDir `
    --warnings default `
    $resolvedSketch 2>&1 | Tee-Object -FilePath $logPath -Append
$rc = $LASTEXITCODE
$ErrorActionPreference = $prevEap

if ($rc -ne 0) {
    throw "Compile failed with exit code $rc. See $logPath"
}
Write-Output "Build succeeded. Log: $logPath"
