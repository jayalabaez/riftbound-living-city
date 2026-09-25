param([switch]$Packaged,[switch]$Render)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$folder=Join-Path $root ('Saved/ArcologyValidation/'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $folder | Out-Null
$log=Join-Path $folder 'Arcology.log'
$saves=@('Saved/SaveGames/Voyager-Expedition.sav','Packaged/Riftbound/Windows/Riftbound/Saved/SaveGames/Voyager-Expedition.sav')
function Hashes { @($saves|ForEach-Object{$p=Join-Path $root $_;if(Test-Path -LiteralPath $p){(Get-FileHash -LiteralPath $p).Hash}else{'absent'}}) }
$before=Hashes
$exe=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Binaries/Win64/Riftbound.exe'}else{'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'}
$arguments=@('/Game/Maps/Forest','-game','-unattended','-nosound','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerArcologyAudit','-VoyagerAuditSeed=700001',('-abslog="'+$log+'"'))
if(!$Packaged){$arguments=@(('"'+(Join-Path $root 'Riftbound.uproject')+'"'))+$arguments}
if($Render){$arguments+=@('-windowed','-ResX=1600','-ResY=900','-VoyagerCapture')}else{$arguments+='-NullRHI'}
$watch=[Diagnostics.Stopwatch]::StartNew();$failure=$null;$process=$null;$started=[DateTime]::UtcNow
try {
    $process=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru
    while(!$process.HasExited -and $watch.Elapsed.TotalSeconds -lt 150){Start-Sleep -Milliseconds 500}
    if(!$process.HasExited){throw 'Arcology audit timed out.'}
    $text=Get-Content -LiteralPath $log -Raw
    if($process.ExitCode -ne 0 -or $text -notmatch 'VOYAGER ARCOLOGY COMPLETE' -or $text -match 'VOYAGER ARCOLOGY FAIL|Fatal error|Assertion failed|Ensure condition failed'){throw 'Arcology runtime audit failed.'}
    if($Render){$captures=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Saved/ArcologyAudit'}else{Join-Path $root 'Saved/ArcologyAudit'}
        foreach($name in @('HighFloorIntact','HighFloorBreach','HighFloorCollapse','GalleryArrival')){$file=Get-Item -LiteralPath (Join-Path $captures ($name+'.png'));if($file.LastWriteTimeUtc -lt $started){throw 'Stale capture.'};Copy-Item -LiteralPath $file.FullName -Destination $folder}}
}catch{$failure=$_.Exception.Message}
finally{
    if($process -and !$process.HasExited){Stop-Process -Id $process.Id -Force}
    $after=Hashes;if(($before -join ';') -ne ($after -join ';')){$failure='Normal expedition save was modified.'}
    [pscustomobject]@{passed=($null -eq $failure);failure=$failure;packaged=[bool]$Packaged;rendered=[bool]$Render;seconds=$watch.Elapsed.TotalSeconds;saveHashesBefore=$before;saveHashesAfter=$after;log=$log}|ConvertTo-Json -Depth 4|Set-Content -LiteralPath (Join-Path $folder 'Report.json')
}
if($failure){throw "$failure Evidence: $folder"}
Write-Output "ARCOLOGY AUDIT PASS: $folder"
