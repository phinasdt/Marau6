param([Guid]$TestRun=[Guid]::Empty)
. (Join-Path $PSScriptRoot 'Marau6Standalone.Common.ps1')
$runtime=Get-Marau6Runtime $TestRun
$record=Join-Path $runtime 'server-process.json'
$server=Get-Marau6RecordedProcess $record
if(!$server){Write-Host 'Nenhum servidor desta execucao ativo.';return}
Stop-Process -Id $server.Id
$server.WaitForExit()
Write-Host 'Servidor encerrado. Diario preservado para recuperacao na proxima inicializacao.'
