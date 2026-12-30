# SPDX-License-Identifier: MIT
# Only inspect three explicitly supplied local ordinary files. Never deploy.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Link','Route')] [string] $Layer,
    [Parameter(Mandatory)][ValidateSet('Install','Rollback')] [string] $Direction,
    [Parameter(Mandatory)] [string] $Current,
    [Parameter(Mandatory)] [string] $Candidate,
    [Parameter(Mandatory)] [string] $Backup
)
$ErrorActionPreference = 'Stop'
$spec = @{
    Link = @{
        Original = 'FA23C061AF9AF5E7DF2C31BE724E478ACC0EF4A60539E72D3930E4580E0232A6'
        OriginalBytes = 10747
        Adapted = '5FF4B8537222B6FAC293449F31B113D9664DFCE2F3CE9FDE2D5995E31AC5C735'
        AdaptedBytes = 15519
    }
    Route = @{
        Original = '27B277371053472A33C4E84E6E45BE7CE7276DA7795D6ACE805762F03817DE07'
        OriginalBytes = 172544
        Adapted = '38EFFC2A801F69442935F3920C9605A9A2D00D119652B1EE1998374232626FB3'
        AdaptedBytes = 173568
    }
}[$Layer]

function Read-Fingerprint([string]$InputPath) {
    # Check local filesystem syntax before accessing the requested path.
    $full = [IO.Path]::GetFullPath($InputPath)
    if ($full -notmatch '^[A-Za-z]:\\' -or $full.Substring(2).Contains(':')) { throw 'Unsupported path' }
    $drive = [IO.DriveInfo]::new([IO.Path]::GetPathRoot($full))
    if ($drive.DriveType -eq [IO.DriveType]::Network) { throw 'Network path' }
    $dirs = @()
    $parentPath = [IO.Path]::GetDirectoryName($full)
    while ($parentPath) {
        $dirs = @($parentPath) + $dirs
        $parentPath = [IO.Path]::GetDirectoryName($parentPath)
    }
    foreach ($directoryPath in $dirs) {
        $directory = Get-Item -LiteralPath $directoryPath -Force
        if (!$directory.PSIsContainer -or ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Linked or invalid directory' }
    }
    $file = Get-Item -LiteralPath $full -Force
    if ($file.PSIsContainer -or $file.PSProvider.Name -ne 'FileSystem') { throw 'Not a file' }
    if (($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $file.LinkType -eq 'HardLink') { throw 'Linked file' }
    $parent = $file.Directory
    while ($null -ne $parent) {
        if ($parent.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Linked directory' }
        $parent = $parent.Parent
    }
    if ($file.Length -gt 1048576) { throw 'File too large for this release' }
    $beforeSize = $file.Length
    $beforeTime = $file.LastWriteTimeUtc.Ticks
    $stream = [IO.File]::Open($full,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        if ($stream.Length -ne $beforeSize) { throw 'File changed' }
        $digest = ([BitConverter]::ToString($sha.ComputeHash($stream))).Replace('-','')
    } finally {
        $sha.Dispose()
        $stream.Dispose()
    }
    $after = Get-Item -LiteralPath $full -Force
    if ($after.PSIsContainer -or ($after.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        $after.LinkType -eq 'HardLink' -or $after.Length -ne $beforeSize -or $after.LastWriteTimeUtc.Ticks -ne $beforeTime) {
        throw 'File changed'
    }
    return [PSCustomObject]@{ Path = $full; SHA256 = $digest; Bytes = $beforeSize }
}
function Matches($Value, [string]$Hash, [long]$Bytes) {
    return ($Value.SHA256 -eq $Hash -and $Value.Bytes -eq $Bytes)
}
function Result([string]$Status, [string]$Reason) {
    [PSCustomObject]@{ layer=$Layer; direction=$Direction; status=$Status; reason=$Reason;
        notice='Read-only fingerprint check. Manual safety, ownership, independent backups and service/network review required.' } | ConvertTo-Json -Compress
}
try {
    $currentFile = Read-Fingerprint $Current
    $candidateFile = Read-Fingerprint $Candidate
    $backupFile = Read-Fingerprint $Backup
    $paths = @($currentFile.Path.ToUpperInvariant(), $candidateFile.Path.ToUpperInvariant(), $backupFile.Path.ToUpperInvariant())
    if (($paths | Select-Object -Unique).Count -ne 3) {
        Result 'BLOCKED' 'ROLES_MUST_BE_DISTINCT'; exit 2
    }
    if (!(Matches $candidateFile $spec.Adapted $spec.AdaptedBytes)) {
        Result 'BLOCKED' 'CANDIDATE_MISMATCH'; exit 2
    }
    if (!(Matches $backupFile $spec.Original $spec.OriginalBytes)) {
        Result 'BLOCKED' 'ORIGINAL_BACKUP_MISMATCH'; exit 2
    }
    $original = Matches $currentFile $spec.Original $spec.OriginalBytes
    $adapted = Matches $currentFile $spec.Adapted $spec.AdaptedBytes
    if (!$original -and !$adapted) {
        Result 'BLOCKED' 'UNKNOWN_CURRENT_VERSION'; exit 2
    }
    if (($Direction -eq 'Install' -and $adapted) -or ($Direction -eq 'Rollback' -and $original)) {
        Result 'ALREADY_DESIRED' 'NO_CHANGE_NEEDED'; exit 0
    }
    Result 'VERIFIED_FOR_MANUAL_REVIEW' 'KNOWN_BYTES_ONLY'; exit 0
} catch {
    # Do not emit private paths, raw exceptions or underlying file contents.
    Result 'BLOCKED' 'INPUT_MISSING_UNREADABLE_UNSUPPORTED_OR_CHANGED'; exit 2
}
