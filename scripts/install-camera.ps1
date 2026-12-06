#Requires -RunAsAdministrator
[CmdletBinding()]
param([string]$UserSid)
$ErrorActionPreference = 'Stop'
$setupLog = Join-Path $env:ProgramData 'LiteCam-setup.log'
function Write-SetupLog([string]$Message) {
    try { "$(Get-Date -Format o) install: $Message" | Add-Content -LiteralPath $setupLog -Encoding utf8 } catch {}
}
try {
    $root = Split-Path $PSScriptRoot
    $source = Join-Path $root 'LiteCamSource.dll'
    if (!(Test-Path -LiteralPath $source)) {
        $developerSource = Join-Path $root 'build\LiteCamSource.dll'
        if (Test-Path -LiteralPath $developerSource) { $source = $developerSource }
    }
    if (!(Test-Path -LiteralPath $source)) { throw "LiteCamSource.dll is missing beside this package. Use the packaged LiteCam build." }

    $data = Join-Path $env:ProgramData 'LiteCam'
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    $userSid = if ($UserSid -match '^S-1-[0-9-]+$') { $UserSid } else { ([Security.Principal.WindowsIdentity]::GetCurrent()).User.Value }
    $regsvr = Join-Path $env:WINDIR 'System32\regsvr32.exe'

    # A versioned filename lets an update register a new file even while Frame Server
    # still has the previous DLL loaded. Reinstalling the same build is a no-op copy.
    $hash = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash.Substring(0, 8).ToLowerInvariant()
    $target = Join-Path $data "LiteCamSource-$hash.dll"
    if (!(Test-Path -LiteralPath $target)) {
        try { Copy-Item -LiteralPath $source -Destination $target -Force }
        catch { throw "Could not copy LiteCamSource.dll into ProgramData. Close LiteCam and camera apps, then retry. $($_.Exception.Message)" }
    }
    Write-SetupLog "source=$target user=$userSid"

    # Source.dll maps this file read-only in Frame Server (session 0); LiteCam writes frames here.
    # The size is sizeof(SharedFrames) and is asserted by native tests.
    $frameSize = 66355264
    $frames = Join-Path $data 'frames.bin'
    $stream = $null; $lastError = $null
    for ($attempt = 0; $attempt -lt 20 -and $null -eq $stream; $attempt++) {
        try { $stream = [IO.File]::Open($frames, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite) }
        catch { $lastError = $_.Exception.Message; Start-Sleep -Milliseconds 250 }
    }
    if ($null -eq $stream) {
        throw "Could not open frames.bin. Stop LiteCam output and close Discord/Windows Camera, then retry. $lastError"
    }
    try {
        if ($stream.Length -ne $frameSize) { $stream.SetLength($frameSize) }
    } catch {
        throw "Could not prepare frames.bin. Stop LiteCam output and close camera apps, then retry. $($_.Exception.Message)"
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
    Write-SetupLog "success"
    Write-Host "LiteCam camera source installed. Start LiteCam and press Start camera to make it visible."
    exit 0
} catch {
    Write-SetupLog "FAILED: $($_.Exception.Message)"
    Write-SetupLog $_.ScriptStackTrace
    Write-Error $_.Exception.Message
    exit 1
}
