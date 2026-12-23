# Check armed cooldown, lateral movement, reload and the four enemy drops.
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
$folder=Join-Path $root ('Saved\VoyagerArsenalAudit\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
# An older build might not know the audit flag. Isolate all writes even then.
$user=Join-Path $folder 'Profile'
[IO.Directory]::CreateDirectory($user)|Out-Null
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-NoScreenMessages',
    '-nosound','-NoVoyagerLocalAI','-windowed','-ForceRes','-ResX=1600','-ResY=900','-VoyagerQuality=2',
    ('-ExecCmds="t.MaxFPS 60, voyager.Gore '+$Gore+'"'),'-VoyagerArsenalAudit','-VoyagerBastionVisit',"-VoyagerAuditSeed=$Seed",
    ('-ArsenalOutput="'+$folder+'"'),('-abslog="'+$log+'"'),('-UserDir="'+$user+'"'))
if($NoCaptures){$arguments+='-ArsenalNoCaptures'}
$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
function Get-ArsenalSaveFingerprint {
    foreach($path in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $path
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-ArsenalSaveFingerprint) -join ','
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
Write-Host "Arsenal PID $($game.Id) evidence $folder"
try{
    if(!$game.WaitForExit(160000)){throw "Arsenal timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Arsenal exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-ArsenalSaveFingerprint) -join ',')){throw 'Expedition save changed during Arsenal'}
}
$body=Get-Content -Raw -LiteralPath $log
if($body -match 'VOYAGER ARSENAL AUDIT FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|: Error:|LogMaterial: Warning:' -or
    $body -notmatch 'VOYAGER ARSENAL AUDIT npc_shots=5 ' -or
    $body -notmatch 'weapon=Shotgun cells_spent=3 ' -or
    $body -notmatch 'weapon=Sniper cells_spent=4 ' -or
    $body -notmatch 'weapon=Pistol cells_spent=1 ' -or
    $body -notmatch 'VOYAGER ARSENAL AUDIT COMPLETE shots=5 pickups=4 cells=170 save=1'){
    throw "Arsenal checks failed. Inspect $log"
}
if($NoCaptures){
    if($body -notmatch 'TIMING frames=[1-9]'){throw "Missing frame sample. Inspect $log"}
}else{
    $photos=foreach($scene in 'Cooldown','Reload','Shotgun','Sniper','Pistol'){
        $path=Join-Path $folder "$scene.png"
        if((Get-Item -LiteralPath $path).Length -lt 30000){throw "Invalid image $path"}
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    }
    if(@($photos|Sort-Object -Unique).Count -ne 5){throw "Duplicate screenshots. Inspect $folder"}
}
[regex]::Matches($body,'VOYAGER ARSENAL AUDIT [^\r\n]+') | ForEach-Object { Write-Host $_.Value }
Write-Host "Arsenal checks passed. $folder"
