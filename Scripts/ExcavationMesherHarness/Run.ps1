<#
.SYNOPSIS
    Runs the excavation mesher checks: on a host compiler, or as the Unreal automation test.

.DESCRIPTION
    `VoyagerExcavationMesher.h` and its checks `VoyagerExcavationMesherChecks.h` are plain C++20
    with no Unreal types, so they compile as they are. By default the headers are staged beside
    the harness entry point in a temporary directory, as the city plan harness does, and built
    with MSVC Build Tools in about a second; nothing in Source is edited.

    Windows Smart App Control can refuse a freshly built executable (D-014); security settings
    are never changed to work around it. -Automation runs the same checks inside the already
    built editor as `Riftbound.Voyager.Excavation.Mesher` instead, which takes about a minute.

.EXAMPLE
    .\Scripts\ExcavationMesherHarness\Run.ps1
    .\Scripts\ExcavationMesherHarness\Run.ps1 -Automation
#>
[CmdletBinding()]
param([switch]$Automation)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ($Automation) {
    $editor = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
    if (-not (Test-Path -LiteralPath $editor)) { throw "Editor not found: $editor" }
    $logPath = Join-Path $root 'Saved\Logs\VoyagerExcavationMesherTest.log'
    if (Test-Path -LiteralPath $logPath) { Remove-Item -LiteralPath $logPath -Force }
    $arguments = @(('"' + (Join-Path $root 'Riftbound.uproject') + '"'), '-unattended', '-nosplash', '-NullRHI', '-nosound', '-NoVoyagerLocalAI',
        '-ExecCmds="Automation RunTests Riftbound.Voyager.Excavation.Mesher; Quit"', ('-abslog="' + $logPath + '"'))
    $process = Start-Process -FilePath $editor -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru -Wait
    $log = if (Test-Path -LiteralPath $logPath) { Get-Content -LiteralPath $logPath -Raw } else { '' }
    $summary = [regex]::Match($log, 'VOYAGER EXCAVATION MESHER TEST[^\r\n]*')
    if ($summary.Success) { Write-Host $summary.Value }
    foreach ($line in [regex]::Matches($log, 'PASS [A-Z_]+[^\r\n]*')) { Write-Host $line.Value }
    if ($log -match 'Test Completed\. Result=\{(Success|Passed)\}' -and $summary.Success -and $summary.Value -match 'failures=0\b') {
        Write-Host 'Excavation mesher automation test passed.'; exit 0
    }
    foreach ($line in [regex]::Matches($log, '(Error|Fail)[^\r\n]*Riftbound\.Voyager\.Excavation[^\r\n]*|LogAutomationController: Error[^\r\n]*')) { Write-Host $line.Value }
    throw "Excavation mesher automation test did not pass (editor exit $($process.ExitCode)); see $logPath"
}
$stage = Join-Path ([IO.Path]::GetTempPath()) 'RiftboundExcavationMesherHarness'
[IO.Directory]::CreateDirectory($stage) | Out-Null
foreach ($header in @('VoyagerExcavationMesher.h', 'VoyagerExcavationMesherChecks.h')) {
    Copy-Item -LiteralPath (Join-Path $root ('Source\Riftbound\' + $header)) -Destination $stage -Force
}
$vcvars = 'C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path -LiteralPath $vcvars)) { throw "MSVC environment script not found: $vcvars" }
$source = Join-Path $PSScriptRoot 'mesher_tests.cpp'
$exe = Join-Path $stage 'mesher_tests.exe'
cmd /c "`"$vcvars`" >nul 2>&1 && cl /std:c++20 /EHsc /O2 /nologo /W4 /WX /I `"$stage`" `"$source`" /Fo:`"$stage\\`" /Fe:`"$exe`""
if ($LASTEXITCODE -ne 0) { throw 'Excavation mesher harness failed to compile.' }
try { & $exe } catch {
    throw "The harness executable could not run ($($_.Exception.Message)). If Smart App Control blocked it, use -Automation."
}
if ($LASTEXITCODE -ne 0) { throw "Excavation mesher harness reported failures (exit $LASTEXITCODE)." }
