<#
.SYNOPSIS
    Runs isolated production landing regressions or five rendered reference scenes and a continuous flight profile.
.DESCRIPTION
    Safety uses real possession, flight velocity, obstacle queries and save/load.
    Benchmark settles 8 s (45 s on capital streets for crowd fill), then samples 10 s at 1080p/60 cap.
    FlightProfile records boosted ascent, descent and four seconds near ground.
    Transfer adds a cruise to another planet. MaxFlightFrameMs gates each leg.
    Normal expedition saves are hashed before and after. Only owned processes stop.
#>
[CmdletBinding()]
param(
    [switch]$Packaged,
    [switch]$Benchmark,
    [switch]$FlightProfile,
    [switch]$Transfer,
    [ValidateRange(1,1000)][double]$MaxFlightFrameMs=50,
    [switch]$HomeBase,
    [switch]$TrafficStress,
    [ValidateRange(0,2)][int]$Quality=2,
    [int[]]$Seeds = @(1,42,9001),
    [ValidateRange(90,300)][int]$TimeoutSeconds = 180
)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
if($Transfer){$FlightProfile=$true}
if($FlightProfile){$Benchmark=$true}
$kind=if($FlightProfile){'Flight'}elseif($Benchmark){'Benchmark'}else{'Safety'}
$variant=if($Packaged){'Packaged'}else{'Editor'}
$stamp=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)
$folder=Join-Path $root "Saved\VoyagerProduction\$kind-$variant-$stamp"
[IO.Directory]::CreateDirectory($folder)|Out-Null
$exe='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
if($Benchmark){$exe=$exe.Replace('UnrealEditor-Cmd.exe','UnrealEditor.exe')}
if($Packaged){$exe=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'}
function SaveHashes {
    foreach($relative in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')) {
        $path=Join-Path $root $relative
        [pscustomobject]@{path=$relative;sha256=$(if(Test-Path -LiteralPath $path){(Get-FileHash -LiteralPath $path).Hash}else{'absent'})}
    }
}
function ReadLog([string]$path) {
    if(!(Test-Path -LiteralPath $path)){return ''}
    $stream=[IO.File]::Open($path,'Open','Read',([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
    $reader=[IO.StreamReader]::new($stream)
    try{return $reader.ReadToEnd()}finally{$reader.Dispose()}
}
$before=@(SaveHashes);$failure=$null;$runs=@();$owned=$null
if($Benchmark -and !$PSBoundParameters.ContainsKey('Seeds')){$Seeds=@(42)}
if($HomeBase){$Seeds=@(700001)}
if($TrafficStress -and (!$HomeBase -or !$Benchmark)){throw 'TrafficStress requires Benchmark and HomeBase.'}
try {
    foreach($seed in $Seeds) {
        if($seed -lt 1){throw 'Seeds must be positive.'}
        $sceneFolder=Join-Path $folder "Seed-$seed";[IO.Directory]::CreateDirectory($sceneFolder)|Out-Null
        $log=Join-Path $sceneFolder 'Game.log'
        $arguments=@(('"'+(Join-Path $root 'Riftbound.uproject')+'"'),'/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode',
            '-game','-nosound','-unattended','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerNatureVisit',
            "-VoyagerAuditSeed=$seed",('-abslog="'+$log+'"'),'-ExecCmds="t.MaxFPS 60"')
        if($Packaged){$arguments=$arguments[1..($arguments.Length-1)]}
        if($Transfer){$arguments+='-VoyagerTransfer'}
        if($FlightProfile){$arguments+='-VoyagerFlightProfile'}
        if($HomeBase){$arguments+='-VoyagerHomeBase'}
        if($TrafficStress){$arguments+='-VoyagerTrafficStress'}
        if($Benchmark){$arguments+=@('-VoyagerBenchmark',"-VoyagerQuality=$Quality",'-windowed','-ResX=1920','-ResY=1080',('-VoyagerBenchmarkOutput="'+$sceneFolder+'"'))}
        else{$arguments+=@('-VoyagerSafetyAudit','-NullRHI')}
        $owned=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru
        Write-Host "$kind $variant seed=$seed PID=$($owned.Id): $sceneFolder"
        $timer=[Diagnostics.Stopwatch]::StartNew()
        $errors='VOYAGER SAFETY FAIL|Fatal error|LowLevelFatalError|Assertion failed|Ensure condition failed|Failed to compile Material|Failed to compile global shader|missing usage flag InstancedStaticMeshes'
        while(!$owned.HasExited -and $timer.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
            if((ReadLog $log) -match $errors){throw "Engine/audit failure: $log"}
            Start-Sleep -Milliseconds 450
        }
        if(!$owned.HasExited){throw "Timed out: $log"}
        $text=ReadLog $log
        if($owned.ExitCode -ne 0 -or $text -match $errors){throw "Game failed: $log"}
        if($FlightProfile) {
            if($text -notmatch 'VOYAGER FLIGHT COMPLETE saved=1'){throw "Flight incomplete: $log"}
            if($text -notmatch "VOYAGER FLIGHT DISPLAY width=1920 height=1080 quality=$Quality"){throw "Unexpected flight resolution or quality: $log"}
            $frames=Import-Csv -LiteralPath (Join-Path $sceneFolder 'Flight.csv')
            $phases=if($Transfer){1,5,2,3}else{1,2,3}
            $worst=0
            foreach($phase in $phases){
                $leg=@($frames | Where-Object { $_.phase -eq $phase })
                $times=@($leg | ForEach-Object { [double]$_.wall_ms } | Sort-Object)
                if($times.Count -lt 100){throw "Missing flight samples for phase $phase"}
                $first=[double]$leg[0].altitude_m
                $last=[double]$leg[-1].altitude_m
                if(($phase -eq 1 -and ($first -gt 15 -or $last -lt 90000)) -or
                   ($phase -eq 2 -and ($first -lt 85000 -or $last -gt 5)) -or
                   ($phase -eq 3 -and $last -gt 5)){throw "Invalid flight heights $phase ($first to $last)"}
                $worst=[Math]::Max([double]$worst,[double]$times[-1])
                $over=@($times | Where-Object {$_ -gt 50}).Count
                Write-Host ("Leg {0} frames={1} p95={2:F2} max={3:F2} over50={4}" -f $phase,$times.Count,$times[[math]::Floor(.95*$times.Count)],$times[-1],$over)
            }
            if($worst -gt $MaxFlightFrameMs){throw "Flight frame budget exceeded ($worst ms, budget $MaxFlightFrameMs ms). See $sceneFolder/Flight.csv"}
        } elseif($Benchmark) {
            if($text -notmatch 'VOYAGER BENCHMARK COMPLETE saved=1'){throw "Benchmark incomplete: $log"}
            $measurements=Get-Content -LiteralPath (Join-Path $sceneFolder 'Measurements.json') -Raw|ConvertFrom-Json
            if($measurements.scenes.Count -ne 5 -or $measurements.width -ne 1920 -or $measurements.height -ne 1080){throw 'Incorrect scene count or resolution.'}
            foreach($scene in $measurements.scenes){
                if($HomeBase -and $scene.scene -in @('Orbit','BoulevardPark') -and $scene.settle_frame_max_ms -gt $MaxFlightFrameMs){
                    throw "$($scene.scene) transition exceeded $MaxFlightFrameMs ms ($($scene.settle_frame_max_ms) ms)."
                }
                if($scene.frames -lt 100 -or $scene.view_alignment -lt .995 -or !(Test-Path -LiteralPath (Join-Path $sceneFolder ($scene.scene+'.png')))){throw 'Insufficient measured frames, moved camera, or missing image.'}
                if($TrafficStress){
                    $expected=if($scene.scene -eq 'Orbit'){0}else{88}
                    if($scene.ambient_vehicles -ne $expected){throw "Traffic stress fixture has $($scene.ambient_vehicles) vehicles in $($scene.scene), expected $expected."}
                }
            }
        } elseif($text -notmatch "VOYAGER SAFETY COMPLETE seed=$seed checks=9") {throw "Safety sequence incomplete: $log"}
        $runs += [pscustomobject]@{seed=$seed;seconds=[Math]::Round($timer.Elapsed.TotalSeconds,2);log=$log;evidence=@([regex]::Matches($text,'VOYAGER (?:SAFETY|BENCHMARK|FLIGHT) (?:PASS|SCENE|COMPLETE|ASCENT|DESCENT|TRANSFER|DISPLAY)[^\r\n]*')|ForEach-Object{$_.Value})}
    }
} catch {$failure=$_.Exception.Message}
finally {
    if($owned -and !$owned.HasExited){Stop-Process -InputObject $owned -Force;$owned.WaitForExit(10000)|Out-Null}
    $after=@(SaveHashes)
    $preserved=($before|ConvertTo-Json -Compress) -eq ($after|ConvertTo-Json -Compress)
    if(!$preserved){$failure='Normal expedition save changed. '+$failure}
    $report=[ordered]@{status=$(if($failure){'failed'}else{'passed'});kind=$kind;variant=$variant;head=(git -C $root rev-parse HEAD);working_tree=(git -C $root status --short);runs=$runs;normal_saves_preserved=$preserved;before=$before;after=$after;failure=$failure}
    $json=$report|ConvertTo-Json -Depth 8
    [IO.File]::WriteAllText((Join-Path $folder 'Report.json'),$json)
    [IO.File]::WriteAllText((Join-Path $root "Saved\Voyager$kind${variant}Report.json"),$json)
}
if($failure){throw $failure}
Write-Host "$kind PASSED: $folder"
