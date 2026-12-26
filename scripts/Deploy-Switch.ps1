param([string]$VerifiedDirectory, [string]$Version, [long]$RunId)
$ErrorActionPreference='Stop'
$repo='Annihilatexv/Ntream'
$base='ftp://192.168.1.171:5000/switch/Ntream/'
$state=Join-Path $env:LOCALAPPDATA 'NtreamDeploy'
New-Item -ItemType Directory -Force $state | Out-Null
$lock=[IO.File]::Open((Join-Path $state 'deploy.lock'),'OpenOrCreate','ReadWrite','None')
function Invoke-SwitchFtp {
    & curl.exe --noproxy '*' --silent --show-error --fail --connect-timeout 5 --max-time 90 @args
    if($LASTEXITCODE){throw "Switch FTP failed ($LASTEXITCODE)"}
}
function Get-GitHubJson([string]$path) {
    Invoke-RestMethod -Uri ("https://api.github.com/repos/"+$repo+'/'+$path) -Headers $headers -TimeoutSec 40
}
try {
    if(!$VerifiedDirectory){
        $cred=("protocol=https`nhost=github.com`n`n" | git credential fill) | ConvertFrom-StringData
        $headers=@{Authorization="Bearer $($cred.password)"}
        $run=(Get-GitHubJson 'actions/workflows/build.yml/runs?branch=main&event=push&status=success&per_page=1').workflow_runs | Select-Object -First 1
        if(!$run){return}
        $RunId=$run.id
        if((Test-Path "$state/current.run") -and [long](Get-Content "$state/current.run") -ge $RunId){return}
        $artifact=(Get-GitHubJson "actions/runs/$RunId/artifacts").artifacts | Where-Object {$_.name -match '^Ntream-v\d+\.\d+\.\d+$' -and !$_.expired} | Select-Object -First 1
        if(!$artifact){return}
        $Version=$artifact.name.Substring(7)
        $VerifiedDirectory=Join-Path $state "$RunId"
        $zip="$VerifiedDirectory.zip"
        $ProgressPreference='SilentlyContinue'
        Invoke-WebRequest -UseBasicParsing -Uri $artifact.archive_download_url -Headers $headers -OutFile $zip -TimeoutSec 180
        if("sha256:$((Get-FileHash $zip).Hash)" -ne $artifact.digest){throw 'ZIP checksum mismatch'}
        Expand-Archive $zip $VerifiedDirectory -Force
    }
    if($Version -notmatch '^\d+\.\d+\.\d+$' -or $RunId -le 0){throw 'Invalid release information'}
    $file=Join-Path $VerifiedDirectory 'Ntream.nro'
    $hash=(Get-FileHash $file).Hash
    if((Get-Content "$VerifiedDirectory/checksums.sha256") -notmatch "^$hash\s+\*?Ntream\.nro$"){throw 'NRO checksum mismatch'}
    $names=@(Invoke-SwitchFtp --list-only $base)
    $backup="Ntream-before-v$Version-$RunId.nro"
    $stage="Ntream-$RunId.part"
    if('Ntream.nro' -notin $names -and $backup -in $names){
        Invoke-SwitchFtp -Q "-RNFR $backup" -Q '-RNTO Ntream.nro' $base | Out-Null
    }
    Invoke-SwitchFtp ($base+'Ntream.nro') -o "$state/previous.nro"
    $old=(Get-FileHash "$state/previous.nro").Hash
    if($old -ne $hash){
        if($backup -in $names -and 'Ntream.nro' -in $names){throw 'Existing backup requires inspection'}
        Invoke-SwitchFtp -T $file ($base+$stage)
        Invoke-SwitchFtp ($base+$stage) -o "$state/stage.nro"
        if((Get-FileHash "$state/stage.nro").Hash -ne $hash){throw 'Staging checksum mismatch'}
        Invoke-SwitchFtp -Q '-RNFR Ntream.nro' -Q "-RNTO $backup" $base | Out-Null
        try {Invoke-SwitchFtp -Q "-RNFR $stage" -Q '-RNTO Ntream.nro' $base | Out-Null}
        catch {Invoke-SwitchFtp -Q "-RNFR $backup" -Q '-RNTO Ntream.nro' $base | Out-Null; throw}
        Invoke-SwitchFtp ($base+$backup) -o "$state/backup.nro"
        if((Get-FileHash "$state/backup.nro").Hash -ne $old){throw 'Backup checksum mismatch'}
    }
    Invoke-SwitchFtp ($base+'Ntream.nro') -o "$state/installed.nro"
    if((Get-FileHash "$state/installed.nro").Hash -ne $hash){throw 'Installed checksum mismatch'}
    Set-Content "$state/current.run" $RunId
    "Verified v$Version run $RunId $hash" | Tee-Object -FilePath "$state/last-success.txt"
} catch {
    Set-Content "$state/last-error.txt" ("$(Get-Date -Format s) "+$_.Exception.GetType().Name)
    throw
} finally {$lock.Dispose()}
