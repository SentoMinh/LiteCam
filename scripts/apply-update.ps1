param([int]$ProcessId,[string]$Source,[string]$Target,[string]$Exe="LiteCam.exe")
$ErrorActionPreference='Stop'
$logDir=Join-Path $env:LOCALAPPDATA 'LiteCam'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$log=Join-Path $logDir 'update.log'
function Write-UpdateLog([string]$Message){try{"$(Get-Date -Format o) $Message"|Add-Content -LiteralPath $log -Encoding utf8}catch{}}
function Show-Failure([string]$Message){
 Write-UpdateLog "FAILED: $Message"
 try{Add-Type -AssemblyName System.Windows.Forms;[System.Windows.Forms.MessageBox]::Show("LiteCam update failed.`n`n$Message`n`nLog: $log","LiteCam update",'OK','Error')|Out-Null}catch{}
 try{if(Test-Path -LiteralPath (Join-Path $Target $Exe)){Start-Process -FilePath (Join-Path $Target $Exe) -WorkingDirectory $Target}}catch{}
 exit 1
}
try{
 Write-UpdateLog "source=$Source target=$Target pid=$ProcessId"
 Wait-Process -Id $ProcessId -Timeout 60 -ErrorAction SilentlyContinue
 Start-Sleep -Milliseconds 700
 $sourceExe=Join-Path $Source $Exe
 if(!(Test-Path -LiteralPath $sourceExe)){Show-Failure "The downloaded archive has no $Exe."}
 & robocopy $Source $Target /E /R:2 /W:2 /NP /NFL /NDL /NJH /NJS | Out-Null
 if($LASTEXITCODE -ge 8){Show-Failure "File copy failed (robocopy exit $LASTEXITCODE). Close LiteCam and camera apps, then run the downloaded LiteCam.exe manually."}
 Write-UpdateLog "copied"
 Start-Process -FilePath (Join-Path $Target $Exe) -WorkingDirectory $Target
 Write-UpdateLog "restarted"
 exit 0
}catch{
 Show-Failure $_.Exception.Message
}
