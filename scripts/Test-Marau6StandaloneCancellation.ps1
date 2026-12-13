$ErrorActionPreference='Stop'
 $scripts=$PSScriptRoot
. (Join-Path $scripts 'Marau6Standalone.Common.ps1')
$runs=Join-Path (Split-Path $scripts -Parent) 'LocalSettings/StandaloneTests'
$before=@(Get-ChildItem -LiteralPath $runs -Directory|ForEach-Object {$_.Name})
$shell=[PowerShell]::Create()
[void]$shell.AddCommand((Join-Path $scripts 'Test-Marau6Standalone.ps1')).AddParameter('Lifecycle').AddParameter('KeepRunning')
$job=$shell.BeginInvoke()
$deadline=[DateTime]::UtcNow.AddMinutes(9)
$runtime=$null
try{
    while(!$job.IsCompleted -and [DateTime]::UtcNow -lt $deadline){
        $fresh=@(Get-ChildItem -LiteralPath $runs -Directory|Where-Object {$_.Name -notin $before})
        foreach($directory in $fresh){
            if(Test-Path -LiteralPath (Join-Path $directory.FullName 'connection-result.json')){$runtime=$directory.FullName;break}
        }
        if($runtime){break}
        Start-Sleep -Milliseconds 500
    }
    if(!$runtime){
        if($job.IsCompleted){$shell.EndInvoke($job)|ForEach-Object {Write-Host $_};$shell.Streams.Error|ForEach-Object {Write-Host $_}}
        throw 'Lifecycle did not reach KeepRunning'
    }
    Write-Host ('PASS final packages lifecycle reached KeepRunning: '+$runtime)
    # PowerShell pipeline cancellation exercises the same finally path as console interruption.
    $shell.Stop()
    try{[void]$shell.EndInvoke($job)}catch [Management.Automation.PipelineStoppedException]{}
    $shell.Streams.Error|ForEach-Object {Write-Host $_}
    foreach($record in @(Get-ChildItem -LiteralPath $runtime -Filter '*process*.json')){
        if(Get-Marau6RecordedProcess $record.FullName){throw ('Owned game process survived cancellation: '+$record.Name)}
    }
    if(Get-NetTCPConnection -State Listen -LocalPort 5187 -ErrorAction SilentlyContinue){throw 'Test backend survived cancellation'}
    $result=Get-Content -LiteralPath (Join-Path $runtime 'connection-result.json') -Raw|ConvertFrom-Json
    if(!$result.lifecycle -or !$result.mainStateUnchanged){throw 'Lifecycle/state verification missing'}
    Write-Host 'PASS cancellation ran finally: owned clients, server and backend stopped; main state unchanged'
}finally{
    if(!$job.IsCompleted){$shell.Stop()}
    $shell.Dispose()
}
