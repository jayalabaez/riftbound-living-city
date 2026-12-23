# Fly the in-game Skyline Rush course. Default to a hidden packaged game with
# real HUD captures. -Headless runs the same route and reward checks on NullRHI.
[CmdletBinding()]
param(
    [switch]$Editor,
    [switch]$Headless,
    [switch]$QuickStart,
    [switch]$Boost,
    [switch]$NoCaptures,
    [ValidateRange(-1,4)][int]$Planet=-1,
    [ValidateRange(1,2147483647)][int]$Seed=700001
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerRushAudit\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
# An older build might not know the audit flag. Isolate all writes even then.
$user=Join-Path $folder 'Profile'
[IO.Directory]::CreateDirectory($user)|Out-Null
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-NoScreenMessages',
    '-nosound','-NoVoyagerLocalAI','-windowed','-ForceRes','-ResX=1600','-ResY=900','-VoyagerQuality=2',
    '-ExecCmds="t.MaxFPS 60"','-VoyagerRushAudit','-VoyagerNatureVisit',"-VoyagerAuditSeed=$Seed",
    ('-RushOutput="'+$folder+'"'),('-abslog="'+$log+'"'),('-UserDir="'+$user+'"'))
if($Planet -ge 0){$arguments+="-RushPlanet=$Planet"}
if($NoCaptures){$arguments+='-RushNoCaptures'}
if($Boost){$arguments+='-RushBoost'}
if($QuickStart){$arguments+='-VoyagerRushVisit'}
if($Headless){$arguments+='-NullRHI'}
else{$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))}
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
function Get-RushSaveFingerprint {
    foreach($path in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $path
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-RushSaveFingerprint) -join ','
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
Write-Host "Skyline Rush PID $($game.Id) evidence $folder"
try{
    if(!$game.WaitForExit(160000)){throw "Skyline Rush timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Skyline Rush exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-RushSaveFingerprint) -join ',')){throw 'Expedition save changed during Skyline Rush'}
}
$body=Get-Content -Raw -LiteralPath $log
if($QuickStart -and $body -notmatch 'VOYAGER RUSH AUDIT PASS quick_start'){throw "Quick start failed. Inspect $log"}
$mode=[int][bool]$Headless
if($body -match 'VOYAGER RUSH AUDIT FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|Failed to compile Material|: Error:|LogMaterial: Warning:' -or
    $body -notmatch 'VOYAGER RUSH AUDIT PASS abort balance=\d+' -or
    $body -notmatch 'VOYAGER RUSH AUDIT PASS ready course=\S' -or
    $body -notmatch 'VOYAGER RUSH AUDIT PASS replay best=[1-9]\d*' -or
    $body -notmatch 'VOYAGER RUSH AUDIT PASS save_readback score=[1-9]\d*' -or
    $body -notmatch "VOYAGER RUSH AUDIT COMPLETE seed=$Seed planet=\d gates=8 score=[1-9]\d* prize=[1-9]\d* balance=\d+ headless=$mode\b"){
    throw "Skyline Rush failed. Inspect $log"
}
$entries=[regex]::Matches($body,'VOYAGER RUSH AUDIT PASS gate=\d+ [^\r\n]+')
if($entries.Count -ne 8){throw "Unexpected number of gate events. Inspect $log"}
$rows=for($i=0;$i -lt $entries.Count;++$i){
    $fields=[ordered]@{}
    foreach($pair in [regex]::Matches($entries[$i].Value,'(\w+)=([-\d.]+)')){$fields[$pair.Groups[1].Value]=$pair.Groups[2].Value}
    if([int]$fields.gate -ne ($i+1) -or [double]$fields.speed_m_s -le 0){throw "Invalid flight at gate $($i+1). Inspect $log"}
    [pscustomobject]$fields
}
if(!$Headless){
    $perf=[regex]::Match($body,'VOYAGER RUSH AUDIT frames=.+')
    if(!$perf.Success){throw "Missing frame samples. Inspect $log"}
    Write-Host $perf.Value
}
if(!$Headless -and !$NoCaptures){
    $captures=foreach($scene in 'Pilot','Ready','Streak','FinalGate','Result'){
        $path=Join-Path $folder "$scene.png"
        if((Get-Item -LiteralPath $path).Length -lt 30000){throw "Invalid image $path"}
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    }
    if(@($captures|Sort-Object -Unique).Count -ne 5){throw "Duplicate screenshots. Inspect $folder"}
}
$rows|Export-Csv -NoTypeInformation -LiteralPath (Join-Path $folder 'Gates.csv')
$rows|Format-Table -AutoSize
Write-Host ([regex]::Match($body,'VOYAGER RUSH AUDIT COMPLETE [^\r\n]+').Value)
Write-Host "Skyline Rush passed. $folder"
