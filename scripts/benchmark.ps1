[CmdletBinding()]
param([int]$Seconds = 30,[string]$Video,[int]$Width = 640,[int]$Height = 480,[int]$Fps = 30)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$arguments = @('run','--project',(Join-Path $root 'src\LiteCam.App'),'-c','Release','--','--native-smoke','--seconds',$Seconds,'--width',$Width,'--height',$Height,'--fps',$Fps)
if ($Video) { $arguments += @('--video',$Video) }
Push-Location $root
try {
    & dotnet @arguments 2>&1 | Tee-Object -FilePath (Join-Path $root 'artifacts\native-smoke.log')
    if ($LASTEXITCODE) { throw "native benchmark failed ($LASTEXITCODE)." }
    Write-Host "Native file pipeline benchmark: $Seconds seconds. Camera installation and consumer checks are separate."
} finally { Pop-Location }
