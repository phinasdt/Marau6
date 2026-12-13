param([string]$Scripts=$PSScriptRoot)
$ErrorActionPreference='Stop'
. (Join-Path $Scripts 'Marau6Standalone.Common.ps1')
$script:checks=0
function Get-ChildItem { @([pscustomobject]@{FullName='fake-client-record'}) }
function Get-Marau6RecordedProcess {
    $script:checks++
    if($script:checks -le 2){return [pscustomobject]@{Id=123}}
    return $null
}
function Start-Sleep {}
Wait-Marau6TestClients 'fake-runtime' ([pscustomobject]@{HasExited=$false})
if($script:checks -ne 3){throw 'Must wait for clients, then return when the last client closes even while backend is alive'}
$script:checks=0
Wait-Marau6TestClients 'fake-runtime' ([pscustomobject]@{HasExited=$true})
if($script:checks -ne 0){throw 'Must return if backend exits'}
Write-Host 'PASS last-client close releases test wait; active clients keep test alive; exited backend releases wait'
