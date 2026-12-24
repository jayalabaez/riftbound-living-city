# Two isolated NullRHI processes run one guest's anti-air battle over loopback.
[CmdletBinding()]
param([switch]$Editor,[ValidateRange(1025,65535)][int]$Port=7832)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$dir=Join-Path $root ('Saved\VoyagerBastionNetAudit\'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$exe=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
if($Editor){$exe='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'}
function Start-BastionPeer([string]$Name,[string]$Address){
    $profile=Join-Path $dir $Name
    [IO.Directory]::CreateDirectory($profile)|Out-Null
    $flags=@($Address,'-game','-NullRHI','-nosound','-unattended','-NoSplash','-NoVoyagerLocalAI',
        '-VoyagerBastionAudit','-VoyagerBastionNet','-VoyagerBastionVisit','-VoyagerAuditSeed=700001',
        '-ExecCmds="t.MaxFPS 60"',('-UserDir="'+$profile+'"'),('-abslog="'+$dir+'\'+$Name+'.log"'))
    if($Editor){$flags=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$flags}
    if($Name -eq 'Host'){$flags+="-port=$Port"}
    Start-Process -FilePath $exe -ArgumentList $flags -WorkingDirectory $root -WindowStyle Hidden -PassThru
}
function Read-BastionPeer([string]$Name){
    $path=Join-Path $dir "$Name.log"
    if(!(Test-Path -LiteralPath $path)){return ''}
    $stream=[IO.File]::Open($path,'Open','Read',([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
    $reader=[IO.StreamReader]::new($stream)
    try{$reader.ReadToEnd()}finally{$reader.Dispose()}
}
function Get-BastionSquadSamples([string]$Log){
    foreach($line in [regex]::Matches($Log,'VOYAGER BASTION NET TEAM ms=(\d+) cm=([0-9,\-]+)')){
        $positions=[int[]]($line.Groups[2].Value.Split(','))
        if($positions.Count -ne 15){throw "Malformed squad sample. Inspect $dir"}
        [pscustomobject]@{Time=[long]$line.Groups[1].Value; Positions=$positions}
    }
}
function Test-BastionSquadPositions([string]$ServerLog,[string]$GuestLog){
    $authority=@(Get-BastionSquadSamples $ServerLog)
    $remote=@(Get-BastionSquadSamples $GuestLog)
    if($authority.Count -lt 8 -or $remote.Count -lt 8){throw "Incomplete garrison stream. Inspect $dir"}
    # Both peers share a PC clock. A client interpolates the two patrols
    # and the hunter independently behind the authoritative 20 Hz steps.
    # Compare against recent positions only, with tighter limits on the
    # stationary pilot and strike craft. Ignore initial replication jitter.
    $names=@('pilot','parked fighter','hunter','vault guard A','vault guard B')
    $tolerance=@(3,3,90,30,30)
    for($slot=0;$slot -lt 5;$slot++){
        $matched=0
        foreach($sample in $remote){
            foreach($frame in $authority){
                $age=$sample.Time-$frame.Time
                if($age -lt -60 -or $age -gt 450){continue}
                $distance=0
                for($k=3*$slot;$k -lt 3*$slot+3;$k++){
                    $delta=$frame.Positions[$k]-$sample.Positions[$k]
                    $distance+=$delta*$delta
                }
                if($distance -le $tolerance[$slot]*$tolerance[$slot]){$matched++;break}
            }
        }
        if($matched -lt [math]::Ceiling(.75*$remote.Count)){
            throw "Garrison mismatch for $($names[$slot]) at $matched of $($remote.Count) samples. Inspect $dir"
        }
    }
    Write-Host "Both peers registered the pilot, parked fighter, moving hunter and two vault guards. Position checks passed over $($remote.Count) remote samples."
}
$server=$null
$client=$null
$timer=[Diagnostics.Stopwatch]::StartNew()
Write-Host "Bastion multiplayer evidence $dir"
try{
    $server=Start-BastionPeer 'Host' '/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode?listen'
    while($timer.Elapsed.TotalSeconds -lt 145){
        $a=Read-BastionPeer 'Host'
        $b=Read-BastionPeer 'Client'
        if(($a+$b) -match 'VOYAGER BASTION NET FAIL|Fatal error|Ensure condition failed|Assertion failed|: Error:'){
            throw "Host or client failure. Inspect $dir"
        }
        if(!$client -and $a -match 'VOYAGER READY'){$client=Start-BastionPeer 'Client' "127.0.0.1:$Port"}
        if($server.HasExited -and (!$client -or $client.HasExited)){break}
        Start-Sleep -Milliseconds 350
    }
    if(!$client -or !$client.HasExited -or !$server.HasExited -or $server.ExitCode -ne 0 -or $client.ExitCode -ne 0){
        throw "Network flight timed out or exited abnormally. Inspect $dir"
    }
    $a=Read-BastionPeer 'Host'
    $b=Read-BastionPeer 'Client'
    Test-BastionSquadPositions $a $b
    if($a -notmatch 'VOYAGER BASTION NET HOST PASS mask=1 host=0 guest=45' -or
       $b -notmatch 'VOYAGER BASTION NET CLIENT LOCK' -or
       $b -notmatch 'VOYAGER BASTION NET CLIENT PASS mask=1 guest=45 shots=\d+'){throw "Missing Bastion result. Inspect $dir"}
    $shield=[regex]::Match($a,'VOYAGER BASTION NET HOST DAMAGE shield=(\d+)').Groups[1].Value
    if(!$shield -or [int]$shield -ge 100 -or $b -notmatch "VOYAGER BASTION NET CLIENT DAMAGE shield=$shield\b"){
        throw "Replicated tower damage mismatch. Inspect $dir"
    }
    Write-Host "Bastion network passed. Guest shield $shield, mask 1, guest cargo +45. Host unharmed and unpaid."
}finally{
    foreach($process in $client,$server){
        if($process -and !$process.HasExited){Stop-Process -InputObject $process -Force; $process.WaitForExit(10000)|Out-Null}
    }
}
