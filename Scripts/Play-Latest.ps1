<#
.SYNOPSIS
    Plays Voyager on the newest code, at the Asterion home city, with your normal progress.

.DESCRIPTION
    The standalone game keeps your expedition save, but it only contains code and content
    from the last time it was packaged. This launcher compares that package with the newest
    file under Source, Content, Config and the project descriptor, and repackages first
    when anything is newer. Before the first launch of a newly built package it copies
    your expedition save into Backups. If packaging fails, it says so and starts the
    current editor build instead, which uses the separate editor save.

.PARAMETER NoLaunch
    Bring the package up to date without starting the game.
.PARAMETER Quality
    Low, Medium or High graphics; Saved keeps the choice made in the Escape menu.
#>
[CmdletBinding()]
param(
    [switch]$NoLaunch,
    [ValidateSet('Saved','Low','Medium','High')][string]$Quality = 'Saved'
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$packagedGame = Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$packagedPak = Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Content\Paks\Riftbound-Windows.pak'
$packagedSave = Join-Path $root 'Packaged\Riftbound\Windows\Riftbound\Saved\SaveGames\Voyager-Expedition.sav'
# Package.ps1 leaves byte-identical files untouched, so the pak's own timestamp can be older
# than a source edit even in a current package. The stamp records when packaging started.
$stampPath = Join-Path $root 'Packaged\Riftbound\Windows\PackagedFrom.txt'

function Get-NewestInput {
    $newest = (Get-Item -LiteralPath (Join-Path $root 'Riftbound.uproject')).LastWriteTimeUtc
    $descriptor = Get-Item -LiteralPath (Join-Path $root 'Plugins/RiftboundACE/RiftboundACE.uplugin')
    if ($descriptor.LastWriteTimeUtc -gt $newest) { $newest = $descriptor.LastWriteTimeUtc }
    foreach ($folder in @('Source','Content','Config','Plugins/RiftboundACE/Source','Plugins/RiftboundACE/ThirdParty')) {
        $path = Join-Path $root $folder
        if (-not (Test-Path -LiteralPath $path)) { continue }
        $latest = Get-ChildItem -LiteralPath $path -Recurse -File -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
        if ($latest -and $latest.LastWriteTimeUtc -gt $newest) { $newest = $latest.LastWriteTimeUtc }
    }
    return $newest
}

function Test-PackageCurrent {
    if (-not (Test-Path -LiteralPath $packagedGame) -or -not (Test-Path -LiteralPath $packagedPak)) { return $false }
    if (Test-Path -LiteralPath $stampPath) {
        $built = [DateTime]::Parse((Get-Content -LiteralPath $stampPath -Raw).Trim(),
            [Globalization.CultureInfo]::InvariantCulture, [Globalization.DateTimeStyles]::RoundtripKind)
    }
    else {
        # No stamp yet: only a package whose executable and pak are both newer counts.
        $built = @((Get-Item -LiteralPath $packagedGame).LastWriteTimeUtc, (Get-Item -LiteralPath $packagedPak).LastWriteTimeUtc) |
            Sort-Object | Select-Object -First 1
    }
    return (Get-NewestInput) -le $built
}

$packageReady = $true
if (Test-PackageCurrent) {
    Write-Host 'The standalone game is up to date.'
}
else {
    Write-Host 'The standalone game is older than the code. Building a fresh package; this takes a few minutes...'
    $started = [DateTime]::UtcNow
    try {
        # A separate process: Windows PowerShell 5.1 turns the Unreal tools' ordinary stderr
        # lines into terminating errors under this script's Stop preference once redirected.
        & powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'Package.ps1')
        if ($LASTEXITCODE -ne 0) { throw "Package.ps1 exited with code $LASTEXITCODE." }
        Set-Content -LiteralPath $stampPath -Value $started.ToString('o') -Encoding ascii
        if (Test-Path -LiteralPath $packagedSave) {
            $backup = Join-Path $root ('Backups\BeforePlay-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
            New-Item -ItemType Directory -Force -Path $backup | Out-Null
            Copy-Item -LiteralPath $packagedSave -Destination $backup
            Write-Host "Your expedition save was backed up to $backup"
        }
    }
    catch {
        $packageReady = $false
        Write-Warning ("Packaging failed: " + $_.Exception.Message)
    }
}

if ($NoLaunch) {
    if (-not $packageReady) { throw 'The package could not be brought up to date.' }
    return
}

if ($packageReady) {
    Write-Host 'Starting Voyager at Asterion Capital. Your ship waits on the plaza.'
    & (Join-Path $PSScriptRoot 'Play.ps1') -Game Voyager -HomeBase -Quality $Quality
}
else {
    Write-Warning 'Starting the editor build instead. It has the newest code but uses the editor save, not your packaged progress.'
    $editor = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $launch = @(('"' + (Join-Path $root 'Riftbound.uproject') + '"'), '/Game/Maps/Forest', '-game', '-windowed',
        '-ResX=1600', '-ResY=900', '-NoSplash', '-NoScreenMessages', '-VoyagerHomeBase')
    if ($Quality -ne 'Saved') { $launch += '-VoyagerQuality=' + (@('Low','Medium','High').IndexOf($Quality)) }
    $launch += @(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1'))
    Start-Process -FilePath $editor -ArgumentList $launch -WorkingDirectory $root
}
