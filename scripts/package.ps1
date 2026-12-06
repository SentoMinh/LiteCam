[CmdletBinding()]
param([switch]$SkipNative,[switch]$SkipUi)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$dist = Join-Path $root 'dist'
$app = Join-Path $dist 'LiteCam'
if (!$SkipNative) { & (Join-Path $PSScriptRoot 'build-native.ps1') }
if (Test-Path -LiteralPath $app) { Remove-Item -LiteralPath $app -Recurse -Force }
New-Item -ItemType Directory -Force -Path $app | Out-Null

& dotnet publish (Join-Path $root 'src\LiteCam.App\LiteCam.App.csproj') -c Release -r win-x64 --self-contained true `
    -p:DebugType=None -p:DebugSymbols=false -o $app
if ($LASTEXITCODE) { throw "dotnet publish failed ($LASTEXITCODE)." }

Copy-Item (Join-Path $root 'build\LiteCamBridge.dll') $app -Force
Copy-Item (Join-Path $root 'build\LiteCamSource.dll') $app -Force
Copy-Item (Join-Path $root 'build\LiteCamProbe.exe') $app -Force
$scripts = Join-Path $app 'scripts'
New-Item -ItemType Directory -Force -Path $scripts | Out-Null
Copy-Item (Join-Path $root 'scripts\install-camera.ps1') $scripts -Force
Copy-Item (Join-Path $root 'scripts\remove-camera.ps1') $scripts -Force
Copy-Item (Join-Path $root 'README.md') $app -Force
Copy-Item (Join-Path $root 'THIRD-PARTY-NOTICES.md') $app -Force
$docs = Join-Path $app 'docs'
New-Item -ItemType Directory -Force -Path $docs | Out-Null
Copy-Item (Join-Path $root 'docs\verification.md') $docs -Force

$zip = Join-Path $dist 'LiteCam-win-x64.zip'
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path $app -DestinationPath $zip -CompressionLevel Optimal
if (!$SkipUi) {
    $ui = Start-Process -FilePath (Join-Path $app 'LiteCam.exe') -ArgumentList '--ui-smoke' -WorkingDirectory $root -Wait -PassThru
    if ($ui.ExitCode) { throw "Packaged UI smoke failed ($($ui.ExitCode))." }
}
Get-ChildItem $app | Select-Object Name,Length
Write-Host "Package: $app"
Write-Host "Archive: $zip"
