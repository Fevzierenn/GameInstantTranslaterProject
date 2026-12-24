# Builds build/installer/OyunCeviri-Kurulum.exe from an existing release build.
# Downloads two pinned packages into build/installer/tools on first use;
# nothing is installed on this computer.
param([ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version = '1.0.0')
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$root = Split-Path -Parent $PSScriptRoot
$output = Join-Path $root 'build\installer'
$tools = Join-Path $output 'tools'
$stage = Join-Path $output 'stage'

function Get-PinnedArchive($name, $url, $sha256) {
    $archive = Join-Path $tools "$name.zip"
    if (-not (Test-Path $archive)) { Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $archive }
    if ((Get-FileHash -Algorithm SHA256 $archive).Hash -ne $sha256) { throw "Unexpected hash: $archive" }
    return $archive
}
function Assert-Signer($path, $signer) {
    $signature = Get-AuthenticodeSignature $path
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notlike "*O=$signer,*") {
        throw "Unexpected signature: $path"
    }
}

New-Item -ItemType Directory -Force $tools | Out-Null
$inno = Get-PinnedArchive 'innosetup-6.7.3' 'https://api.nuget.org/v3-flatcontainer/tools.innosetup/6.7.3/tools.innosetup.6.7.3.nupkg' `
    'f780898e402ff80612cc8d9fcb8c6e02932bd1cb4c900ffdaa31f9341cfb49f4'
$python = Get-PinnedArchive 'python-3.14.7-embed-amd64' 'https://www.python.org/ftp/python/3.14.7/python-3.14.7-embed-amd64.zip' `
    'd297e5ff019966817ad8502465176139f2d3d840fa4ed84b13bed399a6ab1f15'
$innoFolder = Join-Path $tools 'innosetup-6.7.3'
if (-not (Test-Path "$innoFolder\tools\ISCC.exe")) { Expand-Archive $inno $innoFolder -Force }
Assert-Signer "$innoFolder\tools\ISCC.exe" 'Pyrsys B.V.'

if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
Expand-Archive $python "$stage\python"
Assert-Signer "$stage\python\python.exe" 'Python Software Foundation'
# onnxruntime needs the C++ runtime, which a clean Windows does not have.
foreach ($name in 'msvcp140.dll', 'msvcp140_1.dll') {
    $library = Join-Path $env:SystemRoot "System32\$name"
    Assert-Signer $library 'Microsoft Corporation'
    if ([version](Get-Item $library).VersionInfo.FileVersionRaw -lt [version]'14.40') { throw "Too old: $library" }
    Copy-Item $library "$stage\python"
}
& "$stage\python\python.exe" -I -B -W ignore "$PSScriptRoot\stage.py" --root $root --stage $stage
if ($LASTEXITCODE) { throw 'Staging failed' }
& "$innoFolder\tools\ISCC.exe" /Q "/DAppVersion=$Version" "/DStageDir=$stage" "/DOutputDir=$output" "$PSScriptRoot\installer.iss"
if ($LASTEXITCODE) { throw 'Setup compilation failed' }
$setup = Get-Item "$output\OyunCeviri-Kurulum.exe"
'{0} {1:N0} MB sha256={2}' -f $setup.FullName, ($setup.Length / 1MB), (Get-FileHash $setup).Hash.ToLower()
