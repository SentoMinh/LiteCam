#Requires -RunAsAdministrator
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$setupLog = Join-Path $env:ProgramData 'LiteCam-setup.log'
function Write-SetupLog([string]$Message) {
    try { "$(Get-Date -Format o) remove: $Message" | Add-Content -LiteralPath $setupLog -Encoding utf8 } catch {}
}
try {
    $data = Join-Path $env:ProgramData 'LiteCam'
    $clsid = '{595169C8-9647-47DA-A2DF-1379FDAF8347}'
    $key = "HKLM:\Software\Classes\CLSID\$clsid"

    # Removing the CLSID key is the actual unregister operation. It does not load the DLL,
    # so it still works after a crashed install or while Frame Server holds the old file.
    Remove-Item -LiteralPath $key -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath "HKLM:\Software\WOW6432Node\Classes\CLSID\$clsid" -Recurse -Force -ErrorAction SilentlyContinue
    if (Test-Path -LiteralPath $key) { throw "Could not remove the camera registration key. Close apps using LiteCam and retry." }

    $leftover = $false
    if (Test-Path -LiteralPath $data) {
        try { Remove-Item -LiteralPath $data -Recurse -Force }
        catch {
            $leftover = $true
            Write-SetupLog "registration removed; files in use: $($_.Exception.Message)"
        }
    }
    if ($leftover) {
        Write-SetupLog "partial: unregistered, leftover files"
        Write-Host "LiteCam camera was unregistered. Some files are still in use; close Discord/camera apps and run Remove camera again to clean them up."
        exit 2
    }
    Write-SetupLog "success"
    Write-Host "LiteCam camera source removed. Other cameras were not changed."
    exit 0
} catch {
    Write-SetupLog "FAILED: $($_.Exception.Message)"
    Write-SetupLog $_.ScriptStackTrace
    Write-Error $_.Exception.Message
    exit 1
}
