[CmdletBinding()]
param([Guid]$TestRun=[Guid]::Empty,[ValidateRange(0,65535)][int]$Port=0,[switch]$Headless)
. (Join-Path $PSScriptRoot 'Marau6Standalone.Common.ps1')
$root=Split-Path $PSScriptRoot -Parent
$runtime=Get-Marau6Runtime $TestRun
$server=Get-Marau6RecordedProcess (Join-Path $runtime 'server-process.json')
if(!$server){throw 'Inicie primeiro o servidor com Start-Marau6Dedicated.ps1.'}
if($Port -eq 0){$Port=if($TestRun -eq [Guid]::Empty){7777}else{7787}}
$binary=Join-Path $root 'LocalSettings/Packaged/WindowsClient/Marau6/Binaries/Win64/Marau6Client.exe'
if(!(Test-Path -LiteralPath $binary)){throw 'Cliente empacotado ausente.'}
$id=[Guid]::NewGuid().ToString('N')
$gameArgs=@(('127.0.0.1:'+$Port),'-windowed','-ResX=960','-ResY=640','-nosplash',('-AbsLog="'+(Join-Path $runtime ('client-'+$id+'.log'))+'"'))
$gameArgs+=('-UserDir="'+(Join-Path $runtime ('Clients/'+$id))+'"')
$window='Normal'
if($Headless){$gameArgs+=@('-NullRHI','-nosound','-unattended');$window='Hidden'}
$client=Start-Marau6GameProcess $binary $gameArgs $window
Save-Marau6Process $client (Join-Path $runtime ('client-process-'+$id+'.json')) $binary
Write-Host ('Cliente iniciado. Processo '+$client.Id)
