<# Runs the already built Cityfall audit (D-051): the siege arena against the capital's footprints,
   shield and health, the pistol with zones, cadence, reload and a head burst, a materialised
   squad, the live director's fair spawns and closing ring, the survivor going down and the run
   starting over. -Network adds a peer that must see the monsters and build the head burst from
   its cue. Uses Voyager-Automation-Cityfall; normal expedition saves are never touched. #>
[CmdletBinding()]
param([switch]$Render,[switch]$Packaged,[switch]$Network,[ValidateRange(150,900)][int]$TimeoutSeconds=660)
$ErrorActionPreference='Stop'
$projectRoot=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$variant=$(if($Packaged){'Packaged'}else{'Editor'})+$(if($Network){'Network'}else{'Solo'})+$(if($Render){'Rendered'}else{'Headless'})
$runId=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)
$directory=Join-Path $projectRoot ('Saved\VoyagerCityfallAudit\'+$variant+'-'+$runId)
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
$common=@('-game','-nosound','-unattended','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerCityfallAudit','-VoyagerHomeBase','-VoyagerCityfallSeed=42','-ExecCmds="t.MaxFPS 60"')
$arguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),$map)+$common+@('-port=7803',('-abslog="'+$logPath+'"'),('-VoyagerCityfallOutput="'+$directory+'"'))
if($Packaged){$arguments=$arguments[1..($arguments.Length-1)]}
if($Render){$arguments+=@('-windowed','-ResX=1280','-ResY=720','-VoyagerCityfallCapture')}else{$arguments+='-NullRHI'}
$before=@(Save-Hashes);$after=@();$hostProcess=$null;$peer=$null;$failure=$null;$log='';$peerText=''
$checks=[ordered]@{};$captures=@();$started=[DateTime]::UtcNow;$clock=[Diagnostics.Stopwatch]::StartNew()
$errorsPattern='VOYAGER CITYFALL AUDIT FAIL\b|Fatal error\b|LowLevelFatalError|Assertion failed\b|Ensure condition failed|Failed to compile Material|Gamethread hitch waiting for resource cleanup|overwrite took'
try{
    if(-not(Test-Path -LiteralPath $executable -PathType Leaf)){throw "Missing executable: $executable"}
    $hostProcess=Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
    Write-Host "Cityfall audit PID $($hostProcess.Id); evidence $directory"
    while($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds){
        $log=Read-Shared $logPath;if($log -match $errorsPattern){throw 'Cityfall audit or engine reported an error.'}
        if($Network -and -not $peer -and $log -match 'VOYAGER READY'){
            $peerArguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),'127.0.0.1:7803')+$common+@('-NullRHI',('-abslog="'+$peerLog+'"'))
            if($Packaged){$peerArguments=$peerArguments[1..($peerArguments.Length-1)]}
            $peer=Start-Process -FilePath $executable -ArgumentList $peerArguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
        }
        if($peer){$peerText=Read-Shared $peerLog;if($peerText -match $errorsPattern){throw 'Network Cityfall peer reported an error.'}}
        if($hostProcess.HasExited){break};Start-Sleep -Milliseconds 500
    }
    if(-not $hostProcess.HasExited){throw 'Cityfall audit timed out.'}
    if($hostProcess.ExitCode -ne 0){throw "Game exited with code $($hostProcess.ExitCode)."}
    if($peer){$peer.WaitForExit(20000)|Out-Null}
}catch{$failure=$_.Exception.Message}finally{
    foreach($process in @($hostProcess,$peer)){
        if($process -and -not $process.HasExited){Stop-Process -InputObject $process -Force;$process.WaitForExit(10000)|Out-Null}
    }
    $clock.Stop();$log=Read-Shared $logPath;$peerText=Read-Shared $peerLog
    $required=@('CITYFALL_MODE_READY','ARENA_MATCHES_THE_CAPITALS_FOOTPRINTS','SURVIVOR_STARTS_WITH_PISTOL_SHIELD_AND_HEALTH','CLOSE_SQUAD_MATERIALISES',
        'PISTOL_TORSO_HIT_DAMAGES','FIRE_CADENCE_ENFORCED_BY_THE_AUTHORITY','PISTOL_HEADSHOT_KILLS_AND_BURSTS_THE_HEAD','HEAD_BURST_BUILDS_LOCAL_GORE',
        'MONSTER_ATTACK_DRAINS_THE_SHIELD_FIRST','MAGAZINE_EMPTIES_AND_RELOADS','WEAPON_PICKUP_AND_SWITCH','SHIELD_RETURNS_AFTER_SIX_SECONDS',
        'DAMAGE_PAST_THE_SHIELD_REACHES_HEALTH','MEDKIT_RESTORES_HEALTH_ONLY','CITIZENS_EVACUATED','CACHES_PLACED_IN_BUILDINGS','CACHE_GIVES_STAGE_APPROPRIATE_LOOT','LATER_STAGES_FIND_BETTER_WEAPONS',
        'STALKER_POUNCES','CORRODER_POOL_BURNS','SCREECHER_MARKS_A_SURVIVOR','TEMPEST_ARC_BURNS_SHIELD_DOUBLE','BREACHER_BREAKS_INTO_A_BUILDING','BREACHER_COMES_THROUGH_THE_WALL',
        'FOG_MIST_MATCHES_THE_RULES_VISIBILITY','ACID_RAIN_BURNS_ONLY_UNDER_OPEN_SKY','LIGHTNING_STRIKES_A_SURVIVOR_AND_IS_SHOWN','LIGHTNING_DAMAGES_A_BUILDING_THROUGH_THE_STRUCTURE_RULE','THE_SKY_CLEARS','DIRECTOR_SPAWNS_FAR_AND_OUT_OF_SIGHT','PEAK_CLOSES_THE_RING',
        'THE_HORDE_REACHES_THE_SURVIVOR','SURVIVOR_GOES_DOWN_AT_ZERO_HEALTH','DIRECTOR_FIELD_AND_MONSTERS_WITHIN_BUDGET')
    if(-not $Network){$required+='LOST_RUN_STARTS_OVER'}
    # One-off costs are gated headless and packaged; a rendered editor only reports them.
    if(-not $Render -or $Packaged){$required+='WALL_STRIKE_AND_RESTART_WITHIN_FRAME_HEADROOM'}
    foreach($name in $required){$checks[$name]=$log -match ("VOYAGER CITYFALL AUDIT PASS $name\b")}
    $checks['COMPLETE']=$log -match 'VOYAGER CITYFALL AUDIT COMPLETE PASS';$checks['NO_ENGINE_ERRORS']=$log -notmatch $errorsPattern
    if($Network){
        foreach($name in @('REMOTE_SURVIVOR_AND_DIRECTOR_REPLICATE','REMOTE_SEES_MONSTERS','REMOTE_HEAD_BURST_BUILT_FROM_THE_CUE','REMOTE_SEES_CACHES','REMOTE_SEES_THE_ACID_POOL','REMOTE_SEES_THE_WEATHER','REMOTE_SEES_LIGHTNING')){
            $checks[$name]=$peerText -match ("VOYAGER CITYFALL AUDIT PASS $name\b")
        }
        $checks['PEER_COMPLETE']=$peerText -match 'VOYAGER CITYFALL AUDIT CLIENT COMPLETE PASS';$checks['PEER_NO_ENGINE_ERRORS']=$peerText -notmatch $errorsPattern
    }
    $after=@(Save-Hashes);$preserved=$before.Count -eq $after.Count
    for($i=0;$i -lt $before.Count;$i++){if($before[$i].exists -ne $after[$i].exists -or $before[$i].sha256 -ne $after[$i].sha256){$preserved=$false}}
    $checks['NORMAL_SAVES_UNCHANGED']=$preserved
    if($Render){
        Add-Type -AssemblyName System.Drawing
        foreach($name in @('CityfallHorde','CityfallHeadBurst','CityfallCache','CityfallAcidPool','CityfallFog','CityfallAcidRain','CityfallStorm')){
            $path=Join-Path $directory ($name+'.png');$valid=Test-Path -LiteralPath $path -PathType Leaf
            $width=0;$height=0
            if($valid){
                $info=Get-Item -LiteralPath $path;$bitmap=[Drawing.Bitmap]::new($path)
                try{$width=$bitmap.Width;$height=$bitmap.Height}finally{$bitmap.Dispose()}
                $valid=$width -eq 1280 -and $height -eq 720 -and $info.Length -gt 10000 -and $info.LastWriteTimeUtc -ge $started.AddSeconds(-2)
            }
            $checks["CAPTURE_$name"]=[bool]$valid;$captures+=[pscustomobject]@{name=$name;path=$path;width=$width;height=$height;passed=[bool]$valid}
        }
    }
    if(-not $failure -and @($checks.Values|Where-Object{-not $_}).Count){$failure='Required checks failed: '+(($checks.Keys|Where-Object{-not $checks[$_]}) -join ', ')}
    $report=[ordered]@{status=$(if($failure){'failed'}else{'passed'});variant=$variant;elapsed_seconds=[Math]::Round($clock.Elapsed.TotalSeconds,3);
        failure=$failure;checks=$checks;log=$logPath;peer_log=$peerLog;normal_saves_before=$before;normal_saves_after=$after;screenshots=$captures;
        evidence=@([regex]::Matches($log,'VOYAGER GEAR AUDIT (PASS|JETPACK|SUSTAINED)[^\r\n]*')|ForEach-Object{$_.Value});
        coverage='Arena bake against real footprints and street nodes; survivor vitals through TakeDamage; pistol through the mining RPC with zone damage, authority cadence, reload, a granted rifle and weapon switching; head burst cue, hidden head and local gore pools; squad materialisation and melee; live director fairness, peak ring, arrival, downed state and run restart; director, field and monster costs.'}
    $json=$report|ConvertTo-Json -Depth 8;[IO.File]::WriteAllText((Join-Path $directory 'Report.json'),$json)
    [IO.File]::WriteAllText((Join-Path $projectRoot ('Saved\VoyagerCityfall'+$variant+'Report.json')),$json)
}
Write-Host "Cityfall audit evidence: $directory";if($failure){throw $failure}
Write-Host 'Cityfall audit passed; normal expedition saves are unchanged.'
