<# Runs the already built excavation audit (D-048 option A). By default (S3) it drives the record
   subsystem directly: cell addressing, invalid cuts, air bursts, the depth limit, a cell filled
   by 1,000 craters that merge without restoring rock, the protected pole, sites and city planet,
   VEX1 save and restore, corrupt and legacy archives, the disk write under the current schema and the save
   debounce. -Network adds a late-joining peer that must receive the same cells. -Probe runs the
   S0 runtime-mesh measurement instead. Uses Voyager-Automation-Excavation; normal expedition
   saves are never touched. #>
[CmdletBinding()]
param([ValidateRange(0,4)][int]$Planet=0,[switch]$Render,[switch]$Packaged,[switch]$Network,[switch]$Probe,[switch]$Uncapped,[switch]$Trace,[ValidateRange(150,600)][int]$TimeoutSeconds=420)
$ErrorActionPreference='Stop'
$projectRoot=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
# The 60 FPS cap sleeps each frame out to 16.7 ms, which hides any cook-finish or show spike
# shorter than the idle slack. -Uncapped removes the cap and vsync so frame deltas are work.
$variant=$(if($Packaged){'Packaged'}else{'Editor'})+$(if($Network){'Network'}else{'Solo'})+$(if($Render){'Rendered'}else{'Headless'})+$(if($Uncapped){'Uncapped'}else{''})+$(if($Probe){'Probe'}else{''})
$runId=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)
$directory=Join-Path $projectRoot ('Saved\VoyagerExcavationAudit\'+$variant+'-'+$runId)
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
$common=@('-game','-nosound','-unattended','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerExcavationAudit',"-VoyagerExcavationPlanet=$Planet",
    $(if($Uncapped){'-ExecCmds="t.MaxFPS 0, r.VSync 0"'}else{'-ExecCmds="t.MaxFPS 60"'}))
if($Probe){$common+='-VoyagerExcavationProbe'}
$arguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),$map)+$common+@('-port=7801',('-abslog="'+$logPath+'"'),('-VoyagerExcavationOutput="'+$directory+'"'))
if($Packaged){$arguments=$arguments[1..($arguments.Length-1)]}
if($Render){$arguments+=@('-windowed','-ResX=1280','-ResY=720','-VoyagerExcavationCapture')}else{$arguments+='-NullRHI'}
# S8: an Unreal Insights capture of the whole run (cpu, frame and bookmark channels) beside the report.
if($Trace){$arguments+=@('-trace=cpu,frame,bookmark',('-tracefile="'+(Join-Path $directory 'Excavation.utrace')+'"'),'-statnamedevents')}
$before=@(Save-Hashes);$after=@();$hostProcess=$null;$peer=$null;$failure=$null;$log='';$peerText=''
$checks=[ordered]@{};$clock=[Diagnostics.Stopwatch]::StartNew()
$errorsPattern='VOYAGER EXCAVATION AUDIT FAIL\b|Fatal error\b|LowLevelFatalError|Assertion failed\b|Ensure condition failed|Gamethread hitch waiting for resource cleanup|overwrite took|VOYAGER EXCAVATION QUEUE FULL|VOYAGER EXCAVATION RECORD CORRUPT|VOYAGER EXCAVATION SET CELL REJECTED'
try{
    if(-not(Test-Path -LiteralPath $executable -PathType Leaf)){throw "Missing executable: $executable"}
    $hostProcess=Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
    Write-Host "Excavation audit PID $($hostProcess.Id); evidence $directory"
    while($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds){
        $log=Read-Shared $logPath;if($log -match $errorsPattern){throw 'Excavation audit or engine reported an error.'}
        # The peer joins late, after the host has filled a cell, so dormant cells must reach it.
        if($Network -and -not $peer -and $log -match 'VOYAGER EXCAVATION AUDIT PASS FULL_CELL_REFUSALS_ZERO'){
            $peerArguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),'127.0.0.1:7801')+$common+@('-NullRHI',('-abslog="'+$peerLog+'"'))
            if($Packaged){$peerArguments=$peerArguments[1..($peerArguments.Length-1)]}
            $peer=Start-Process -FilePath $executable -ArgumentList $peerArguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
        }
        if($peer){$peerText=Read-Shared $peerLog;if($peerText -match $errorsPattern){throw 'Network excavation peer reported an error.'}}
        if($hostProcess.HasExited){break};Start-Sleep -Milliseconds 500
    }
    if(-not $hostProcess.HasExited){throw 'Excavation audit timed out.'}
    if($hostProcess.ExitCode -ne 0){throw "Game exited with code $($hostProcess.ExitCode)."}
}catch{$failure=$_.Exception.Message}finally{
    foreach($process in @($hostProcess,$peer)){
        if($process -and -not $process.HasExited){Stop-Process -InputObject $process -Force;$process.WaitForExit(10000)|Out-Null}
    }
    $clock.Stop();$log=Read-Shared $logPath;$peerText=Read-Shared $peerLog
    if($Probe){
        foreach($name in @('EXCAVATION_PROBE_READY','EXCAVATION_PROBE_ALL_COOKS_READY')){$checks[$name]=$log -match ("VOYAGER EXCAVATION AUDIT PASS $name\b")}
        $checks['TERRAIN_INSTALL_COST_REPORTED']=$log -match 'VOYAGER TERRAIN COST installs='
        $checks['PROBE_REPORT_WRITTEN']=Test-Path -LiteralPath (Join-Path $directory 'VoyagerExcavationProbe.json') -PathType Leaf
    }else{
        $required=@('EXCAVATION_FIXTURE_READY','CORE_CELL_MATCHES_HOST_FACEUV','INVALID_CUTS_REJECTED_WITHOUT_MUTATION','AIR_BURST_LEAVES_NO_CUT',
            'DEPTH_LIMIT_REFUSES_WITH_NOTICE','FULL_CELL_MERGES_NEVER_RESTORE','FULL_CELL_REFUSALS_ZERO','CUT_WITHIN_BUDGET',
            'PROTECTED_POLE_REFUSES_SURFACE_CUT','PROTECTED_SITE_REFUSES_SURFACE_CUT_KEEPS_BUILDING_DAMAGE','PROTECTED_SITE_ALLOWS_DEEP_TUNNEL',
            'CITY_PLANET_REFUSES_CUT','MERGE_NEVER_ENTERS_PROTECTED_VOLUME','RESTORE_HASH_EQUALS_SAVED_HASH','TERRAIN_SIGNATURE_MATCHES',
            'OTHER_SYSTEM_ARCHIVES_PASS_THROUGH','CORRUPT_ARCHIVE_PRESERVED_NOT_LOADED','LEGACY_SCHEMA_6_LOADS_EMPTY','WRITTEN_TO_DISK_CURRENT_SCHEMA_VEX1',
            'TEARDOWN_SAVE_KEEPS_EXCAVATION','SAVE_DEBOUNCED_5S','FORCED_CHAIN_SHOWS_ONLY_WHEN_COOKED','FORCED_INSTALL_WITHIN_BUDGET',
            'FORCED_COLUMNS_VISIBLE_AT_L17','FORCED_RELEASE_RETIRES_CHAIN',
            'CRATER_PRESENTED_AFTER_COOK','PRESENTED_EVENT_MATCHES_PLANET','COOK_READINESS_GATES_COMMIT','NO_LID_AFTER_COMMIT','UNEDITED_VOXEL_SURFACE_MATCHES_ANALYTIC','SKIRTS_BURIED',
            'SEAM_WATERTIGHT','NO_COLLISION_GAP_DURING_SWAP','COLUMN_RETIRE_RESTORES_LID_SAME_FRAME','PARTIAL_PRESENTATION_IS_SEALED','SPLIT_COMMIT_IS_SEALED',
            'CONTINUOUS_DIG_NEVER_STARVES','NO_STALE_VOXEL_CHUNKS','VOXEL_APPLY_WITHIN_BUDGET','CHUNK_MEMORY_WITHIN_CAP',
            'PLAYER_WALKS_30M_TUNNEL_NO_RESCUE','SHAFT_DESCENT_TO_100M','DEPTH_HUD_READOUT','UNDERGROUND_ENCLOSURE_DARKENS','INTEREST_GATES_HOLD_AT_50M_DEPTH',
            'RESCUE_ONLY_WHEN_EMBEDDED','BOLT_FROM_INSIDE_ROCK_DETONATES_AT_WALL','POLICE_GROUND_FOLLOWS_CRATER_FLOOR','ANIMAL_STOPS_AT_RIM','DRONE_NEVER_SPAWNS_IN_ROCK',
            'LANDING_REFUSED_OVER_EXCAVATION','VEGETATION_OVER_CRATER_REMOVED','DEBRIS_FALLS_INTO_CRATER',
            'EDIT_REBUILDS_NO_VEGETATION_CELL','SCATTER_BEYOND_CUT_STANDS','NOTHING_STANDS_IN_FRESH_CUT',
            'SIDEARM_BOLT_DIGS_CRATER','SHIP_BOLT_DIGS_CRATER','ARMED_CHARGE_CAP','CHARGE_ON_TERRAIN_DIGS_CRATER','PULSE_AND_LASER_NEVER_CUT',
            'DIG_TOOL_BORES_WALKABLE_TUNNEL','BURST_OF_TEN_CHARGES_DRAINS','SYNC_BANDWIDTH_REPORTED')
        foreach($name in $required){$checks[$name]=$log -match ("VOYAGER EXCAVATION AUDIT PASS $name\b")}
        $checks['RESTORE_LOGGED']=$log -match 'VOYAGER EXCAVATION RESTORE schema='
        $checks['NO_FORCED_BUDGET_EXHAUSTED']=$log -notmatch 'VOYAGER EXCAVATION FORCED_BUDGET_EXHAUSTED'
        $checks['NO_COOK_FAILURES']=$log -notmatch 'VOYAGER EXCAVATION COOK FAILED'
        $checks['NO_HOLD_RELEASED_BY_TIMEOUT']=$log -notmatch 'VOYAGER EXCAVATION HOLD RELEASED'
        $observed=[ordered]@{};foreach($name in @('EXIT_REFUSED_OVER_CRATER','CRYSTAL_BESIDE_DIG_STAYS','CRYSTAL_UNDERMINED_SETTLES_NO_REWARD')){$observed[$name]=$log -match ("VOYAGER EXCAVATION AUDIT PASS $name\b")}
        $checks['PRESENTER_COST_REPORTED']=$log -match 'VOYAGER EXCAVATION COST presenter_frames='
        $checks['SAVE_CARRIES_EXCAVATION_BYTES']=$log -match 'VOYAGER SAVE SERIALIZE [^\r\n]*excavation_bytes=[1-9]'
        if($Network){
            foreach($name in @('REMOTE_EXCAVATION_AUTHORITY_GUARD','REMOTE_CELLS_ARRIVE')){$checks[$name]=$peerText -match ("VOYAGER EXCAVATION AUDIT PASS $name\b")}
            $checks['LATE_JOIN_RECEIVES_DORMANT_CELLS']=$checks['REMOTE_CELLS_ARRIVE']
            # Cells replicate within relevancy of the peer's pawn: every cell the host names as
            # within reach must be held by the peer with the same digest (its latest report wins).
            $expected=@{};foreach($m in [regex]::Matches($log,'VOYAGER EXCAVATION AUDIT HOST EXPECT key=(\d+) digest=([0-9a-f]{16})')){$expected[$m.Groups[1].Value]=$m.Groups[2].Value}
            $held=@{};foreach($m in [regex]::Matches($peerText,'VOYAGER EXCAVATION AUDIT CLIENT CELL key=(\d+) digest=([0-9a-f]{16})')){$held[$m.Groups[1].Value]=$m.Groups[2].Value}
            $matched=$expected.Count -gt 0
            foreach($key in $expected.Keys){if(-not $held.ContainsKey($key) -or $held[$key] -ne $expected[$key]){$matched=$false}}
            $checks['REMOTE_CELLS_MATCH_SERVER_DIGESTS']=[bool]$matched
            $peerDigests=[regex]::Matches($peerText,'VOYAGER EXCAVATION AUDIT CLIENT DIGEST [^\r\n]*digest=([0-9a-f]{16}) rejected=(\d+)')
            $lastPeer=$(if($peerDigests.Count -gt 0){$peerDigests[$peerDigests.Count-1]}else{$null})
            $checks['REMOTE_NO_REJECTED_CELLS']=[bool]($lastPeer -and $lastPeer.Groups[2].Value -eq '0')
            $checks['PEER_COMPLETE']=[bool]$lastPeer;$checks['PEER_NO_ENGINE_ERRORS']=$peerText -notmatch $errorsPattern
            $checks['REMOTE_CRATER_PRESENTED_WITHIN_2S']=$peerText -match 'VOYAGER EXCAVATION AUDIT PASS REMOTE_CRATER_PRESENTED_WITHIN_2S\b'
            $checks['REMOTE_HOLD_RELEASES']=$peerText -match 'VOYAGER EXCAVATION AUDIT PASS REMOTE_HOLD_RELEASES\b'
            $checks['REMOTE_VEGETATION_INVALIDATED']=$peerText -match 'VOYAGER EXCAVATION AUDIT PASS REMOTE_VEGETATION_INVALIDATED\b'
            $checks['REMOTE_EDITS_REBUILD_NO_CELL']=$peerText -match 'VOYAGER EXCAVATION AUDIT PASS REMOTE_EDITS_REBUILD_NO_CELL\b'
            $checks['PEER_NO_HOLD_TIMEOUT']=$peerText -notmatch 'VOYAGER EXCAVATION HOLD RELEASED'
            # Both peers trace the same 25 points over the crater; every depth must agree within 2 cm.
            $hostGrid=[regex]::Match($log,'VOYAGER EXCAVATION AUDIT HOST CRATER GRID [^\r\n]*depths=([-0-9.,]+)')
            $peerGrid=[regex]::Match($peerText,'VOYAGER EXCAVATION AUDIT CLIENT CRATER GRID [^\r\n]*depths=([-0-9.,]+)')
            $gridMatch=$hostGrid.Success -and $peerGrid.Success
            if($gridMatch){
                $a=$hostGrid.Groups[1].Value -split ',';$b=$peerGrid.Groups[1].Value -split ','
                if($a.Count -ne 25 -or $b.Count -ne 25){$gridMatch=$false}
                else{for($i=0;$i -lt 25;$i++){if([double]$a[$i] -lt 0 -or [double]$b[$i] -lt 0 -or [Math]::Abs([double]$a[$i]-[double]$b[$i]) -gt 2.0){$gridMatch=$false}}}
            }
            $checks['REMOTE_CRATER_COLLISION_MATCHES']=[bool]$gridMatch
        }
    }
    $captures=@()
    if($Render -and -not $Probe){
        Add-Type -AssemblyName System.Drawing
        $luminance=@{}
        foreach($name in @('Surface','Crater','TunnelInterior','TunnelInteriorNoLamp','SeamCloseup','ShaftFromAbove')){
            $path=Join-Path $directory ($name+'.png');$valid=Test-Path -LiteralPath $path -PathType Leaf
            $width=0;$height=0;$hash=$null;$mean=$null
            if($valid){
                $info=Get-Item -LiteralPath $path;$bitmap=[Drawing.Bitmap]::new($path)
                try{
                    $width=$bitmap.Width;$height=$bitmap.Height;$sum=0.0;$count=0
                    for($y=0;$y -lt $height;$y+=8){for($x=0;$x -lt $width;$x+=8){$c=$bitmap.GetPixel($x,$y);$sum+=(0.2126*$c.R+0.7152*$c.G+0.0722*$c.B);$count++}}
                    if($count){$mean=[Math]::Round($sum/$count,2)}
                }finally{$bitmap.Dispose()}
                $hash=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
                $valid=$width -eq 1280 -and $height -eq 720 -and $info.Length -gt 10000
            }
            $luminance[$name]=$mean
            $checks["CAPTURE_$name"]=[bool]$valid;$captures+=[pscustomobject]@{name=$name;path=$path;width=$width;height=$height;sha256=$hash;mean_luminance=$mean;passed=[bool]$valid}
        }
        # The tunnel interior, lit by the skylight alone, must read darker than 35% of the surface view.
        $checks['UNDERGROUND_TUNNEL_LUMINANCE_UNDER_35_PERCENT']=[bool]($luminance['Surface'] -and $luminance['TunnelInteriorNoLamp'] -and $luminance['TunnelInteriorNoLamp'] -lt 0.35*$luminance['Surface'])
        foreach($name in @('HEADLAMP_ON_WHEN_ENCLOSED','OCEAN_HIDDEN_UNDERGROUND','UNDERGROUND_SKYLIGHT_FADES')){$checks[$name]=$log -match ("VOYAGER EXCAVATION AUDIT PASS $name\b")}
    }
    $checks['COMPLETE']=$log -match 'VOYAGER EXCAVATION AUDIT COMPLETE PASS';$checks['NO_ENGINE_ERRORS']=$log -notmatch $errorsPattern
    $after=@(Save-Hashes);$preserved=$before.Count -eq $after.Count
    for($i=0;$i -lt $before.Count;$i++){if($before[$i].exists -ne $after[$i].exists -or $before[$i].sha256 -ne $after[$i].sha256){$preserved=$false}}
    $checks['NORMAL_SAVES_UNCHANGED']=$preserved
    if(-not $failure -and @($checks.Values|Where-Object{-not $_}).Count){$failure='Required checks failed: '+(($checks.Keys|Where-Object{-not $checks[$_]}) -join ', ')}
    $probeReport=$null;$probePath=Join-Path $directory 'VoyagerExcavationProbe.json'
    if($Probe -and (Test-Path -LiteralPath $probePath -PathType Leaf)){$probeReport=Get-Content -LiteralPath $probePath -Raw|ConvertFrom-Json}
    $report=[ordered]@{status=$(if($failure){'failed'}else{'passed'});variant=$variant;elapsed_seconds=[Math]::Round($clock.Elapsed.TotalSeconds,3);
        failure=$failure;checks=$checks;observed=$(if($Probe){$null}else{$observed});log=$logPath;peer_log=$peerLog;normal_saves_before=$before;normal_saves_after=$after;probe=$probeReport;screenshots=$captures;trace=$(if($Trace){Join-Path $directory 'Excavation.utrace'}else{$null});
        terrain_costs=@([regex]::Matches($log,'VOYAGER TERRAIN COST[^\r\n]*')|Select-Object -First 40|ForEach-Object{$_.Value});
        evidence=@([regex]::Matches($log,'VOYAGER EXCAVATION (AUDIT|PROBE|SYNC|RESTORE|SYSTEM|COST|COMMIT)[^\r\n]*')|ForEach-Object{$_.Value});
        peer_evidence=@([regex]::Matches($peerText,'VOYAGER EXCAVATION (AUDIT|REMOTE)[^\r\n]*')|ForEach-Object{$_.Value});
        coverage=$(if($Probe){'S0 measurement only: runtime mesh components with inert async collision installed on the real world actor for 2k-16k triangle heightfields, a tunnel bore and an eight-component burst; cook latency, cook-finish frame time, collision flips with and without overlap events, show-frame time and disposal; plus the existing terrain patch install and visibility costs. No gameplay change.'}
            else{'S3 records: the pure cell of 10,000 directions matches the host face and gnomonic index; invalid cuts change nothing; an air burst and a cut below the depth limit leave no record; 1,000 craters in one cell apply within the 1 ms budget, merge when full and never restore a carved point; the pole, a site slab and the city planet refuse surface cuts while a tunnel under the slab is allowed; no merged cover enters a protected volume; VEX1 archives round-trip with equal digests and terrain signature, other systems pass through untouched, a corrupt archive is preserved but not loaded and disables digging, a legacy save loads empty; the disk save carries the current schema and restores the same digest; saves are debounced to 5 s; a forced 3x3 block of level-17 columns 600 m away installs its chains with asynchronous cooking, is shown only when cooked, stays at level 17 and retires when released. Network: a late-joining peer refuses cuts, receives the dormant cells and reports the host digest with no rejected cell. Not covered here: the live system switch (travel audits, S8), relevancy return (S5, with the presenter).'})}
    $json=$report|ConvertTo-Json -Depth 8;[IO.File]::WriteAllText((Join-Path $directory 'Report.json'),$json)
    [IO.File]::WriteAllText((Join-Path $projectRoot ('Saved\VoyagerExcavation'+$variant+'Report.json')),$json)
}
Write-Host "Excavation audit evidence: $directory";if($failure){throw $failure}
Write-Host 'Excavation audit passed; normal expedition saves are unchanged.'
