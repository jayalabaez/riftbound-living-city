<# Isolated atmosphere, orbital and two-hop wormhole integration audit. #>
[CmdletBinding()]
param([switch]$Render,[switch]$Packaged,[switch]$Diagnostic,[ValidateRange(60,300)][int]$TimeoutSeconds=240,
    [switch]$WormholeOnly,[switch]$FromOrbit,[switch]$Network,[ValidateRange(1024,65535)][int]$Port=7797,[ValidateRange(1,2147483647)][int]$Seed=1,
    [switch]$NoCapture,[ValidateRange(1,500)][int]$MaxFrameMs=50,[switch]$RoundTrip,[switch]$GuideReturn)
if($GuideReturn){$RoundTrip=$true}
$ErrorActionPreference='Stop'
if($Network -and ($Diagnostic -or ($Render -and !$NoCapture))){throw 'Use -Network -Render -NoCapture for a rendered host with a headless client.'}
if($WormholeOnly -and $Diagnostic){throw 'Choose a wormhole run or a cloud diagnostic.'}
if($NoCapture -and $Diagnostic){throw 'Diagnostic mode requires screenshots.'}
if($RoundTrip -and $Diagnostic){throw 'The return trip and cloud diagnostic are separate runs.'}
$projectRoot=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$variant=$(if($Packaged){'Packaged'}else{'Editor'})+$(if($Render){'Rendered'}else{'Headless'})
if($Network){$variant+='Network'}
if($Diagnostic){$variant+='Diagnostic'}
if($WormholeOnly){$variant+='WormholeOnly'}
if($RoundTrip){$variant+='RoundTrip'}
if($GuideReturn){$variant+='Guided'}
if($NoCapture){$variant+='Timing'}
$runDirectory=Join-Path $projectRoot ('Saved\VoyagerCosmosAudit\'+$variant+'-'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
[IO.Directory]::CreateDirectory($runDirectory)|Out-Null
$logPath=Join-Path $runDirectory 'Host.log'
$executable='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
if($Render){$executable=$executable.Replace('UnrealEditor-Cmd.exe','UnrealEditor.exe')}
if($Packaged){$executable=Join-Path $projectRoot 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'}
function Read-Shared([string]$Path){
    if(-not(Test-Path -LiteralPath $Path)){return ''}
    $stream=[IO.File]::Open($Path,'Open','Read',([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
    $reader=[IO.StreamReader]::new($stream)
    try{return $reader.ReadToEnd()}finally{$reader.Dispose()}
}
function Save-Hashes {
    foreach($relative in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $path=Join-Path $projectRoot $relative
        [pscustomobject]@{path=$relative;hash=$(if(Test-Path -LiteralPath $path){(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash}else{''})}
    }
}
$arguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),'/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode',
    '-game','-nosound','-unattended','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerCosmosAudit','-VoyagerProbe',
    '-ExecCmds="t.MaxFPS 60"',('-abslog="'+$logPath+'"'),('-VoyagerCosmosOutput="'+$runDirectory+'"'))
$peer=$null
$peerPath=Join-Path $runDirectory 'Peer.log'
if($Network){
    $arguments[1]+='?listen'
    $arguments+="-port=$Port"
    $peerArgs=@($arguments[0],"127.0.0.1:$Port",'-game','-unattended','-nosound','-NoSplash','-NullRHI','-NoVoyagerLocalAI',
        '-VoyagerCosmosAudit','-VoyagerProbe','-ExecCmds="t.MaxFPS 60"',('-abslog="'+$peerPath+'"'))
    if($Packaged){$peerArgs=$peerArgs[1..($peerArgs.Length-1)]}
}
if($Packaged){$arguments=$arguments[1..($arguments.Length-1)]}
$arguments+="-VoyagerAuditSeed=$Seed"
if($Diagnostic){$arguments+='-VoyagerCloudDiagnostic'}
if($WormholeOnly){$arguments+='-VoyagerWormholeOnly'}
if($FromOrbit){$arguments+='-VoyagerWormholeOrbit'}
if($RoundTrip){$arguments+='-VoyagerWormholeRoundTrip'}
if($GuideReturn){$arguments+='-VoyagerGuideReturn'}
if($Render){
    $arguments+=@('-windowed','-ResX=1920','-ResY=1080')
    if(!$NoCapture){$arguments+='-VoyagerCosmosCapture'}
}else{$arguments+='-NullRHI'}
if($NoCapture){$arguments+='-VoyagerCosmosTiming'}
function Test-ArrivalHorizon([string]$Path) {
    # From the ship's default arrival pitch the sunlit limb fills two
    # clear strips between the wings and side panels at 1920x1080.
    Add-Type -AssemblyName System.Drawing
    $frame=[System.Drawing.Bitmap]::new($Path)
    try {
        $lit=0
        foreach($side in -1,1) {
            for($x=13;$x -le 21;$x++){
                for($y=64;$y -le 71;$y++){
                    $p=$frame.GetPixel([int]($frame.Width*(50+$x*$side)/100),[int]($frame.Height*$y/100))
                    if([Math]::Max([int]$p.R,[Math]::Max([int]$p.G,[int]$p.B)) -gt 35){$lit++}
                }
            }
        }
        return $lit
    } finally {$frame.Dispose()}
}
$before=@(Save-Hashes);$owned=$null;$failure=$null;$checks=[ordered]@{};$log=''
$clock=[Diagnostics.Stopwatch]::StartNew()
$pattern='VOYAGER COSMOS AUDIT FAIL\b|VOYAGER COSMOS MISSING|Fatal error\b|LowLevelFatalError|Assertion failed\b|Ensure condition failed|Failed to compile Material|missing usage flag|GPU Crashed or D3D Device Removed'
try{
    $owned=Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
    Write-Host "Cosmos audit PID $($owned.Id), $variant; evidence $runDirectory"
    while($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds){
        $log=Read-Shared $logPath
        if($log -match $pattern){throw 'Cosmos audit or engine reported an error.'}
        if($Network){
            if(!$peer -and $log -match "IpNetDriver listening on port $Port\b"){
                $peer=Start-Process -FilePath $executable -ArgumentList $peerArgs -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
            }
            if($peer -and $peer.HasExited){throw 'Peer exited before the host completed the route.'}
        }
        if($owned.HasExited){break}
        Start-Sleep -Milliseconds 450
    }
    if(-not $owned.HasExited){throw 'Cosmos audit timed out.'}
    if($owned.ExitCode -ne 0){throw "Game exited with code $($owned.ExitCode)."}
}catch{$failure=$_.Exception.Message}finally{
    if($owned -and -not $owned.HasExited){Stop-Process -InputObject $owned -Force;$owned.WaitForExit(10000)|Out-Null}
    if($peer -and !$peer.HasExited){Stop-Process -InputObject $peer -Force;$peer.WaitForExit(10000)|Out-Null}
    $clock.Stop();$log=Read-Shared $logPath
    if($Network) {
        $peerLog=Read-Shared $peerPath
        $checks['PEER_JOINED']=$peerLog -match "VOYAGER PROBE net=3 players=2 system=$Seed\b"
        $checks['PEER_NO_ERRORS']=$peerLog -notmatch $pattern
        $matchesArrival=[regex]::Matches($log,'VOYAGER COSMOS ARRIVAL system=(\d+)')
        $checks['PEER_ARRIVALS']=$matchesArrival.Count -eq 2
        # Match in order. On a return the initial system log precedes the first
        # departure and cannot satisfy the second crossing.
        $peerArrivalLog=$peerLog
        foreach($visit in $matchesArrival){
            $target=$visit.Groups[1].Value
            $ready=[regex]::Match($peerArrivalLog,"VOYAGER COSMOS READY system=$target\b")
            $checks["PEER_SYSTEM_$target"]=$ready.Success
            if($ready.Success){$peerArrivalLog=$peerArrivalLog.Substring($ready.Index+$ready.Length)}
        }
    }
    if(-not $Diagnostic){
        $required=@('SEEDED_WORMHOLE_VISUALS','DISTANT_SEEDED_DESTINATION','SURVEY_CRUISE_STARTS_WITHOUT_TELEPORT',
            'CANCEL_AND_REENGAGE','SURVEY_CONTINUOUS_CRUISE_ARRIVAL','WORMHOLE_OBSERVATION','AUTOPILOT_MOUTH_CROSSING',
            'OTHER_STAR_SYSTEM_REBUILDS_SEEDED_COSMOS','AUTOPILOT_ARRIVAL_SAVED',
            'SHIP_AND_CARGO_PRESERVED','DEPARTURE_CITIES_RESTORED')
        if($GuideReturn){$required+=@('GUIDED_RETURN_COURSE','GUIDED_RETURN_MOUTH_CROSSING','GUIDED_RETURN_SAVED')}
        else{
            $required+=@('MANUAL_MOUTH_CROSSING','MANUAL_ARRIVAL_SAVED')
            if($RoundTrip){$required+='TURN_IN_PLACE_FOR_RETURN'}
        }
        if($RoundTrip){$required+='PAIRED_RETURN_TO_ORIGINAL_SYSTEM'}
        if(-not $WormholeOnly){$required+=@('NATIVE_ATMOSPHERE_AND_VOLUMETRIC_CLOUDS','MATCHED_PLANET_SKY_CENTER_AND_RADIUS',
            'ORBIT_USES_SAME_PLANET_TERRAIN','ATMOSPHERE_DESCENT_RETAINS_COORDINATES')}
        foreach($name in $required){$checks[$name]=$log -match ("VOYAGER COSMOS AUDIT PASS $name\b")}
        $checks['REQUESTED_SEED']=$log -match ("VOYAGER COSMOS ROUTE source=$Seed\b")
        $arrivals=[regex]::Matches($log,'VOYAGER COSMOS ARRIVAL system=(\d+)')
        $checks['TWO_ARRIVALS']=$arrivals.Count -eq 2
        if($RoundTrip){
            $checks['RETURNED_TO_START']=$arrivals.Count -eq 2 -and [int]$arrivals[0].Groups[1].Value -ne $Seed -and [int]$arrivals[1].Groups[1].Value -eq $Seed
        }
        $checks['COMPLETE']=$log -match 'VOYAGER COSMOS AUDIT COMPLETE PASS'
        # After CityLife's final save an actor can still be found by Logout.
        # Restarting the service here would replace the saved city with a fresh one.
        $shutdown=($log -split 'VOYAGER COSMOS AUDIT COMPLETE PASS')[-1]
        $checks['FINAL_SAVE']=$shutdown -match 'VOYAGER SAVE PASS system='
        $checks['NO_CITY_RESTART_ON_EXIT']=$shutdown -notmatch 'VOYAGER CITY LIFE READY'
    }else{$checks['COMPLETE']=$log -match 'VOYAGER CLOUD DIAGNOSTIC COMPLETE'}
    $checks['NO_ENGINE_ERRORS']=$log -notmatch $pattern
    $after=@(Save-Hashes);$preserved=$true
    for($i=0;$i -lt $before.Count;$i++){if($before[$i].hash -ne $after[$i].hash){$preserved=$false}}
    $checks['NORMAL_SAVES_UNCHANGED']=$preserved
    $timings=@()
    if($NoCapture){
        $timings=@([regex]::Matches($log,'VOYAGER COSMOS TIMING (\{[^\r\n]+\})') | ForEach-Object {
            $sample=$_.Groups[1].Value|ConvertFrom-Json
            if($sample.phase -eq 'arrival'){
                # The first arrival sample starts before the game mode changes system.
                $sample | Add-Member -NotePropertyName handoff_ms -NotePropertyValue $sample.first_ms
            }
            $sample
        })
        $checks['FRAME_TIMINGS']=$timings.Count -eq 4 -and (Test-Path -LiteralPath (Join-Path $runDirectory 'Frames.csv'))
        foreach($hop in 1,2){
            foreach($phase in 'transit','arrival'){
                $rows=@($timings | Where-Object {$_.hop -eq $hop -and $_.phase -eq $phase})
                $checks["TIMING_${hop}_$phase"]=$rows.Count -eq 1 -and $rows[0].frames -gt 1 -and $rows[0].first_ms -gt 0
            }
        }
        $checks['FRAME_BUDGET']=@($timings|Where-Object {$_.worst_ms -gt $MaxFrameMs}).Count -eq 0
        $checks['STAGED_ORBITS']=[regex]::Matches($log,'VOYAGER ORBIT BUILD system=\d+ roots=30 staged=30\b').Count -eq 2
        $timings | Format-Table hop,phase,frames,fps,p95_ms,worst_ms,over_33ms,handoff_ms | Out-Host
    }
    $captureNames=if($Diagnostic){@('DenseWeather','DirectVolume','EngineCloud')}else{@('OpenSpace','Route','Wormhole','Approach','EarlyTransit','Transit','Exit','Arrival','ReturnMouth')}
    if(-not $Diagnostic -and -not $WormholeOnly){$captureNames+=@('NaturalSky','PlanetOrbit','CloudFlight')}
    if($Render -and !$NoCapture){foreach($name in $captureNames){
        $path=Join-Path $runDirectory ($name+'.png');$checks["CAPTURE_$name"]=(Test-Path -LiteralPath $path) -and (Get-Item -LiteralPath $path).Length -gt 10000
    }}
    if($Render -and !$Diagnostic -and $Seed -eq 700001 -and $checks['CAPTURE_Arrival']){
        $checks['ASTERION_ARRIVAL_HORIZON']=(Test-ArrivalHorizon (Join-Path $runDirectory 'Arrival.png')) -ge 72
    }
    if(-not $failure -and @($checks.Values|Where-Object{-not $_}).Count){$failure='Required checks failed: '+(($checks.Keys|Where-Object{-not $checks[$_]}) -join ', ')}
    $report=[ordered]@{status=$(if($failure){'failed'}else{'passed'});variant=$variant;seed=$Seed;elapsed_seconds=[Math]::Round($clock.Elapsed.TotalSeconds,2);checks=$checks;failure=$failure;log=$logPath;normal_saves_before=$before;normal_saves_after=$after;evidence=@([regex]::Matches($log,'VOYAGER COSMOS (?:AUDIT PASS|ROUTE|ARRIVAL|APPROACH|CRUISE)[^\r\n]*')|ForEach-Object{$_.Value})}
    $report['round_trip']=[bool]$RoundTrip
    $report['guided_return']=[bool]$GuideReturn
    if($NoCapture){
        $report['timings']=$timings
        $report['max_frame_ms']=$MaxFrameMs
        $report['frames']=Join-Path $runDirectory 'Frames.csv'
        $report['timing_method']='Post-actor wall time at 60 FPS cap with captures disabled. Each arrival includes the transition handoff frame and the next three seconds. p95 uses nearest rank.'
    }
    $json=$report|ConvertTo-Json -Depth 7
    [IO.File]::WriteAllText((Join-Path $runDirectory 'Report.json'),$json)
    [IO.File]::WriteAllText((Join-Path $projectRoot ('Saved\VoyagerCosmos'+$variant+'Report.json')),$json)
}
if($failure){throw $failure}
Write-Host "Voyager cosmos audit PASSED: $runDirectory"
