param([switch]$Packaged,[switch]$Render)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$stamp=Get-Date -Format 'yyyyMMdd-HHmmss'
$evidence=Join-Path $root "Saved/HollowValidation/$stamp"
[IO.Directory]::CreateDirectory($evidence)|Out-Null
$editor='C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
$exe=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Binaries/Win64/Riftbound.exe'}else{$editor}
$savePaths=@('Saved/SaveGames/Voyager-Expedition.sav','Packaged/Riftbound/Windows/Riftbound/Saved/SaveGames/Voyager-Expedition.sav')|ForEach-Object{Join-Path $root $_}
function Get-ExpeditionHashes { @($savePaths|ForEach-Object{if(Test-Path -LiteralPath $_){(Get-FileHash -LiteralPath $_).Hash}else{'absent'}}) }
$before=Get-ExpeditionHashes
$log=Join-Path $evidence 'Hollow.log'
$captureRoot=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Saved/HollowAudit'}else{Join-Path $root 'Saved/HollowAudit'}
$arguments=@('/Game/Maps/Forest','-game','-unattended','-nosound','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerHollowAudit','-VoyagerAuditSeed=700001','-VoyagerHomeBase','-VoyagerHollowVisit','-ExecCmds="t.MaxFPS 60"',('-abslog="'+$log+'"'))
if(!$Packaged){$arguments=@(('"'+(Join-Path $root 'Riftbound.uproject')+'"'))+$arguments}
if($Render){$arguments+=@('-windowed','-ResX=1920','-ResY=1080','-VoyagerCapture')}else{$arguments+='-NullRHI'}
$started=[DateTime]::UtcNow
$timer=[Diagnostics.Stopwatch]::StartNew()
$failure=$null
$process=$null
$timing=@()
$pedestrians=0
try {
    $process=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru
    while(!$process.HasExited -and $timer.Elapsed.TotalSeconds -lt 200){Start-Sleep -Milliseconds 500}
    if(!$process.HasExited){throw 'Vesper Hollow audit timed out.'}
    $text=Get-Content -LiteralPath $log -Raw
    if($process.ExitCode -ne 0 -or $text -notmatch 'VOYAGER HOLLOW COMPLETE' -or
       $text -match 'VOYAGER HOLLOW FAIL|Fatal error|Assertion failed|Failed to compile Material|Ensure condition failed|missing usage flag InstancedStaticMeshes'){
        throw 'Vesper Hollow audit failed. Inspect Hollow.log.'
    }
    foreach($row in [regex]::Matches($text,'VOYAGER HOLLOW TIMING (\{[^\r\n]+\})')){
        $timing+=($row.Groups[1].Value|ConvertFrom-Json)
    }
    if($timing.Count -ne 3 -or $timing[0].scene -ne 'flight' -or $timing[1].scene -ne 'market' -or $timing[2].scene -ne 'interiors'){throw 'Missing frame samples.'}
    if($text -notmatch 'VOYAGER HOLLOW MARKET pedestrians=(\d+)'){throw 'Missing crowd check.'}
    $pedestrians=[int]$Matches[1]
    if($Render){foreach($name in @('Outside','Cavern','Port','Market','Tideglass','Amethyst','Lobby','Lift','Apartment','Exit')){
        $file=Get-Item -LiteralPath (Join-Path $captureRoot "$name.png")
        if($file.LastWriteTimeUtc -lt $started -or $file.Length -lt 10000){throw "Missing fresh capture $name"}
        Copy-Item -LiteralPath $file.FullName -Destination $evidence
    }}
} catch {$failure=$_.Exception.Message}
finally {
    if($process -and !$process.HasExited){Stop-Process -Id $process.Id -Force}
    $after=Get-ExpeditionHashes
    if(($before -join ';') -ne ($after -join ';')){$failure='Normal expedition save changed during isolated audit.'}
    [pscustomobject]@{
        passed=($null -eq $failure)
        failure=$failure
        packaged=[bool]$Packaged
        rendered=[bool]$Render
        seconds=$timer.Elapsed.TotalSeconds
        timing=$timing
        pedestrians=$pedestrians
        saveHashesBefore=$before
        saveHashesAfter=$after
        log=$log
    }|ConvertTo-Json -Depth 4|Set-Content -LiteralPath (Join-Path $evidence 'Report.json')
}
if($failure){throw "$failure Evidence at $evidence"}
Write-Output ($timing|ConvertTo-Json -Compress)
Write-Output "VESPER HOLLOW AUDIT PASS $evidence ($($timer.Elapsed.TotalSeconds.ToString('F2')) s)"
