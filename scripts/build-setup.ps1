[CmdletBinding()]
param([string]$Version = '1.0.5')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$zip = Join-Path $root 'dist\LiteCam-win-x64.zip'
if (!(Test-Path -LiteralPath $zip)) { throw 'Run scripts\package.ps1 first so dist\LiteCam-win-x64.zip exists.' }
$project = Join-Path $root 'tools\LiteCam.Setup\LiteCam.Setup.csproj'
$out = Join-Path $root 'dist\setup'
if (Test-Path -LiteralPath $out) { Remove-Item -LiteralPath $out -Recurse -Force }
$publish = @($project, '-c', 'Release', '-r', 'win-x64', '--self-contained', 'true',
    '-p:PublishSingleFile=true', '-p:EnableCompressionInSingleFile=true', '-p:PublishTrimmed=true',
    "-p:PayloadZip=$zip", "-p:Version=$Version", '-p:DebugType=None', '-p:DebugSymbols=false',
    '-p:SatelliteResourceLanguages=en', '-o', $out)
& dotnet publish @publish
if ($LASTEXITCODE) { throw "Setup publish failed ($LASTEXITCODE)." }
$exe = Join-Path $out 'LiteCam-Setup.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'The setup executable was not produced.' }
$target = Join-Path $root "dist\LiteCam-Setup-$Version.exe"
Copy-Item -LiteralPath $exe -Destination $target -Force
$hash = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $([IO.Path]::GetFileName($target))" | Out-File -LiteralPath "$target.sha256" -Encoding ascii -NoNewline
Get-Item -LiteralPath $target | Select-Object Name, Length
Write-Host "Setup: $target"
Write-Host "Checksum: $target.sha256"
