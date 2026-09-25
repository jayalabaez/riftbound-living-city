[CmdletBinding()]
param([ValidateSet('Tests','Budget','Dump')][string]$Mode='Tests')
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
# Quoted includes search beside the including header before /I paths. Stage the exact
# production header beside the existing city-plan shim, without changing its contents.
$stage=Join-Path ([IO.Path]::GetTempPath()) ('RiftboundTowerPlan-'+[Guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($stage)|Out-Null
Copy-Item -LiteralPath (Join-Path $root 'Source/Riftbound/VoyagerTowerPlan.h') -Destination $stage
Copy-Item -Path (Join-Path $PSScriptRoot '../CityPlanHarness/shim/*.h') -Destination $stage
$vcvars='C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
if(!(Test-Path -LiteralPath $vcvars)){throw "MSVC environment not found: $vcvars"}
$name='tower_'+$Mode.ToLowerInvariant()
$source=Join-Path $PSScriptRoot ($name+'.cpp');$exe=Join-Path $stage ($name+'.exe')
cmd /c "`"$vcvars`" >nul 2>&1 && cl /std:c++20 /EHsc /O2 /nologo /W4 /I `"$stage`" `"$source`" /Fo:`"$stage\\`" /Fe:`"$exe`""
if($LASTEXITCODE -ne 0){throw 'Tower harness compilation failed.'}
& $exe
if($LASTEXITCODE -ne 0){throw "Tower harness failed with exit $LASTEXITCODE."}
