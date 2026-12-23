# Two isolated NullRHI processes run one guest's challenge over loopback.
[CmdletBinding()]
param([switch]$Editor,[ValidateRange(1025,65535)][int]$Port=7817)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$dir=Join-Path $root ('Saved\VoyagerRushNetAudit\'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$exe=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
if($Editor){$exe='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'}
function Start-RushPeer([string]$Name,[string]$Address){
    $profile=Join-Path $dir $Name
    [IO.Directory]::CreateDirectory($profile)|Out-Null
    $flags=@($Address,'-game','-NullRHI','-nosound','-unattended','-NoSplash','-NoVoyagerLocalAI',
        '-VoyagerRushAudit','-VoyagerRushNet','-VoyagerNatureVisit','-VoyagerAuditSeed=700001',
        '-ExecCmds="t.MaxFPS 60"',('-UserDir="'+$profile+'"'),('-abslog="'+$dir+'\'+$Name+'.log"'))
    if($Editor){$flags=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$flags}
    if($Name -eq 'Host'){$flags+="-port=$Port"}
    Start-Process -FilePath $exe -ArgumentList $flags -WorkingDirectory $root -WindowStyle Hidden -PassThru
}
function Read-RushPeer([string]$Name){
    $path=Join-Path $dir "$Name.log"
    if(!(Test-Path -LiteralPath $path)){return ''}
    $stream=[IO.File]::Open($path,'Open','Read',([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
    $reader=[IO.StreamReader]::new($stream)
    try{$reader.ReadToEnd()}finally{$reader.Dispose()}
}
$server=$null
$client=$null
$timer=[Diagnostics.Stopwatch]::StartNew()
Write-Host "Skyline Rush multiplayer evidence $dir"
try{
    $server=Start-RushPeer 'Host' '/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode?listen'
    while($timer.Elapsed.TotalSeconds -lt 145){
        $a=Read-RushPeer 'Host'
        $b=Read-RushPeer 'Client'
        if(($a+$b) -match 'VOYAGER RUSH NET FAIL|Fatal error|Ensure condition failed|Assertion failed|: Error:'){
            throw "Host or client failure. Inspect $dir"
        }
        if(!$client -and $a -match 'VOYAGER READY'){$client=Start-RushPeer 'Client' "127.0.0.1:$Port"}
        if($server.HasExited -and (!$client -or $client.HasExited)){break}
        Start-Sleep -Milliseconds 350
    }
    if(!$client -or !$client.HasExited -or !$server.HasExited -or $server.ExitCode -ne 0 -or $client.ExitCode -ne 0){
        throw "Network flight timed out or exited abnormally. Inspect $dir"
    }
    $a=Read-RushPeer 'Host'
    $b=Read-RushPeer 'Client'
    if($a -notmatch 'VOYAGER RUSH NET HOST PASS' -or $a -notmatch 'VOYAGER RUSH NET HOST EPOCH RESET' -or
       $b -notmatch 'VOYAGER RUSH NET CLIENT PASS' -or $b -notmatch 'VOYAGER RUSH NET CLIENT READY' -or
       $b -notmatch 'VOYAGER RUSH NET CLIENT ABORT'){throw "Incomplete challenge. Inspect $dir"}
    $score=[regex]::Match($a,'VOYAGER RUSH NET HOST GATE score=([1-9]\d*)').Groups[1].Value
    if(!$score -or $b -notmatch "VOYAGER RUSH NET CLIENT GATE score=$score\b"){throw "Replicated score mismatch. Inspect $dir"}
    Write-Host "Skyline Rush network passed. Guest score $score, host isolated, abort and flight reset verified."
}finally{
    foreach($process in $client,$server){
        if($process -and !$process.HasExited){Stop-Process -InputObject $process -Force; $process.WaitForExit(10000)|Out-Null}
    }
}
