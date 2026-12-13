param([string]$EditorExe='E:/Jogos/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe',[switch]$DisconnectOther,[switch]$PIE,[switch]$Bots,[switch]$Healing,[switch]$Wear,[switch]$InventoryUI,[switch]$Destruction,[switch]$ArenaSolo,[switch]$ArenaDuo,[switch]$ProgressionSolo,[switch]$ProgressionDuo,[switch]$RotationSolo,[switch]$RotationDuo,[switch]$Render)
$ErrorActionPreference='Stop'
$arena=$ArenaSolo -or $ArenaDuo
$progression=$ProgressionSolo -or $ProgressionDuo
$rotation=$RotationSolo -or $RotationDuo
$modes=@($Bots,$Healing,$Wear,$InventoryUI,$Destruction,$ArenaSolo,$ArenaDuo,$ProgressionSolo,$ProgressionDuo,$RotationSolo,$RotationDuo)
if($Render -and ((!$InventoryUI -and !$Destruction -and !$arena -and !$progression -and !$rotation) -or !$PIE)){throw 'Use -Render com -PIE e um modo com suporte a captura.'}
if(@($modes|Where-Object {$_}).Count -gt 0 -and !$PIE){throw 'Os modos de integração exigem -PIE.'}
if(@($modes|Where-Object {$_}).Count -gt 1){throw 'Escolha apenas um modo de integração.'}
$root=Split-Path $PSScriptRoot -Parent
$settings=Get-Content (Join-Path $root 'LocalSettings/marau6.json') -Raw | ConvertFrom-Json
. (Join-Path $PSScriptRoot 'Marau6Database.ps1')
$dbPort=Get-Marau6DatabasePort $settings
$env:MARAU6_DB_PORT=$dbPort
$env:MARAU6_DB_PASSWORD=$settings.password
$env:MARAU6_API_KEY=$settings.apiKey
$schema='integration_'+[Guid]::NewGuid().ToString('N')
& docker compose -p marau6 -f (Join-Path $root 'infra/compose.yaml') exec -T postgres psql -U marau6 -d marau6 -c "CREATE SCHEMA $schema"
if($LASTEXITCODE -ne 0){throw 'Banco de testes indisponível.'}
$env:MARAU6_DB="Host=127.0.0.1;Port=$dbPort;Database=marau6;Username=marau6;Password=$($settings.password);Search Path=$schema"
if(Get-NetTCPConnection -State Listen -LocalPort 5187 -ErrorAction SilentlyContinue){throw 'Porta 5187 ocupada; nada foi encerrado.'}
$testBuild=Join-Path $root 'LocalSettings/test-build'
& dotnet build (Join-Path $root 'Backend/Marau6.Backend') -c Release --nologo -o $testBuild
if($LASTEXITCODE -ne 0){throw 'Build falhou.'}
$dll=Join-Path $testBuild 'Marau6.Backend.dll'
@{apiKey=$settings.apiKey;url='http://127.0.0.1:5187'}|ConvertTo-Json|Set-Content (Join-Path $root 'LocalSettings/integration-server.json') -Encoding utf8
$server=Start-Process -FilePath (Get-Command dotnet).Source -ArgumentList @('"'+$dll+'"','--urls','http://127.0.0.1:5187') -WorkingDirectory $root -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $root 'LocalSettings/integration-backend.log') -RedirectStandardError (Join-Path $root 'LocalSettings/integration-backend-error.log')
$runId=[Guid]::NewGuid().ToString()
try {
    $ready=$false
    for($n=0;$n -lt 50;$n++){try{Invoke-RestMethod 'http://127.0.0.1:5187/health' -Headers @{'X-Marau6-Key'=$settings.apiKey}|Out-Null;$ready=$true;break}catch{Start-Sleep -Milliseconds 200}}
    if(!$ready){throw 'Backend de testes não iniciou.'}
    if($PIE){
        $testName=if($RotationSolo){'TerminalRotationSolo'}elseif($RotationDuo){'TerminalRotationDuo'}elseif($ProgressionSolo){'ProgressionSolo'}elseif($ProgressionDuo){'ProgressionDuo'}elseif($ArenaSolo){'TerminalSolo'}elseif($ArenaDuo){'TerminalDuo'}elseif($Destruction){'DestructionOnlineAndTeardown'}elseif($InventoryUI){'InventoryUIOnlineAndTeardown'}elseif($Wear){'WearOnlineAndTeardown'}elseif($Healing){'HealingOnlineAndTeardown'}elseif($Bots){'BotsOnlineAndTeardown'}else{'BaseOnlineAndTeardown'}
        $logFile=if($RotationSolo){'terminal-rotation-solo-pie.log'}elseif($RotationDuo){'terminal-rotation-duo-pie.log'}elseif($ProgressionSolo){'progression-solo-pie.log'}elseif($ProgressionDuo){'progression-duo-pie.log'}elseif($ArenaSolo){'arena-solo-pie.log'}elseif($ArenaDuo){'arena-duo-pie.log'}else{'unreal-pie-online.log'}
        $log=Join-Path $root "LocalSettings/$logFile"
        $gameArgs=@('"'+(Join-Path $root 'Marau6.uproject')+'"','-unattended','-NullRHI','-nosound','-nop4','-Marau6Integration',"-Marau6IntegrationRun=$runId",'"-ExecCmds=Automation RunTests EditorLifecycle.'+$testName+'"','"-TestExit=Automation Test Queue Empty"','"-AbsLog='+$log+'"')
        if($Bots -or $Healing -or $rotation){$gameArgs+='-Marau6BotsTest'}
        if($Healing){$gameArgs+='-Marau6HealingTest'}
        if($Wear){$gameArgs+='-Marau6WearTest'}
        if($InventoryUI){$gameArgs+='-Marau6InventoryUITest'}
        if($Destruction){$gameArgs+='-Marau6DestructionTest'}
        if($Render){$gameArgs=@($gameArgs|ForEach-Object {$_.Replace('-NullRHI','')});if($Destruction){$gameArgs+='-Marau6DestructionRender'}elseif($arena){$gameArgs+='-Marau6ArenaRender'}elseif($progression){$gameArgs+='-Marau6ProgressionRender'}elseif($rotation){$gameArgs+='-Marau6TerminalRotationRender'}else{$gameArgs+='-Marau6UIRender'}}
        $game=Start-Process -FilePath $EditorExe -ArgumentList $gameArgs -WorkingDirectory $root -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $root 'LocalSettings/unreal-pie-console.log') -RedirectStandardError (Join-Path $root 'LocalSettings/unreal-pie-error.log')
        $timeout=if($rotation){320000}elseif($arena -or $progression){280000}else{180000}
        if(!$game.WaitForExit($timeout)){Stop-Process -Id $game.Id;throw "Timeout no teste PIE. Consulte $log"}
        $body=Get-Content -LiteralPath $log -Raw
        if($body -notmatch ("Result=\{Success\} Name=\{"+$testName+"\}") -or $body -match 'Result=\{Fail\}'){throw "Falha no PIE. Consulte $log"}
        if($rotation){
            $resultFile=if($RotationSolo){'terminal-rotation-solo-result.json'}else{'terminal-rotation-duo-result.json'}
            $result=Get-Content -LiteralPath (Join-Path $root "LocalSettings/$resultFile") -Raw | ConvertFrom-Json
            if($result.run -ne $runId){throw 'Relatório de desconexão pertence a outro teste.'}
            $headers=@{'X-Marau6-Key'=$settings.apiKey}
            $raid=Invoke-RestMethod ("http://127.0.0.1:5187/raids/"+$result.raid) -Headers $headers
            $profile=Invoke-RestMethod ("http://127.0.0.1:5187/state/"+$result.disconnected) -Headers $headers
            $leaver=@($raid.participants | Where-Object profile -eq $result.disconnected)
            if($leaver.Count -ne 1 -or $leaver[0].outcome -ne 'eliminated' -or $profile.lastRaid.outcome -ne 'eliminated' -or
                @($profile.items | Where-Object id -eq $result.rifle).Count -ne 0){
                throw 'A desconexão durante a extração não foi gravada corretamente.'
            }
            if($RotationDuo -and @($raid.participants | Where-Object {$_.profile -eq 1 -and $_.outcome -eq 'extracted'}).Count -ne 1){
                throw 'O outro cliente não conseguiu concluir a extração.'
            }
            Write-Host "PASS ${testName}: three shared layouts, ammo unlock and use, both exits, disconnect and persisted result"
        }
        elseif($progression){Write-Host "PASS ${testName}: cargo, bot perception and cover, crafting, extraction and next kit"}
        elseif($arena){Write-Host "PASS ${testName}: routes, both exits, loot and restart round"}
        else{Write-Host 'PASS two real PIE clients: profiles, reserved equipment, replication and End Play'}
        if($InventoryUI){
            $report=Get-Content -LiteralPath (Join-Path $root 'LocalSettings/inventory-ui-result.json') -Raw|ConvertFrom-Json
            if($report.run -ne $runId){throw 'Relatorio da interface pertence a outra execucao.'}
            Stop-Process -Id $server.Id;$server.WaitForExit()
            $server=Start-Process -FilePath (Get-Command dotnet).Source -ArgumentList @('"'+$dll+'"','--urls','http://127.0.0.1:5187') -WorkingDirectory $root -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $root 'LocalSettings/inventory-ui-restart.log') -RedirectStandardError (Join-Path $root 'LocalSettings/inventory-ui-restart-error.log')
            $ready=$false
            for($n=0;$n -lt 50;$n++){try{Invoke-RestMethod 'http://127.0.0.1:5187/health' -Headers @{'X-Marau6-Key'=$settings.apiKey}|Out-Null;$ready=$true;break}catch{Start-Sleep -Milliseconds 200}}
            if(!$ready){throw 'Backend de testes nao reiniciou.'}
            $profile=Invoke-RestMethod 'http://127.0.0.1:5187/state/1' -Headers @{'X-Marau6-Key'=$settings.apiKey}
            $rifles=@($profile.items|Where-Object {$_.id -eq $report.item})
            if($rifles.Count -ne 1 -or $rifles[0].durability -ne 9600 -or $rifles[0].magazine -ne 16 -or $rifles[0].reserve -ne 60){throw 'A interface mudou identidade, condicao ou municao.'}
            Write-Host 'PASS inventory UI: base and raid transfers, stale/rejected requests, two raids and backend restart'
        }
        if($Wear){
            $report=Get-Content -LiteralPath (Join-Path $root 'LocalSettings/wear-test-result.json') -Raw|ConvertFrom-Json
            if($report.run -ne $runId){throw 'Relatorio de desgaste pertence a outra execucao.'}
            Stop-Process -Id $server.Id;$server.WaitForExit()
            $server=Start-Process -FilePath (Get-Command dotnet).Source -ArgumentList @('"'+$dll+'"','--urls','http://127.0.0.1:5187') -WorkingDirectory $root -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $root 'LocalSettings/wear-restart.log') -RedirectStandardError (Join-Path $root 'LocalSettings/wear-restart-error.log')
            $ready=$false
            for($n=0;$n -lt 50;$n++){try{Invoke-RestMethod 'http://127.0.0.1:5187/health' -Headers @{'X-Marau6-Key'=$settings.apiKey}|Out-Null;$ready=$true;break}catch{Start-Sleep -Milliseconds 200}}
            if(!$ready){throw 'Backend de testes nao reiniciou.'}
            $profile=Invoke-RestMethod 'http://127.0.0.1:5187/state/2' -Headers @{'X-Marau6-Key'=$settings.apiKey}
            $rifles=@($profile.items|Where-Object {$_.id -eq $report.item})
            if($rifles.Count -ne 1 -or $null -eq $rifles[0].durability -or $rifles[0].durability -ne 0 -or $rifles[0].magazine -ne 20){throw 'Rifle perdeu durabilidade, identidade ou municao apos reinicio.'}
            Write-Host 'PASS zero condition and remaining ammo survive transfer, two raids and backend restart'
        }
        if($Healing){
            $report=Get-Content -LiteralPath (Join-Path $root 'LocalSettings/healing-test-result.json') -Raw|ConvertFrom-Json
            if($report.run -ne $runId){throw 'Relatorio de cura pertence a outra execucao.'}
            Stop-Process -Id $server.Id;$server.WaitForExit()
            $server=Start-Process -FilePath (Get-Command dotnet).Source -ArgumentList @('"'+$dll+'"','--urls','http://127.0.0.1:5187') -WorkingDirectory $root -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $root 'LocalSettings/healing-restart.log') -RedirectStandardError (Join-Path $root 'LocalSettings/healing-restart-error.log')
            $ready=$false
            for($n=0;$n -lt 50;$n++){try{Invoke-RestMethod 'http://127.0.0.1:5187/health' -Headers @{'X-Marau6-Key'=$settings.apiKey}|Out-Null;$ready=$true;break}catch{Start-Sleep -Milliseconds 200}}
            if(!$ready){throw 'Backend de testes nao reiniciou.'}
            $profileA=Invoke-RestMethod 'http://127.0.0.1:5187/state/1' -Headers @{'X-Marau6-Key'=$settings.apiKey}
            $profileB=Invoke-RestMethod 'http://127.0.0.1:5187/state/2' -Headers @{'X-Marau6-Key'=$settings.apiKey}
            $raid=Invoke-RestMethod ('http://127.0.0.1:5187/raids/'+$report.raid) -Headers @{'X-Marau6-Key'=$settings.apiKey}
            foreach($item in @($report.safe,$report.bag)){
                if(@($profileA.items|Where-Object {$_.id -eq $item}).Count -ne 0 -or @($raid.items|Where-Object {$_.id -eq $item -and $_.custody -eq 'consumed'}).Count -ne 1){throw 'Suprimento consumido reapareceu ou perdeu seu registro.'}
            }
            if(@($profileB.items|Where-Object {$_.id -eq $report.kept}).Count -ne 1){throw 'Suprimento nao usado do segundo perfil nao foi preservado.'}
            Write-Host 'PASS safe and bag supplies remain consumed after backend restart; unused safe retained'
        }
        if($Bots){
            $report=Get-Content -LiteralPath (Join-Path $root 'LocalSettings/bots-test-result.json') -Raw | ConvertFrom-Json
            if($report.run -ne $runId){throw 'Relatorio pertence a outra execucao.'}
            Stop-Process -Id $server.Id;$server.WaitForExit()
            $server=Start-Process -FilePath (Get-Command dotnet).Source -ArgumentList @('"'+$dll+'"','--urls','http://127.0.0.1:5187') -WorkingDirectory $root -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $root 'LocalSettings/bots-restart.log') -RedirectStandardError (Join-Path $root 'LocalSettings/bots-restart-error.log')
            $ready=$false
            for($n=0;$n -lt 50;$n++){try{Invoke-RestMethod 'http://127.0.0.1:5187/health' -Headers @{'X-Marau6-Key'=$settings.apiKey}|Out-Null;$ready=$true;break}catch{Start-Sleep -Milliseconds 200}}
            if(!$ready){throw 'Backend de teste nao reiniciou.'}
            $state=Invoke-RestMethod ('http://127.0.0.1:5187/state/'+$report.profile) -Headers @{'X-Marau6-Key'=$settings.apiKey}
            if(@($state.items|Where-Object {$_.id -eq $report.item}).Count -ne 1){throw 'Loot de bot nao persistiu exatamente uma vez.'}
            Write-Host 'PASS bot loot remains unique after backend process restart'
        }
        return
    }
    foreach($phase in @('cycle','verify')){
        $log=Join-Path $root "LocalSettings/unreal-$phase.log"
        $command=if($phase -eq 'verify'){'Marau6.TestPersistenceCycle verify'}else{'Marau6.TestPersistenceCycle'}
        if($DisconnectOther -and $phase -eq 'cycle'){$command+='/other'; $command=$command.Replace('/other',' other')}
        $args=@('"'+(Join-Path $root 'Marau6.uproject')+'"','/Game/FirstPerson/Lvl_FirstPerson','-game','-NullRHI','-nosound','-unattended','-nop4','-Marau6Integration',"-Marau6IntegrationRun=$runId",'"-ExecCmds='+$command+'"','"-AbsLog='+$log+'"')
        $game=Start-Process -FilePath $EditorExe -ArgumentList $args -WorkingDirectory $root -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $root "LocalSettings/unreal-$phase-console.log") -RedirectStandardError (Join-Path $root "LocalSettings/unreal-$phase-error.log")
        if(!$game.WaitForExit(240000)){Stop-Process -Id $game.Id;throw "Timeout na fase $phase"}
        $body=Get-Content -LiteralPath $log -Raw
        $marker=if($phase -eq 'verify'){'recovery'}else{'cycle'}
        if($body -notmatch "MARAU6_INTEGRATION ALL PASSED $marker" -or $body -match 'MARAU6_INTEGRATION FAILED'){throw "Integração falhou na fase $phase. Consulte $log"}
        Write-Host "PASS Unreal/API/PostgreSQL $phase"
    }
}finally{
    if(!$server.HasExited){Stop-Process -Id $server.Id}
    Remove-Item Env:MARAU6_DB -ErrorAction SilentlyContinue
}
