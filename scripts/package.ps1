[CmdletBinding()]
param([switch]$SkipNative,[switch]$SkipUi,[string]$Version)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$dist = Join-Path $root 'dist'
$app = Join-Path $dist 'LiteCam'
if (!$SkipNative) { & (Join-Path $PSScriptRoot 'build-native.ps1') }
if (Test-Path -LiteralPath $app) { Remove-Item -LiteralPath $app -Recurse -Force }
New-Item -ItemType Directory -Force -Path $app | Out-Null

$publish = @((Join-Path $root 'src\LiteCam.App\LiteCam.App.csproj'),'-c','Release','-r','win-x64','--self-contained','true','-p:DebugType=None','-p:DebugSymbols=false','-o',$app)
if ($Version) { $publish += "-p:Version=$Version" }
& dotnet publish @publish
if ($LASTEXITCODE) { throw "dotnet publish failed ($LASTEXITCODE)." }

Copy-Item (Join-Path $root 'build\LiteCamBridge.dll') $app -Force
Copy-Item (Join-Path $root 'build\LiteCamSource.dll') $app -Force
$expectedFrameSize = 66355264
$installer = Get-Content -Raw (Join-Path $root 'scripts\install-camera.ps1')
if ($installer -notmatch ('\$frameSize = ' + $expectedFrameSize)) { throw "install-camera.ps1 frame size does not match native SharedFrames ($expectedFrameSize)." }
$smokeSource = Get-Content -Raw (Join-Path $root 'src\LiteCam.App\NativeSmoke.cs')
if ($smokeSource -notmatch [regex]::Escape("$expectedFrameSize")) { throw "NativeSmoke.cs frame size does not match native SharedFrames ($expectedFrameSize)." }
$mainSource = Get-Content -Raw (Join-Path $root 'src\LiteCam.App\MainForm.cs')
if ($mainSource -notmatch [regex]::Escape("FrameFileBytes=$expectedFrameSize")) { throw "MainForm.cs frame size does not match native SharedFrames ($expectedFrameSize)." }
if ((Get-FileHash (Join-Path $app 'LiteCamSource.dll')).Hash -ne (Get-FileHash (Join-Path $root 'build\LiteCamSource.dll')).Hash) { throw "Packaged LiteCamSource.dll does not match the native build." }
Copy-Item (Join-Path $root 'build\LiteCamProbe.exe') $app -Force
$scripts = Join-Path $app 'scripts'
New-Item -ItemType Directory -Force -Path $scripts | Out-Null
Copy-Item (Join-Path $root 'scripts\install-camera.ps1') $scripts -Force
Copy-Item (Join-Path $root 'scripts\remove-camera.ps1') $scripts -Force
Copy-Item (Join-Path $root 'scripts\apply-update.ps1') $scripts -Force
Copy-Item (Join-Path $root 'README.md') $app -Force
Copy-Item (Join-Path $root 'THIRD-PARTY-NOTICES.md') $app -Force
$docs = Join-Path $app 'docs'
New-Item -ItemType Directory -Force -Path $docs | Out-Null
Copy-Item (Join-Path $root 'docs\verification.md') $docs -Force

$zip = Join-Path $dist 'LiteCam-win-x64.zip'
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path $app -DestinationPath $zip -CompressionLevel Optimal
$sha = Join-Path $dist 'LiteCam-win-x64.zip.sha256'
$hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  LiteCam-win-x64.zip" | Out-File -LiteralPath $sha -Encoding ascii -NoNewline
if (!$SkipUi) {
    $ui = Start-Process -FilePath (Join-Path $app 'LiteCam.exe') -ArgumentList '--ui-smoke' -WorkingDirectory $root -Wait -PassThru
    if ($ui.ExitCode) { throw "Packaged UI smoke failed ($($ui.ExitCode))." }
}
Get-ChildItem $app | Select-Object Name,Length
Write-Host "Package: $app"
Write-Host "Archive: $zip"
Write-Host "Checksum: $sha"
