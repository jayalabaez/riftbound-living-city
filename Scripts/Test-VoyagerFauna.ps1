# Render ten native land species and five plants. Verify the final pose and early or late harvest.
# -Headless exercises the same geometry and gameplay checks without writing PNGs.
[CmdletBinding()]
param(
    [switch]$Editor,
    [switch]$Headless,
    [ValidateRange(1,2147483647)][int]$Seed=42
)
$ErrorActionPreference='Stop'
if($Seed -eq 700001){throw 'Choose a wilderness system for the five landing clearings. Asterion has an urban pole.'}
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerFaunaAudit\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-nosound','-NoScreenMessages',
    '-windowed','-ResX=1600','-ResY=900','-VoyagerWildAudit','-VoyagerFaunaAudit','-VoyagerNatureVisit','-VoyagerQuality=2',
    '-ExecCmds="t.MaxFPS 60"',"-VoyagerAuditSeed=$Seed",('-WildOutput="'+$folder+'"'),('-abslog="'+$log+'"'))
if($Headless){$arguments+='-nullrhi'}
else{$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))}
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
function Get-FaunaSaveFingerprint {
    foreach($path in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $path
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-FaunaSaveFingerprint) -join ','
[IO.Directory]::CreateDirectory($folder)|Out-Null
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
try{
    if(!$game.WaitForExit(160000)){throw "Fauna survey timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Fauna survey exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-FaunaSaveFingerprint) -join ',')){throw 'Expedition save changed during survey'}
}
$body=Get-Content -Raw -LiteralPath $log
$mode=[int][bool]$Headless
if($body -match 'VOYAGER FAUNA FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|Failed to compile Material|: Error:|LogMaterial: Warning:' -or
    $body -notmatch "VOYAGER FAUNA COMPLETE seed=$Seed species=10 headless=$mode\b"){throw "Fauna survey failed. Inspect $log"}
$readings=foreach($id in 0..9){
    $entries=[regex]::Matches($body,"VOYAGER FAUNA PASS species=$id [^\r\n]+")
    if($entries.Count -ne 1){throw "Missing or duplicate species $id in $log"}
    $fields=[ordered]@{}
    foreach($pair in [regex]::Matches($entries[0].Value,'(\w+)=([-\d.]+)|(\bname)=(.+)$')){
        if($pair.Groups[3].Success){$fields['name']=$pair.Groups[4].Value}
        else{$fields[$pair.Groups[1].Value]=$pair.Groups[2].Value}
    }
    if(!$Headless){
        foreach($phase in 'Live','Fall','Rest'){
            $image=Join-Path $folder ('Species{0:D2}_{1}.png' -f $id,$phase)
            if((Get-Item -LiteralPath $image).Length -lt 30000){throw "Invalid capture $image"}
        }
    }
    [pscustomobject]$fields
}
if(!$Headless){
    foreach($plant in 'Sunrose','SpireAloe','SnowTuft','EmberPod','VioletParasol'){
        if($body -notmatch "VOYAGER FLORA PASS planet=\d mesh=SM_$plant instances=[1-9]" -or
           (Get-Item -LiteralPath (Join-Path $folder "SM_$plant.png")).Length -lt 30000){throw "Missing plant $plant in $log"}
    }
}
if(@($readings.planet | Sort-Object -Unique).Count -ne 5){throw "Missing climate survey in $log"}
$readings | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $folder 'Results.csv')
$readings | Format-Table -AutoSize
Write-Host "Fauna survey passed. $folder"
