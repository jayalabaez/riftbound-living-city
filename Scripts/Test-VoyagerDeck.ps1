param([switch]$Packaged,[switch]$Render,[int]$Seed=1,[string]$BaselineLog)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$stamp=Get-Date -Format 'yyyyMMdd-HHmmss'
$evidence=Join-Path $root "Saved/DeckValidation/$stamp"
[IO.Directory]::CreateDirectory($evidence)|Out-Null
$editor='C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
$exe=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Binaries/Win64/Riftbound.exe'}else{$editor}
$savePaths=@('Saved/SaveGames/Voyager-Expedition.sav','Packaged/Riftbound/Windows/Riftbound/Saved/SaveGames/Voyager-Expedition.sav')|ForEach-Object{Join-Path $root $_}
function Hashes { @($savePaths|ForEach-Object{if(Test-Path -LiteralPath $_){(Get-FileHash -LiteralPath $_).Hash}else{'absent'}}) }
# Packages predating the instrument displays logged no individual frame times.
# Their steps 4 and 5 still bracket precisely the same capped, screenshot-free
# ascent. UE log frame numbers wrap every 1000 frames (~16.7 s at the cap).
function Get-DeckAscentMean([string]$LogText) {
    $points=[regex]::Matches($LogText,'\[(\d{4}\.\d\d\.\d\d-\d\d\.\d\d\.\d\d:\d{3})\]\[\s*(\d+)\]LogTemp: Display: VOYAGER DECK PASS step=([45]) ')
    if($points.Count -ne 2 -or $points[0].Groups[3].Value -ne '4' -or $points[1].Groups[3].Value -ne '5'){throw 'Ascent interval missing or ambiguous.'}
    $culture=[Globalization.CultureInfo]::InvariantCulture
    $start=[datetime]::ParseExact($points[0].Groups[1].Value,'yyyy.MM.dd-HH.mm.ss:fff',$culture)
    $stop=[datetime]::ParseExact($points[1].Groups[1].Value,'yyyy.MM.dd-HH.mm.ss:fff',$culture)
    $seconds=($stop-$start).TotalSeconds
    $frames=(1000+[int]$points[1].Groups[2].Value-[int]$points[0].Groups[2].Value)%1000
    if($seconds -le 0 -or $seconds -ge (1000/60) -or $frames -le 0){throw 'Cannot resolve the logged frame counter for the ascent.'}
    return [pscustomobject]@{frames=$frames;seconds=$seconds;fps=[Math]::Round($frames/$seconds,3)}
}
$comparison=$null
$timing=$null
if($BaselineLog){
    $old=Get-Content -LiteralPath $BaselineLog -Raw
    if(!$Render -or $old -notmatch 'VOYAGER DECK COMPLETE' -or $old -notmatch "-VoyagerAuditSeed=$Seed\b" -or
       $old -notmatch 't\.MaxFPS 60' -or $old -notmatch '-ResX=1920 -ResY=1080 -VoyagerCapture'){
        throw 'Compare rendered deck logs with the same seed, 1080p resolution and 60 FPS cap.'
    }
    $comparison=[pscustomobject]@{log=$BaselineLog;before=(Get-DeckAscentMean $old);after=$null}
}
$before=Hashes
$log=Join-Path $evidence 'Deck.log'
$captureRoot=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Saved/DeckAudit'}else{Join-Path $root 'Saved/DeckAudit'}
$args=@('/Game/Maps/Forest','-game','-unattended','-nosound','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerDeckAudit','-ExecCmds="t.MaxFPS 60"',"-VoyagerAuditSeed=$Seed",('-abslog="'+$log+'"'))
if(!$Packaged){$args=@(('"'+(Join-Path $root 'Riftbound.uproject')+'"'))+$args}
if($Render){$args+=@('-windowed','-ResX=1920','-ResY=1080','-VoyagerCapture')}else{$args+='-NullRHI'}
$started=[DateTime]::UtcNow;$timer=[Diagnostics.Stopwatch]::StartNew();$failure=$null;$process=$null;$text=''
try {
    $process=Start-Process -FilePath $exe -ArgumentList $args -WorkingDirectory $root -WindowStyle Hidden -PassThru
    while(!$process.HasExited -and $timer.Elapsed.TotalSeconds -lt 180){Start-Sleep -Milliseconds 500}
    if(!$process.HasExited){throw 'Deck audit timed out.'}
    $text=Get-Content -LiteralPath $log -Raw
    if($process.ExitCode -ne 0 -or $text -notmatch 'VOYAGER DECK COMPLETE' -or $text -notmatch 'VOYAGER DECK POINTER PASS' -or $text -match 'VOYAGER DECK FAIL|Fatal error|Assertion failed|Failed to compile Material|Ensure condition failed|missing usage flag InstancedStaticMeshes'){throw 'Deck audit failed; inspect Deck.log.'}
    if($text -notmatch 'VOYAGER DECK ASCENT (\{[^\r\n]+\})'){throw 'Missing cockpit ascent timing.'}
    $timing=$Matches[1]|ConvertFrom-Json
    if($timing.frames -lt 2 -or $timing.p95_ms -le 0){throw 'Invalid cockpit ascent samples.'}
    if($comparison){
        $comparison.after=Get-DeckAscentMean $text
        if($comparison.after.frames -ne $timing.frames){throw 'Wall-frame and UE log sample counts disagree.'}
    }
    if($Render){foreach($name in @('DeckEntry','Bridge','Underway','Exterior','Gallery','FlightPanel')){
        $file=Get-Item -LiteralPath (Join-Path $captureRoot "$name.png")
        if($file.LastWriteTimeUtc -lt $started -or $file.Length -lt 10000){throw "Missing fresh capture: $name"}
        Copy-Item -LiteralPath $file.FullName -Destination $evidence
    }}
} catch {$failure=$_.Exception.Message}
finally {
    if($process -and !$process.HasExited){Stop-Process -Id $process.Id -Force}
    $after=Hashes
    if(($before -join ';') -ne ($after -join ';')){$failure='Normal expedition save changed during isolated audit.'}
    [pscustomobject]@{passed=($null -eq $failure);failure=$failure;packaged=[bool]$Packaged;rendered=[bool]$Render;seed=$Seed;ascent=$timing;comparison=$comparison;seconds=$timer.Elapsed.TotalSeconds;saveHashesBefore=$before;saveHashesAfter=$after;log=$log}|ConvertTo-Json -Depth 4|Set-Content -LiteralPath (Join-Path $evidence 'Report.json')
}
if($failure){throw "$failure Evidence: $evidence"}
Write-Output ($timing|ConvertTo-Json -Compress)
if($comparison){Write-Output ($comparison|ConvertTo-Json -Compress)}
Write-Output "DECK AUDIT PASS: $evidence ($($timer.Elapsed.TotalSeconds.ToString('F2')) s)"
