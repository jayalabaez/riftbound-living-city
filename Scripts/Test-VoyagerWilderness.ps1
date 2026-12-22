# Run an isolated, rendered survey of the five climate families and their habitats.
[CmdletBinding()]
param(
    [switch]$Editor,
    [switch]$Timing,
    [switch]$DX11,
    [switch]$ForestOnly,
    [switch]$SoftwareRender,
    [switch]$Headless,
    # Use with a pre-extension build of the survey to confirm an empty far tier.
    [switch]$ForestBaseline,
    [ValidateRange(1,2147483647)][int]$Seed=700001
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerWildAudit\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-nosound','-NoScreenMessages',
    '-windowed','-ResX=1920','-ResY=1080','-VoyagerWildAudit',"-VoyagerAuditSeed=$Seed",('-WildOutput="'+$folder+'"'),('-abslog="'+$log+'"'))
if($Headless -and $SoftwareRender){throw 'Choose one render mode'}
if($Headless){$arguments+='-nullrhi';$Timing=$true}
if($SoftwareRender){
    if($DX11){throw 'The software render check uses D3D12'}
    $arguments=$arguments | Where-Object {$_ -notmatch '^-Res[XY]='}
    $arguments+=@('-warp','-dx12','-RenderOffscreen','-ResX=800','-ResY=450')
}
if($ForestOnly){$arguments+='-WildForestOnly'}
if($Timing){$arguments+='-WildTiming'}
if($DX11){$arguments+='-dx11'}
elseif(!$Headless -and !$SoftwareRender){$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))}
if($ForestBaseline){$arguments+='-ForestBaseline'}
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
    $timeout=if($SoftwareRender){540000}else{140000}
    if(!$game.WaitForExit($timeout)){throw "Wilderness survey timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Wilderness survey exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-WildernessSaveFingerprint) -join ',')){throw 'Expedition save changed during survey'}
}
$body=Get-Content -Raw -LiteralPath $log
if($body -match 'VOYAGER WILD FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|Failed to compile Material|: Error:|LogMaterial: Warning:' -or
    $body -notmatch "VOYAGER WILD COMPLETE seed=$Seed\b" -or
    [regex]::Matches($body,'VOYAGER WILD FIELD seed=').Count -ne 20){throw "Survey failed. Inspect $log"}
$scenes=if($ForestOnly){'Meadow','Canopy','HighForest'}else{'IceRange','Inlet','Shoal','Meadow','Flock','Mesa','Caldera','Crater','Mycelium','Canopy','HighForest'}
$readings=foreach($name in $scenes){
    $entry=[regex]::Match($body,"VOYAGER WILD PASS scene=$name [^\r\n]+")
    if(!$entry.Success){throw "Missing $name results in $log"}
    if(!$Timing -and (Get-Item -LiteralPath (Join-Path $folder "$name.png")).Length -lt 30000){throw "Invalid $name screenshot"}
    $fields=[ordered]@{}
    foreach($pair in [regex]::Matches($entry.Value,'(\w+)=([\w.]+)')){$fields[$pair.Groups[1].Value]=$pair.Groups[2].Value}
    if($name -eq 'HighForest' -and (!$fields.Contains('distant') -or (([int]$fields.distant -gt 0) -eq [bool]$ForestBaseline))){
        throw "Unexpected distant canopy count for HighForest. Inspect $log"
    }
    if($SoftwareRender -or $Headless){
        $fields.Remove('p95_ms');$fields.Remove('worst_ms')
        $fields['mode']=if($Headless){'headless'}else{'software'}
    }
    [pscustomobject]$fields
}
if(!$Timing -and (Get-Item -LiteralPath (Join-Path $folder 'CanopyApproach.png')).Length -lt 30000){throw 'Invalid canopy approach screenshot'}
$readings | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $folder 'Results.csv')
$readings | Format-Table -AutoSize
Write-Host "Wilderness survey passed. $folder"
