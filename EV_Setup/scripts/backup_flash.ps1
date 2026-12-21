param(
    [string]$Port = "",
    [string]$Baud = "921600",
    [string]$OutputName = ""
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "env.ps1")

$comPort = Get-Esp32C6Port -PreferredPort $Port
$esptool = Get-EsptoolPath
New-Item -ItemType Directory -Force -Path $BACKUPS_DIR | Out-Null
New-Item -ItemType Directory -Force -Path $LOGS_DIR | Out-Null

$stamp = Get-Date -Format "yyyyMMdd_HHmmss"
if (-not $OutputName) { $OutputName = "factory_flash_16MB_$stamp.bin" }
$binPath = Join-Path $BACKUPS_DIR $OutputName
$shaPath = "$binPath.sha256"
$chipLog = Join-Path $LOGS_DIR "chip_and_flash_info_$stamp.log"
$bakLog = Join-Path $LOGS_DIR "flash_backup_$stamp.log"

"=== [$(Get-Date -Format o)] Reading chip_id / flash_id on $comPort ===" | Tee-Object -FilePath $chipLog
& $esptool --chip esp32c6 --port $comPort --baud 115200 flash_id 2>&1 | Tee-Object -FilePath $chipLog -Append
if ($LASTEXITCODE -ne 0) { throw "esptool flash_id failed ($LASTEXITCODE)" }

"=== [$(Get-Date -Format o)] Reading MAC on $comPort ===" | Tee-Object -FilePath $chipLog -Append
& $esptool --chip esp32c6 --port $comPort --baud 115200 read_mac 2>&1 | Tee-Object -FilePath $chipLog -Append

"=== [$(Get-Date -Format o)] Backing up full 16MB (0x0..0x1000000) to $binPath ===" | Tee-Object -FilePath $bakLog
& $esptool --chip esp32c6 --port $comPort --baud $Baud read_flash 0x0 0x1000000 $binPath 2>&1 | Tee-Object -FilePath $bakLog -Append
if ($LASTEXITCODE -ne 0) { throw "esptool read_flash failed ($LASTEXITCODE)" }

$size = (Get-Item $binPath).Length
$hash = (Get-FileHash -Path $binPath -Algorithm SHA256).Hash.ToLower()
"$hash  $OutputName" | Set-Content -Path $shaPath -Encoding ASCII

"Backup complete: $binPath" | Tee-Object -FilePath $bakLog -Append
"Size: $size bytes (expected 16777216)" | Tee-Object -FilePath $bakLog -Append
"SHA256: $hash" | Tee-Object -FilePath $bakLog -Append
if ($size -ne 16777216) { throw "Backup size mismatch! Got $size bytes." }
