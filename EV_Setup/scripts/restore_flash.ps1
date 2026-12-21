param(
    [Parameter(Mandatory = $true)]
    [string]$BackupBinPath,
    [string]$Port = "",
    [string]$Baud = "921600",
    [switch]$ConfirmRestore
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "env.ps1")

if (-not $ConfirmRestore) {
    Write-Output "DRY RUN: Pass -ConfirmRestore to actually write $BackupBinPath to Flash 0x0."
    exit 0
}

$binPath = (Resolve-Path $BackupBinPath).Path
$size = (Get-Item $binPath).Length
if ($size -ne 16777216) {
    throw "Unexpected backup file size ($size bytes, expected 16777216)."
}

$shaPath = "$binPath.sha256"
if (Test-Path $shaPath) {
    $expected = ((Get-Content $shaPath -First 1) -split '\s+')[0].ToLower()
    $actual = (Get-FileHash -Path $binPath -Algorithm SHA256).Hash.ToLower()
    if ($actual -ne $expected) {
        throw "SHA256 mismatch! Expected $expected, got $actual. Aborting restore."
    }
    Write-Output "SHA256 verified OK: $actual"
}

$comPort = Get-Esp32C6Port -PreferredPort $Port
$esptool = Get-EsptoolPath
$logPath = Join-Path $LOGS_DIR "flash_restore_$(Get-Date -Format 'yyyyMMdd_HHmmss').log"

"=== [$(Get-Date -Format o)] Restoring $binPath to $comPort ===" | Tee-Object -FilePath $logPath
& $esptool --chip esp32c6 --port $comPort --baud $Baud --before default_reset --after hard_reset write_flash --flash_mode keep --flash_freq keep --flash_size keep 0x0 $binPath 2>&1 | Tee-Object -FilePath $logPath -Append
if ($LASTEXITCODE -ne 0) { throw "Restore failed with exit code $LASTEXITCODE" }
Write-Output "Restore succeeded. Log: $logPath"
