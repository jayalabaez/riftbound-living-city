# Per-user Win64 voice runtime. Re-run after updating voyager_voice.py.
# Network access is only needed for the first install or a missing download.
# Requires x64 CPython 3.12, curl.exe and tar.exe.
$ErrorActionPreference = 'Stop'
$source = Join-Path $PSScriptRoot 'voyager_voice.py'
if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing voice worker $source" }
$root = Join-Path $env:LOCALAPPDATA 'Riftbound\Voice-en-v1'
$runtime = Join-Path $root 'runtime'
$python = Join-Path $runtime 'Scripts\python.exe'
$requirePython = "import sys, sysconfig; sys.exit(0 if sys.version_info[:2] == (3,12) and sysconfig.get_platform() == 'win-amd64' else 1)"

if (!(Test-Path -LiteralPath $python -PathType Leaf)) {
    $launcher = 'python.exe'
    $options = @()
    if (Get-Command py.exe -ErrorAction SilentlyContinue) {
        $launcher = 'py.exe'
        $options = @('-3.12-64')
    }
    & $launcher @options -I -c $requirePython
    if ($LASTEXITCODE -ne 0) { throw 'Install CPython 3.12 for Windows x64 with venv and pip.' }
    & $launcher @options -I -m venv $runtime
    if ($LASTEXITCODE -ne 0) { throw "Could not create $runtime" }
}
& $python -I -c $requirePython
if ($LASTEXITCODE -ne 0) { throw "The environment at $runtime requires CPython 3.12 x64." }

# Hashes for the Windows x64 wheels only. Keep pip out of the user's Python.
$requirements = Join-Path $root 'requirements.txt'
@(
    'numpy==2.3.5 --hash=sha256:86945f2ee6d10cdfd67bcb4069c1662dd711f7e2a4343db5cecec06b87cf31aa'
    'sherpa-onnx==1.13.3 --hash=sha256:aac2e4a7e8691656595df10bd1894c0bc61d5418647c695c157dc6e0a0f816ac'
    'sherpa-onnx-core==1.13.3 --hash=sha256:c0422955d525244599c7d1b57198ff5c9644cec021bf82f7a1067bfe44c34966'
) | Set-Content -LiteralPath $requirements -Encoding ascii
& $python -I -m pip --isolated --disable-pip-version-check install --no-deps --only-binary=:all: --require-hashes -r $requirements
if ($LASTEXITCODE -ne 0) { throw 'Failed to install the verified voice dependencies.' }
& $python -I -c 'import numpy, sherpa_onnx'
if ($LASTEXITCODE -ne 0) { throw 'Unable to load the local speech runtime.' }

function Install-VoyagerModel {
    param([string]$Name, [string]$Release, [string]$Sha256, [string[]]$Required)
    $archive = Join-Path $root "$Name.tar.bz2"
    $folder = Join-Path $root $Name
    if (!(Test-Path -LiteralPath $archive -PathType Leaf) -or
        (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $Sha256) {
        $url = "https://github.com/k2-fsa/sherpa-onnx/releases/download/$Release/$Name.tar.bz2"
        $partial = "$archive.partial"
        Write-Host "Downloading $Name"
        & curl.exe --disable --fail --location --proto '=https' --proto-redir '=https' --retry 2 --output $partial $url
        if ($LASTEXITCODE -ne 0) { throw "Could not download $Name" }
        if ((Get-FileHash -LiteralPath $partial -Algorithm SHA256).Hash -ne $Sha256) {
            throw "SHA256 mismatch for $Name. Extraction stopped."
        }
        Move-Item -LiteralPath $partial -Destination $archive -Force
    }

    $marker = Join-Path $folder '.voyager-sha256'
    $missing = @($Required | Where-Object { !(Test-Path -LiteralPath (Join-Path $folder $_) -PathType Leaf) })
    if (!$missing.Count -and (Test-Path -LiteralPath $marker -PathType Leaf) -and
        (Get-Content -LiteralPath $marker -TotalCount 1) -eq $Sha256) { return }

    Write-Host "Extracting $Name"
    & tar.exe -xf $archive -C $root
    if ($LASTEXITCODE -ne 0) { throw "Could not extract $Name" }
    foreach ($file in $Required) {
        if (!(Test-Path -LiteralPath (Join-Path $folder $file) -PathType Leaf)) { throw "Missing $file in $Name" }
    }
    Set-Content -LiteralPath $marker -Value $Sha256 -Encoding ascii
}

Install-VoyagerModel -Name 'kitten-nano-en-v0_8-int8' -Release 'tts-models' -Sha256 '6fa5be852612ce761094ba74ee6123b4fc4acfefa79bf64dc63acae4a83af2fd' -Required @(
    'model.int8.onnx', 'tokens.txt', 'voices.bin', 'espeak-ng-data\en_dict'
)
Install-VoyagerModel -Name 'sherpa-onnx-nemo-parakeet_tdt_ctc_110m-en-36000-int8' -Release 'asr-models' -Sha256 '17f945007b52ccd8b7200ffc7c5652e9e8e961dfdf479cefcabd06cf5703630b' -Required @(
    'model.int8.onnx', 'tokens.txt'
)
Copy-Item -LiteralPath $source -Destination (Join-Path $root 'voice.py') -Force
Write-Host "Voyager voice is installed in $root"
