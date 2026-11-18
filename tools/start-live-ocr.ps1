[CmdletBinding()]
param(
    [ValidateRange(1, 2147483647)][int]$TargetProcessId,
    [UInt64]$TargetWindowHandle = 0,
    [ValidateSet("tesseract", "local")][string]$OcrEngine = "tesseract",
    [ValidateSet("baseline", "sensitive")][string]$LocalProfile = "baseline",
    [string]$LocalConfig,
    [switch]$ValidateOnly
)

$ErrorActionPreference = 'Stop'
if ($LocalProfile -ne 'baseline' -and $OcrEngine -ne 'local') {
    throw 'LocalProfile requires OcrEngine local; no engine was substituted.'
}
if ($LocalProfile -ne 'baseline' -and $LocalConfig) {
    throw 'Choose LocalProfile or LocalConfig explicitly, not both.'
}
$projectRoot = Split-Path -Parent $PSScriptRoot
$viewer = Join-Path $projectRoot 'build\release\regions_debug.exe'
$engineArguments = @('--ocr-subtitle-mode')
$requiredFiles = @($viewer)
if ($OcrEngine -eq 'local') {
    if (-not $LocalConfig) {
        $profileFile = if ($LocalProfile -eq 'sensitive') { 'stream-config-sensitive.json' } else { 'stream-config.json' }
        $LocalConfig = Join-Path $projectRoot (Join-Path 'build\ocr-local-20261118' $profileFile)
    }
    $configuration = (Resolve-Path -LiteralPath $LocalConfig).Path
    if ((Get-Item -LiteralPath $configuration).Length -gt 65536) { throw 'Local OCR configuration is too large.' }
    $candidate = Get-Content -LiteralPath $configuration -Raw | ConvertFrom-Json
    if ($candidate.policy.execution_mode -ne 'bounded_stream_v1' -or
        $candidate.bootstrap -ne 'tools/ocr_stream_candidate_bootstrap.py') {
        throw 'Expected the explicitly frozen streaming OCR candidate; no fallback was selected.'
    }
    if ($LocalProfile -eq 'sensitive' -and ($candidate.detector.thresh -ne 0.2 -or
        $candidate.detector.box_thresh -ne 0.5 -or $candidate.detector.limit_side_len -ne 960 -or
        $candidate.detector.unclip_ratio -ne 1.6)) {
        throw 'The sensitive profile configuration differs from the reviewed detector settings.'
    }
    $python = [string]$candidate.interpreter_executable
    $bootstrap = Join-Path $projectRoot $candidate.bootstrap
    $requiredFiles += @($python, $bootstrap, $configuration)
    $engineArguments += @('--ocr-local-python', ('"' + $python + '"'), '--ocr-local-bootstrap',
        ('"' + $bootstrap + '"'), '--ocr-local-config', ('"' + $configuration + '"'))
} else {
    $engine = Join-Path $projectRoot 'build\ocr-dependencies\tesseract-5.5.3\tesseract.exe'
    $models = Join-Path $projectRoot 'build\ocr-dependencies\tesseract-5.5.3\tessdata'
    $requiredFiles += @($engine, (Join-Path $models 'eng.traineddata'))
    $engineArguments += @('--ocr-executable', ('"' + $engine + '"'), '--ocr-tessdata', ('"' + $models + '"'))
}
foreach ($required in $requiredFiles) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw 'Existing viewer or OCR dependency is missing; nothing was installed or launched.'
    }
}
if ($ValidateOnly) {
    Write-Output "Live OCR prerequisites: PASS ($OcrEngine). No process launched or game captured."
    if ($LocalProfile -eq 'sensitive') { Write-Output 'Experimental sensitive profile selected; live recognition quality is not accepted.' }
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
$launchArguments += $engineArguments
if ($LocalProfile -eq 'sensitive') { Write-Output 'Deneysel hassas OCR profili kullaniliyor; kucuk yazilarin tam okunmasi henuz dogrulanmadi.' }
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
