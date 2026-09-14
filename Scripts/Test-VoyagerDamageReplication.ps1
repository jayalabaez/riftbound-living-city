<# Runs the already built damage replication audit: a listen server restores many buildings shot
   to full opening records, then a peer joins and must receive every record and later damage.
   Uses Voyager-Automation-Replication; normal expedition saves are never touched. #>
[CmdletBinding()]
param([switch]$Packaged,[ValidateRange(150,400)][int]$TimeoutSeconds=240)
$ErrorActionPreference='Stop'
$projectRoot=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$variant=$(if($Packaged){'Packaged'}else{'Editor'})+'Network'
$runId=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)
$directory=Join-Path $projectRoot ('Saved\VoyagerReplicationAudit\'+$variant+'-'+$runId)
[IO.Directory]::CreateDirectory($directory)|Out-Null
$logPath=Join-Path $directory 'Host.log';$peerLog=Join-Path $directory 'Peer.log'
$executable='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
if($Packaged){$executable=Join-Path $projectRoot 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'}
function Read-Shared([string]$Path){
    if(-not(Test-Path -LiteralPath $Path -PathType Leaf)){return ''}
    $stream=[IO.File]::Open($Path,[IO.FileMode]::Open,[IO.FileAccess]::Read,([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
    $reader=[IO.StreamReader]::new($stream);try{return $reader.ReadToEnd()}finally{$reader.Dispose()}
}
function Save-Hashes {
    foreach($relative in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $path=Join-Path $projectRoot $relative;$exists=Test-Path -LiteralPath $path -PathType Leaf
        [pscustomobject]@{path=$relative;exists=[bool]$exists;sha256=$(if($exists){(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash}else{$null})}
    }
}
$map='/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode?listen'
$common=@('-game','-nosound','-unattended','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerReplicationAudit','-VoyagerCityVisit','-NullRHI','-ExecCmds="t.MaxFPS 60"')
$arguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),$map)+$common+@('-port=7799',('-abslog="'+$logPath+'"'))
if($Packaged){$arguments=$arguments[1..($arguments.Length-1)]}
$before=@(Save-Hashes);$after=@();$hostProcess=$null;$peer=$null;$failure=$null;$log='';$peerText=''
$checks=[ordered]@{};$clock=[Diagnostics.Stopwatch]::StartNew()
# An oversized actor update is refused with an ensure and never sent.
$errorsPattern='VOYAGER REPLICATION AUDIT FAIL\b|Fatal error\b|LowLevelFatalError|Assertion failed\b|Ensure condition failed|exceeding max allowed size|overwrite took'
try{
    if(-not(Test-Path -LiteralPath $executable -PathType Leaf)){throw "Missing executable: $executable"}
    $hostProcess=Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
    Write-Host "Replication audit PID $($hostProcess.Id); evidence $directory"
    while($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds){
        $log=Read-Shared $logPath;if($log -match $errorsPattern){throw 'Replication audit or engine reported an error.'}
        if(-not $peer -and $log -match 'VOYAGER REPLICATION FIXTURE READY'){
            $peerArguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),'127.0.0.1:7799')+$common+@(('-abslog="'+$peerLog+'"'))
            if($Packaged){$peerArguments=$peerArguments[1..($peerArguments.Length-1)]}
            $peer=Start-Process -FilePath $executable -ArgumentList $peerArguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
        }
        if($peer){$peerText=Read-Shared $peerLog;if($peerText -match $errorsPattern){throw 'Replication peer reported an error.'}}
        if($hostProcess.HasExited){break};Start-Sleep -Milliseconds 500
    }
    if(-not $hostProcess.HasExited){throw 'Replication audit timed out.'}
    if($hostProcess.ExitCode -ne 0){throw "Game exited with code $($hostProcess.ExitCode)."}
    if($peer){$peer.WaitForExit(20000)|Out-Null}
}catch{$failure=$_.Exception.Message}finally{
    foreach($process in @($hostProcess,$peer)){
        if($process -and -not $process.HasExited){Stop-Process -InputObject $process -Force;$process.WaitForExit(10000)|Out-Null}
    }
    $clock.Stop();$log=Read-Shared $logPath;$peerText=Read-Shared $peerLog
    foreach($name in @('REPLICATION_FIXTURE_SATURATES_BUILDINGS','HOST_LIVE_DAMAGE_COMMITTED')){$checks[$name]=$log -match ("VOYAGER REPLICATION AUDIT PASS $name\b")}
    $checks['COMPLETE']=$log -match 'VOYAGER REPLICATION AUDIT COMPLETE PASS';$checks['NO_ENGINE_ERRORS']=$log -notmatch $errorsPattern
    foreach($name in @('PEER_RECEIVES_EVERY_SATURATED_RECORD','PEER_RECEIVES_LIVE_DAMAGE_AFTER_JOIN')){$checks[$name]=$peerText -match ("VOYAGER REPLICATION AUDIT PASS $name\b")}
    $checks['PEER_COMPLETE']=$peerText -match 'VOYAGER REPLICATION AUDIT CLIENT COMPLETE PASS';$checks['PEER_NO_ENGINE_ERRORS']=$peerText -notmatch $errorsPattern
    $after=@(Save-Hashes);$preserved=$before.Count -eq $after.Count
    for($i=0;$i -lt $before.Count;$i++){if($before[$i].exists -ne $after[$i].exists -or $before[$i].sha256 -ne $after[$i].sha256){$preserved=$false}}
    $checks['NORMAL_SAVES_UNCHANGED']=$preserved
    if(-not $failure -and @($checks.Values|Where-Object{-not $_}).Count){$failure='Required checks failed: '+(($checks.Keys|Where-Object{-not $checks[$_]}) -join ', ')}
    $report=[ordered]@{status=$(if($failure){'failed'}else{'passed'});variant=$variant;elapsed_seconds=[Math]::Round($clock.Elapsed.TotalSeconds,3);
        failure=$failure;checks=$checks;log=$logPath;peer_log=$peerLog;normal_saves_before=$before;normal_saves_after=$after;
        evidence=@([regex]::Matches($log+"`n"+$peerText,'VOYAGER REPLICATION (AUDIT|FIXTURE)[^\r\n]*')|ForEach-Object{$_.Value});
        coverage='A listen server restores 40 buildings with full 256-opening records before a peer launches. The peer regenerates the same records and must receive each one field for field, then an opening committed after it joined. Oversized actor updates fail the run.'}
    $json=$report|ConvertTo-Json -Depth 6;[IO.File]::WriteAllText((Join-Path $directory 'Report.json'),$json)
    [IO.File]::WriteAllText((Join-Path $projectRoot ('Saved\VoyagerDamageReplication'+$variant+'Report.json')),$json)
}
Write-Host "Replication audit evidence: $directory";if($failure){throw $failure}
Write-Host 'Replication audit passed; normal expedition saves are unchanged.'
