# Rebuild the original flight deck surface maps with Windows PowerShell 5.1.
$ErrorActionPreference='Stop'
Add-Type -Path (Join-Path $PSScriptRoot 'CabinSurfaces.cs')
[CabinSurfaces]::Generate((Join-Path (Split-Path $PSScriptRoot) 'Art/Ships/Cabin'))
