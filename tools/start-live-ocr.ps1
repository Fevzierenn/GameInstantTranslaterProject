[CmdletBinding()]
param(
    [ValidateRange(1, 2147483647)][int]$TargetProcessId,
    [UInt64]$TargetWindowHandle = 0,
    [switch]$ValidateOnly
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$viewer = Join-Path $projectRoot 'build\release\regions_debug.exe'
$engine = Join-Path $projectRoot 'build\ocr-dependencies\tesseract-5.5.3\tesseract.exe'
$models = Join-Path $projectRoot 'build\ocr-dependencies\tesseract-5.5.3\tessdata'
foreach ($required in @($viewer, $engine, (Join-Path $models 'eng.traineddata'))) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw 'Existing viewer or English OCR dependency is missing; nothing was installed or launched.'
    }
}
if ($ValidateOnly) {
    Write-Output 'Live OCR prerequisites: PASS. No process launched or game captured.'
    return
}

# The user must already have the intended game open in Chiaki. This launcher
# never opens Chiaki, connects an account or sends input to the game.
if ($TargetProcessId) {
    $target = Get-Process -Id $TargetProcessId -ErrorAction Stop
    if ($target.ProcessName -ne 'chiaki') { throw 'Target must be the existing chiaki process.' }
} else {
    $candidates = @(Get-Process -Name chiaki -ErrorAction SilentlyContinue |
        Where-Object { $_.MainWindowHandle -ne 0 })
    if ($candidates.Count -ne 1) {
        throw 'Expected one visible Chiaki process. Bring the game window forward, or pass -TargetProcessId explicitly.'
    }
    $target = $candidates[0]
}
if (@(Get-Process -Name regions_debug -ErrorAction SilentlyContinue).Count -gt 0) {
    throw 'A region viewer is already running; use that window instead of launching a duplicate.'
}
$launchArguments = @('--pid', [string]$target.Id)
if ($TargetWindowHandle) { $launchArguments += @('--hwnd', [string]$TargetWindowHandle) }
# Baseline preserves the entire selection. Subtitle mode changes scheduling
# only; no experimental glyph mask, category filtering or central crop is used.
$launchArguments += @('--ocr-subtitle-mode', '--ocr-executable', ('"' + $engine + '"'),
    '--ocr-tessdata', ('"' + $models + '"'))
$logDirectory = Join-Path $projectRoot 'logs'
New-Item -ItemType Directory -Path $logDirectory -Force | Out-Null
$runId = [Guid]::NewGuid().ToString('N')
# Explicitly requested interactive viewer; logs stay private and are not echoed.
$viewerProcess = Start-Process -FilePath $viewer -ArgumentList $launchArguments -WorkingDirectory $projectRoot `
    -WindowStyle Normal -RedirectStandardOutput (Join-Path $logDirectory "live-ocr-$runId.stdout.local.log") `
    -RedirectStandardError (Join-Path $logDirectory "live-ocr-$runId.stderr.local.log") -PassThru
Write-Output "Live OCR viewer requested (process $($viewerProcess.Id)); verify the window is visible."
Write-Output 'Draw one complete text region directly on the game preview, then click OCR start. Draw again to replace it; R reselects.'
Write-Output 'This viewer shows original English OCR only; Turkish translation is not integrated. Escape closes the viewer.'
