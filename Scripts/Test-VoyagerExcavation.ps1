<# Runs the already built excavation audit (D-048 option A). Step S0 measures runtime mesh
   install, async collision cooking, collision flips, showing and disposal on the real world actor
   before any excavation budget is fixed. Uses Voyager-Automation-Excavation; normal expedition
   saves are never touched. #>
[CmdletBinding()]
param([switch]$Render,[switch]$Packaged,[switch]$Uncapped,[ValidateRange(150,400)][int]$TimeoutSeconds=300)
$ErrorActionPreference='Stop'
$projectRoot=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
# The 60 FPS cap sleeps each frame out to 16.7 ms, which hides any cook-finish or show spike
# shorter than the idle slack. -Uncapped removes the cap and vsync so frame deltas are work.
$variant=$(if($Packaged){'Packaged'}else{'Editor'})+'Solo'+$(if($Render){'Rendered'}else{'Headless'})+$(if($Uncapped){'Uncapped'}else{''})
$runId=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)
$directory=Join-Path $projectRoot ('Saved\VoyagerExcavationAudit\'+$variant+'-'+$runId)
[IO.Directory]::CreateDirectory($directory)|Out-Null
$logPath=Join-Path $directory 'Host.log'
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
$map='/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode'
$arguments=@(('"'+(Join-Path $projectRoot 'Riftbound.uproject')+'"'),$map,'-game','-nosound','-unattended','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI',
    '-VoyagerExcavationAudit',$(if($Uncapped){'-ExecCmds="t.MaxFPS 0, r.VSync 0"'}else{'-ExecCmds="t.MaxFPS 60"'}),('-abslog="'+$logPath+'"'),('-VoyagerExcavationOutput="'+$directory+'"'))
if($Packaged){$arguments=$arguments[1..($arguments.Length-1)]}
if($Render){$arguments+=@('-windowed','-ResX=1280','-ResY=720')}else{$arguments+='-NullRHI'}
$before=@(Save-Hashes);$after=@();$process=$null;$failure=$null;$log=''
$checks=[ordered]@{};$clock=[Diagnostics.Stopwatch]::StartNew()
$errorsPattern='VOYAGER EXCAVATION AUDIT FAIL\b|Fatal error\b|LowLevelFatalError|Assertion failed\b|Ensure condition failed|Gamethread hitch waiting for resource cleanup|overwrite took'
try{
    if(-not(Test-Path -LiteralPath $executable -PathType Leaf)){throw "Missing executable: $executable"}
    $process=Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru
    Write-Host "Excavation audit PID $($process.Id); evidence $directory"
    while($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds){
        $log=Read-Shared $logPath;if($log -match $errorsPattern){throw 'Excavation audit or engine reported an error.'}
        if($process.HasExited){break};Start-Sleep -Milliseconds 500
    }
    if(-not $process.HasExited){throw 'Excavation audit timed out.'}
    if($process.ExitCode -ne 0){throw "Game exited with code $($process.ExitCode)."}
}catch{$failure=$_.Exception.Message}finally{
    if($process -and -not $process.HasExited){Stop-Process -InputObject $process -Force;$process.WaitForExit(10000)|Out-Null}
    $clock.Stop();$log=Read-Shared $logPath
    foreach($name in @('EXCAVATION_PROBE_READY','EXCAVATION_PROBE_ALL_COOKS_READY')){$checks[$name]=$log -match ("VOYAGER EXCAVATION AUDIT PASS $name\b")}
    $checks['TERRAIN_INSTALL_COST_REPORTED']=$log -match 'VOYAGER TERRAIN COST installs='
    $probePath=Join-Path $directory 'VoyagerExcavationProbe.json'
    $checks['PROBE_REPORT_WRITTEN']=Test-Path -LiteralPath $probePath -PathType Leaf
    $checks['COMPLETE']=$log -match 'VOYAGER EXCAVATION AUDIT COMPLETE PASS';$checks['NO_ENGINE_ERRORS']=$log -notmatch $errorsPattern
    $after=@(Save-Hashes);$preserved=$before.Count -eq $after.Count
    for($i=0;$i -lt $before.Count;$i++){if($before[$i].exists -ne $after[$i].exists -or $before[$i].sha256 -ne $after[$i].sha256){$preserved=$false}}
    $checks['NORMAL_SAVES_UNCHANGED']=$preserved
    if(-not $failure -and @($checks.Values|Where-Object{-not $_}).Count){$failure='Required checks failed: '+(($checks.Keys|Where-Object{-not $checks[$_]}) -join ', ')}
    $probe=$null;if($checks['PROBE_REPORT_WRITTEN']){$probe=Get-Content -LiteralPath $probePath -Raw|ConvertFrom-Json}
    $report=[ordered]@{status=$(if($failure){'failed'}else{'passed'});variant=$variant;elapsed_seconds=[Math]::Round($clock.Elapsed.TotalSeconds,3);
        failure=$failure;checks=$checks;log=$logPath;normal_saves_before=$before;normal_saves_after=$after;probe=$probe;
        terrain_costs=@([regex]::Matches($log,'VOYAGER TERRAIN COST[^\r\n]*')|Select-Object -First 40|ForEach-Object{$_.Value});
        evidence=@([regex]::Matches($log,'VOYAGER EXCAVATION (AUDIT|PROBE)[^\r\n]*')|ForEach-Object{$_.Value});
        coverage='S0 measurement only: runtime mesh components with inert async collision installed on the real world actor for 2k-16k triangle heightfields, a tunnel bore and an eight-component burst; cook latency, cook-finish frame time, collision flips with and without overlap events, show-frame time and disposal; plus the existing terrain patch install and visibility costs. No gameplay change.'}
    $json=$report|ConvertTo-Json -Depth 8;[IO.File]::WriteAllText((Join-Path $directory 'Report.json'),$json)
    [IO.File]::WriteAllText((Join-Path $projectRoot ('Saved\VoyagerExcavation'+$variant+'Report.json')),$json)
}
Write-Host "Excavation audit evidence: $directory";if($failure){throw $failure}
Write-Host 'Excavation audit passed; normal expedition saves are unchanged.'
