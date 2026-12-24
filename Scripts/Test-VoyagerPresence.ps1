# Verify the on-foot rig, camera transitions and a real conversation in Asterion.
# -NoCaptures uses the same route without screenshot I/O for frame timings.
[CmdletBinding()]
param(
    [switch]$Editor,
    [switch]$NoCaptures,
    [switch]$Voice,
    [switch]$WithOllama
)
$Seed=700001
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$bin=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$folder=Join-Path $root ('Saved\VoyagerPresenceAudit\'+$Seed+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$log=Join-Path $folder 'Game.log'
# An older build might not know the audit flag. Isolate all writes even then.
$user=Join-Path $folder 'Profile'
[IO.Directory]::CreateDirectory($user)|Out-Null
$arguments=@('/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode','-game','-unattended','-NoSplash','-NoScreenMessages',
    '-nosound','-NoVoyagerLocalAI','-windowed','-ForceRes','-ResX=1600','-ResY=900','-VoyagerQuality=2',
    '-ExecCmds="t.MaxFPS 60"','-VoyagerPresenceAudit','-VoyagerHomeBase',"-VoyagerAuditSeed=$Seed",
    ('-PresenceOutput="'+$folder+'"'),('-abslog="'+$log+'"'),('-UserDir="'+$user+'"'))
if($WithOllama -and !$Voice){throw 'Use -WithOllama with -Voice'}
if($Voice){
    $fixture=[IO.File]::ReadAllBytes((Join-Path $root 'Art/Voice/RecallQuestion.wav'))
    if($fixture.Length -ne 128044 -or [BitConverter]::ToInt32($fixture,24) -ne 16000){throw 'Missing voice fixture. Check Git LFS.'}
    [IO.File]::WriteAllBytes((Join-Path $folder 'Question.pcm'),$fixture[44..128043])
    $arguments=@($arguments | Where-Object {$_ -ne '-nosound' -and (!$WithOllama -or $_ -ne '-NoVoyagerLocalAI')})
    if($WithOllama){
        $social=[IO.File]::ReadAllBytes((Join-Path $root 'Art/Voice/SmallTalk.wav'))
        if($social.Length -ne 128044 -or [BitConverter]::ToInt32($social,24) -ne 16000){throw 'Missing social fixture. Check Git LFS.'}
        [IO.File]::WriteAllBytes((Join-Path $folder 'SmallTalk.pcm'),$social[44..128043])
    }
    $arguments+='-VoyagerVoiceAudit'
}
if($NoCaptures){$arguments+='-PresenceNoCaptures'}
$arguments+=@(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))
if($Editor){
    $bin='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $arguments=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$arguments
}
function Get-PresenceSaveFingerprint {
    foreach($path in @('Saved\SaveGames\Voyager-Expedition.sav','Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav')){
        $file=Join-Path $root $path
        if(Test-Path -LiteralPath $file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}else{'absent'}
    }
}
$before=(Get-PresenceSaveFingerprint) -join ','
$game=Start-Process -FilePath $bin -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
Write-Host "Presence PID $($game.Id) evidence $folder"
try{
    if(!$game.WaitForExit(160000)){throw "Presence timed out. Inspect $log"}
    if($game.ExitCode -ne 0){throw "Presence exited with $($game.ExitCode). Inspect $log"}
}finally{
    if(!$game.HasExited){Stop-Process -InputObject $game -Force; $game.WaitForExit(10000)|Out-Null}
    if($before -ne ((Get-PresenceSaveFingerprint) -join ',')){throw 'Expedition save changed during Presence'}
}
$body=Get-Content -Raw -LiteralPath $log
if($body -match 'VOYAGER PRESENCE AUDIT FAIL|GPU timeout|DXGI_ERROR_DEVICE|Fatal error|Ensure condition failed|: Error:|LogMaterial: Warning:' -or
    $body -notmatch 'VOYAGER PRESENCE AUDIT citizen=' -or
    $body -notmatch 'VOYAGER PRESENCE AUDIT COMPLETE third=1 armed=1 fallback=1 first=1 conversation=1 question=1 save=1'){
    throw "Presence checks failed. Inspect $log"
}
if($Voice){
    [regex]::Matches($body,'VOYAGER VOICE [^\r\n]+') | ForEach-Object {Write-Host $_.Value}
    if($body -notmatch 'VOYAGER VOICE PASS recognition=1 answer=1 playback=1 jaw=1 mute=1 cancel=1'){throw "Voice checks failed. Inspect $log"}
}
if($NoCaptures){
    if($body -notmatch 'TIMING frames=[1-9]'){throw "Missing frame sample. Inspect $log"}
}else{
    $scenes=@('Market','Shoulder','Armed','FirstPerson','Resident','ShipRecall')
    if($Voice){$scenes+='Spoken'}
    if($WithOllama){$scenes+='SmallTalk'}
    $photos=foreach($scene in $scenes){
        $path=Join-Path $folder "$scene.png"
        if((Get-Item -LiteralPath $path).Length -lt 30000){throw "Invalid image $path"}
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    }
    if(@($photos|Sort-Object -Unique).Count -ne $scenes.Count){throw "Duplicate screenshots. Inspect $folder"}
}
[regex]::Matches($body,'VOYAGER PRESENCE AUDIT [^\r\n]+') | ForEach-Object { Write-Host $_.Value }
Write-Host "Presence checks passed. $folder"
