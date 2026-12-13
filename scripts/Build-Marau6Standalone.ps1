[CmdletBinding()]
param(
    [string]$EngineRoot = 'E:\UE584',
    [ValidateSet('Server','Client')][string]$Target = 'Server',
    [switch]$SkipBuild
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$project = Join-Path $root 'Marau6.uproject'
$uat = Join-Path $EngineRoot 'Engine/Build/BatchFiles/RunUAT.bat'
$versionFile = Join-Path $EngineRoot 'Engine/Build/Build.version'
if (!(Test-Path -LiteralPath $project) -or !(Test-Path -LiteralPath $uat) -or !(Test-Path -LiteralPath $versionFile)) {
    throw 'Projeto ou engine fonte indisponivel. Nenhuma compilacao iniciada.'
}
$version = Get-Content -LiteralPath $versionFile -Raw | ConvertFrom-Json
if ($version.MajorVersion -ne 5 -or $version.MinorVersion -ne 8 -or $version.PatchVersion -ne 4) {
    throw 'Esta preparacao requer Unreal Engine 5.8.4.'
}
if (Test-Path -LiteralPath (Join-Path $EngineRoot 'Engine/Build/InstalledBuild.txt')) {
    throw 'Selecione a engine fonte preparada para servidor, nao a instalacao do Launcher.'
}
$drive = [IO.Path]::GetPathRoot($root).TrimEnd('\').TrimEnd(':')
if ((Get-PSDrive -Name $drive).Free -lt 35GB) {
    throw 'Menos de 35 GB livres. Avalie o espaco antes de continuar; nenhum arquivo foi apagado.'
}
foreach ($tool in @('UnrealPak','ShaderCompileWorker')) {
    $toolPath = Join-Path $EngineRoot ('Engine/Binaries/Win64/'+$tool+'.exe')
    if (!(Test-Path -LiteralPath $toolPath)) {
        throw ('Ferramenta de empacotamento ausente: '+$tool+'. Compile-a antes do cook; o servidor existente foi preservado.')
    }
}
$logs = Join-Path $root 'LocalSettings/StandaloneLogs'
$archive = Join-Path $root 'LocalSettings/Packaged'
New-Item -ItemType Directory -Path $logs,$archive -Force | Out-Null
$log = Join-Path $logs (('package-{0}-{1}.log' -f $Target,(Get-Date -Format 'yyyyMMdd-HHmmss')))
$ubtArguments='-MaxParallelActions=2 -NoUBA -NoDebugInfo'
if($Target -eq 'Client'){$ubtArguments+=' -NoLinkerDebugInfo'}
$uatArgs = @('BuildCookRun',('-project='+$project),'-noP4','-unattended','-utf8output',
    '-nocompileeditor','-cook','-stage','-pak','-archive',('-archivedirectory='+$archive),
    '-map=/Game/Marau6/Arena/Lvl_Terminal+/Game/FirstPerson/Lvl_FirstPerson','-NoXGE',
    ('-ubtargs='+$ubtArguments))
if (!$SkipBuild) { $uatArgs += '-build' }
if ($Target -eq 'Server') {
    $uatArgs += @('-server','-noclient','-serverplatform=Win64','-serverconfig=Development')
} else {
    $uatArgs += @('-client','-platform=Win64','-clientconfig=Development')
}
Write-Host ('Preparando {0}. Registro: {1}' -f $Target,$log)
& $uat @uatArgs *> $log
if ($LASTEXITCODE -ne 0) {
    Get-Content -LiteralPath $log -Tail 35
    throw ('Empacotamento falhou. Preserve o registro: '+$log)
}
$folder = if ($Target -eq 'Server') { 'WindowsServer' } else { 'WindowsClient' }
$binary = Join-Path $archive ($folder+'/Marau6/Binaries/Win64/Marau6'+$Target+'.exe')
if (!(Test-Path -LiteralPath $binary)) { throw ('Executavel esperado ausente: '+$binary) }
if(Test-Path -LiteralPath (Join-Path $archive ($folder+'/Marau6/Saved'))){throw 'Pacote contem arquivos de execucao em Saved. Preserve-os fora do pacote antes de distribuir.'}
$forbidden = Get-ChildItem -LiteralPath (Join-Path $archive $folder) -File -Recurse |
    Where-Object { $_.Name -in @('server.json','integration-server.json','marau6.json','current.json','.env') }
if ($forbidden) { throw 'Configuracao privada encontrada no pacote. Nao distribua esta pasta.' }
Write-Host ('Pacote gerado: '+$binary)
Write-Host 'Ainda requer teste de execucao, conexao e persistencia.'
