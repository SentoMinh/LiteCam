#Requires -RunAsAdministrator
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$data = Join-Path $env:ProgramData 'LiteCam'
$target = Join-Path $data 'LiteCamSource.dll'
$regsvr = Join-Path $env:WINDIR 'System32\regsvr32.exe'
if (Test-Path -LiteralPath $target) {
    & $regsvr /s /u $target
    if ($LASTEXITCODE -ne 0) { throw "Camera source unregistration failed (regsvr32 exit $LASTEXITCODE). Close camera consumers and retry." }
}
# Remove a stale key even if the DLL was deleted or unregistration could not run.
$clsid = '{595169C8-9647-47DA-A2DF-1379FDAF8347}'
Remove-Item -LiteralPath "HKLM:\Software\Classes\CLSID\$clsid" -Recurse -Force -ErrorAction SilentlyContinue
if (Test-Path -LiteralPath $data) {
    try { Remove-Item -LiteralPath $data -Recurse -Force }
    catch { throw "The camera files are still in use. Close LiteCam and any app using the LiteCam camera, then run Remove camera again. $($_.Exception.Message)" }
}
Write-Host "LiteCam camera source removed. Other cameras were not changed."
