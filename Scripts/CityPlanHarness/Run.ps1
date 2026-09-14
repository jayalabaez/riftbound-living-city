<#
.SYNOPSIS
    Builds and runs the host-compiler city plan harness with MSVC Build Tools.

.DESCRIPTION
    `VoyagerCityPlan.h` includes "VoyagerData.h" with quotes, and every compiler searches the
    including file's own directory first. Compiling it in place would pick up the real Unreal
    header instead of the shim, so the plan header is staged beside the shim in a temporary
    directory. The staged copy is byte-identical; nothing in Source is edited.
#>
[CmdletBinding()]
param([switch]$Dump)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$stage = Join-Path ([IO.Path]::GetTempPath()) 'RiftboundCityPlanHarness'
[IO.Directory]::CreateDirectory($stage) | Out-Null
Copy-Item -LiteralPath (Join-Path $root 'Source\Riftbound\VoyagerCityPlan.h') -Destination $stage -Force
Copy-Item -Path (Join-Path $PSScriptRoot 'shim\*.h') -Destination $stage -Force
$vcvars = 'C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path -LiteralPath $vcvars)) { throw "MSVC environment script not found: $vcvars" }
$source = Join-Path $PSScriptRoot $(if ($Dump) { 'plan_dump.cpp' } else { 'plan_tests.cpp' })
$exe = Join-Path $stage $(if ($Dump) { 'plan_dump.exe' } else { 'plan_tests.exe' })
cmd /c "`"$vcvars`" >nul 2>&1 && cl /std:c++20 /EHsc /O2 /nologo /W4 /I `"$stage`" `"$source`" /Fo:`"$stage\\`" /Fe:`"$exe`""
if ($LASTEXITCODE -ne 0) { throw 'City plan harness failed to compile.' }
& $exe
if ($LASTEXITCODE -ne 0) { throw "City plan harness reported failures (exit $LASTEXITCODE)." }
