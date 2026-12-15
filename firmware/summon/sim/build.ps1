# Build the local headless renderer with the same library sources as ESP-IDF.
$ErrorActionPreference='Stop'
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -products '*' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$vs){throw 'MSVC x64 build tools are required'}
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64 -no_logo' | Out-Null
$lua=(Resolve-Path "$PSScriptRoot\..\managed_components\georgik__lua").Path
$json=(Resolve-Path "$PSScriptRoot\..\managed_components\espressif__cjson\cJSON").Path
$sources=Get-Content -LiteralPath "$lua\CMakeLists.txt" | ForEach-Object {
    if($_ -match '"(lua/[a-z0-9]+\.c)"' -and $Matches[1] -notin @('lua/linit.c','lua/liolib.c','lua/loslib.c','lua/loadlib.c','lua/ldblib.c')){
        Join-Path $lua $Matches[1]
    }
}
$folder=New-Item -ItemType Directory -Force -Path "$PSScriptRoot\bin"
Push-Location -LiteralPath $folder.FullName
try {
    & cl.exe /nologo /std:c17 /O2 /utf-8 /MT /MP8 /D_CRT_SECURE_NO_WARNINGS /DCONFIG_LUA_MAXSTACK=10000 "/I$lua\include" "/I$lua\lua" "/I$json" /Fesummon-sim.exe "$PSScriptRoot\desktop.c" "$json\cJSON.c" @sources /link /INCREMENTAL:NO
    if($LASTEXITCODE){throw "Simulator compilation failed ($LASTEXITCODE)"}
} finally {Pop-Location}
