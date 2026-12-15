param([Parameter(ValueFromRemainingArguments=$true)][string[]]$Options)
$ErrorActionPreference='Stop'
$py=Join-Path $PSScriptRoot '..\..\tools\espressif\python_env\idf6.2_py3.12_env\Scripts\python.exe'
$env:PYTHONUTF8='1'
& $py "$PSScriptRoot\host\link.py" @Options
if ($LASTEXITCODE -ne 0) {throw "Summon Link failed ($LASTEXITCODE)"}
