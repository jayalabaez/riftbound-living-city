# Source texture bake for the Unreal ship importer. Run in Windows PowerShell 5.1.
$ErrorActionPreference='Stop'
Add-Type -Path (Join-Path $PSScriptRoot 'FleetPaint.cs') -ReferencedAssemblies System.Drawing
[FleetPaint]::Generate((Join-Path (Split-Path $PSScriptRoot) 'Art/Ships/Textures'))
