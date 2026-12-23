# Exercise real sidearm and blaster hits on three separate Eos patrols. Default to a hidden packaged game with
# in-game captures. -Headless runs the same combat and reward checks on NullRHI.
[CmdletBinding()]
param(
    [switch]$Editor,
    [switch]$Headless,
    [switch]$NoCaptures,
    [switch]$Stress,
    [ValidateSet(0,1,2)][int]$Gore=2,
    [ValidateRange(0,12)][int]$Ragdolls=8
)
$Seed=700001
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerTraumaAudit\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
# An older build might not know the audit flag. Isolate all writes even then.
$user=Join-Path $folder 'Profile'
[IO.Directory]::CreateDirectory($user)|Out-Null
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-NoScreenMessages',
    '-nosound','-NoVoyagerLocalAI','-windowed','-ForceRes','-ResX=1600','-ResY=900','-VoyagerQuality=2',
    ('-ExecCmds="t.MaxFPS 60, voyager.Gore '+$Gore+', voyager.Ragdolls '+$Ragdolls+'"'),'-VoyagerTraumaAudit','-VoyagerBastionVisit',"-VoyagerAuditSeed=$Seed",
    ('-TraumaOutput="'+$folder+'"'),('-abslog="'+$log+'"'),('-UserDir="'+$user+'"'))
if($Stress){
    if($Headless -or $Ragdolls -ne 8){throw 'Stress requires rendering and the default eight-rig budget.'}
    $arguments+='-TraumaStress'
}
if($NoCaptures){$arguments+='-TraumaNoCaptures'}
if($Headless){$arguments+='-NullRHI'}
else{$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))}
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
function Get-TraumaSaveFingerprint {
    foreach($path in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $path
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-TraumaSaveFingerprint) -join ','
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
Write-Host "Trauma PID $($game.Id) evidence $folder"
try{
    if(!$game.WaitForExit(160000)){throw "Trauma timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Trauma exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-TraumaSaveFingerprint) -join ',')){throw 'Expedition save changed during Trauma'}
}
$body=Get-Content -Raw -LiteralPath $log
if($Stress){
    if($body -match 'VOYAGER TRAUMA AUDIT FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|: Error:|LogMaterial: Warning:' -or
       $body -notmatch 'VOYAGER STRESS PASS peak=8 fallback=1 asleep=8'){
        throw "Stress check failed. Inspect $log"
    }
    [regex]::Matches($body,'VOYAGER STRESS [^\r\n]+') | ForEach-Object { Write-Host $_.Value }
    return
}
if($body -match 'VOYAGER TRAUMA AUDIT FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|: Error:|LogMaterial: Warning:' -or
    $body -notmatch 'VOYAGER TRAUMA AUDIT PASS head fatal=1' -or
    $body -notmatch 'VOYAGER TRAUMA AUDIT PASS postmortem rewards=1' -or
    $body -notmatch 'VOYAGER TRAUMA AUDIT PASS leg damage=27 shots=4' -or
    $body -notmatch 'VOYAGER TRAUMA AUDIT PASS torso damage=34' -or
    $body -notmatch 'VOYAGER TRAUMA AUDIT PASS arm damage=24 interrupt=1' -or
    $body -notmatch 'VOYAGER TRAUMA AUDIT PASS blast mask=62' -or
    $body -notmatch 'VOYAGER TRAUMA AUDIT COMPLETE kills=3 mask=168 shots=8 cells=12 minerals=36 save=1'){
    throw "Precision hit checks failed. Inspect $log"
}
if(!$Headless){
    if($body -notmatch 'VOYAGER TRAUMA AUDIT CHAOS kills=(\d+) peak_awake=(\d+)'){throw "Missing solver check. Inspect $log"}
    $kills=[int]$Matches[1]
    $peak=[int]$Matches[2]
    if($peak -gt $Ragdolls -or ($Ragdolls -ge 3 -and $kills -ne 3) -or ($Ragdolls -gt 0 -and !$peak) -or (!$Ragdolls -and $kills)){
        throw "Unexpected ragdoll count. Inspect $log"
    }
}
if(!$Headless -and $Gore -eq 0 -and $body -notmatch 'FX drops=0 stains=0 pieces=0 wounds=0'){throw "Effects on with gore disabled. Inspect $log"}
if(!$Headless -and $Gore -eq 1 -and $body -notmatch 'FX drops=[1-9]\d* stains=\d+ pieces=0 wounds=0'){throw "Unexpected reduced effects. Inspect $log"}
if(!$Headless -and $NoCaptures -and $body -notmatch 'TIMING frames=[1-9]'){throw "Missing timing sample. Inspect $log"}
if(!$Headless -and !$NoCaptures){
    if($Gore -eq 2 -and $body -notmatch 'VOYAGER TRAUMA AUDIT FX drops=[1-9]\d* stains=[1-9]\d* pieces=[1-9]'){
        throw "Missing effect samples. Inspect $log"
    }
    $captures=foreach($scene in 'HeadBefore','HeadAfter','Postmortem','LegBefore','LegAfter','BlastBefore','BlastAfter','Falling','Airborne'){
        $path=Join-Path $folder "$scene.png"
        if((Get-Item -LiteralPath $path).Length -lt 30000){throw "Invalid image $path"}
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    }
    if(@($captures|Sort-Object -Unique).Count -ne 9){throw "Duplicate screenshots. Inspect $folder"}
}
[regex]::Matches($body,'VOYAGER TRAUMA AUDIT [^\r\n]+') | ForEach-Object { Write-Host $_.Value }
Write-Host "Trauma checks passed. $folder"
