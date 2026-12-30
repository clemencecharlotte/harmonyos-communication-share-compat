[CmdletBinding()]
param([switch]$Restore)
$ErrorActionPreference='Stop'
$old='FA23C061AF9AF5E7DF2C31BE724E478ACC0EF4A60539E72D3930E4580E0232A6'
$new='5FF4B8537222B6FAC293449F31B113D9664DFCE2F3CE9FDE2D5995E31AC5C735'
$target='C:\Program Files\Huawei\PCManager\CommunicationShare\_internal\trace.js'
$original=Join-Path $PSScriptRoot 'trace.original.js'
$source=Join-Path $PSScriptRoot 'Trial\_internal\trace.js'
if((Get-FileHash -LiteralPath $original).Hash -ne $old){throw 'Original backup does not match 0.6.6.'}
$from=$old
$to=$new
if($Restore){$from=$new; $to=$old; $source=$original}
$actual=(Get-FileHash -LiteralPath $target).Hash
if($actual -eq $to){Write-Output 'Already in requested state.'; return}
if($actual -ne $from){throw 'Another version is installed. No changes made.'}
$data=[IO.File]::ReadAllBytes($source)
if([BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($data)).Replace('-','') -ne $to){throw 'Source mismatch.'}
if(Get-Process -Name ShareModem,HwPCModem -ErrorAction SilentlyContinue){throw 'Disconnect Communication Sharing before changing the plug-in.'}
$identity=[Security.Principal.WindowsIdentity]::GetCurrent()
if(!([Security.Principal.WindowsPrincipal]$identity).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Administrator rights required.'}
$tmp=$target+'.'+[guid]::NewGuid().ToString('N')+'.tmp'
try{
 [IO.File]::WriteAllBytes($tmp,$data)
 if((Get-FileHash -LiteralPath $target).Hash -ne $from){throw 'File changed during check.'}
 [IO.File]::Replace($tmp,$target,[NullString]::Value)
 if((Get-FileHash -LiteralPath $target).Hash -ne $to){throw 'Verification failed.'}
 Write-Output 'Verified. Changes take effect on the next connection.'
} finally {if(Test-Path -LiteralPath $tmp){Remove-Item -LiteralPath $tmp}}

