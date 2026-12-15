param([Parameter(ValueFromRemainingArguments=$true)][string[]]$IdfArgs)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..\..").Path
if (!(Test-Path S:\)) { & subst S: $root }
if (!(Test-Path S:\firmware\summon\main\idf_component.yml) -or !([System.IO.Path]::GetFullPath($root) -eq 'S:\' -or ((& subst) -contains "S:\: => $root"))) {throw 'S: must point to this Mosaico workspace.'}
$env:IDF_PATH='S:\tools\idf'
$env:IDF_TOOLS_PATH='S:\tools\espressif'
$env:IDF_PYTHON_ENV_PATH="$env:IDF_TOOLS_PATH\python_env\idf6.2_py3.12_env"
$env:ESP_ROM_ELF_DIR="$env:IDF_TOOLS_PATH\tools\esp-rom-elfs\20260528"
$bin=Get-ChildItem "$env:IDF_TOOLS_PATH\tools\riscv32-esp-elf" -Recurse -Filter riscv32-esp-elf-gcc.exe | Select-Object -First 1 -ExpandProperty DirectoryName
$env:Path="$env:IDF_PYTHON_ENV_PATH\Scripts;$bin;S:\tools\espressif\tools\cmake\4.0.3\bin;S:\tools\espressif\tools\ninja\1.12.1;$env:Path"
# The vendor camera patch contains LF context while Windows IDF sources may be CRLF.
$env:GIT_CONFIG_COUNT='1'
$env:GIT_CONFIG_KEY_0='apply.ignorewhitespace'
$env:GIT_CONFIG_VALUE_0='change'
$env:IDF_TARGET='esp32s31'
$env:ESP_IDF_VERSION='6.2'
$env:IDF_SKIP_TOOLS_CHECK='1'
$env:PYTHONUTF8='1'
$env:PYTHONIOENCODING='utf-8'
$env:PYTHONUNBUFFERED='1'
$env:IDF_PY_BUILD_JOBS='18'
if(!$IdfArgs){$IdfArgs=@('build')}
& "$env:IDF_PYTHON_ENV_PATH\Scripts\python.exe" "$env:IDF_PATH\tools\idf.py" --preview -C S:/firmware/summon -B S:/firmware/summon/build @IdfArgs
if($LASTEXITCODE){throw "IDF failed $LASTEXITCODE"}
