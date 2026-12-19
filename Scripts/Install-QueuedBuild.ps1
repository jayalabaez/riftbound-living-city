# Finish a local Package.ps1 run after the previous executable has exited.
$ErrorActionPreference='Stop'
$archive = Join-Path (Split-Path -Parent $PSScriptRoot) 'Packaged\Riftbound'
$ready = Join-Path $archive 'Update.ready'
if (!(Test-Path -LiteralPath $ready)) { return }
$target = Join-Path $archive 'Windows'
$next = Join-Path $archive 'Next'
$game = Join-Path $target 'Riftbound\Binaries\Win64\Riftbound.exe'
if (Get-Process -Name Riftbound -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $game }) {
    throw 'Save and close the running Riftbound session before launching the update.'
}
$files = @(Get-Content -LiteralPath $ready)
if ($files -notcontains 'Riftbound\Binaries\Win64\Riftbound.exe') { throw 'Incomplete game update.' }
foreach ($relative in $files) {
    if ($relative -match '(^|\\)\.\.?(\\|$)|[:/]|^\\|^Riftbound\\Saved\\' -or
        !(Test-Path -LiteralPath (Join-Path $next $relative) -PathType Leaf)) {
        throw "Invalid update entry $relative"
    }
}
foreach ($relative in $files) {
    $source = Join-Path $next $relative
    $destination = Join-Path $target $relative
    if ((Test-Path -LiteralPath $destination) -and
        (Get-FileHash -LiteralPath $source).Hash -eq (Get-FileHash -LiteralPath $destination).Hash) { continue }
    New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
    Copy-Item -LiteralPath $source -Destination $destination -Force
}
Remove-Item -LiteralPath $ready
Write-Host 'Installed the queued Riftbound build.'
