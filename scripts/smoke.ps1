[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$log = Join-Path $root 'artifacts'
New-Item -ItemType Directory -Force -Path $log | Out-Null

function Step([string]$name, [scriptblock]$command) {
    Write-Host "== $name =="
    & $command 2>&1 | Tee-Object -FilePath (Join-Path $log "$name.log")
    if ($LASTEXITCODE) { throw "$name failed ($LASTEXITCODE)." }
}

Step 'native-tests' { & (Join-Path $root 'build\LiteCamNativeTests.exe') }
Step 'core-tests' { & dotnet run --project (Join-Path $root 'tests\LiteCam.Tests') -c Release }
Step 'ui-smoke' { & dotnet run --project (Join-Path $root 'src\LiteCam.App') -c Release -- --ui-smoke }
Step 'browser-30s' { & dotnet run --project (Join-Path $root 'src\LiteCam.App') -c Release -- --browser-smoke --seconds 30 }
Step 'vdo-smoke' { & dotnet run --project (Join-Path $root 'src\LiteCam.App') -c Release -- --vdo-smoke }
Write-Host "Synthetic and protocol checks passed. Camera installation and physical-device checks are reported separately."
