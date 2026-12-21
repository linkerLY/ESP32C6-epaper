param(
    [string]$Port = "",
    [int]$BaudRate = 115200,
    [int]$DurationSeconds = 0,
    [string]$LogFile = "",
    [switch]$ResetOnOpen,
    [string]$SendCommand = ""
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "env.ps1")

$comPort = Get-Esp32C6Port -PreferredPort $Port
$sp = New-Object System.IO.Ports.SerialPort $comPort, $BaudRate, "None", 8, "One"
$sp.ReadTimeout = 200
$sp.WriteTimeout = 1000
$sp.NewLine = "`n"
$sp.DtrEnable = $false
$sp.RtsEnable = $false

$writer = $null
if ($LogFile) {
    $parentDir = Split-Path $LogFile -Parent
    if ($parentDir) { New-Item -ItemType Directory -Force -Path $parentDir | Out-Null }
    $writer = New-Object System.IO.StreamWriter($LogFile, $false, [System.Text.Encoding]::UTF8)
    $writer.AutoFlush = $true
}

try {
    $sp.Open()
    $header = "=== Serial monitor opened on $comPort @ $BaudRate baud [$(Get-Date -Format o)] ==="
    Write-Output $header
    if ($writer) { $writer.WriteLine($header) }

    if ($ResetOnOpen) {
        # Native USB-Serial/JTAG reset pulse via RTS
        $sp.DtrEnable = $false
        $sp.RtsEnable = $true
        Start-Sleep -Milliseconds 100
        $sp.RtsEnable = $false
        Start-Sleep -Milliseconds 100
    }

    if ($SendCommand) {
        Start-Sleep -Milliseconds 300
        $sp.WriteLine($SendCommand)
    }

    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    while ($true) {
        if ($DurationSeconds -gt 0 -and $sw.Elapsed.TotalSeconds -ge $DurationSeconds) {
            break
        }
        try {
            $line = $sp.ReadLine()
            $ts = Get-Date -Format "HH:mm:ss.fff"
            $out = "[$ts] $($line.TrimEnd("`r"))"
            Write-Output $out
            if ($writer) { $writer.WriteLine($out) }
        } catch [System.TimeoutException] {
            # Normal read timeout
        }
    }
} finally {
    if ($sp.IsOpen) { $sp.Close() }
    $sp.Dispose()
    if ($writer) { $writer.Close(); $writer.Dispose() }
}
