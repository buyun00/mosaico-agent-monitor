# Per-user background bridge. Calling again is safe. No system autostart is added.
param([switch]$Stop)
if($Stop){
    New-Item -Path "$PSScriptRoot\host\bridge.stop" -ItemType File -Force | Out-Null
    return
}
$ErrorActionPreference='Stop'
$py=(Resolve-Path "$PSScriptRoot\..\..\tools\espressif\python_env\idf6.2_py3.12_env\Scripts\pythonw.exe").Path
$env:PYTHONUTF8='1'
$process=Start-Process -FilePath $py -WorkingDirectory "$PSScriptRoot\host" -ArgumentList @('-X','utf8','link.py','bridge') -WindowStyle Hidden -PassThru
$process.Id
