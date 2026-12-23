# Let a wounded patrol recover first, then claim the next drop and use it.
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
$folder=Join-Path $root ('Saved\VoyagerSalvageAudit\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
# An older build might not know the audit flag. Isolate all writes even then.
$user=Join-Path $folder 'Profile'
[IO.Directory]::CreateDirectory($user)|Out-Null
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-NoScreenMessages',
    '-nosound','-NoVoyagerLocalAI','-windowed','-ForceRes','-ResX=1600','-ResY=900','-VoyagerQuality=2',
    ('-ExecCmds="t.MaxFPS 60, voyager.Gore '+$Gore+'"'),'-VoyagerSalvageAudit','-VoyagerBastionVisit',"-VoyagerAuditSeed=$Seed",
    ('-SalvageOutput="'+$folder+'"'),('-abslog="'+$log+'"'),('-UserDir="'+$user+'"'))
if($NoCaptures){$arguments+='-SalvageNoCaptures'}
$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
function Get-SalvageSaveFingerprint {
    foreach($path in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $path
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-SalvageSaveFingerprint) -join ','
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
Write-Host "Salvage PID $($game.Id) evidence $folder"
try{
    if(!$game.WaitForExit(160000)){throw "Salvage timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Salvage exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-SalvageSaveFingerprint) -join ',')){throw 'Expedition save changed during Salvage'}
}
$body=Get-Content -Raw -LiteralPath $log
if($body -match 'VOYAGER SALVAGE AUDIT FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|: Error:|LogMaterial: Warning:' -or
    $body -notmatch 'VOYAGER SALVAGE AUDIT recovery_s=' -or
    $body -notmatch 'VOYAGER SALVAGE AUDIT wall_blocked=1 reattached=1 magazine=24 cells=151' -or
    $body -notmatch 'VOYAGER SALVAGE AUDIT COMPLETE recovered=1 denied=1 claims=2 carbine_shots=3 cells_gained=36 save=1'){
    throw "Salvage checks failed. Inspect $log"
}
if($NoCaptures){
    if($body -notmatch 'TIMING frames=[1-9]'){throw "Missing frame sample. Inspect $log"}
}else{
    $photos=foreach($scene in 'Rifle','Carbine','Ammo'){
        $path=Join-Path $folder "$scene.png"
        if((Get-Item -LiteralPath $path).Length -lt 30000){throw "Invalid image $path"}
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    }
    if(@($photos|Sort-Object -Unique).Count -ne 3){throw "Duplicate screenshots. Inspect $folder"}
}
[regex]::Matches($body,'VOYAGER SALVAGE AUDIT [^\r\n]+') | ForEach-Object { Write-Host $_.Value }
Write-Host "Salvage checks passed. $folder"

# Verify the inventory goes through normal host login in a new process.
$reload=Join-Path $folder 'Reload.log'
$reloadArgs=@($arguments | Where-Object {$_ -notlike '-abslog=*'})
$reloadArgs+=@('-NullRHI','-SalvageReload',('-abslog="'+$reload+'"'))
$again=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $reloadArgs -PassThru
try{
    if(!$again.WaitForExit(110000)){throw "Salvage reload timeout. Inspect $reload"}
    $report=Get-Content -LiteralPath $reload -Raw
    if($again.ExitCode -ne 0 -or $report -match ': Error:|Ensure condition failed|Fatal error' -or
       $report -notmatch 'VOYAGER SALVAGE RELOAD PASS mask=40 rifles=1 cells=151'){
        throw "Salvage reload failed. Inspect $reload"
    }
    Write-Host 'Salvage reload passed. One carbine and 151 cells.'
}finally{
    if(!$again.HasExited){Stop-Process -InputObject $again -Force; $again.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-SalvageSaveFingerprint) -join ',')){throw 'Expedition save changed during Salvage reload'}
}
