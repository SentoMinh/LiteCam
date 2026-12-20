[CmdletBinding()]
param([switch]$ProbeOnly)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Install Visual Studio 2022 C++ Build Tools and a Windows 11 SDK.' }
& (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
$out = Join-Path $root 'build'
$obj = Join-Path $out 'native-obj'
New-Item -ItemType Directory -Force $obj | Out-Null
Push-Location $obj
try {
    function Compile([string]$name, [string[]]$sources, [string[]]$extra) {
        $inputs = @($sources | ForEach-Object {Join-Path $root $_})
        $flags = @('/nologo','/std:c++20','/EHsc','/permissive-','/W4','/wd4324','/O2','/MT','/utf-8','/DUNICODE','/D_UNICODE','/DNOMINMAX','/D_WIN32_WINNT=0x0A00',"/I$root\native","/Fe:$out\$name")
        & cl @flags @inputs @extra '/link' '/INCREMENTAL:NO' 'mf.lib' 'mfplat.lib' 'mfuuid.lib' 'mfreadwrite.lib' 'mfsensorgroup.lib' 'd3d11.lib' 'dxgi.lib' 'ole32.lib' 'advapi32.lib' 'propsys.lib' 'runtimeobject.lib' 'shlwapi.lib' 'ksuser.lib' 'winmm.lib'
        if ($LASTEXITCODE) {throw "Compiling $name failed ($LASTEXITCODE)."}
    }
    Compile 'LiteCamProbe.exe' @('tests/native/Probe.cpp') @()
    if (!$ProbeOnly) {
        Compile 'LiteCamSource.dll' @('native/CameraSource/Source.cpp') @('/LD')
        Compile 'LiteCamBridge.dll' @('native/Bridge.cpp') @('/LD')
        Compile 'LiteCamNativeTests.exe' @('tests/native/NativeTests.cpp') @()
    }
} finally { Pop-Location }