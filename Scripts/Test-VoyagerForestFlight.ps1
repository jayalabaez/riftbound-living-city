# Standalone low-altitude forest pass, braking descent, landing and exit.
# The automation slot and telemetry are independent of the player's expedition.
[CmdletBinding()]
param(
    [switch]$Headless,
    [switch]$Editor,
    [switch]$DX11,
    # Test the packaged game's configured pacing without issuing t.MaxFPS.
    [switch]$GamePacing,
    [switch]$DefaultQueues,
    [ValidateRange(800,7680)][int]$Width=1920,
    [ValidateRange(600,4320)][int]$Height=1080,
    [switch]$RequireSerialCompute,
    [ValidateRange(0,16)][int]$Adapter=0,
    [string]$ExpectedAdapter='RX 7900 XT',
    [ValidateRange(0,360)][int]$FrameCap=0,
    [ValidateRange(1,2147483647)][int]$Seed=700001
)
$ErrorActionPreference='Stop'
if($GamePacing -and ($PSBoundParameters.ContainsKey('FrameCap') -or $Headless -or $Editor)){
    throw 'Use -GamePacing with a packaged render and no explicit -FrameCap.'
}
if($RequireSerialCompute -and ($DefaultQueues -or $Headless -or $DX11)){
    throw 'Serial queue verification requires a D3D12 game render with the driver profile active.'
}
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerForestFlight\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash',
    '-windowed','-ForceRes',"-ResX=$Width","-ResY=$Height",'-VoyagerWildAudit','-VoyagerNatureVisit','-WildForestFlight',
    '-VoyagerQuality=2',"-VoyagerAuditSeed=$Seed",('-WildOutput="'+$folder+'"'),('-abslog="'+$log+'"'))
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
if($Headless){
    $arguments+=@('-nullrhi','-nosound','-ExecCmds="t.MaxFPS 120"')
}else{
    $rhi=if($DX11){'D3D11'}else{'D3D12'}
    if($DefaultQueues){$arguments+='-RiftDefaultQueues'}
    elseif(!$DX11 -and $Adapter -eq 0){$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))}
    $capCommand="t.MaxFPS $FrameCap,"
    if($GamePacing){
        $arguments+='-VoyagerGamePacing'
        $capCommand=''
        $config=Get-Content -Raw -LiteralPath (Join-Path $root 'Config/DefaultEngine.ini')
        if($config -notmatch '(?m)^t\.MaxFPS=(\d+)\s*$'){throw 'Project frame limit is missing.'}
        $FrameCap=[int]$Matches[1]
    }
    $arguments+=@("-$rhi","-graphicsadapter=$Adapter","-ForestFrameCap=$FrameCap",
        ('-ExecCmds="'+$capCommand+'r.VSync 0,r.ScreenPercentage 100,r.DynamicRes.OperationMode 0"'))
}
function Get-ForestSaveFingerprint {
    foreach($relative in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $relative
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-ForestSaveFingerprint) -join ','
[IO.Directory]::CreateDirectory($folder)|Out-Null
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
Write-Host "Forest flight PID $($game.Id) evidence $folder"
try{
    if(!$game.WaitForExit(155000)){throw "Flight timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Flight exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-ForestSaveFingerprint) -join ',')){throw 'Expedition save changed during flight'}
}
$body=Get-Content -Raw -LiteralPath $log
$expected=[int][bool]$Headless
if($body -match 'VOYAGER WILD FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|Failed to compile Material|: Error:|LogMaterial: Warning:' -or
    $body -notmatch "VOYAGER FOREST COMPLETE seed=$Seed\b.*grounded=1 landed=1 headless=$expected\b" -or
    $body -notmatch 'VOYAGER DISEMBARKED' -or $body -notmatch 'VOYAGER FOREST TOUCHDOWN'){
    throw "Invalid flight, landing or render. Inspect $log"
}
$frames=Import-Csv -LiteralPath (Join-Path $folder 'Flight.csv')
$gpu=Import-Csv -LiteralPath (Join-Path $folder 'Gpu.csv')
$pass=@($frames|Where-Object phase -eq 'LowPass')
$distance=[double]$pass[0].pad_distance_m-[double]$pass[-1].pad_distance_m
if($distance -lt 600 -or [double]$pass[-1].time_s -lt 10 -or
    ($pass|Where-Object {[int]$_.trees -lt 1 -or [double]$_.altitude_m -lt 40 -or [double]$_.altitude_m -gt 58})){
    throw "Incomplete low-level forest traversal. Inspect $log"
}
Write-Host "Low flight crossed $([math]::Round($distance)) metres. Grounded exit verified."
if($Headless){Write-Host 'Headless rehearsal passed. No rendered FPS measurements.'; return}
$display=[regex]::Matches($body,'VOYAGER FOREST DISPLAY [^\r\n]+')
if($display.Count -ne 2 -or $display[0].Value -ne $display[1].Value -or
    $display[0].Value -notmatch ('rhi='+$rhi+' adapter="[^"]*'+[regex]::Escape($ExpectedAdapter)+'[^"]*"')){
    throw "Display configuration or adapter mismatch. Inspect $log"
}
if($RequireSerialCompute -and ($display[0].Value -notmatch 'rdg_async=0 efficient_async=0\b' -or $body -notmatch 'RIFTBOUND D3D12 .*rdg_async=0\b')){
    throw "The game did not apply the serial compute profile. Inspect $log"
}
Write-Host $display[0].Value
function Get-ForestPercentile([double[]]$sorted,[double]$fraction){
    if($sorted.Length){[math]::Round($sorted[[int][math]::Ceiling($sorted.Length*$fraction)-1],3)}
}
# GPU frame history can be delayed, so GPU samples are grouped by receipt
# phase and never interpreted as synchronous per-frame GPU timings.
$summary=foreach($leg in 'LowPass','Approach','Touchdown'){
    $rows=@($frames | Where-Object phase -eq $leg)
    if($rows.Count -lt 2){throw "Missing flight intervals in $leg"}
    [double[]]$wall=$rows.wall_ms
    [double[]]$gt=$rows.game_ms
    [double[]]$rt=$rows.render_ms
    [double[]]$busy=@($gpu|Where-Object phase -eq $leg|ForEach-Object {[double]$_.gpu_ms})
    [array]::Sort($wall)
    [array]::Sort($gt)
    [array]::Sort($rt)
    [array]::Sort($busy)
    $duration=($wall|Measure-Object -Sum).Sum
    # 1% low is the reciprocal mean frame time of the slowest one percent.
    $tail=[int][math]::Ceiling($wall.Length*.01)
    $slowSum=($wall|Select-Object -Last $tail|Measure-Object -Sum).Sum
    [pscustomobject]@{
        Phase=$leg; Frames=$wall.Length; Seconds=[math]::Round($duration/1000,3)
        FPS=[math]::Round(1000*$wall.Length/$duration,2)
        Low1PctFPS=[math]::Round(1000*$tail/$slowSum,2)
        P95ms=Get-ForestPercentile $wall .95; P99ms=Get-ForestPercentile $wall .99
        WorstMs=[math]::Round($wall[-1],3)
        Over16_67ms=@($wall|Where-Object {$_ -gt (1000/60)}).Count
        Over33_33ms=@($wall|Where-Object {$_ -gt (1000/30)}).Count
        GTP95ms=Get-ForestPercentile $gt .95; RTP95ms=Get-ForestPercentile $rt .95
        GPUP95ms=Get-ForestPercentile $busy .95; GPUSamples=$busy.Length
    }
}
$summary|Export-Csv -NoTypeInformation -LiteralPath (Join-Path $folder 'Summary.csv')
$summary|Format-Table Phase,Frames,FPS,Low1PctFPS,P95ms,P99ms,WorstMs,GTP95ms,RTP95ms,GPUP95ms -AutoSize
Write-Host "Flight results and raw intervals in $folder"
