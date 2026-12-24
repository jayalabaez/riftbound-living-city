# Check the Eos c defense perimeter. Default to a hidden packaged game with
# real HUD captures. -Headless runs the same combat and reward checks on NullRHI.
[CmdletBinding()]
param(
    [switch]$Editor,
    [switch]$Headless,
    [switch]$Sortie,
    [switch]$Occupation,
    [switch]$NoCaptures
)
$Seed=700001
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerBastionAudit\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
# An older build might not know the audit flag. Isolate all writes even then.
$user=Join-Path $folder 'Profile'
[IO.Directory]::CreateDirectory($user)|Out-Null
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-NoScreenMessages',
    '-nosound','-NoVoyagerLocalAI','-windowed','-ForceRes','-ResX=1600','-ResY=900','-VoyagerQuality=2',
    '-ExecCmds="t.MaxFPS 60"','-VoyagerBastionAudit','-VoyagerBastionVisit',"-VoyagerAuditSeed=$Seed",
    ('-BastionOutput="'+$folder+'"'),('-abslog="'+$log+'"'),('-UserDir="'+$user+'"'))
if($Occupation -and $Sortie){throw 'Run the two scenarios separately.'}
if($Occupation){$arguments+='-EosOccupation'}
if($Sortie){$arguments+='-BastionSortie'}
if($NoCaptures){$arguments+='-BastionNoCaptures'}
if($Headless){$arguments+='-NullRHI'}
else{$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))}
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
function Get-BastionSaveFingerprint {
    foreach($path in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $path
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-BastionSaveFingerprint) -join ','
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
Write-Host "Bastion PID $($game.Id) evidence $folder"
try{
    if(!$game.WaitForExit(160000)){throw "Bastion timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Bastion exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-BastionSaveFingerprint) -join ',')){throw 'Expedition save changed during Bastion'}
}
$body=Get-Content -Raw -LiteralPath $log
if($Sortie){
    if($body -match 'VOYAGER BASTION AUDIT FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|: Error:' -or
        $body -notmatch 'VOYAGER BASTION SORTIE PASS seeker damage=65' -or
        $body -notmatch 'VOYAGER BASTION SORTIE PASS intercept shield=' -or
        $body -notmatch 'VOYAGER BASTION SORTIE COMPLETE withdraw=1'){throw "Bastion sortie failed. Inspect $log"}
    Write-Host "Bastion missile and patrol sortie passed. $folder"
    return
}
if($Occupation){
    if($body -match 'GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|: Error:|LogMaterial: Warning:' -or
       $body -notmatch 'VOYAGER EOS PASS sidearm=2 cells=2' -or
       $body -notmatch 'VOYAGER EOS PASS board=1 seat=1' -or
       $body -notmatch 'VOYAGER EOS PASS airborne=1 hunter=1' -or
       $body -notmatch 'VOYAGER EOS PASS barracks=1 floor=1 guards=2 return=1' -or
       $body -notmatch 'VOYAGER EOS PASS remote_fighter=1' -or
       $body -notmatch 'VOYAGER EOS PASS south=1' -or $body -notmatch 'VOYAGER EOS COMPLETE frames='){
        throw "Occupation failed. Inspect $log"
    }
    if(!$Headless -and !$NoCaptures){
        foreach($name in 'Boarding','Airstrike','Hatch','Barracks'){
            $path=Join-Path $folder "$name.png"
            if((Get-Item -LiteralPath $path).Length -lt 30000){throw "Invalid image $path"}
        }
    }
    [regex]::Matches($body,'VOYAGER EOS [^\r\n]+') | ForEach-Object { Write-Host $_.Value }
}else{
if($body -match 'VOYAGER BASTION AUDIT FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|Failed to compile Material|: Error:|LogMaterial: Warning:' -or
    $body -notmatch 'VOYAGER BASTION AUDIT PASS roster towers=3 guards=6' -or
    $body -notmatch 'VOYAGER BASTION AUDIT PASS break_lock' -or
    $body -notmatch 'VOYAGER BASTION AUDIT PASS anti_air shield=' -or
    $body -notmatch 'VOYAGER BASTION AUDIT PASS tower minerals=45\b' -or
    $body -notmatch 'VOYAGER BASTION AUDIT PASS infantry health=' -or
    $body -notmatch 'VOYAGER BASTION AUDIT COMPLETE mask=511 minerals=207 wanted=0 save=1' -or
    $body -notmatch 'VOYAGER BASTION AUDIT PASS partial mask=(9|17) minerals=57 shots=4 wanted=0 save=1'){
    throw "Bastion failed. Inspect $log"
}
if(!$Headless -and $body -notmatch 'VOYAGER BASTION AUDIT frames=[1-9]\d*'){throw "Missing frame samples. Inspect $log"}
if(!$Headless -and !$NoCaptures){
    $captures=foreach($scene in 'Approach','Lock','ReturnFire','Wreck','Soldier','Victory'){
        $path=Join-Path $folder "$scene.png"
        if((Get-Item -LiteralPath $path).Length -lt 30000){throw "Invalid image $path"}
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    }
    if(@($captures|Sort-Object -Unique).Count -ne 6){throw "Duplicate screenshots. Inspect $folder"}
}
[regex]::Matches($body,'VOYAGER BASTION AUDIT [^\r\n]+') | ForEach-Object { Write-Host $_.Value }
Write-Host "Bastion passed. $folder"
}

# Reopen this exact disposable profile in a fresh game process.
$reloadLog=Join-Path $folder 'Reload.log'
$reloadArgs=@($arguments | Where-Object { $_ -notlike '-abslog=*' })
$reloadArgs+=@('-BastionReload',('-abslog="'+$reloadLog+'"'))
if(!$Headless){$reloadArgs+='-NullRHI'}
$again=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $reloadArgs -PassThru
try{
    if(!$again.WaitForExit(120000)){throw "Bastion reload timed out. Inspect $reloadLog"}
    $report=Get-Content -Raw -LiteralPath $reloadLog
    if($again.ExitCode -ne 0 -or $report -match 'AUDIT FAIL|Fatal error|Ensure condition failed|: Error:' -or
        ($Occupation -and $report -notmatch 'VOYAGER EOS RELOAD PASS bunk=1 no_respawn=1') -or
        (!$Occupation -and $report -notmatch 'VOYAGER BASTION RELOAD PASS wrecks=3 guards=0 minerals=207')){
        throw "Bastion reload failed. Inspect $reloadLog"
    }
    if($Occupation){Write-Host "Reload passed. Vault and flight losses preserved."}
    else{Write-Host "Reload passed. Three wrecks, no guards and 207 minerals."}
}finally{
    if(!$again.HasExited){Stop-Process -InputObject $again -Force; $again.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-BastionSaveFingerprint) -join ',')){throw 'Expedition save changed during reload'}
}
