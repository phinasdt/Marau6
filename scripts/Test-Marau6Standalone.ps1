[CmdletBinding()]
param([switch]$Render,[switch]$KeepRunning,[switch]$Lifecycle)
. (Join-Path $PSScriptRoot 'Marau6Standalone.Common.ps1')
$root=Split-Path $PSScriptRoot -Parent
$settings=Get-Content -LiteralPath (Join-Path $root 'LocalSettings/marau6.json') -Raw|ConvertFrom-Json
. (Join-Path $PSScriptRoot 'Marau6Database.ps1')
$dbPort=Get-Marau6DatabasePort $settings
$run=[Guid]::NewGuid()
$runtime=Get-Marau6Runtime $run
$schema='standalone_'+$run.ToString('N')
$compose=Join-Path $root 'infra/compose.yaml'
$api=$null
$envNames=@('MARAU6_DB_PASSWORD','MARAU6_API_KEY','MARAU6_DB','MARAU6_DB_PORT')
$oldEnv=@{}
foreach($name in $envNames){$oldEnv[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
New-Item -ItemType Directory -Path $runtime -Force|Out-Null
try {
    if(Get-NetTCPConnection -State Listen -LocalPort 5187 -ErrorAction SilentlyContinue){throw 'Porta de teste 5187 ocupada; nada foi encerrado.'}
    if(Get-NetUDPEndpoint -LocalPort 7787 -ErrorAction SilentlyContinue){throw 'Porta de teste 7787 ocupada; nada foi encerrado.'}
    $env:MARAU6_DB_PORT=$dbPort
$env:MARAU6_DB_PASSWORD=$settings.password
    $env:MARAU6_API_KEY=$settings.apiKey
    $env:MARAU6_DB="Host=127.0.0.1;Port=$dbPort;Database=marau6;Username=marau6;Password=$($settings.password);Search Path=$schema"
    $nativePreference=$ErrorActionPreference
    try{$ErrorActionPreference='Continue'; & docker compose -p marau6 -f $compose up -d --wait postgres}
    finally{$ErrorActionPreference=$nativePreference}
    if($LASTEXITCODE -ne 0){throw 'PostgreSQL Marau6 nao iniciou.'}
    $before=& docker compose -p marau6 -f $compose exec -T postgres psql -U marau6 -d marau6 -Atc 'SELECT md5(body::text) FROM public.marau6_state'
    if($LASTEXITCODE -ne 0){throw 'Nao foi possivel conferir estado principal do banco.'}
    & docker compose -p marau6 -f $compose exec -T postgres psql -U marau6 -d marau6 -c "CREATE SCHEMA $schema"
    if($LASTEXITCODE -ne 0){throw 'Banco Marau6 indisponivel.'}
    $build=Join-Path $root 'LocalSettings/standalone-test-backend'
    & dotnet build (Join-Path $root 'Backend/Marau6.Backend') -c Release --nologo -o $build
    if($LASTEXITCODE -ne 0){throw 'Backend de testes nao compilou.'}
    $dll=Join-Path $build 'Marau6.Backend.dll'
    $api=Start-Process -FilePath (Get-Command dotnet).Source -ArgumentList @('"'+$dll+'"','--urls','http://127.0.0.1:5187') -WorkingDirectory $root -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $runtime 'backend.log') -RedirectStandardError (Join-Path $runtime 'backend-error.log')
    $ready=$false
    for($n=0;$n -lt 50;$n++){
        try {Invoke-RestMethod 'http://127.0.0.1:5187/health' -Headers @{'X-Marau6-Key'=$settings.apiKey} -TimeoutSec 2|Out-Null;$ready=$true;break}catch{Start-Sleep -Milliseconds 200}
    }
    if(!$ready){throw 'Backend de testes nao respondeu.'}
    @{url='http://127.0.0.1:5187';apiKey=$settings.apiKey}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $runtime 'integration-server.json') -Encoding UTF8
    @{run=$run.ToString();schema=$schema;backendPid=$api.Id}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $runtime 'test-session.json')
    & (Join-Path $PSScriptRoot 'Start-Marau6Dedicated.ps1') -TestRun $run
    $serverLog=Join-Path $runtime 'server.log'
    $ready=$false
    for($n=0;$n -lt 120;$n++){
        if(!(Get-Marau6RecordedProcess (Join-Path $runtime 'server-process.json'))){throw 'Servidor encerrou antes da prontidao.'}
        if(Test-Path -LiteralPath $serverLog){
            $text=Get-Content -LiteralPath $serverLog -Raw
            if($text -match 'MARAU6_SERVER_READY raid='){$ready=$true;break}
            if($text -match 'Marau6 persistence:|Fatal error:'){throw 'Servidor recusou a preparacao. Consulte server.log.'}
        }
        Start-Sleep -Milliseconds 1000
    }
    if(!$ready){throw 'Servidor nao ficou pronto no prazo.'}
    Write-Host 'PASS packaged dedicated server: backend, journal and navigation ready'
    & (Join-Path $PSScriptRoot 'Start-Marau6Client.ps1') -TestRun $run -Headless:(!$Render)
    & (Join-Path $PSScriptRoot 'Start-Marau6Client.ps1') -TestRun $run -Headless:(!$Render)
    $connected=$false
    for($n=0;$n -lt 120;$n++){
        $clients=@(Get-ChildItem -LiteralPath $runtime -Filter 'client-process-*.json')
        if($n -ge 10 -and @($clients|Where-Object {Get-Marau6RecordedProcess $_.FullName}).Count -ne 2){throw 'Um cliente encerrou inesperadamente.'}
        $welcomed=@(Get-ChildItem -LiteralPath $runtime -Filter 'client-*.log'|Where-Object {(Get-Content -LiteralPath $_.FullName -Raw) -match 'Welcomed by server'})
        $joins=(Select-String -LiteralPath $serverLog -SimpleMatch 'Join succeeded:').Count
        if($welcomed.Count -eq 2 -and $joins -ge 2){$connected=$true;break}
        Start-Sleep -Milliseconds 1000
    }
    if(!$connected){throw 'Dois clientes nao confirmaram conexao no prazo.'}
    Write-Host 'PASS two packaged clients joined a dedicated server without UnrealEditor'
    if($Lifecycle){
        $headers=@{'X-Marau6-Key'=$settings.apiKey}
        $profiles=@{}
        foreach($number in 1,2){$profiles[$number]=Invoke-RestMethod ("http://127.0.0.1:5187/state/$number") -Headers $headers}
        $readyText=Get-Content -LiteralPath $serverLog -Raw
        if($readyText -notmatch 'MARAU6_SERVER_READY raid=([0-9a-f-]+)'){throw 'Identificador da partida ausente.'}
        $previousRaid=$Matches[1]
        $firstRecord=Get-ChildItem -LiteralPath $runtime -Filter 'client-process-*.json'|Select-Object -First 1
        $first=Get-Marau6RecordedProcess $firstRecord.FullName
        $first.Kill();$first.WaitForExit()
        $closed=$false
        for($n=0;$n -lt 90;$n++){
            if(Select-String -LiteralPath $serverLog -SimpleMatch 'UNetConnection::Close:' -Quiet){$closed=$true;break}
            Start-Sleep -Milliseconds 1000
        }
        if(!$closed){throw 'Servidor nao reconheceu a desconexao no prazo.'}
        if(!(Get-Marau6RecordedProcess (Join-Path $runtime 'server-process.json'))){throw 'Servidor caiu ao desconectar cliente.'}
        & (Join-Path $PSScriptRoot 'Start-Marau6Client.ps1') -TestRun $run -Headless:(!$Render)
        $rejoined=$false
        for($n=0;$n -lt 120;$n++){
            if((Select-String -LiteralPath $serverLog -SimpleMatch 'Join succeeded:').Count -ge 3){$rejoined=$true;break}
            Start-Sleep -Milliseconds 1000
        }
        if(!$rejoined){throw 'Cliente nao reconectou.'}
        Write-Host 'PASS packaged client disconnect and reconnect at base'
        foreach($record in @(Get-ChildItem -LiteralPath $runtime -Filter 'client-process-*.json')){
            $client=Get-Marau6RecordedProcess $record.FullName
            if($client){$client.Kill();$client.WaitForExit()}
        }
        & (Join-Path $PSScriptRoot 'Stop-Marau6Dedicated.ps1') -TestRun $run
        $api.Kill();$api.WaitForExit()
        $api=Start-Process -FilePath (Get-Command dotnet).Source -ArgumentList @('"'+$dll+'"','--urls','http://127.0.0.1:5187') -WorkingDirectory $root -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $runtime 'backend-restart.log') -RedirectStandardError (Join-Path $runtime 'backend-restart-error.log')
        $ready=$false
        for($n=0;$n -lt 50;$n++){try{Invoke-RestMethod 'http://127.0.0.1:5187/health' -Headers $headers -TimeoutSec 2|Out-Null;$ready=$true;break}catch{Start-Sleep -Milliseconds 200}}
        if(!$ready){throw 'Backend nao reiniciou.'}
        & (Join-Path $PSScriptRoot 'Start-Marau6Dedicated.ps1') -TestRun $run
        $readyText=Get-Content -LiteralPath $serverLog -Raw
        if($readyText -notmatch 'MARAU6_SERVER_READY raid=([0-9a-f-]+)'){throw 'Servidor nao recuperou prontidao.'}
        if($Matches[1] -eq $previousRaid){throw 'Partida interrompida nao foi substituida apos recuperacao.'}
        $oldRaid=Invoke-RestMethod ('http://127.0.0.1:5187/raids/'+$previousRaid) -Headers $headers
        if(!$oldRaid.closed){throw 'Partida anterior permaneceu aberta.'}
        foreach($number in 1,2){
            $afterProfile=Invoke-RestMethod ("http://127.0.0.1:5187/state/$number") -Headers $headers
            $oldItems=@($profiles[$number].items|ForEach-Object {$_|ConvertTo-Json -Compress -Depth 10}|Sort-Object)
            $newItems=@($afterProfile.items|ForEach-Object {$_|ConvertTo-Json -Compress -Depth 10}|Sort-Object)
            if(($oldItems -join '|') -ne ($newItems -join '|')){throw 'Itens de perfil mudaram na recuperacao da base.'}
            if(@($afterProfile.items|Group-Object id|Where-Object {$_.Count -gt 1}).Count){throw 'Identidade duplicada apos recuperacao.'}
        }
        Write-Host 'PASS abrupt dedicated-server and backend restart: journal recovered, old raid closed, base items preserved'
        & (Join-Path $PSScriptRoot 'Start-Marau6Client.ps1') -TestRun $run -Headless:(!$Render)
        & (Join-Path $PSScriptRoot 'Start-Marau6Client.ps1') -TestRun $run -Headless:(!$Render)
        $rejoined=$false
        for($n=0;$n -lt 120;$n++){
            if((Select-String -LiteralPath $serverLog -SimpleMatch 'Join succeeded:').Count -ge 2){$rejoined=$true;break}
            Start-Sleep -Milliseconds 1000
        }
        if(!$rejoined){throw 'Clientes nao reconectaram ao servidor recuperado.'}
        Write-Host 'PASS two clients reconnect after server recovery'
    }
    $after=& docker compose -p marau6 -f $compose exec -T postgres psql -U marau6 -d marau6 -Atc 'SELECT md5(body::text) FROM public.marau6_state'
    if($LASTEXITCODE -ne 0 -or ($before -join '') -ne ($after -join '')){throw 'O estado principal mudou durante o teste isolado.'}
    Write-Host 'PASS main stash database unchanged'
    @{run=$run.ToString();schema=$schema;serverReady=$true;clients=2;mainStateUnchanged=$true;lifecycle=[bool]$Lifecycle}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $runtime 'connection-result.json')
    Write-Host ('Registros: '+$runtime)
    if($KeepRunning){Write-Host 'Teste ativo; ao fechar as duas janelas do jogo, servidor e backend serao encerrados.';Wait-Marau6TestClients $runtime $api}
}finally{
    foreach($record in @(Get-ChildItem -LiteralPath $runtime -Filter 'client-process-*.json' -ErrorAction SilentlyContinue)){
        $client=Get-Marau6RecordedProcess $record.FullName
        if($client){$client.Kill();$client.WaitForExit()}
    }
    & (Join-Path $PSScriptRoot 'Stop-Marau6Dedicated.ps1') -TestRun $run
    if($api -and !$api.HasExited){$api.Kill();while(!$api.HasExited){Start-Sleep -Milliseconds 250}}
    foreach($name in $envNames){[Environment]::SetEnvironmentVariable($name,$oldEnv[$name],'Process')}
}
