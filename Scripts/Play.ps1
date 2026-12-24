param(
    [ValidateSet('Solo','Host','Join')][string]$Mode = 'Solo',
    [string]$Address = '127.0.0.1',
    [ValidateSet('Voyager','Survival')][string]$Game = 'Voyager',
    [switch]$DefaultQueues,
    [switch]$CityVisit,
    [switch]$NatureVisit,
    [switch]$RushVisit,
    [switch]$BastionVisit,
    [switch]$Firefight,
    [switch]$EosRaid,
    [switch]$HomeBase,
    [switch]$HollowVisit,
    [switch]$ResetAsterion,
    [switch]$Cityfall,
    [ValidateSet('Saved','Low','Medium','High')][string]$Quality='Saved'
)
$ErrorActionPreference = 'Stop'
if($ResetAsterion){$HomeBase=$true;if($Mode -eq 'Join'){throw 'Asterion can only be reset by its host.'}}
$projectRoot = Split-Path -Parent $PSScriptRoot
$engineRoot = 'C:\Program Files\Epic Games\UE_5.8'
$editor = Join-Path $engineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$project = Join-Path $projectRoot 'Riftbound.uproject'
$standalone = Join-Path $projectRoot 'Packaged\Riftbound\Windows\Riftbound\Binaries\Win64\Riftbound.exe'
$update = Join-Path $projectRoot 'Packaged\Riftbound\Update.ready'
if (Test-Path -LiteralPath $update) {
    & (Join-Path $PSScriptRoot 'Install-QueuedBuild.ps1')
}
$useStandalone = Test-Path -LiteralPath $standalone
if (-not $useStandalone -and -not (Test-Path -LiteralPath $editor)) { throw 'Unreal Engine 5.8 was not found. Update engineRoot in Scripts/Play.ps1.' }
if (-not $useStandalone -and -not (Test-Path -LiteralPath (Join-Path $projectRoot 'Binaries\Win64\UnrealEditor-Riftbound.dll'))) {
    & (Join-Path $PSScriptRoot 'Build.ps1')
}
$destination = '/Game/Maps/Forest'
if ($Game -eq 'Survival') { $destination += '?game=/Script/Riftbound.RiftGameMode' }
if ($Mode -eq 'Host') { $destination += '?listen' }
if ($Mode -eq 'Join') {
    if ($Address -notmatch '^[a-zA-Z0-9.:-]+$') { throw 'Enter a valid host name or IP address.' }
    $destination = $Address
}
$launchArgs = @(('"' + $project + '"'), $destination, '-game', '-windowed', '-ResX=1600', '-ResY=900', '-NoSplash', '-NoScreenMessages')
if ($useStandalone) {
    $launchArgs = @($destination, '-windowed', '-ResX=1600', '-ResY=900', '-NoSplash', '-NoScreenMessages')
    if(($HomeBase -or $Cityfall) -and $Mode -ne 'Join'){$launchArgs += '-VoyagerHomeBase'}
    if($Cityfall -and $Game -eq 'Voyager' -and $Mode -ne 'Join'){$launchArgs += '-VoyagerCityfall'}
    if($Quality -ne 'Saved'){$launchArgs += '-VoyagerQuality='+(@('Low','Medium','High').IndexOf($Quality))}
    if ($CityVisit -and $Game -eq 'Voyager' -and $Mode -ne 'Join') { $launchArgs += '-VoyagerCityVisit' }
    if ($NatureVisit -and $Game -eq 'Voyager' -and $Mode -ne 'Join') { $launchArgs += '-VoyagerNatureVisit' }
    if($ResetAsterion){$launchArgs+='-VoyagerResetAsterion'}
    if($HollowVisit -and $Game -eq 'Voyager' -and $Mode -ne 'Join'){$launchArgs+='-VoyagerHollowVisit'}
    $gameExe = $standalone
    $working = Split-Path -Parent $standalone
} else {
    if(($HomeBase -or $Cityfall) -and $Mode -ne 'Join'){$launchArgs += '-VoyagerHomeBase'}
    if($Cityfall -and $Game -eq 'Voyager' -and $Mode -ne 'Join'){$launchArgs += '-VoyagerCityfall'}
    if($Quality -ne 'Saved'){$launchArgs += '-VoyagerQuality='+(@('Low','Medium','High').IndexOf($Quality))}
    if ($CityVisit -and $Game -eq 'Voyager' -and $Mode -ne 'Join') { $launchArgs += '-VoyagerCityVisit' }
    if ($NatureVisit -and $Game -eq 'Voyager' -and $Mode -ne 'Join') { $launchArgs += '-VoyagerNatureVisit' }
    if($ResetAsterion){$launchArgs+='-VoyagerResetAsterion'}
    if($HollowVisit -and $Game -eq 'Voyager' -and $Mode -ne 'Join'){$launchArgs+='-VoyagerHollowVisit'}
    $gameExe = $editor
    $working = $projectRoot
}
if ($Firefight -or $EosRaid) {
    if ($Game -ne 'Voyager' -or $Mode -ne 'Solo') { throw 'Firefight is a solo Voyager start.' }
    $profile = Join-Path $projectRoot 'Saved\Firefight'
    if ($EosRaid) {
        $profile = Join-Path $projectRoot 'Saved\EosRaid'
        $launchArgs += '-VoyagerEosRaid'
    }
    [IO.Directory]::CreateDirectory($profile) | Out-Null
    $launchArgs += @('-VoyagerFirefight', ('-UserDir="'+$profile+'"'))
}
if ($BastionVisit -and $Game -eq 'Voyager' -and $Mode -ne 'Join') { $launchArgs += '-VoyagerBastionVisit' }
if ($RushVisit -and $Game -eq 'Voyager' -and $Mode -ne 'Join') { $launchArgs += @('-VoyagerNatureVisit','-VoyagerRushVisit') }
if ($DefaultQueues) { $launchArgs += '-RiftDefaultQueues' }
elseif ($Game -eq 'Voyager') { $launchArgs += @(& (Join-Path $PSScriptRoot 'Get-VoyagerGraphicsArgs.ps1')) }
Start-Process -FilePath $gameExe -ArgumentList $launchArgs -WorkingDirectory $working -WindowStyle Normal
