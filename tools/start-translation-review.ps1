[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$PythonExecutable,
    [Parameter(Mandatory = $true)][string]$Manifest,
    [string]$Translations,
    [string]$Requests,
    [string]$ProviderConfig,
    [ValidateSet('on', 'off')][string]$Context,
    [switch]$Follow,
    [switch]$ValidateOnly
)

$ErrorActionPreference = 'Stop'
$pythonPath = (Resolve-Path -LiteralPath $PythonExecutable).Path
$manifestPath = (Resolve-Path -LiteralPath $Manifest).Path
$scriptPath = Join-Path $PSScriptRoot 'translation_review.py'
$arguments = @($scriptPath, '--manifest', $manifestPath)
if ($Translations) {
    $arguments += @('--translations', (Resolve-Path -LiteralPath $Translations).Path)
}
if ($Requests) {
    $arguments += @('--requests', [IO.Path]::GetFullPath($Requests))
}
if ($ProviderConfig) {
    $arguments += @('--provider-config', (Resolve-Path -LiteralPath $ProviderConfig).Path)
}
if ($Context) { $arguments += @('--context', $Context) }
if ($Follow) { $arguments += '--follow' }
if ($ValidateOnly) {
    $arguments += '--validate-only'
    & $pythonPath @arguments
    if ($LASTEXITCODE -ne 0) { throw 'Review input validation failed.' }
    exit 0
}
# pythonw displays the requested Tk window without a separate console window.
$pythonWindowed = Join-Path (Split-Path -Parent $pythonPath) 'pythonw.exe'
if (-not (Test-Path -LiteralPath $pythonWindowed -PathType Leaf)) {
    throw 'An existing pythonw.exe beside PythonExecutable is required; no install is performed.'
}
# Start-Process joins arguments on Windows; quote paths and reject embedded quotes.
$quotedArguments = foreach ($argument in $arguments) {
    if ($argument.Contains('"')) { throw 'Quotes are not allowed in launcher arguments.' }
    '"' + $argument + '"'
}
# This is the explicitly requested interactive window; pythonw itself has no console.
Start-Process -FilePath $pythonWindowed -ArgumentList $quotedArguments -WindowStyle Normal | Out-Null
