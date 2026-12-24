# Exercise the ordinary solo game mode and Firefight save isolation without an audit pawn.
[CmdletBinding()]
param([switch]$EosRaid)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerFirefightSmoke\'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$profile=Join-Path $folder 'Profile'
[IO.Directory]::CreateDirectory($profile)|Out-Null
$log=Join-Path $folder 'Game.log'
$flags=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-VoyagerFirefight',
    '-NoSplash','-unattended','-nosound','-NoVoyagerLocalAI','-NoScreenMessages','-windowed','-ForceRes','-ResX=1600','-ResY=900',
    '-seconds=10','-ExecCmds="t.MaxFPS 60"','-VoyagerQuality=2',('-UserDir="'+$profile+'"'),('-abslog="'+$log+'"'))
if($EosRaid){$flags+='-VoyagerEosRaid'}
$flags+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $flags -PassThru
try {
    if(!$game.WaitForExit(90000)){throw "Firefight did not exit. Inspect $log"}
    $body=Get-Content -Raw -LiteralPath $log
    if($game.ExitCode -ne 0 -or
       $body -notmatch 'VOYAGER FIREFIGHT READY armed=1 mask=0 slot=Voyager-Firefight' -or
       $body -match 'VOYAGER SAVE .*slot=Voyager-Expedition|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|: Error:|LogMaterial: Warning:'){
        throw "Firefight start failed. Inspect $log"
    }
    Write-Host "Firefight start passed. $log"
} finally {
    if(!$game.HasExited){Stop-Process -InputObject $game -Force}
}
