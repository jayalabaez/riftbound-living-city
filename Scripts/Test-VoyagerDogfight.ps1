param([switch]$Packaged,[switch]$Render,[switch]$Audio)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$stamp=Get-Date -Format 'yyyyMMdd-HHmmss'
$evidence=Join-Path $root "Saved/DogfightValidation/$stamp"
[IO.Directory]::CreateDirectory($evidence)|Out-Null
$editor='C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
$exe=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Binaries/Win64/Riftbound.exe'}else{$editor}
$savePaths=@('Saved/SaveGames/Voyager-Expedition.sav','Packaged/Riftbound/Windows/Riftbound/Saved/SaveGames/Voyager-Expedition.sav')|ForEach-Object{Join-Path $root $_}
function Hashes { @($savePaths|ForEach-Object{if(Test-Path -LiteralPath $_){(Get-FileHash -LiteralPath $_).Hash}else{'absent'}}) }
$before=Hashes
$log=Join-Path $evidence 'Dogfight.log'
$captureRoot=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Saved/DogfightAudit'}else{Join-Path $root 'Saved/DogfightAudit'}
$args=@('/Game/Maps/Forest','-game','-unattended','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerDogfightAudit','-ExecCmds="t.MaxFPS 60"',"-VoyagerAuditSeed=700001",('-abslog="'+$log+'"'))
if(!$Audio){$args+='-nosound'}
if(!$Packaged){$args=@(('"'+(Join-Path $root 'Riftbound.uproject')+'"'))+$args}
if($Render){$args+=@('-windowed','-ResX=1920','-ResY=1080','-VoyagerCapture')}else{$args+='-NullRHI'}
$started=[DateTime]::UtcNow;$timer=[Diagnostics.Stopwatch]::StartNew();$failure=$null;$process=$null;$text=''
$defence=@()
try {
    $process=Start-Process -FilePath $exe -ArgumentList $args -WorkingDirectory $root -WindowStyle Hidden -PassThru
    while(!$process.HasExited -and $timer.Elapsed.TotalSeconds -lt 180){Start-Sleep -Milliseconds 500}
    if(!$process.HasExited){throw 'Dogfight audit timed out.'}
    $text=Get-Content -LiteralPath $log -Raw
    if($process.ExitCode -ne 0 -or $text -notmatch 'VOYAGER DOGFIGHT COMPLETE' -or $text -notmatch 'VOYAGER DOGFIGHT TIMING' -or $text -match 'VOYAGER DOGFIGHT FAIL|Fatal error|Assertion failed|Failed to compile Material|Ensure condition failed|missing usage flag InstancedStaticMeshes'){throw 'Dogfight audit failed; inspect Dogfight.log.'}
    $timing=@($text -split '\r?\n'|Where-Object {$_ -match 'VOYAGER DOGFIGHT TIMING '})[-1]
    $timing=$timing.Substring($timing.IndexOf('{'))|ConvertFrom-Json
    if($timing.frames -lt 100 -or $timing.p95_ms -le 0){throw 'Insufficient dogfight frame samples.'}
    $outcomes='Hit','Flares','Roll','Reset'
    foreach($row in [regex]::Matches($text,'VOYAGER DOGFIGHT DEFENCE response=(\d+) shield=([\d.]+) lock=([\d.]+)')){
        if([int]$row.Groups[1].Value -ne $defence.Count){throw 'Unexpected missile defence test sequence.'}
        $defence+=[pscustomobject]@{case=$outcomes[$defence.Count];shield=[double]$row.Groups[2].Value;lock=[double]$row.Groups[3].Value}
    }
    if($defence.Count -ne $outcomes.Count){throw 'Incomplete missile defence checks.'}
    if($Render){foreach($name in @('Lock','Missile','Roll','Loop','Battle','Incoming','Flares')){
        $file=Get-Item -LiteralPath (Join-Path $captureRoot "$name.png")
        if($file.LastWriteTimeUtc -lt $started -or $file.Length -lt 10000){throw "Missing fresh capture: $name"}
        Copy-Item -LiteralPath $file.FullName -Destination $evidence
    }}
} catch {$failure=$_.Exception.Message}
finally {
    if($process -and !$process.HasExited){Stop-Process -Id $process.Id -Force}
    $after=Hashes
    if(($before -join ';') -ne ($after -join ';')){$failure='Normal expedition save changed during isolated audit.'}
    [pscustomobject]@{passed=($null -eq $failure);failure=$failure;packaged=[bool]$Packaged;rendered=[bool]$Render;audioRequested=[bool]$Audio;seconds=$timer.Elapsed.TotalSeconds;timing=$timing;defence=$defence;saveHashesBefore=$before;saveHashesAfter=$after;log=$log}|ConvertTo-Json -Depth 4|Set-Content -LiteralPath (Join-Path $evidence 'Report.json')
}
if($failure){throw "$failure Evidence: $evidence"}
Write-Output ($timing|ConvertTo-Json -Compress)
Write-Output "DOGFIGHT AUDIT PASS: $evidence ($($timer.Elapsed.TotalSeconds.ToString('F2')) s)"
