function Get-Marau6DatabasePort($Settings) {
    $port=if($null -ne $Settings.dbPort){[int]$Settings.dbPort}else{55436}
    if($port -lt 1024 -or $port -gt 65535){throw 'Porta local do PostgreSQL invalida.'}
    return $port
}
