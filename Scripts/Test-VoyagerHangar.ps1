param([switch]$Packaged,[switch]$Render,[int]$Seed=700001,[switch]$FleetOnly,[switch]$HelmOnly)
$ErrorActionPreference='Stop'
if($FleetOnly -and $HelmOnly){throw 'Choose either the fleet exterior check or the helm check.'}
$root=[IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$stamp=Get-Date -Format 'yyyyMMdd-HHmmss'
$evidence=Join-Path $root "Saved/HangarValidation/$stamp"
[IO.Directory]::CreateDirectory($evidence)|Out-Null
$editor='C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
$exe=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Binaries/Win64/Riftbound.exe'}else{$editor}
$savePaths=@('Saved/SaveGames/Voyager-Expedition.sav','Packaged/Riftbound/Windows/Riftbound/Saved/SaveGames/Voyager-Expedition.sav')|ForEach-Object{Join-Path $root $_}
function Hashes { @($savePaths|ForEach-Object{if(Test-Path -LiteralPath $_){(Get-FileHash -LiteralPath $_).Hash}else{'absent'}}) }
$before=Hashes
$log=Join-Path $evidence 'Hangar.log'
$captureRoot=if($Packaged){Join-Path $root 'Packaged/Riftbound/Windows/Riftbound/Saved/HangarAudit'}else{Join-Path $root 'Saved/HangarAudit'}
$args=@('/Game/Maps/Forest','-game','-unattended','-nosound','-NoSplash','-NoScreenMessages','-NoVoyagerLocalAI','-VoyagerHangarAudit','-ExecCmds="t.MaxFPS 60"',"-VoyagerAuditSeed=$Seed",('-abslog="'+$log+'"'))
if(!$Packaged){$args=@(('"'+(Join-Path $root 'Riftbound.uproject')+'"'))+$args}
if($FleetOnly){$args+='-VoyagerFleetOnly'}
if($HelmOnly){$args+='-VoyagerHelmOnly'}
if($Render){$args+=@('-windowed','-ResX=1920','-ResY=1080','-VoyagerCapture')}else{$args+='-NullRHI'}
$started=[DateTime]::UtcNow;$timer=[Diagnostics.Stopwatch]::StartNew();$failure=$null;$process=$null;$text=''
try {
    $process=Start-Process -FilePath $exe -ArgumentList $args -WorkingDirectory $root -WindowStyle Hidden -PassThru
    while(!$process.HasExited -and $timer.Elapsed.TotalSeconds -lt 180){Start-Sleep -Milliseconds 500}
    if(!$process.HasExited){throw 'Hangar audit timed out.'}
    $text=Get-Content -LiteralPath $log -Raw
    $completed=if($FleetOnly){$text -match 'VOYAGER HANGAR FLEET COMPLETE'}
        elseif($HelmOnly){$text -match 'VOYAGER HANGAR HELM COMPLETE'}
        else{$text -match 'VOYAGER HANGAR COMPLETE' -and $text -match 'VOYAGER HANGAR INTERCEPTOR PASS'}
    if($process.ExitCode -ne 0 -or !$completed -or $text -match 'VOYAGER HANGAR FAIL|Fatal error|Assertion failed|Failed to compile Material|Ensure condition failed|missing usage flag InstancedStaticMeshes'){throw 'Hangar audit failed; inspect Hangar.log.'}
    $captures=@('Menu','Fleet','OpenRoof','Peregrine')
    foreach($model in @('Kestrel','Odyssey','Swift','Peregrine')){
        if($text -notmatch "VOYAGER HANGAR HULL PASS $model "){throw "Missing hull validation for $model"}
        $captures+="Hull$model"
        if(!$FleetOnly){
            if($text -notmatch "VOYAGER HANGAR HELM PASS $model buttons=6"){throw "Missing cockpit controls for $model"}
            $captures+=@("Helm$model","Panel$model","Systems$model")
        }
    }
    if(!$FleetOnly -and !$HelmOnly){$captures+=@('PeregrineCockpit','PeregrineChase','Living','Galley','Bunk','Washroom','Launch','Hillside')}
    if($Render){foreach($name in $captures){
        $file=Get-Item -LiteralPath (Join-Path $captureRoot "$name.png")
        if($file.LastWriteTimeUtc -lt $started -or $file.Length -lt 10000){throw "Missing fresh capture: $name"}
        Copy-Item -LiteralPath $file.FullName -Destination $evidence
    }}
} catch {$failure=$_.Exception.Message}
finally {
    if($process -and !$process.HasExited){Stop-Process -Id $process.Id -Force}
    $after=Hashes
    if(($before -join ';') -ne ($after -join ';')){$failure='Normal expedition save changed during isolated audit.'}
    [pscustomobject]@{passed=($null -eq $failure);failure=$failure;packaged=[bool]$Packaged;rendered=[bool]$Render;seed=$Seed;fleetOnly=[bool]$FleetOnly;helmOnly=[bool]$HelmOnly;seconds=$timer.Elapsed.TotalSeconds;saveHashesBefore=$before;saveHashesAfter=$after;log=$log}|ConvertTo-Json -Depth 4|Set-Content -LiteralPath (Join-Path $evidence 'Report.json')
}
if($failure){throw "$failure Evidence: $evidence"}
$suite=if($FleetOnly){'HANGAR FLEET'}elseif($HelmOnly){'HANGAR HELM'}else{'HANGAR'}
Write-Output "$suite AUDIT PASS: $evidence ($($timer.Elapsed.TotalSeconds.ToString('F2')) s)"
