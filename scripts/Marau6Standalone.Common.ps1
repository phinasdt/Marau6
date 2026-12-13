$ErrorActionPreference='Stop'
function Get-Marau6Runtime([Guid]$TestRun) {
    $root=Split-Path $PSScriptRoot -Parent
    if($TestRun -eq [Guid]::Empty){return (Join-Path $root 'LocalSettings/DedicatedRuntime')}
    return (Join-Path $root ('LocalSettings/StandaloneTests/'+$TestRun.ToString()))
}
function Get-Marau6RecordedProcess([string]$RecordPath) {
    if(!(Test-Path -LiteralPath $RecordPath)){return $null}
    $record=Get-Content -LiteralPath $RecordPath -Raw|ConvertFrom-Json
    $root=Split-Path $PSScriptRoot -Parent
    $allowed=@((Join-Path $root 'LocalSettings/Packaged/WindowsServer/Marau6/Binaries/Win64/Marau6Server.exe'),
        (Join-Path $root 'LocalSettings/Packaged/WindowsClient/Marau6/Binaries/Win64/Marau6Client.exe'))
    if($record.path -notin $allowed){return $null}
    $process=Get-Process -Id $record.pid -ErrorAction SilentlyContinue
    if(!$process){return $null}
    if(![string]::Equals($process.Path,$record.path,[StringComparison]::OrdinalIgnoreCase) -or
       $process.StartTime.ToUniversalTime().Ticks.ToString() -ne $record.started){return $null}
    return $process
}
function Save-Marau6Process($Process,[string]$RecordPath,[string]$Binary) {
    @{pid=$Process.Id;path=$Binary;started=$Process.StartTime.ToUniversalTime().Ticks.ToString()}|
        ConvertTo-Json|Set-Content -LiteralPath $RecordPath -Encoding UTF8
}
function Start-Marau6GameProcess([string]$Binary,[string[]]$GameArgs,[string]$Window) {
    $names=@('MARAU6_DB','MARAU6_DB_PASSWORD','MARAU6_API_KEY')
    $previous=@{}
    try {
        foreach($name in $names){$previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process');[Environment]::SetEnvironmentVariable($name,$null,'Process')}
        return (Start-Process -FilePath $Binary -ArgumentList $GameArgs -WorkingDirectory (Split-Path $Binary -Parent) -WindowStyle $Window -PassThru)
    }finally{foreach($name in $names){[Environment]::SetEnvironmentVariable($name,$previous[$name],'Process')}}
}

function Get-Marau6PersistenceUsers {
    # Conservative: do not migrate while an editor or game server might own the old journal.
    @(Get-Process UnrealEditor,UnrealEditor-Cmd,Marau6Server -ErrorAction SilentlyContinue)
}
function Import-Marau6LegacyJournal([string]$ProjectRoot,[string]$Runtime) {
    if(@(Get-Marau6PersistenceUsers).Count){throw 'Feche a Unreal e os servidores de jogo antes de iniciar os perfis principais. Nenhum processo foi encerrado.'}
    $legacy=Join-Path $ProjectRoot 'Saved/Persistence/current.json'
    $directory=Join-Path $Runtime 'Persistence'
    $target=Join-Path $directory 'current.json'
    if((Test-Path -LiteralPath $target) -or !(Test-Path -LiteralPath $legacy)){return}
    $source=$null;$destination=$null;$temporary=$null
    try {
        $source=[IO.File]::Open($legacy,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::None)
        $reader=New-Object IO.StreamReader($source,[Text.Encoding]::UTF8,$true,1024,$true)
        try{$data=$reader.ReadToEnd()|ConvertFrom-Json -ErrorAction Stop}finally{$reader.Dispose()}
        $raid=[Guid]::Empty
        if($null -eq $data -or $data.raidId -isnot [string] -or
           ($data.raidId -ne '' -and ![Guid]::TryParse($data.raidId,[ref]$raid)) -or
           $null -eq $data.queue -or $data.queue -isnot [Array]){throw 'Diario anterior invalido; preserve Saved/Persistence/current.json para recuperacao.'}
        foreach($command in $data.queue){
            if($command.path -isnot [string] -or $command.body -isnot [string]){throw 'Comando invalido no diario anterior; nenhuma migracao realizada.'}
        }
        if(@(Get-Marau6PersistenceUsers).Count){throw 'Um editor/servidor foi aberto durante a preparacao. Feche-o e tente novamente.'}
        New-Item -ItemType Directory -Path $directory -Force|Out-Null
        # Exclusive creation: retries never overwrite an existing dedicated journal or backup.
        $backup=Join-Path $directory 'legacy-editor-backup.json'
        if(!(Test-Path -LiteralPath $backup)){
            $backupStream=[IO.File]::Open($backup,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
            try{$source.Position=0;$source.CopyTo($backupStream);$backupStream.Flush($true)}finally{$backupStream.Dispose()}
        }
        $temporary=Join-Path $directory ('migration-'+[Guid]::NewGuid()+'.tmp')
        $destination=[IO.File]::Open($temporary,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
        $source.Position=0;$source.CopyTo($destination);$destination.Flush($true)
        $destination.Dispose();$destination=$null
        [IO.File]::Move($temporary,$target)
        Write-Host 'Diario anterior preservado e copiado para recuperacao pelo servidor dedicado.'
    }finally{
        if($destination){$destination.Dispose()}
        if($source){$source.Dispose()}
        if($temporary -and (Test-Path -LiteralPath $temporary)){Remove-Item -LiteralPath $temporary}
    }
}

function Wait-Marau6TestClients([string]$Runtime,$Backend) {
    while(!$Backend.HasExited){
        $active=@(Get-ChildItem -LiteralPath $Runtime -Filter 'client-process-*.json' -ErrorAction SilentlyContinue | ForEach-Object {
            Get-Marau6RecordedProcess $_.FullName
        } | Where-Object {$null -ne $_})
        if(!$active.Count){return}
        Start-Sleep -Milliseconds 250
    }
}
