# Two isolated NullRHI processes run one guest's sidearm shots over loopback.
[CmdletBinding()]
param([switch]$Editor,[switch]$Bleed,[ValidateRange(1025,65535)][int]$Port=7846,[switch]$Injury,[switch]$Salvage,[switch]$Shotgun)
$ErrorActionPreference='Stop'
if(@($Injury,$Bleed,$Salvage,$Shotgun | Where-Object {$_}).Count -gt 1){throw 'Use one of -Injury, -Bleed, -Salvage or -Shotgun.'}
$root=Split-Path -Parent $PSScriptRoot
$dir=Join-Path $root ('Saved\VoyagerTraumaNetAudit\'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$exe=Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
if($Editor){$exe='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'}
function Start-TraumaPeer([string]$Name,[string]$Address){
    $profile=Join-Path $dir $Name
    [IO.Directory]::CreateDirectory($profile)|Out-Null
    $flags=@($Address,'-game','-NullRHI','-nosound','-unattended','-NoSplash','-NoVoyagerLocalAI',
        '-VoyagerTraumaAudit','-VoyagerTraumaNet','-VoyagerBastionVisit','-VoyagerAuditSeed=700001',
        '-ExecCmds="t.MaxFPS 60, voyager.Gore 2"',('-UserDir="'+$profile+'"'),('-abslog="'+$dir+'\'+$Name+'.log"'))
    if($Editor){$flags=@('"'+(Join-Path $root 'Riftbound.uproject')+'"')+$flags}
    if($Bleed){$flags+='-TraumaNetBleed'}
    if($Salvage){$flags+='-TraumaNetSalvage'}
    if($Shotgun){$flags+='-TraumaNetShotgun'}
    if($Injury){$flags+='-TraumaNetInjury'}
    if($Name -eq 'Host'){$flags+="-port=$Port"}
    Start-Process -FilePath $exe -ArgumentList $flags -WorkingDirectory $root -WindowStyle Hidden -PassThru
}
function Read-TraumaPeer([string]$Name){
    $path=Join-Path $dir "$Name.log"
    if(!(Test-Path -LiteralPath $path)){return ''}
    $stream=[IO.File]::Open($path,'Open','Read',([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
    $reader=[IO.StreamReader]::new($stream)
    try{$reader.ReadToEnd()}finally{$reader.Dispose()}
}
$server=$null
$client=$null
$timer=[Diagnostics.Stopwatch]::StartNew()
Write-Host "Trauma multiplayer evidence $dir"
try{
    $server=Start-TraumaPeer 'Host' '/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode?listen'
    while($timer.Elapsed.TotalSeconds -lt 145){
        $a=Read-TraumaPeer 'Host'
        $b=Read-TraumaPeer 'Client'
        if(($a+$b) -match 'VOYAGER TRAUMA NET FAIL|Fatal error|Ensure condition failed|Assertion failed|: Error:'){
            throw "Host or client failure. Inspect $dir"
        }
        if(!$client -and $a -match 'VOYAGER READY'){$client=Start-TraumaPeer 'Client' "127.0.0.1:$Port"}
        if($server.HasExited -and (!$client -or $client.HasExited)){break}
        Start-Sleep -Milliseconds 350
    }
    if(!$client -or !$client.HasExited -or !$server.HasExited -or $server.ExitCode -ne 0 -or $client.ExitCode -ne 0){
        throw "Network precision test timed out or exited abnormally. Inspect $dir"
    }
    $a=Read-TraumaPeer 'Host'
    $b=Read-TraumaPeer 'Client'
    if($Shotgun){
        if($a -notmatch 'VOYAGER TRAUMA NET HOST DEPLOY slot=4' -or
           ([regex]::Matches($b,'VOYAGER TRAUMA NET CLIENT FIRED slot=4')).Count -ne 1 -or
           $a -notmatch 'VOYAGER TRAUMA NET HOST SHOTGUN PASS equipped=1 shotguns=1 cells=12 reward=12 host=0' -or
           $b -notmatch 'VOYAGER TRAUMA NET CLIENT SHOTGUN PASS equipped=1 shotguns=1 cells=12 reward=12 requests=2'){
            throw "Network shotgun pickup missing or inconsistent. Inspect $dir"
        }
        Write-Host 'Both peers confirmed one equipped shotgun and 12 cells from two guest interactions. Host inventory unchanged.'
        return
    }
    if($Salvage){
        if($a -notmatch 'VOYAGER TRAUMA NET HOST SALVAGE PASS rifles=1 cells=18 host=0' -or
           $b -notmatch 'VOYAGER TRAUMA NET CLIENT SALVAGE PASS rifles=1 cells=18 requests=2'){
            throw "Guest pickup missing or inconsistent. Inspect $dir"
        }
        Write-Host 'Network salvage passed. Two guest interactions, one rifle, 18 cells and no grant to the host.'
        return
    }
    if($Injury){
        $expected='INJURY PASS leg_hp=92 arm_hp=(\d+) crawl=1 rise=1 aid=2 disarmed=1 cells=2 reward=0'
        $hostResult=[regex]::Match($a,('VOYAGER TRAUMA NET HOST '+$expected))
        $guestResult=[regex]::Match($b,('VOYAGER TRAUMA NET CLIENT '+$expected))
        if(!$hostResult.Success -or !$guestResult.Success -or
           $hostResult.Groups[1].Value -ne $guestResult.Groups[1].Value -or
           ([regex]::Matches($b,'VOYAGER TRAUMA NET CLIENT FIRED slot=3')).Count -ne 2){
            throw "Guest injury result missing or inconsistent. Inspect $dir"
        }
        Write-Host "Network injuries passed. Both peers saw the guard crawl, apply pressure, rise and lose the rifle after a second hit. Guest spent two cells, guard ended at $($hostResult.Groups[1].Value) HP."
        return
    }
    if($Bleed){
        if($a -notmatch 'VOYAGER TRAUMA NET HOST RESOLVED slot=3 ammo=3 reward=12' -or
           $a -notmatch 'VOYAGER TRAUMA NET HOST BLEED PASS serial=4 mask=8 hp=0 host=0 guest=12' -or
           ([regex]::Matches($b,'VOYAGER TRAUMA NET CLIENT FIRED slot=3')).Count -ne 3 -or
           $b -notmatch 'VOYAGER TRAUMA NET CLIENT BLEED PASS serial=4 mask=8 hp=0 guest=12 shots=3'){
            throw "Guest bleed result missing or inconsistent. Inspect $dir"
        }
        Write-Host "Network bleeding passed. Host and guest saw the drain and subsequent death. Guest spent three cells and received 12 minerals."
        return
    }
    if($a -notmatch 'VOYAGER TRAUMA NET HOST RESOLVED slot=3 ammo=1 reward=12' -or
       $a -notmatch 'VOYAGER TRAUMA NET HOST PASS serial=1 sever=2 hidden=1 mask=8 hp=0 host=0 guest=12' -or
       ([regex]::Matches($b,'VOYAGER TRAUMA NET CLIENT FIRED slot=3')).Count -ne 1 -or
       $b -notmatch 'VOYAGER TRAUMA NET CLIENT PASS serial=1 sever=2 hidden=1 mask=8 hp=0 guest=12 shots=1'){
        throw "Guest precision result missing or inconsistent. Inspect $dir"
    }
    Write-Host "Precision network passed. Both peers saw a single fatal head hit on guard 3. Guest lost one cell and received 12 minerals. Host unaffected."
}finally{
    foreach($process in $client,$server){
        if($process -and !$process.HasExited){Stop-Process -InputObject $process -Force; $process.WaitForExit(10000)|Out-Null}
    }
}
