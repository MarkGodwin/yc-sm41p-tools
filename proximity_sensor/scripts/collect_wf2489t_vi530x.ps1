[CmdletBinding()]
param(
    [string]$AdbPath,
    [string]$OutputDirectory,
    [switch]$RunLiveTest
)

$ErrorActionPreference = 'Stop'

if (-not $AdbPath) {
    $adbCommand = Get-Command adb -ErrorAction SilentlyContinue
    if ($adbCommand) {
        $AdbPath = $adbCommand.Source
    } else {
        $defaultAdb = Join-Path $env:LOCALAPPDATA 'Android\Sdk\platform-tools\adb.exe'
        if (Test-Path -LiteralPath $defaultAdb) {
            $AdbPath = $defaultAdb
        }
    }
}

if (-not $AdbPath -or -not (Test-Path -LiteralPath $AdbPath)) {
    throw 'ADB was not found. Pass -AdbPath with the full path to adb.exe.'
}

if (-not $OutputDirectory) {
    $timestamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $OutputDirectory = Join-Path $PSScriptRoot "..\investigations\wf2489t-rk3576-a14\captures\$timestamp"
}
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null

function Invoke-AdbCapture {
    param(
        [Parameter(Mandatory)] [string]$Name,
        [Parameter(Mandatory)] [string[]]$Arguments
    )

    $output = & $AdbPath @Arguments 2>&1
    $exitCode = $LASTEXITCODE
    $output | Out-File -LiteralPath (Join-Path $OutputDirectory "$Name.txt") -Encoding utf8
    if ($exitCode -ne 0) {
        throw "ADB capture '$Name' failed with exit code $exitCode."
    }
    return $output
}

function Get-RootValue {
    param([Parameter(Mandatory)] [string]$Path)

    $value = & $AdbPath shell su 0 cat $Path 2>&1
    if ($LASTEXITCODE -ne 0) {
        throw "Unable to read $Path"
    }
    return (($value -join "`n").Trim())
}

$deviceLines = & $AdbPath devices 2>&1
if ($LASTEXITCODE -ne 0) {
    throw 'Unable to query ADB devices.'
}
$connected = @($deviceLines | Where-Object { $_ -match "`tdevice$" })
if ($connected.Count -ne 1) {
    throw "Expected exactly one authorized ADB device; found $($connected.Count)."
}

Invoke-AdbCapture identity @('devices', '-l') | Out-Null
Invoke-AdbCapture properties @('shell', 'getprop') | Out-Null
Invoke-AdbCapture kernel @('shell', 'su', '0', 'sh', '-c', 'uname -a; cat /proc/version; zcat /proc/config.gz') | Out-Null
Invoke-AdbCapture i2c @('shell', 'su', '0', 'ls', '-la', '/sys/bus/i2c/devices') | Out-Null
Invoke-AdbCapture vi530x-i2c @('shell', 'su', '0', 'sh', '-c', 'ls -la /sys/bus/i2c/devices/4-006c; cat /sys/bus/i2c/devices/4-006c/uevent') | Out-Null
Invoke-AdbCapture vi530x-device-tree @('shell', 'su', '0', 'ls', '-la', '/proc/device-tree/i2c@2ac70000/vi530x@6c') | Out-Null
Invoke-AdbCapture input-devices @('shell', 'su', '0', 'cat', '/proc/bus/input/devices') | Out-Null
Invoke-AdbCapture vi530x-events @('shell', 'su', '0', 'getevent', '-lp', '/dev/input/event3') | Out-Null
Invoke-AdbCapture sensorservice @('shell', 'dumpsys', 'sensorservice') | Out-Null
Invoke-AdbCapture modules @('shell', 'su', '0', 'cat', '/proc/modules') | Out-Null
Invoke-AdbCapture vi530x-files @('shell', 'su', '0', 'sh', '-c', 'ls -l /dev/vi530x /dev/input/event3 /system/xbin/vi530x_general_ioctl /vendor/etc/firmware/VI5301-V40_Firmware_R03_V1.18.bin') | Out-Null
Invoke-AdbCapture vi530x-dmesg @('shell', 'su', '0', 'dmesg') | Out-Null

$controlPaths = [ordered]@{
    wake_distance_cm = '/sys/class/input/input3/wake_distance_cm'
    wakeup_enable = '/sys/class/input/input3/wakeup_enable'
    wakeup_threshold = '/sys/class/input/input3/wakeup_threshold'
    chip_enable = '/sys/class/input/input3/chip_enable'
    period = '/sys/class/input/input3/period'
}

$before = [ordered]@{}
foreach ($item in $controlPaths.GetEnumerator()) {
    $before[$item.Key] = Get-RootValue $item.Value
}
$before.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" } |
    Out-File -LiteralPath (Join-Path $OutputDirectory 'vi530x-controls-before.txt') -Encoding utf8

if ($RunLiveTest) {
    try {
        Invoke-AdbCapture live-ranging @('shell', 'su', '0', 'timeout', '15', '/system/xbin/vi530x_general_ioctl') | Out-Null
    } finally {
        $restoreLog = [Collections.Generic.List[string]]::new()
        foreach ($item in $controlPaths.GetEnumerator()) {
            $current = Get-RootValue $item.Value
            $expected = $before[$item.Key]
            if ($current -ne $expected) {
                if ($expected -notmatch '^\d+$') {
                    throw "Refusing to restore non-numeric value for $($item.Key): '$expected'"
                }
                $command = "printf '%s\n' '$expected' > '$($item.Value)'"
                & $AdbPath shell su 0 sh -c $command
                if ($LASTEXITCODE -ne 0) {
                    throw "Failed to restore $($item.Key) to $expected"
                }
                $restoreLog.Add("restored $($item.Key)=$expected")
            } else {
                $restoreLog.Add("unchanged $($item.Key)=$expected")
            }
        }
        $restoreLog | Out-File -LiteralPath (Join-Path $OutputDirectory 'vi530x-restore.txt') -Encoding utf8
    }
}

$after = [ordered]@{}
foreach ($item in $controlPaths.GetEnumerator()) {
    $after[$item.Key] = Get-RootValue $item.Value
}
$after.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" } |
    Out-File -LiteralPath (Join-Path $OutputDirectory 'vi530x-controls-after.txt') -Encoding utf8

Write-Host "VI530x investigation captured in $OutputDirectory"
