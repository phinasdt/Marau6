param([string]$Scripts=$PSScriptRoot)
$ErrorActionPreference='Stop'
. (Join-Path $Scripts 'Marau6Standalone.Common.ps1')
function Assert($condition,$message){if(!$condition){throw $message}}
$temp=Join-Path ([IO.Path]::GetTempPath()) ('marau6-launchers-'+[Guid]::NewGuid())
New-Item -ItemType Directory -Path (Join-Path $temp 'Saved/Persistence') -Force|Out-Null
$runtime=Join-Path $temp 'runtime'
$legacy=Join-Path $temp 'Saved/Persistence/current.json'
$target=Join-Path $runtime 'Persistence/current.json'
function Get-Marau6PersistenceUsers { @() }
try {
    $original='{"raidId":"11111111-1111-1111-1111-111111111111","queue":[{"path":"/raids/close","body":"{}"}]}'
    [IO.File]::WriteAllText($legacy,$original)
    Import-Marau6LegacyJournal $temp $runtime
    Assert (([IO.File]::ReadAllText($target)) -ceq $original) 'Journal and queued operations must migrate byte-for-byte'
    Assert (([IO.File]::ReadAllText($legacy)) -ceq $original) 'Original journal must be preserved'
    Assert (Test-Path (Join-Path $runtime 'Persistence/legacy-editor-backup.json')) 'Migration backup missing'
    [IO.File]::WriteAllText($target,'{"raidId":"","queue":[]}')
    Import-Marau6LegacyJournal $temp $runtime
    Assert (([IO.File]::ReadAllText($target)) -ceq '{"raidId":"","queue":[]}') 'Existing dedicated journal must not be overwritten'
    Remove-Item -LiteralPath $target
    [IO.File]::WriteAllText($legacy,'{"raidId":"invalid","queue":[]}')
    $rejected=$false;try{Import-Marau6LegacyJournal $temp $runtime}catch{$rejected=$true}
    Assert ($rejected -and !(Test-Path $target)) 'Invalid legacy journal must fail closed'
    [IO.File]::WriteAllText($legacy,$original)
    function Get-Marau6PersistenceUsers { @([pscustomobject]@{Id=999}) }
    $rejected=$false;try{Import-Marau6LegacyJournal $temp $runtime}catch{$rejected=$true}
    Assert ($rejected -and !(Test-Path $target)) 'Live editor/server must block migration'
    $text=Get-Content (Join-Path $Scripts 'Test-Marau6Standalone.ps1') -Raw
    Assert ($text -notmatch 'if\(\$KeepRunning\)[^\r\n]*\$api\.WaitForExit') 'KeepRunning must use an interruptible wait'
    Write-Host 'PASS migration preserves queued commands and original; backup; no overwrite; invalid/active-owner rejection; interruptible wait'
}finally{
    # This generated, uniquely named test directory is the only removal target.
    if(([IO.Path]::GetFullPath($temp)).StartsWith([IO.Path]::GetTempPath(),[StringComparison]::OrdinalIgnoreCase)){
        Remove-Item -LiteralPath $temp -Recurse -Force
    }
}
