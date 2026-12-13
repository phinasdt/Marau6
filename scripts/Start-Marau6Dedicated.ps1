[CmdletBinding()]
param([Guid]$TestRun=[Guid]::Empty,[ValidateRange(0,65535)][int]$Port=0)
. (Join-Path $PSScriptRoot 'Marau6Standalone.Common.ps1')
$root=Split-Path $PSScriptRoot -Parent
$runtime=Get-Marau6Runtime $TestRun
New-Item -ItemType Directory -Path $runtime -Force|Out-Null
$lock=$null
$server=$null
try {
    $lock=[IO.File]::Open((Join-Path $runtime 'start.lock'),[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
    $record=Join-Path $runtime 'server-process.json'
    $existing=Get-Marau6RecordedProcess $record
    if($existing){Write-Host ('Servidor ja iniciado. Processo '+$existing.Id);return}
    if($Port -eq 0){$Port=if($TestRun -eq [Guid]::Empty){7777}else{7787}}
    if(Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue){throw 'Porta ocupada; nenhum processo foi encerrado.'}
    $binary=Join-Path $root 'LocalSettings/Packaged/WindowsServer/Marau6/Binaries/Win64/Marau6Server.exe'
    if(!(Test-Path -LiteralPath $binary)){throw 'Servidor empacotado ausente. Execute Build-Marau6Standalone.ps1 -Target Server.'}
    if($TestRun -eq [Guid]::Empty){
        Import-Marau6LegacyJournal $root $runtime
        & (Join-Path $PSScriptRoot 'Start-Marau6.ps1')
        if($LASTEXITCODE -ne 0){throw 'Nao foi possivel preparar o backend.'}
        Copy-Item -LiteralPath (Join-Path $root 'LocalSettings/server.json') -Destination (Join-Path $runtime 'server.json')
        $configName='server.json'
    }else{$configName='integration-server.json'}
    $config=Get-Content -LiteralPath (Join-Path $runtime $configName) -Raw|ConvertFrom-Json
    $url=if($TestRun -eq [Guid]::Empty){'http://127.0.0.1:5186'}else{'http://127.0.0.1:5187'}
    if($config.url -ne $url -or $config.apiKey.Length -lt 32){throw 'Configuracao privada invalida.'}
    $health=Invoke-RestMethod ($url+'/health') -Headers @{'X-Marau6-Key'=$config.apiKey} -TimeoutSec 3
    if($health.status -ne 'ok'){throw 'Backend indisponivel.'}
    $log=Join-Path $runtime 'server.log'
    $gameArgs=@('-unattended','-nosound','-NullRHI','-MULTIHOME=127.0.0.1',('-port='+$Port),
        ('-Marau6RuntimeRoot="'+$runtime+'"'),('-AbsLog="'+$log+'"'))
    $gameArgs+=('-UserDir="'+(Join-Path $runtime 'EngineServer')+'"')
    if($TestRun -ne [Guid]::Empty){$gameArgs+=@('-Marau6Integration',('-Marau6IntegrationRun='+$TestRun.ToString()))}
    $server=Start-Marau6GameProcess $binary $gameArgs 'Hidden'
    Save-Marau6Process $server $record $binary
    for($n=0;$n -lt 90;$n++){
        if($server.HasExited){throw ('Servidor encerrou. Consulte '+$log)}
        if((Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue|Where-Object {$_.OwningProcess -eq $server.Id}) -and (Test-Path -LiteralPath $log) -and (Select-String -LiteralPath $log -SimpleMatch 'MARAU6_SERVER_READY raid=' -Quiet)){
            Write-Host ('Servidor pronto em 127.0.0.1:'+$Port+'.');return
        }
        Start-Sleep -Milliseconds 1000
    }
    throw ('Servidor nao abriu a porta no prazo. Consulte '+$log)
}catch{
    if($server -and !$server.HasExited){
        $owned=Get-Marau6RecordedProcess $record
        if($owned -and $owned.Id -eq $server.Id){$owned.Kill();$owned.WaitForExit()}
    }
    throw
}finally{if($lock){$lock.Dispose()}}
