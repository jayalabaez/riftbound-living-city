# Windows D3D12 reads DisableAsyncCompute before a game module can run.
# Only infer the adapter when one display adapter is active. In ambiguous
# cases let the game match the actual RHI adapter and driver after startup.
[CmdletBinding()]
param()
$ini = Join-Path (Split-Path -Parent $PSScriptRoot) 'Config\DefaultEngine.ini'
if (!(Test-Path -LiteralPath $ini)) { return }
$profile = @{}
$inside = $false
foreach ($line in Get-Content -LiteralPath $ini) {
    if ($line -match '^\s*\[(.+)\]') { $inside = $Matches[1] -eq 'Riftbound.D3D12' }
    elseif ($inside -and $line -match '^\s*(SerialAdapter|SerialDriver)\s*=\s*(.+?)\s*$') {
        $profile[$Matches[1]] = $Matches[2]
    }
}
if (!$profile.SerialAdapter -or !$profile.SerialDriver) { return }
try {
    $active = @(Get-CimInstance -ClassName Win32_VideoController -Property Name,DriverVersion,CurrentHorizontalResolution -OperationTimeoutSec 3 -ErrorAction Stop |
        Where-Object { $_.CurrentHorizontalResolution -gt 0 })
    if ($active.Count -eq 1 -and $active[0].Name -eq $profile.SerialAdapter -and $active[0].DriverVersion -eq $profile.SerialDriver) {
        '-DisableAsyncCompute'
    }
} catch {
    Write-Verbose "Display detection unavailable. Using the in-game adapter check. $_"
}
