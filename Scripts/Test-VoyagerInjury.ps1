# Two ordinary sidearm rays against Eos patrols. Render to inspect the live pose and weapon.
# -NoCaptures uses the same route without screenshot I/O for frame timings.
[CmdletBinding()]
param(
    [switch]$Editor,
    [switch]$NoCaptures,
    [ValidateSet(0,1,2)][int]$Gore=2
)
$Seed=700001
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerInjuryAudit\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
# An older build might not know the audit flag. Isolate all writes even then.
$user=Join-Path $folder 'Profile'
[IO.Directory]::CreateDirectory($user)|Out-Null
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-NoScreenMessages',
    '-nosound','-NoVoyagerLocalAI','-windowed','-ForceRes','-ResX=1600','-ResY=900','-VoyagerQuality=2',
    ('-ExecCmds="t.MaxFPS 60, voyager.Gore '+$Gore+'"'),'-VoyagerInjuryAudit','-VoyagerBastionVisit',"-VoyagerAuditSeed=$Seed",
    ('-InjuryOutput="'+$folder+'"'),('-abslog="'+$log+'"'),('-UserDir="'+$user+'"'))
if($NoCaptures){$arguments+='-InjuryNoCaptures'}
$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
function Get-InjurySaveFingerprint {
    foreach($path in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $path
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-InjurySaveFingerprint) -join ','
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
Write-Host "Injury PID $($game.Id) evidence $folder"
try{
    if(!$game.WaitForExit(160000)){throw "Injury timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Injury exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-InjurySaveFingerprint) -join ',')){throw 'Expedition save changed during Injury'}
}
$body=Get-Content -Raw -LiteralPath $log
if($body -match 'VOYAGER INJURY AUDIT FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|: Error:|LogMaterial: Warning:' -or
    $body -notmatch 'VOYAGER INJURY AUDIT PASS crawl_cm=' -or
    $body -notmatch 'VOYAGER INJURY AUDIT COMPLETE shots=2 aid=2 disarmed=1 cover=1 kills=0 save=1'){
    throw "Injury checks failed. Inspect $log"
}
if($NoCaptures){
    if($body -notmatch 'TIMING frames=[1-9]'){throw "Missing frame sample. Inspect $log"}
}else{
    $photos=foreach($scene in 'Fall','Crawl','ProneAid','Dropped','ArmAid'){
        $path=Join-Path $folder "$scene.png"
        if((Get-Item -LiteralPath $path).Length -lt 30000){throw "Invalid image $path"}
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    }
    if(@($photos|Sort-Object -Unique).Count -ne 5){throw "Duplicate screenshots. Inspect $folder"}
}
[regex]::Matches($body,'VOYAGER INJURY AUDIT [^\r\n]+') | ForEach-Object { Write-Host $_.Value }
Write-Host "Injury checks passed. $folder"
