# Run an isolated, rendered survey of the five climate families and their habitats.
[CmdletBinding()]
param(
    [switch]$Editor,
    [switch]$Timing,
    [ValidateRange(1,2147483647)][int]$Seed=700001
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerWildAudit\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-nosound','-NoScreenMessages',
    '-windowed','-ResX=1920','-ResY=1080','-VoyagerWildAudit',"-VoyagerAuditSeed=$Seed",('-WildOutput="'+$folder+'"'),('-abslog="'+$log+'"'))
if($Timing){$arguments+='-WildTiming'}
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
function Get-WildernessSaveFingerprint {
    foreach($path in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $path
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-WildernessSaveFingerprint) -join ','
[IO.Directory]::CreateDirectory($folder)|Out-Null
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
try{
    if(!$game.WaitForExit(140000)){throw "Wilderness survey timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Wilderness survey exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-WildernessSaveFingerprint) -join ',')){throw 'Expedition save changed during survey'}
}
$body=Get-Content -Raw -LiteralPath $log
if($body -match 'VOYAGER WILD FAIL|Fatal error|Ensure condition failed|Failed to compile Material|: Error:|LogMaterial: Warning:' -or
    $body -notmatch "VOYAGER WILD COMPLETE seed=$Seed\b" -or
    [regex]::Matches($body,'VOYAGER WILD FIELD seed=').Count -ne 20){throw "Survey failed. Inspect $log"}
$readings=foreach($name in 'IceRange','Inlet','Shoal','Meadow','Flock','Mesa','Caldera','Crater','Mycelium','Canopy'){
    $entry=[regex]::Match($body,"VOYAGER WILD PASS scene=$name [^\r\n]+")
    if(!$entry.Success){throw "Missing $name results in $log"}
    if(!$Timing -and (Get-Item -LiteralPath (Join-Path $folder "$name.png")).Length -lt 30000){throw "Invalid $name screenshot"}
    $fields=[ordered]@{}
    foreach($pair in [regex]::Matches($entry.Value,'(\w+)=([\w.]+)')){$fields[$pair.Groups[1].Value]=$pair.Groups[2].Value}
    [pscustomobject]$fields
}
if(!$Timing -and (Get-Item -LiteralPath (Join-Path $folder 'CanopyApproach.png')).Length -lt 30000){throw 'Invalid canopy approach screenshot'}
$readings | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $folder 'Results.csv')
$readings | Format-Table -AutoSize
Write-Host "Wilderness survey passed. $folder"
