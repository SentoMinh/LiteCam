#Requires -RunAsAdministrator
[CmdletBinding()]
param([string]$UserSid)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$source = Join-Path $root 'LiteCamSource.dll'
if (!(Test-Path -LiteralPath $source)) {
    $developerSource = Join-Path $root 'build\LiteCamSource.dll'
    if (Test-Path -LiteralPath $developerSource) { $source = $developerSource }
}
if (!(Test-Path -LiteralPath $source)) { throw "LiteCamSource.dll is missing beside this package. Use the packaged LiteCam build." }
$data = Join-Path $env:ProgramData 'LiteCam'
New-Item -ItemType Directory -Force -Path $data | Out-Null
$target = Join-Path $data 'LiteCamSource.dll'
$userSid = if ($UserSid -match '^S-1-[0-9-]+$') { $UserSid } else { ([Security.Principal.WindowsIdentity]::GetCurrent()).User.Value }

# Replace a previous copy without unregistering it first. If a consumer holds the DLL,
# the copy fails and the existing registration remains intact; close consumers and retry.
$regsvr = Join-Path $env:WINDIR 'System32\regsvr32.exe'
try {
    Copy-Item -LiteralPath $source -Destination $target -Force
} catch {
    throw "Could not replace LiteCamSource.dll. Close LiteCam and any app using the LiteCam camera, then retry. $($_.Exception.Message)"
}

# Source.dll maps this file read-only in Frame Server (session 0); LiteCam writes frames here.
# The size is sizeof(SharedFrames) and is asserted in NativeTests.cpp.
$frameSize = 7372864
$frames = Join-Path $data 'frames.bin'
$stream = [IO.File]::Open($frames, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite)
try {
    if ($stream.Length -ne $frameSize) { $stream.SetLength($frameSize) }
} finally { $stream.Dispose() }

# Frame Server runs as Local Service / Local System. The LiteCam user gets read/write
# access to frame data only (no DELETE). Do not grant write access to the DLL or directory.
& icacls $target /inheritance:r /grant:r "*${userSid}:RX" '*S-1-5-19:RX' '*S-1-5-18:RX' '*S-1-5-32-544:F' | Out-Null
if ($LASTEXITCODE) { throw "Could not set camera DLL permissions (icacls exit $LASTEXITCODE)." }
& icacls $data /inheritance:r `
    /grant:r '*S-1-5-18:(OI)(CI)F' '*S-1-5-32-544:(OI)(CI)F' "*${userSid}:(OI)(CI)RX" '*S-1-5-19:(OI)(CI)RX' | Out-Null
if ($LASTEXITCODE) { throw "Could not restrict camera data permissions (icacls exit $LASTEXITCODE)." }
# RW is read/write frame data without DELETE; the camera only needs to update the file.
& icacls $frames /inheritance:r /grant:r "*${userSid}:RW" '*S-1-5-19:R' '*S-1-5-18:F' '*S-1-5-32-544:F' | Out-Null
if ($LASTEXITCODE) { throw "Could not set frame file permissions (icacls exit $LASTEXITCODE)." }

& $regsvr /s $target
if ($LASTEXITCODE -ne 0) { throw "Camera source registration failed (regsvr32 exit $LASTEXITCODE)." }
$clsid = '{595169C8-9647-47DA-A2DF-1379FDAF8347}'
if (!(Test-Path -LiteralPath "HKLM:\Software\Classes\CLSID\$clsid\InprocServer32")) {
    throw "Camera source registration did not create the expected CLSID key."
}

$log = Join-Path $data 'install.log'
"Installed LiteCam camera source at $(Get-Date -Format o)`r`nSource: $target`r`nData: $frames`r`n" |
    Out-File -LiteralPath $log -Encoding utf8 -Append
Write-Host "LiteCam camera source installed. Start LiteCam and press Start camera to make it visible."
