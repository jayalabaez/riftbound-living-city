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
