# Fire three normal rounds at two real Bastion patrols, then withdraw.
# NullRHI is the default to verify that blood loss does not require rendering.
[CmdletBinding()]
param(
    [switch]$Editor,
    [switch]$Render,
    [ValidateSet(0,1,2)][int]$Gore=2
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerBleedAudit\700001-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
$user=Join-Path $folder 'Profile'
[IO.Directory]::CreateDirectory($user)|Out-Null
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-NoScreenMessages',
    '-nosound','-NoVoyagerLocalAI','-windowed','-ForceRes','-ResX=1600','-ResY=900','-VoyagerQuality=2',
    ('-ExecCmds="t.MaxFPS 60, voyager.Gore '+$Gore+'"'),'-VoyagerBleedAudit','-VoyagerBastionVisit','-VoyagerAuditSeed=700001',
    ('-abslog="'+$log+'"'),('-UserDir="'+$user+'"'))
if($Render){$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))}
else{$arguments+='-NullRHI'}
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
function Get-BleedSaveFingerprint {
    foreach($path in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $path
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-BleedSaveFingerprint) -join ','
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
Write-Host "Bleed PID $($game.Id) evidence $folder"
try{
    if(!$game.WaitForExit(160000)){throw "Bleed timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Bleed exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-BleedSaveFingerprint) -join ',')){throw 'Expedition save changed during Bleed'}
}
$body=Get-Content -Raw -LiteralPath $log
if($body -match 'VOYAGER BLEED AUDIT FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|: Error:|LogMaterial: Warning:' -or
    $body -notmatch 'VOYAGER BLEED AUDIT PASS direct shots=3 hp=56,22' -or
    ([regex]::Matches($body,'VOYAGER BLEED AUDIT pulse slot=3 ')).Count -notin 1,2,3 -or
    ([regex]::Matches($body,'VOYAGER BLEED AUDIT pulse slot=5 ')).Count -ne 4 -or
    $body -notmatch 'VOYAGER BLEED AUDIT COMPLETE treated_hp=(47|50|53) fatal_hp=0 reward=12 mask=32 shots=3 save=1'){
    throw "Bleed checks failed. Inspect $log"
}
[regex]::Matches($body,'VOYAGER BLEED AUDIT [^\r\n]+') | ForEach-Object { Write-Host $_.Value }
Write-Host "Bleed checks passed. $folder"
