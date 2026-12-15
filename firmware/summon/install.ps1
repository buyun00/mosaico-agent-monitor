param([string]$Port="COM5")
$ErrorActionPreference='Stop'
$serial=$env:SUMMON_MOSAICO_USB
if(!$serial){$serial=Get-Content -LiteralPath "$PSScriptRoot\host\device.local" -Raw}
$serial=$serial.Trim().ToUpperInvariant()
if($serial -cnotmatch '^SM-[0-9A-F]{12}$'){throw 'Missing or invalid Mosaico board USB serial.'}
$mac=$serial.Substring(3) -replace '(..)(?=.)','$1:'
$device=Get-CimInstance Win32_SerialPort | Where-Object DeviceID -eq $Port
$hardware=Get-PnpDevice -PresentOnly | Where-Object InstanceId -eq "USB\VID_303A&PID_0020\$mac"
if(!$hardware -or $device.PNPDeviceID -notlike 'USB\VID_303A&PID_0020&MI_00\*'){throw 'Target Mosaico ROM port not found.'}
$py=Join-Path $PSScriptRoot '..\..\tools\espressif\python_env\idf6.2_py3.12_env\Scripts\python.exe'
$env:PYTHONUTF8='1'
Push-Location "$PSScriptRoot\build"
try {
    $opts=@('--chip','esp32s31','-p',$Port,'--before','no-reset','--after','no-reset','--no-stub')
    $info=(& $py -m esptool @opts flash-id | Out-String)
    if ($LASTEXITCODE -or $info -notmatch [regex]::Escape($mac) -or $info -notmatch 'Detected flash size: 16MB'){throw 'Device identity or flash size mismatch.'}
    if((Get-Item summon-mosaico.bin).Length -gt 3145728 -or (Get-Item bootloader/bootloader.bin).Length -gt 24576){throw 'Firmware too large.'}
    & $py -m esptool --chip esp32s31 -p $Port -b 460800 --before no-reset --after hard-reset --no-stub write-flash --flash-mode dio --flash-freq 80m --flash-size 16MB 0x2000 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0x10000 summon-mosaico.bin 0xe10000 ota_data_initial.bin
    # On this S31, watchdog reset can disconnect COM5 before esptool restores the baud rate.
    # Only the expected application on the same board can resolve that ambiguous result.
    $writeStatus=$LASTEXITCODE
    & $py "$PSScriptRoot\host\link.py" confirm
    if($LASTEXITCODE){throw "USB startup not confirmed. esptool exit $writeStatus."}
} finally { Pop-Location }
