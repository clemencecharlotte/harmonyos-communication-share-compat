[CmdletBinding()]
param([switch]$Restore)
$ErrorActionPreference='Stop'
$old='27B277371053472A33C4E84E6E45BE7CE7276DA7795D6ACE805762F03817DE07'
$new='38EFFC2A801F69442935F3920C9605A9A2D00D119652B1EE1998374232626FB3'
$service='CommunicationShareRoute'
$target='C:\Program Files\Huawei\PCManager\CommunicationShare\RouteService.exe'
$dir=Split-Path -Parent $target
$backup=Join-Path $PSScriptRoot 'RouteService.original.exe'
$source=Join-Path $PSScriptRoot 'RouteService.exe'
$expected='D4ED381FD95C7A3F4F2F0AC8B4C92D041AA9D2EAFDA2E08B55983AF72E8CC9AD'
$desired=$new
if((Get-FileHash -LiteralPath $target).Hash -eq $old){$expected=$old}
if($Restore){$source=$backup;$expected=$new;$desired=$old}
function Verify-File([string]$path,[string]$hash) {
 if((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $hash){throw "Unexpected file version for $path"}
}
function Start-Checked {
 Start-Service -Name $service
 (Get-Service $service).WaitForStatus('Running',[TimeSpan]::FromSeconds(10))
 Start-Sleep -Seconds 2
 if((Get-Service $service).Status -ne 'Running'){throw 'Service terminated'}
}
function Halt-Checked {
 if((Get-Service $service).Status -ne 'Stopped'){Stop-Service -Name $service}
 (Get-Service $service).WaitForStatus('Stopped',[TimeSpan]::FromSeconds(12))
}
$svc=Get-CimInstance Win32_Service -Filter "Name='CommunicationShareRoute'"
if($svc.PathName -ne ('"'+$target+'"') -or $svc.StartMode -ne 'Auto'){throw 'Unexpected service configuration'}
if((Get-NetAdapter -Name WLAN).Status -ne 'Up' -or (Get-Process PhoneLink -ErrorAction SilentlyContinue)){throw 'Active phone uplink or no WLAN'}
Verify-File $backup $old
if((Get-FileHash -LiteralPath $target).Hash -eq $desired){return}
Verify-File $target $expected
$staged=Join-Path $dir ('RouteService-'+[guid]::NewGuid().ToString('N')+'.tmp')
$recover=$staged+'.previous'
$done=$false
try{
 [IO.File]::WriteAllBytes($staged,[IO.File]::ReadAllBytes($source))
 Verify-File $staged $desired
 Halt-Checked
 try{
  Verify-File $target $expected
  [IO.File]::Replace($staged,$target,$recover)
  Verify-File $target $desired
  Start-Checked
  $done=$true
 }catch{
  if(Test-Path -LiteralPath $recover){
   Halt-Checked
   Verify-File $recover $expected
   [IO.File]::Replace($recover,$target,[NullString]::Value)
  }
  Verify-File $target $expected
  Start-Checked
  throw
 }
}finally{
 if(Test-Path -LiteralPath $staged){Remove-Item -LiteralPath $staged}
 if($done -and (Test-Path -LiteralPath $recover)){Remove-Item -LiteralPath $recover}
}

