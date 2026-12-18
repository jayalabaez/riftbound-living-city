<# Runs the already built destruction integration audit. Uses Voyager-Automation-Destruction;
   actual instance traces, structural thresholds and Chaos debris never touch normal saves. #>
[CmdletBinding()]
param([switch]$LargeArchive,[switch]$Render,[switch]$Packaged,[switch]$Network,[ValidateRange(150,300)][int]$TimeoutSeconds=180)
$ErrorActionPreference='Stop'
$projectRoot=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$variant=$(if($Packaged){'Packaged'}else{'Editor'})+$(if($Network){'Network'}else{'Solo'})+$(if($Render){'Rendered'}else{'Headless'})
$runId=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)
$directory=Join-Path $projectRoot ('Saved\VoyagerDestructionAudit\'+$variant+'-'+$runId)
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
$common=@('-game','-nosound','-unattended','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerDestructionAudit','-VoyagerCityVisit','-ExecCmds="t.MaxFPS 60"')
$arguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),$map)+$common+@('-port=7797',('-abslog="'+$logPath+'"'),('-VoyagerDestructionOutput="'+$directory+'"'))
if($LargeArchive){$arguments+='-VoyagerLargeArchive'}
if($Packaged){$arguments=$arguments[1..($arguments.Length-1)]}
if($Render){$arguments+=@('-windowed','-ResX=1280','-ResY=720','-VoyagerDestructionCapture')}else{$arguments+='-NullRHI'}
$before=@(Save-Hashes);$after=@();$hostProcess=$null;$peer=$null;$failure=$null;$log='';$peerText=''
$checks=[ordered]@{};$captures=@();$started=[DateTime]::UtcNow;$clock=[Diagnostics.Stopwatch]::StartNew()
$errorsPattern='VOYAGER DESTRUCTION AUDIT FAIL\b|Fatal error\b|LowLevelFatalError|Assertion failed\b|Ensure condition failed|Failed to compile Material|VOYAGER CHARACTER MISSING|Gamethread hitch waiting for resource cleanup|overwrite took'
try{
    if(-not(Test-Path -LiteralPath $executable -PathType Leaf)){throw "Missing executable: $executable"}
    $hostProcess=Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
    Write-Host "Destruction audit PID $($hostProcess.Id); evidence $directory"
    while($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds){
        $log=Read-Shared $logPath;if($log -match $errorsPattern){throw 'Destruction audit or engine reported an error.'}
        if($Network -and -not $peer -and $log -match 'VOYAGER READY'){
            $peerArguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),'127.0.0.1:7797')+$common+@('-NullRHI',('-abslog="'+$peerLog+'"'))
            if($Packaged){$peerArguments=$peerArguments[1..($peerArguments.Length-1)]}
            $peer=Start-Process -FilePath $executable -ArgumentList $peerArguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
        }
        if($peer){$peerText=Read-Shared $peerLog;if($peerText -match $errorsPattern){throw 'Network destruction peer reported an error.'}}
        if($hostProcess.HasExited){break};Start-Sleep -Milliseconds 500
    }
    if(-not $hostProcess.HasExited){throw 'Destruction audit timed out.'}
    if($hostProcess.ExitCode -ne 0){throw "Game exited with code $($hostProcess.ExitCode)."}
}catch{$failure=$_.Exception.Message}finally{
    foreach($process in @($hostProcess,$peer)){
        if($process -and -not $process.HasExited){Stop-Process -InputObject $process -Force;$process.WaitForExit(10000)|Out-Null}
    }
    $clock.Stop();$log=Read-Shared $logPath;$peerText=Read-Shared $peerLog
    $required=@('INTACT_BUILDINGS_READY','INVALID_BUILDING_DAMAGE_REJECTED','REAL_TRACE_RESOLVES_WINDOW','REAL_TRACE_RESOLVES_UPPER_WALL',
        'FIRST_HIT_IN_A_CITY_WITHIN_FRAME_HEADROOM','GLASS_SHARDS_COME_FROM_THE_BROKEN_PANE','NATIVE_CHAOS_BODIES_SIMULATE','GLASS_NATIVE_MASS_FRICTION_AND_DAMPING',
        'LOCAL_GLASS_BREAK_REMOVES_PANE_COLLISION','LOCAL_GLASS_BREAK_KEEPS_OTHER_PANES','REPEATED_GLASS_HIT_WIDENS_THE_BREAK',
        'CHAOS_DEBRIS_ACTUALLY_MOVES','WALL_CHUNKS_BREAK_FROM_THE_OPENING','MATERIAL_AWARE_CHAOS_RESPONSE_AND_MASS',
        'SHOT_OPENS_A_LOCAL_HOLE_WITHOUT_REMOVING_FLOORS','SHOT_OPENING_REMOVES_LOCAL_COLLISION',
        'OPENING_RIM_KEEPS_COLLISION_AND_RESOLVES_TO_BUILDING','OTHER_BUILDING_REMAINS_INTACT',
        'REPEATED_FIRE_WIDENS_ONE_OPENING_TO_ITS_LIMIT','WIDENED_OPENING_CLEARS_COLLISION',
        'WALL_LOSS_COLLAPSES_ONLY_THE_OPENED_STOREY_AND_ABOVE','FALLEN_STOREYS_BECOME_BOUNDED_CHAOS_SECTIONS',
        'COLLAPSED_UPPER_STOREY_HAS_NO_COLLISION','STANDING_STOREYS_KEEP_COLLISION','GROUND_BLAST_BRINGS_DOWN_THE_REST',
        'FULL_COLLAPSE_PERSISTS_FOUNDATION','COLLAPSE_LEAVES_A_RUBBLE_PILE_WITH_COLLISION','DEBRIS_HARD_LIMIT','CHAOS_POOL_REUSES_BODIES_WITHOUT_ACTOR_GROWTH',
        'COLLAPSE_FRAGMENTS_REST_ON_SURFACES','RESTING_DEBRIS_IS_SUPPORTED','FROZEN_DEBRIS_WAKES_WHEN_ITS_SUPPORT_FALLS',
        'RUBBLE_HEAP_BOXES_REST_ON_SUPPORT','WOKEN_DEBRIS_FALLS_WITH_THE_RUIN','BLAST_FRAGMENTS_REST_ON_SURFACES',
        'BUILDING_DAMAGE_AND_OPENINGS_WRITTEN_TO_DISK','CLEAN_RESTORE_REBUILDS_INTACT_COLLISION','DISK_RESTORE_REAPPLIES_DAMAGE_AND_COLLISION',
        'BACKPACK_ACTION_PLACES_AND_CONSUMES_CHARGE','ARMED_CHARGE_OBSERVES_FUSE','TIMED_CHARGE_EXPLODES_AND_DAMAGES_REAL_BUILDING',
        'ONE_FAILED_SUPPORT_RETAINS_STOREYS','LOCAL_SUPPORT_LOSS_COLLAPSES_ONLY_UPPER_STOREYS','SUPPORT_COLLAPSE_UPDATES_REAL_COLLISION',
        'SUPPORT_DELTAS_SAVED_TO_DISK','MALFORMED_SUPPORT_DELTA_REJECTED','MALFORMED_OPENING_DELTA_REJECTED',
        'LEGACY_INTEGRITY_AND_GLASS_SAVE_PRESERVED','CURRENT_SCHEMA_INTEGRITY_DOES_NOT_REMOVE_STOREYS','UNMARKED_SUPPORT_RECORD_KEEPS_ITS_STOREYS',
        'SUPPORT_DISK_RESTORE_RETAINS_COLLAPSE_AND_OPENINGS','GROUND_SUPPORT_LOSS_COLLAPSES_WITH_POSITIVE_INTEGRITY',
        'POSITIVE_INTEGRITY_RUINS_REFUSE_CITY_SERVICES','BLAST_ABOVE_RUIN_DAMAGES_REMAINING_SUPPORT')
    if($LargeArchive){
        $required+='LARGE_ARCHIVE_DAMAGE_ROUND_TRIP'
        $checks['WALL_AUTOSAVE_FINISHED']=$log -match '(?s)COST event=wall_shot.*?VOYAGER SAVE PASS [^\r\n]+.*?VOYAGER DESTRUCTION WALL FRAMES'
        $checks['SMALL_GAME_THREAD_HEADER']=$log -match 'VOYAGER SAVE SERIALIZE [^\r\n]*header_bytes=[0-9]{1,6} '
        $checks['WORKER_WRITES_FULL_HISTORY']=$log -match 'VOYAGER SAVE PAYLOAD [^\r\n]*bytes=[6-9][0-9]{7} '
    }
    foreach($name in $required){$checks[$name]=$log -match ("VOYAGER DESTRUCTION AUDIT PASS $name\b")}
    $checks['COMPLETE']=$log -match 'VOYAGER DESTRUCTION AUDIT COMPLETE PASS';$checks['NO_ENGINE_ERRORS']=$log -notmatch $errorsPattern
    if($Network){
        foreach($name in @('REMOTE_INTACT_BUILDING','REMOTE_LOCAL_GLASS_BREAK','REMOTE_SHOT_OPENING_KEEPS_FLOORS','REMOTE_WALL_LOSS_COLLAPSE','REMOTE_FULL_COLLAPSE','REMOTE_DESTRUCTION_AUTHORITY_GUARD','REMOTE_DEBRIS_PRESENT','REMOTE_DEBRIS_IS_PRESENTATION_ONLY',
            'REMOTE_RECYCLED_FRAGMENTS_SNAP_TO_REPLICATED_POSES','REMOTE_SUPPORT_DELTAS_AND_PARTIAL_COLLAPSE',
            'REMOTE_SUPPORT_LOSS_REMOVES_GROUND_STOREY','REMOTE_LOCAL_SUPPORT_AUTHORITY_GUARD')){
            $checks[$name]=$peerText -match ("VOYAGER DESTRUCTION AUDIT PASS $name\b")
        }
        $checks['PEER_COMPLETE']=$peerText -match 'VOYAGER DESTRUCTION AUDIT CLIENT COMPLETE PASS';$checks['PEER_NO_ENGINE_ERRORS']=$peerText -notmatch $errorsPattern
    }
    $after=@(Save-Hashes);$preserved=$before.Count -eq $after.Count
    for($i=0;$i -lt $before.Count;$i++){if($before[$i].exists -ne $after[$i].exists -or $before[$i].sha256 -ne $after[$i].sha256){$preserved=$false}}
    $checks['NORMAL_SAVES_UNCHANGED']=$preserved
    if($Render){
        Add-Type -AssemblyName System.Drawing
        foreach($name in @('Intact','GlassBroken','WallOpening','Collapse','FragmentsSettled','Rubble')){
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
        failure=$failure;checks=$checks;log=$logPath;peer_log=$peerLog;normal_saves_before=$before;normal_saves_after=$after;screenshots=$captures;
        evidence=@([regex]::Matches($log,'VOYAGER DESTRUCTION AUDIT PASS[^\r\n]*')|ForEach-Object{$_.Value});
        coverage='Every resting fragment of a collapse or a blast, every frozen Chaos body and every rubble-heap box lies on static geometry, and bodies frozen on a ruin fall when it does (D-066); real instanced wall/window traces; a local glass break that clears one pane and keeps the others; a real shot that opens a local hole, removes only that collision, keeps rim fragments resolvable and every storey standing; widening to the reviewed limit; wall-loss collapse of exactly the opened storey and above, presented as bounded falling Chaos sections; ground blast total collapse; native glass/concrete mass and contact settings; moving Chaos bodies; recycling within 96 actors; intact, schema-5 legacy, schema-6, malformed support and malformed opening disk saves; charge placement/fuse/explosion; and service refusal at positive-integrity ruins. Network mode also observes replicated openings, wall-loss and ground-storey collapse, authority rejection and recycled fragment poses on the first client frame receiving a new serial; it never invokes OnRep manually. Resource-cleanup overwrite warnings fail the run. Screenshots require visual inspection.'}
    $json=$report|ConvertTo-Json -Depth 8;[IO.File]::WriteAllText((Join-Path $directory 'Report.json'),$json)
    [IO.File]::WriteAllText((Join-Path $projectRoot ('Saved\VoyagerDestruction'+$variant+'Report.json')),$json)
}
Write-Host "Destruction audit evidence: $directory";if($failure){throw $failure}
Write-Host 'Destruction audit passed; normal expedition saves are unchanged.'
