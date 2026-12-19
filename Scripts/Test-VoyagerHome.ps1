param([switch]$Packaged,[switch]$Render)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$stamp=Get-Date -Format 'yyyyMMdd-HHmmss'
$evidence=Join-Path $root "Saved/HomeValidation/$stamp"
[IO.Directory]::CreateDirectory($evidence)|Out-Null
$editor='C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
$exe=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Binaries/Win64/Riftbound.exe'}else{$editor}
$savePaths=@('Saved/SaveGames/Voyager-Expedition.sav','Packaged/Riftbound/Windows/Riftbound/Saved/SaveGames/Voyager-Expedition.sav')|ForEach-Object{Join-Path $root $_}
function Hashes { @($savePaths|ForEach-Object{if(Test-Path -LiteralPath $_){(Get-FileHash -LiteralPath $_).Hash}else{'absent'}}) }
$before=Hashes
$log=Join-Path $evidence 'Home.log'
$captureRoot=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Saved/HomeAudit'}else{Join-Path $root 'Saved/HomeAudit'}
$args=@('/Game/Maps/Forest','-game','-unattended','-nosound','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerHomeAudit','-VoyagerAuditSeed=700001',('-abslog="'+$log+'"'))
if(!$Packaged){$args=@(('"'+(Join-Path $root 'Riftbound.uproject')+'"'))+$args}
if($Render){$args+=@('-windowed','-ResX=1600','-ResY=900','-VoyagerCapture','-ExecCmds="t.MaxFPS 60"')}else{$args+='-NullRHI'}
$started=[DateTime]::UtcNow;$timer=[Diagnostics.Stopwatch]::StartNew();$failure=$null;$process=$null;$text=''
try {
    $process=Start-Process -FilePath $exe -ArgumentList $args -WorkingDirectory $root -WindowStyle Hidden -PassThru
    while(!$process.HasExited -and $timer.Elapsed.TotalSeconds -lt 150){Start-Sleep -Milliseconds 500}
    if(!$process.HasExited){throw 'Home audit timed out.'}
    $text=Get-Content -LiteralPath $log -Raw
    if($process.ExitCode -ne 0 -or $text -notmatch 'VOYAGER HOME COMPLETE checks=24' -or $text -match 'VOYAGER HOME FAIL|Fatal error|Assertion failed|Failed to compile Material|Ensure condition failed'){throw 'Home audit failed; inspect Home.log.'}
    if($Render){foreach($name in @('SurfaceMap','MarketWalk','Apartment','KitchenTap','Drinking','Eating','Sitting','Sleeping','CitySkyline','ArchBridge','Wilderness','SystemMap','UrbanOrbit','BoulevardPark','CityDirectory')){
        $file=Get-Item -LiteralPath (Join-Path $captureRoot "$name.png")
        if($file.LastWriteTimeUtc -lt $started -or $file.Length -lt 10000){throw "Missing fresh capture: $name"}
        Copy-Item -LiteralPath $file.FullName -Destination $evidence
    }
    $resident=Join-Path $captureRoot 'Resident.png'
    if((Test-Path $resident) -and (Get-Item $resident).LastWriteTimeUtc -ge $started){Copy-Item -LiteralPath $resident -Destination $evidence}
    }
} catch {$failure=$_.Exception.Message}
finally {
    if($process -and !$process.HasExited){Stop-Process -Id $process.Id -Force}
    $after=Hashes
    if(($before -join ';') -ne ($after -join ';')){$failure='Normal expedition save changed during isolated audit.'}
    [pscustomobject]@{passed=($null -eq $failure);failure=$failure;packaged=[bool]$Packaged;rendered=[bool]$Render;seconds=$timer.Elapsed.TotalSeconds;saveHashesBefore=$before;saveHashesAfter=$after;log=$log}|ConvertTo-Json -Depth 4|Set-Content -LiteralPath (Join-Path $evidence 'Report.json')
}
if($failure){throw "$failure Evidence: $evidence"}
Write-Output "HOME AUDIT PASS: $evidence ($($timer.Elapsed.TotalSeconds.ToString('F2')) s)"
