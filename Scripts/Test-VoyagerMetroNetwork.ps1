param([switch]$Packaged,[int]$Port=7798)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$evidence=Join-Path $root ('Saved/MetroNetworkValidation/'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
[IO.Directory]::CreateDirectory($evidence)|Out-Null
$exe=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Binaries/Win64/Riftbound.exe'}else{'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe'}
$prefix=@();if(!$Packaged){$prefix=@(('"'+(Join-Path $root 'Riftbound.uproject')+'"'))}
$owned=[Collections.Generic.List[Diagnostics.Process]]::new()
$paths=@('Saved/SaveGames/Voyager-Expedition.sav','Packaged/Riftbound/Windows/Riftbound/Saved/SaveGames/Voyager-Expedition.sav')|ForEach-Object{Join-Path $root $_}
function Hashes { @($paths|ForEach-Object{if(Test-Path -LiteralPath $_){(Get-FileHash -LiteralPath $_).Hash}else{'absent'}}) }
$before=Hashes;$failure=$null;$timer=[Diagnostics.Stopwatch]::StartNew()
try {
 if(Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue){throw 'Metro test port is already in use.'}
 for($i=0;$i -lt 4;$i++){
  $url=if($i -eq 0){'/Game/Maps/Forest?game=/Script/Riftbound.VoyagerGameMode?listen'}else{"127.0.0.1:$Port"}
  $log=Join-Path $evidence "Peer$i.log"
  $arguments=$prefix+@($url,'-game','-NullRHI','-nosound','-unattended','-NoSplash','-NoVoyagerLocalAI','-VoyagerMetroNetAudit','-VoyagerAuditSeed=700001','-ExecCmds="t.MaxFPS 60"',"-port=$Port",('-abslog="'+$log+'"'))
  $owned.Add((Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru))
  if($i -eq 0){Start-Sleep -Seconds 12}
 }
 $passed=$false
 while($timer.Elapsed.TotalSeconds -lt 250){
  $complete=0
  for($i=0;$i -lt 4;$i++){
   $log=Join-Path $evidence "Peer$i.log"
   $text=if(Test-Path $log){Get-Content $log -Raw}else{''}
   if($text -match 'VOYAGER METRO NETWORK FAIL|Fatal error|Assertion failed|Ensure condition failed'){throw "Peer $i failed; inspect $log"}
   if($text -match 'VOYAGER METRO NETWORK (HOST|CLIENT) PASS'){$complete++}
   if($owned[$i].HasExited){throw "Peer $i exited unexpectedly."}
  }
  if($complete -eq 4){$passed=$true;break}
  Start-Sleep -Milliseconds 500
 }
 if(!$passed){throw 'Four-player metro test timed out.'}
}catch{$failure=$_.Exception.Message}
finally{
 foreach($p in $owned){if(!$p.HasExited){Stop-Process -Id $p.Id -Force}}
 $after=Hashes;if(($before -join ';') -ne ($after -join ';')){$failure='Normal save changed during test.'}
 [pscustomobject]@{passed=($null -eq $failure);failure=$failure;packaged=[bool]$Packaged;players=4;seconds=$timer.Elapsed.TotalSeconds;saveHashesBefore=$before;saveHashesAfter=$after}|ConvertTo-Json -Depth 4|Set-Content (Join-Path $evidence 'Report.json')
}
if($failure){throw "$failure Evidence: $evidence"}
Write-Output "FOUR-PLAYER METRO PASS: $evidence"
