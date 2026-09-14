<# Runs the already built explorer gear audit: jetpack, sidearm and ship blasters, and sustained
   fire at one building. Uses Voyager-Automation-Gear; normal expedition saves are never touched. #>
[CmdletBinding()]
param([switch]$Render,[switch]$Packaged,[switch]$Network,[ValidateRange(150,400)][int]$TimeoutSeconds=260)
$ErrorActionPreference='Stop'
$projectRoot=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$variant=$(if($Packaged){'Packaged'}else{'Editor'})+$(if($Network){'Network'}else{'Solo'})+$(if($Render){'Rendered'}else{'Headless'})
$runId=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)
$directory=Join-Path $projectRoot ('Saved\VoyagerGearAudit\'+$variant+'-'+$runId)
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
$common=@('-game','-nosound','-unattended','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerGearAudit','-VoyagerCityVisit','-ExecCmds="t.MaxFPS 60"')
$arguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),$map)+$common+@('-port=7798',('-abslog="'+$logPath+'"'),('-VoyagerGearOutput="'+$directory+'"'))
if($Packaged){$arguments=$arguments[1..($arguments.Length-1)]}
if($Render){$arguments+=@('-windowed','-ResX=1280','-ResY=720','-VoyagerGearCapture')}else{$arguments+='-NullRHI'}
$before=@(Save-Hashes);$after=@();$hostProcess=$null;$peer=$null;$failure=$null;$log='';$peerText=''
$checks=[ordered]@{};$captures=@();$started=[DateTime]::UtcNow;$clock=[Diagnostics.Stopwatch]::StartNew()
$errorsPattern='VOYAGER GEAR AUDIT FAIL\b|Fatal error\b|LowLevelFatalError|Assertion failed\b|Ensure condition failed|Failed to compile Material|Gamethread hitch waiting for resource cleanup|overwrite took'
try{
    if(-not(Test-Path -LiteralPath $executable -PathType Leaf)){throw "Missing executable: $executable"}
    $hostProcess=Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
    Write-Host "Gear audit PID $($hostProcess.Id); evidence $directory"
    while($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds){
        $log=Read-Shared $logPath;if($log -match $errorsPattern){throw 'Gear audit or engine reported an error.'}
        if($Network -and -not $peer -and $log -match 'VOYAGER READY'){
            $peerArguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),'127.0.0.1:7798')+$common+@('-NullRHI',('-abslog="'+$peerLog+'"'))
            if($Packaged){$peerArguments=$peerArguments[1..($peerArguments.Length-1)]}
            $peer=Start-Process -FilePath $executable -ArgumentList $peerArguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
        }
        if($peer){$peerText=Read-Shared $peerLog;if($peerText -match $errorsPattern){throw 'Network gear peer reported an error.'}}
        if($hostProcess.HasExited){break};Start-Sleep -Milliseconds 500
    }
    if(-not $hostProcess.HasExited){throw 'Gear audit timed out.'}
    if($hostProcess.ExitCode -ne 0){throw "Game exited with code $($hostProcess.ExitCode)."}
    if($peer){$peer.WaitForExit(20000)|Out-Null}
}catch{$failure=$_.Exception.Message}finally{
    foreach($process in @($hostProcess,$peer)){
        if($process -and -not $process.HasExited){Stop-Process -InputObject $process -Force;$process.WaitForExit(10000)|Out-Null}
    }
    $clock.Stop();$log=Read-Shared $logPath;$peerText=Read-Shared $peerLog
    $required=@('GEAR_READY','JETPACK_THRUST_LIFTS_THE_EXPLORER','JETPACK_BURNS_FUEL','JETPACK_RELEASE_RETURNS_TO_GROUND',
        'JETPACK_FUEL_RECHARGES_ON_THE_GROUND','EMPTY_JETPACK_ONLY_JUMPS','SIDEARM_BLASTER_LAUNCHES_A_BOLT','SIDEARM_BLAST_COSTS_ENERGY_CELLS',
        'SIDEARM_BLASTER_COOLDOWN_ENFORCED','SIDEARM_BOLT_BLASTS_A_REAL_BUILDING','BLAST_THROWS_CHUNKS','SHIP_BLASTER_REQUIRES_FLIGHT',
        'SHIP_BLASTER_LAUNCHES_A_HEAVY_BOLT','SHIP_BOLT_BLASTS_A_REAL_BUILDING','SUSTAINED_FIRE_NEVER_STOPS_AFFECTING_A_BUILDING',
        'FULL_OPENING_RECORD_STILL_TAKES_HITS','FALLEN_BUILDING_FOUNDATION_STAYS_DESTRUCTIBLE','SUSTAINED_FIRE_EACH_HIT_WITHIN_FRAME_HEADROOM',
        'DEFERRED_REBUILDS_DRAIN')
    if($Network){$required+='SERVER_SIMULATES_REMOTE_JETPACK'}
    foreach($name in $required){$checks[$name]=$log -match ("VOYAGER GEAR AUDIT PASS $name\b")}
    $checks['COMPLETE']=$log -match 'VOYAGER GEAR AUDIT COMPLETE PASS';$checks['NO_ENGINE_ERRORS']=$log -notmatch $errorsPattern
    if($Network){
        foreach($name in @('REMOTE_JETPACK_LIFTS_THE_EXPLORER','REMOTE_JETPACK_FUEL_MATCHES_ITS_THRUST','REMOTE_JETPACK_RETURNS_TO_GROUND','REMOTE_JETPACK_TAKES_THE_AUTHORITY_FUEL','REMOTE_BLASTER_BOLT_REPLICATES','REMOTE_BLASTER_DAMAGE_REPLICATES')){
            $checks[$name]=$peerText -match ("VOYAGER GEAR AUDIT PASS $name\b")
        }
        $checks['PEER_COMPLETE']=$peerText -match 'VOYAGER GEAR AUDIT CLIENT COMPLETE PASS';$checks['PEER_NO_ENGINE_ERRORS']=$peerText -notmatch $errorsPattern
    }
    $after=@(Save-Hashes);$preserved=$before.Count -eq $after.Count
    for($i=0;$i -lt $before.Count;$i++){if($before[$i].exists -ne $after[$i].exists -or $before[$i].sha256 -ne $after[$i].sha256){$preserved=$false}}
    $checks['NORMAL_SAVES_UNCHANGED']=$preserved
    if($Render){
        Add-Type -AssemblyName System.Drawing
        foreach($name in @('Jetpack','SidearmBlast','ShipBlast')){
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
        coverage='Jetpack thrust, fuel burn, landing, ground recharge and empty-tank jump through the real movement component; sidearm blaster RPC with energy cost and cooldown; ship blaster refused while landed and fired in flight; both bolts detonating on real buildings with chunks; several hundred traced hits on one building with none refused, a saturated opening record and a destructible fallen foundation. Network mode adds a predicted remote jetpack observed by the server and replicated bolts and damage. Screenshots require visual inspection.'}
    $json=$report|ConvertTo-Json -Depth 8;[IO.File]::WriteAllText((Join-Path $directory 'Report.json'),$json)
    [IO.File]::WriteAllText((Join-Path $projectRoot ('Saved\VoyagerGear'+$variant+'Report.json')),$json)
}
Write-Host "Gear audit evidence: $directory";if($failure){throw $failure}
Write-Host 'Gear audit passed; normal expedition saves are unchanged.'
