# Single-region live OCR/translation launcher (interactive user session).
# Usage: powershell -NoProfile -File tools/start-live-ocr.ps1
#     [-TargetProcessId <id>] [-TargetWindowHandle <hwnd>]
#     [-OcrEngine tesseract|local] [-LocalProfile baseline|sensitive] [-LocalConfig <path>]
#     [-TranslationEngine none|simulated|deepl] [-DeeplConfig <absolute private config>]
#     [-MeasureTranslation] [-ValidateOnly] [-PrintArguments]
# Live mode: powershell -NoProfile -File tools/start-live-ocr.ps1 -Live
#     [-Region x,y,width,height] [-ReplayVideo <video> [-ReplayStart <seconds>]]
# -Region starts reading at once; the viewer log prints region= for reuse.
# -Live selects the fast OCR worker, DeepL and automatic captions over the
# game. -ReplayVideo tries the same pipeline on a saved video without a PS5.
# -ValidateOnly checks prerequisites offline; no window, capture or API call.
# -PrintArguments validates and prints the exact regions_debug engine argument
# plan as JSON; it never reaches target detection or launch.
# DeepL passes only the private config path to the viewer; the API key stays in
# its ignored file and is never on a command line, in output or in tracked files.
# See docs/live-translation-launch.md for the full launcher contract.
[CmdletBinding()]
param(
    [ValidateRange(1, 2147483647)][int]$TargetProcessId,
    [UInt64]$TargetWindowHandle = 0,
    [switch]$Live,
    [ValidatePattern('^\d{1,4},\d{1,4},\d{1,4},\d{1,4}$')][string]$Region,
    [string]$ReplayVideo,
    [ValidateRange(0, 86400)][int]$ReplayStart = 0,
    [ValidateSet("tesseract", "local", "fast")][string]$OcrEngine = "tesseract",
    [ValidateSet("baseline", "sensitive")][string]$LocalProfile = "baseline",
    [string]$LocalConfig,
    [ValidateSet("none", "simulated", "deepl")][string]$TranslationEngine = "none",
    [string]$DeeplConfig,
    [switch]$MeasureTranslation,
    [switch]$ValidateOnly,
    [switch]$PrintArguments
)

$ErrorActionPreference = 'Stop'
if ($Live) {
    if (-not $PSBoundParameters.ContainsKey('OcrEngine')) { $OcrEngine = 'fast' }
    if (-not $PSBoundParameters.ContainsKey('TranslationEngine')) { $TranslationEngine = 'deepl' }
    if ($OcrEngine -eq 'tesseract' -or $TranslationEngine -eq 'none') { throw 'Live requires OcrEngine fast or local and a translation engine.' }
}
if ($LocalProfile -ne 'baseline' -and $OcrEngine -ne 'local') {
    throw 'LocalProfile requires OcrEngine local; no engine was substituted.'
}
if ($LocalProfile -ne 'baseline' -and $LocalConfig) {
    throw 'Choose LocalProfile or LocalConfig explicitly, not both.'
}
if ($DeeplConfig -and $TranslationEngine -ne 'deepl') {
    throw 'DeeplConfig requires TranslationEngine deepl; no engine was substituted.'
}
if ($MeasureTranslation -and $TranslationEngine -eq 'none') {
    throw 'MeasureTranslation requires a translation engine.'
}
$projectRoot = Split-Path -Parent $PSScriptRoot
$viewer = Join-Path $projectRoot 'build\release\regions_debug.exe'
$engineArguments = @('--ocr-subtitle-mode')
$requiredFiles = @($viewer)
if ($OcrEngine -eq 'fast') {
    $configuration = Join-Path $projectRoot 'config\ocr-fast.json'
    $bootstrap = Join-Path $projectRoot 'tools\ocr_fast_worker.py'
    $candidate = Get-Content -LiteralPath $configuration -Raw | ConvertFrom-Json
    $supply = Join-Path $projectRoot $candidate.supply
    # The OCR packages were built for the interpreter named by their own venv.
    $venvConfig = Join-Path $supply 'venv\pyvenv.cfg'
    if (-not (Test-Path -LiteralPath $venvConfig -PathType Leaf)) { throw "OCR runtime is missing: $supply" }
    $pythonHome = (Get-Content -LiteralPath $venvConfig | Where-Object { $_ -match '^home\s*=' }) -replace '^home\s*=\s*', ''
    $python = Join-Path $pythonHome.Trim() 'python.exe'
    $requiredFiles += @($python, $bootstrap, $configuration,
        (Join-Path $supply ('models\' + $candidate.models.detector.file)),
        (Join-Path $supply ('models\' + $candidate.models.recognizer.file)))
    $engineArguments += @('--ocr-local-python', ('"' + $python + '"'), '--ocr-local-bootstrap',
        ('"' + $bootstrap + '"'), '--ocr-local-config', ('"' + $configuration + '"'))
} elseif ($OcrEngine -eq 'local') {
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
# Translation selection mirrors the OCR engine style: nothing is selected by
# default, no fallback happens, and DeepL requires its private configuration.
# Only the config path crosses into the viewer; the fingerprint below is
# computed offline by the config's own interpreter importing the repository
# worker, which never touches the network or the credential on this path.
$deeplBootstrap = Join-Path $projectRoot 'tools\deepl_translation_worker.py'
if ($TranslationEngine -eq 'simulated') {
    $engineArguments += '--deepl-simulated'
} elseif ($TranslationEngine -eq 'deepl') {
    if (-not $DeeplConfig) {
        $DeeplConfig = Join-Path $projectRoot 'build\translation-context\deepl.json'
    }
    if (-not (Test-Path -LiteralPath $DeeplConfig -PathType Leaf)) {
        throw "DeepL configuration is missing: $DeeplConfig. Expected the private build\translation-context\deepl.json, or pass -DeeplConfig <absolute path>."
    }
    $deeplConfiguration = (Resolve-Path -LiteralPath $DeeplConfig).Path
    if ($deeplConfiguration -notmatch '^[A-Za-z]:[\\/]') {
        throw "DeepL configuration must resolve to an absolute local drive path; got '$deeplConfiguration'."
    }
    try {
        $deeplRawConfig = Get-Content -LiteralPath $deeplConfiguration -Raw
    } catch {
        throw "DeepL configuration is not readable: $deeplConfiguration."
    }
    try {
        $deeplCandidate = $deeplRawConfig | ConvertFrom-Json
    } catch {
        throw "DeepL configuration is not valid JSON: $deeplConfiguration."
    }
    foreach ($field in @('schema_version', 'python_executable', 'provider_kind', 'endpoint',
        'model_type', 'key_file', 'developer_trial_confirmed')) {
        if (-not ($deeplCandidate.PSObject.Properties.Name -contains $field)) {
            throw "DeepL configuration is missing the '$field' field: $deeplConfiguration."
        }
    }
    if (-not ($deeplCandidate.schema_version -is [int]) -or $deeplCandidate.schema_version -ne 1 -or
        [string]$deeplCandidate.provider_kind -ne 'deepl') {
        throw "DeepL configuration does not match the frozen schema (schema_version 1, provider_kind deepl): $deeplConfiguration."
    }
    $deeplContext = 'on'
    if ($deeplCandidate.PSObject.Properties.Name -contains 'context') {
        $deeplContext = [string]$deeplCandidate.context
        if ($deeplContext -notin @('on', 'off')) {
            throw "DeepL context must be 'on' or 'off'; the configuration has '$deeplContext': $deeplConfiguration."
        }
    }
    $deeplPython = [string]$deeplCandidate.python_executable
    if (-not $deeplPython -or $deeplPython -notmatch '^[A-Za-z]:[\\/]') {
        throw "DeepL python_executable must be an absolute local path; the configuration has '$deeplPython'."
    }
    if (-not (Test-Path -LiteralPath $deeplPython -PathType Leaf)) {
        throw "DeepL python_executable does not exist: $deeplPython."
    }
    if (-not (Test-Path -LiteralPath $deeplBootstrap -PathType Leaf)) {
        throw "DeepL worker script is missing: $deeplBootstrap."
    }
    # Offline fingerprint query: the config's interpreter imports the worker
    # module and prints the provider fingerprint. No network call occurs and
    # the key file is never read; load_config enforces the frozen schema.
    $deeplFingerprintQuery = 'import sys; sys.path.insert(0, sys.argv[1]); import deepl_translation_worker as worker; sys.stdout.write(worker.fingerprint(worker.load_config(sys.argv[2])))'
    $deeplToolsDirectory = Join-Path $projectRoot 'tools'
    $fingerprintOut = Join-Path ([System.IO.Path]::GetTempPath()) ("companion-deepl-fp-" + [Guid]::NewGuid().ToString('N') + '.out')
    $fingerprintErr = Join-Path ([System.IO.Path]::GetTempPath()) ("companion-deepl-fp-" + [Guid]::NewGuid().ToString('N') + '.err')
    $deeplFingerprint = ''
    $deeplFailure = $null
    $deeplQuery = $null
    try {
        $deeplQuery = Start-Process -FilePath $deeplPython `
            -ArgumentList @('-c', ('"' + $deeplFingerprintQuery + '"'), ('"' + $deeplToolsDirectory + '"'),
                ('"' + $deeplConfiguration + '"')) `
            -NoNewWindow -Wait -PassThru -RedirectStandardOutput $fingerprintOut -RedirectStandardError $fingerprintErr
        $fingerprintStdout = Get-Content -LiteralPath $fingerprintOut -Raw
        if ($null -ne $fingerprintStdout) { $deeplFingerprint = $fingerprintStdout.Trim() }
        if ($null -ne $deeplQuery -and $deeplQuery.ExitCode -ne 0) {
            $fingerprintStderr = Get-Content -LiteralPath $fingerprintErr -Raw
            if ($null -ne $fingerprintStderr) {
                $deeplFailure = [regex]::Match($fingerprintStderr, 'ValueError: ([a-z_]+)').Groups[1].Value
            }
        }
    } catch {
        throw "The offline DeepL fingerprint query could not run with python_executable '$deeplPython'."
    } finally {
        Remove-Item -LiteralPath $fingerprintOut, $fingerprintErr -Force -ErrorAction SilentlyContinue
    }
    if ($null -eq $deeplQuery -or $deeplQuery.ExitCode -ne 0 -or -not $deeplFingerprint) {
        $workerReason = if ($deeplFailure) { " The worker reported: $deeplFailure." } else { '' }
        throw "The offline DeepL fingerprint query failed for $deeplConfiguration.$workerReason Check endpoint, model_type, key_file and developer_trial_confirmed against the frozen worker schema."
    }
    if ($deeplFingerprint -notmatch '^[0-9a-f]{64}$') {
        throw "The offline DeepL fingerprint is malformed; expected 64 lowercase hex characters."
    }
    $engineArguments += @('--deepl-python', ('"' + $deeplPython + '"'), '--deepl-bootstrap',
        ('"' + $deeplBootstrap + '"'), '--deepl-config', ('"' + $deeplConfiguration + '"'),
        '--deepl-fingerprint', $deeplFingerprint, '--deepl-context', $deeplContext)
}
if ($MeasureTranslation) { $engineArguments += '--measure-translation' }
if ($Live) { $engineArguments += '--live' }
foreach ($required in $requiredFiles) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw 'Existing viewer or OCR dependency is missing; nothing was installed or launched.'
    }
}
if ($ValidateOnly) {
    Write-Output "Live OCR prerequisites: PASS ($OcrEngine). No process launched or game captured."
    if ($LocalProfile -eq 'sensitive') { Write-Output 'Experimental sensitive profile selected; live recognition quality is not accepted.' }
    if ($TranslationEngine -eq 'simulated') {
        Write-Output 'Simulated translation selected: scripted fake replies only, never real quality. No window opened or API called.'
    } elseif ($TranslationEngine -eq 'deepl') {
        Write-Output 'DeepL translation prerequisites: PASS. No window opened, capture started or API called.'
        Write-Output "translation_provider=deepl context=$deeplContext fingerprint_prefix=$($deeplFingerprint.Substring(0,8)) offline_query=passed quality=unverified"
    }
    return
}
if ($PrintArguments) {
    # Dry plan seam for offline checks: everything above was validated, and
    # the exact engine arguments are printed as JSON. --pid/--hwnd are derived
    # from the confirmed target at launch and never appear here.
    $launchPlan = [ordered]@{
        viewer = $viewer
        ocr_engine = $OcrEngine
        translation_engine = $TranslationEngine
        engine_arguments = $engineArguments
    }
    if ($TranslationEngine -eq 'deepl') {
        $launchPlan['translation_context'] = $deeplContext
        $launchPlan['translation_fingerprint_prefix'] = $deeplFingerprint.Substring(0, 8)
    }
    $launchPlan | ConvertTo-Json | Write-Output
    return
}

# The user must already have the intended game open in Chiaki. This launcher
# never opens Chiaki, connects an account or sends input to the game.
if ($ReplayVideo) {
    $video = (Resolve-Path -LiteralPath $ReplayVideo).Path
    $vlc = Join-Path $env:ProgramFiles 'VideoLAN\VLC\libvlc.dll'
    if (-not (Test-Path -LiteralPath $vlc -PathType Leaf)) { throw 'ReplayVideo requires an installed 64-bit VLC.' }
} elseif ($TargetProcessId) {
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
$launchArguments = if ($ReplayVideo) {
    @('--replay', ('"' + $video + '"'), '--replay-vlc', ('"' + $vlc + '"'), '--replay-start', [string]$ReplayStart, '--replay-seconds', '60')
} else { @('--pid', [string]$target.Id) }
if ($TargetWindowHandle -and -not $ReplayVideo) { $launchArguments += @('--hwnd', [string]$TargetWindowHandle) }
# Baseline preserves the entire selection. Subtitle mode changes scheduling
# only; no experimental glyph mask, category filtering or central crop is used.
$launchArguments += $engineArguments
if ($Region) { $launchArguments += @('--region', $Region) }
if ($LocalProfile -eq 'sensitive') { Write-Output 'Experimental sensitive OCR profile in use; complete reading of small text is not verified yet.' }
if ($TranslationEngine -eq 'simulated') {
    Write-Output 'translation_provider=simulated synthetic_replies_only quality=unverified'
} elseif ($TranslationEngine -eq 'deepl') {
    Write-Output "translation_provider=deepl context=$deeplContext fingerprint_prefix=$($deeplFingerprint.Substring(0,8)) quality=unverified"
}
$logDirectory = Join-Path $projectRoot 'logs'
New-Item -ItemType Directory -Path $logDirectory -Force | Out-Null
$runId = [Guid]::NewGuid().ToString('N')
$viewerStdout = Join-Path $logDirectory "live-ocr-$runId.stdout.local.log"
# Explicitly requested interactive viewer; logs stay private and are not echoed.
$viewerProcess = Start-Process -FilePath $viewer -ArgumentList $launchArguments -WorkingDirectory $projectRoot `
    -WindowStyle Normal -RedirectStandardOutput $viewerStdout `
    -RedirectStandardError (Join-Path $logDirectory "live-ocr-$runId.stderr.local.log") -PassThru
Write-Output "Live OCR viewer requested (process $($viewerProcess.Id)); verify the window is visible."
if ($MeasureTranslation) { Write-Output "Viewer timing will be written on orderly close to $viewerStdout" }
Write-Output 'Draw one complete text region directly on the game preview, then click OCR start. Draw again to replace it; R reselects.'
if ($TranslationEngine -eq 'none') {
    Write-Output 'This viewer shows original English OCR only; no translation engine was requested. Escape closes the viewer.'
} elseif ($TranslationEngine -eq 'simulated') {
    Write-Output 'This viewer also shows scripted fake Turkish replies; simulated is a UI fixture, never real quality. Escape closes the viewer.'
} elseif ($Live) {
    Write-Output 'Select the subtitle area and start reading; Turkish captions appear automatically. Escape closes the viewer.'
} else {
    Write-Output 'Turkish translation is enabled through the private DeepL config; review the English, then submit it or enable the automatic opt-in. Escape closes the viewer.'
}
