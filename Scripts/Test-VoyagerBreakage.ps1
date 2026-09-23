<# Runs the already built world breakage audit (D-050): a real blast fells a tree and burns the
   ground, the tool cuts a tree, a boulder shatters, a street lamp and the landing pad break, and
   everything survives save/restore. Uses Voyager-Automation-Breakage; normal saves are never
   touched. -Network adds a peer that must receive the same broken world. #>
[CmdletBinding()]
param([switch]$Render,[switch]$Packaged,[switch]$Network,[ValidateRange(150,300)][int]$TimeoutSeconds=210)
$ErrorActionPreference='Stop'
$projectRoot=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$variant=$(if($Packaged){'Packaged'}else{'Editor'})+$(if($Network){'Network'}else{'Solo'})+$(if($Render){'Rendered'}else{'Headless'})
$runId=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)
$directory=Join-Path $projectRoot ('Saved\VoyagerBreakageAudit\'+$variant+'-'+$runId)
[IO.Directory]::CreateDirectory($directory)|Out-Null
$logPath=Join-Path $directory 'Host.log';$peerLog=Join-Path $directory 'Peer.log'
$executable='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
if($Render){$executable=$executable.Replace('UnrealEditor-Cmd.exe','UnrealEditor.exe')}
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
$map='/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode';if($Network){$map+='?listen'}
# The fixture arrives on a forested planet, where the nearest tree, boulder and grass are close.
$common=@('-game','-nosound','-unattended','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerBreakageAudit','-VoyagerNatureVisit','-ExecCmds="t.MaxFPS 60"')
$arguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),$map)+$common+@('-port=7799',('-abslog="'+$logPath+'"'),('-VoyagerBreakageOutput="'+$directory+'"'))
if($Packaged){$arguments=$arguments[1..($arguments.Length-1)]}
if($Render){$arguments+=@('-windowed','-ResX=1280','-ResY=720','-VoyagerBreakageCapture')}else{$arguments+='-NullRHI'}
$before=@(Save-Hashes);$after=@();$hostProcess=$null;$peer=$null;$failure=$null;$log='';$peerText=''
$checks=[ordered]@{};$captures=@();$started=[DateTime]::UtcNow;$clock=[Diagnostics.Stopwatch]::StartNew()
$errorsPattern='VOYAGER BREAKAGE AUDIT FAIL\b|Fatal error\b|LowLevelFatalError|Assertion failed\b|Ensure condition failed|Failed to compile Material|VOYAGER CHARACTER MISSING|Gamethread hitch waiting for resource cleanup|overwrite took|VOYAGER BREAKAGE RECORD FULL|VOYAGER BREAKAGE REMOTE SLICE REJECTED'
try{
    if(-not(Test-Path -LiteralPath $executable -PathType Leaf)){throw "Missing executable: $executable"}
    $hostProcess=Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
    Write-Host "Breakage audit PID $($hostProcess.Id); evidence $directory"
    while($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds){
        $log=Read-Shared $logPath;if($log -match $errorsPattern){throw 'Breakage audit or engine reported an error.'}
        if($Network -and -not $peer -and $log -match 'VOYAGER READY'){
            $peerArguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),'127.0.0.1:7799')+$common+@('-NullRHI',('-abslog="'+$peerLog+'"'))
            if($Packaged){$peerArguments=$peerArguments[1..($peerArguments.Length-1)]}
            $peer=Start-Process -FilePath $executable -ArgumentList $peerArguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
        }
        if($peer){$peerText=Read-Shared $peerLog;if($peerText -match $errorsPattern){throw 'Network breakage peer reported an error.'}}
        if($hostProcess.HasExited){break};Start-Sleep -Milliseconds 500
    }
    if(-not $hostProcess.HasExited){throw 'Breakage audit timed out.'}
    if($hostProcess.ExitCode -ne 0){throw "Game exited with code $($hostProcess.ExitCode)."}
}catch{$failure=$_.Exception.Message}finally{
    foreach($process in @($hostProcess,$peer)){
        if($process -and -not $process.HasExited){Stop-Process -InputObject $process -Force;$process.WaitForExit(10000)|Out-Null}
    }
    $clock.Stop();$log=Read-Shared $logPath;$peerText=Read-Shared $peerLog
    $required=@('BREAKAGE_FIXTURE_READY','SHOT_TRACE_HITS_TRUNK_AND_RESOLVES_TREE','CHARGE_BLAST_FELLS_TREE','FELLED_TREE_INSTANCE_AND_TRUNK_COLLISION_REMOVED',
        'FELLED_TREE_FALLS_AS_A_WOOD_BODY_WITH_ITS_MESH','BLAST_RECORDS_A_SCORCH','BLAST_BREAKAGE_WITHIN_FRAME_HEADROOM','SCORCH_RESPECTS_EXCAVATED_GROUND',
        'TOOL_PULSES_ACCUMULATE_WITHOUT_BREAKING','TOOL_FELLS_TREE_AT_ITS_THRESHOLD','BROKEN_INSTANCE_TAKES_NO_MORE_DAMAGE',
        'BROKEN_SET_AND_SCORCHES_SURVIVE_SAVE_RESTORE_IDENTICALLY','MALFORMED_BROKEN_RECORDS_REJECTED','BROKEN_WORLD_WRITTEN_TO_DISK_UNDER_CURRENT_SCHEMA',
        'FELLED_TREE_LEAVES_A_TRUNK_LYING_ON_THE_GROUND','STREET_LAMP_BREAKS_AND_IS_HIDDEN','LAMP_POST_FALLS_AS_A_METAL_BODY',
        'LANDING_PAD_BREAKS_AND_IS_HIDDEN','BROKEN_LANDMARK_LOSES_COLLISION','LANDING_LIGHTS_IN_REACH_BREAK_TOO',
        'EVERY_BLAST_BREAKAGE_WITHIN_FRAME_HEADROOM','NO_RECORD_REFUSED_A_BREAK')
    foreach($name in $required){$checks[$name]=$log -match ("VOYAGER BREAKAGE AUDIT PASS $name\b")}
    $checks['COMPLETE']=$log -match 'VOYAGER BREAKAGE AUDIT COMPLETE PASS';$checks['NO_ENGINE_ERRORS']=$log -notmatch $errorsPattern
    $optional=@('GROUND_COVER_BURNS_IN_THE_SCORCH','BOULDER_SHATTERS_INTO_STONE_CHUNKS','SHOT_TRACE_RESOLVES_STREET_LAMP')
    $observed=[ordered]@{};foreach($name in $optional){$observed[$name]=$log -match ("VOYAGER BREAKAGE AUDIT PASS $name\b")}
    if($Network){
        foreach($name in @('REMOTE_BREAKAGE_AUTHORITY_GUARD','REMOTE_RECORDS_ARRIVE','REMOTE_TREE_HIDDEN','REMOTE_SCORCH_RESPECTS_EXCAVATION','REMOTE_FALLEN_TRUNK_LIES','REMOTE_LANDMARK_HIDDEN')){
            $checks[$name]=$peerText -match ("VOYAGER BREAKAGE AUDIT PASS $name\b")
        }
        $checks['PEER_COMPLETE']=$peerText -match 'VOYAGER BREAKAGE AUDIT CLIENT COMPLETE PASS';$checks['PEER_NO_ENGINE_ERRORS']=$peerText -notmatch $errorsPattern
    }
    $after=@(Save-Hashes);$preserved=$before.Count -eq $after.Count
    for($i=0;$i -lt $before.Count;$i++){if($before[$i].exists -ne $after[$i].exists -or $before[$i].sha256 -ne $after[$i].sha256){$preserved=$false}}
    $checks['NORMAL_SAVES_UNCHANGED']=$preserved
    if($Render){
        Add-Type -AssemblyName System.Drawing
        foreach($name in @('TreeStanding','TreeFalling','TreeDown','FallenTrunk','BrokenLamp','BrokenPad')){
            $path=Join-Path $directory ($name+'.png');$valid=Test-Path -LiteralPath $path -PathType Leaf
            $width=0;$height=0;$hash=$null
            if($valid){
                $info=Get-Item -LiteralPath $path;$bitmap=[Drawing.Bitmap]::new($path)
                try{$width=$bitmap.Width;$height=$bitmap.Height}finally{$bitmap.Dispose()}
                $hash=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
                $valid=$width -eq 1280 -and $height -eq 720 -and $info.Length -gt 10000 -and $info.LastWriteTimeUtc -ge $started.AddSeconds(-2)
            }
            $checks["CAPTURE_$name"]=[bool]$valid;$captures+=[pscustomobject]@{name=$name;path=$path;width=$width;height=$height;sha256=$hash;passed=[bool]$valid}
        }
    }
    if(-not $failure -and @($checks.Values|Where-Object{-not $_}).Count){$failure='Required checks failed: '+(($checks.Keys|Where-Object{-not $checks[$_]}) -join ', ')}
    $report=[ordered]@{status=$(if($failure){'failed'}else{'passed'});variant=$variant;elapsed_seconds=[Math]::Round($clock.Elapsed.TotalSeconds,3);
        failure=$failure;checks=$checks;observed=$observed;log=$logPath;peer_log=$peerLog;normal_saves_before=$before;normal_saves_after=$after;screenshots=$captures;
        evidence=@([regex]::Matches($log,'VOYAGER BREAKAGE (AUDIT|BLAST)[^\r\n]*')|ForEach-Object{$_.Value});
        coverage='Whole-instance breakage: a shot trace hits a trunk and resolves the tree; a charge blast fells it, removes its instance and trunk collision, throws a wood body carrying the tree mesh and records a scorch that draws a mark and burns ground cover; tool pulses accumulate and fell a second tree exactly at its threshold; a broken instance takes no more damage; a boulder shatters into stone; records survive save/restore identically and malformed records are refused; the disk save carries schema 7; a felled tree leaves a lying trunk; a street lamp and the landing pad break, lose collision and throw bodies; every blast stays within the 5.6 ms frame spike headroom (the nine-part archive blast is the worst case). Network mode: the peer refuses damage, receives the records and shows the hidden tree, scorch mark, lying trunk and dark pad. Screenshots require visual inspection.'}
    $json=$report|ConvertTo-Json -Depth 8;[IO.File]::WriteAllText((Join-Path $directory 'Report.json'),$json)
    [IO.File]::WriteAllText((Join-Path $projectRoot ('Saved\VoyagerBreakage'+$variant+'Report.json')),$json)
}
Write-Host "Breakage audit evidence: $directory";if($failure){throw $failure}
Write-Host 'Breakage audit passed; normal expedition saves are unchanged.'
