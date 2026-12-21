param([switch]$Packaged,[int]$Port=7827)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$evidence=Join-Path $root ('Saved/HollowNetworkValidation/'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
[IO.Directory]::CreateDirectory($evidence)|Out-Null
$exe=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Binaries/Win64/Riftbound.exe'}else{'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe'}
$prefix=@();if(!$Packaged){$prefix=@(('"'+(Join-Path $root 'Riftbound.uproject')+'"'))}
$owned=[Collections.Generic.List[Diagnostics.Process]]::new()
$paths=@('Saved/SaveGames/Voyager-Expedition.sav','Packaged/Riftbound/Windows/Riftbound/Saved/SaveGames/Voyager-Expedition.sav')|ForEach-Object{Join-Path $root $_}
function Hashes { @($paths|ForEach-Object{if(Test-Path -LiteralPath $_){(Get-FileHash -LiteralPath $_).Hash}else{'absent'}}) }
$before=Hashes;$failure=$null;$timer=[Diagnostics.Stopwatch]::StartNew()
try {
 if(Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue){throw 'Vesper Hollow test port is already in use.'}
 for($i=0;$i -lt 2;$i++){
  $url=if($i -eq 0){'/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode?listen'}else{"127.0.0.1:$Port"}
  $log=Join-Path $evidence "Peer$i.log"
  $arguments=$prefix+@($url,'-game','-NullRHI','-nosound','-unattended','-NoSplash','-NoVoyagerLocalAI','-VoyagerHollowAudit','-VoyagerHollowNet','-VoyagerHollowVisit','-VoyagerHomeBase','-VoyagerAuditSeed=700001','-ExecCmds="t.MaxFPS 60"',"-port=$Port",('-abslog="'+$log+'"'))
  $owned.Add((Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru))
  if($i -eq 0){
   do {
    Start-Sleep -Milliseconds 500
    $text=if(Test-Path $log){Get-Content $log -Raw}else{''}
    if($owned[0].HasExited -or $timer.Elapsed.TotalSeconds -gt 45){throw 'Listen host did not finish startup.'}
   } until($text -match 'VOYAGER READY' -and $text -match "IpNetDriver listening on port $Port\b")
  }
 }
 $passed=$false
 while($timer.Elapsed.TotalSeconds -lt 120){
  $complete=0
  for($i=0;$i -lt 2;$i++){
   $log=Join-Path $evidence "Peer$i.log"
   $text=if(Test-Path $log){Get-Content $log -Raw}else{''}
   if($text -match 'VOYAGER HOLLOW NETWORK FAIL|FNetGUIDCache::SupportsObject:.*VoyagerHollow|Fatal error|Assertion failed|Ensure condition failed'){throw "Peer $i failed; inspect $log"}
   $role=if($i -eq 0){'HOST'}else{'CLIENT'}
   if($text -match "VOYAGER HOLLOW NETWORK $role lift ride PASS tower=18 apartment_level=1" -and
      $text -match "VOYAGER HOLLOW NETWORK $role PASS berth=1 scan=1 reboard=1"){$complete++}
   if($owned[$i].HasExited){throw "Peer $i exited unexpectedly."}
  }
  if($complete -eq 2){$passed=$true;break}
  Start-Sleep -Milliseconds 500
 }
 if(!$passed){throw 'Two-player Vesper Hollow test timed out.'}
}catch{$failure=$_.Exception.Message}
finally{
 foreach($p in $owned){if(!$p.HasExited){Stop-Process -Id $p.Id -Force;$null=$p.WaitForExit(5000)}}
 $after=Hashes;if(($before -join ';') -ne ($after -join ';')){$failure='Normal save changed during test.'}
 [pscustomobject]@{passed=($null -eq $failure);failure=$failure;packaged=[bool]$Packaged;players=2;seconds=$timer.Elapsed.TotalSeconds;saveHashesBefore=$before;saveHashesAfter=$after}|ConvertTo-Json -Depth 4|Set-Content (Join-Path $evidence 'Report.json')
}
if($failure){throw "$failure Evidence: $evidence"}
Write-Output "TWO-PLAYER HOLLOW PASS: $evidence"
