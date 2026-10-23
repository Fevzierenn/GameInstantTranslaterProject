[CmdletBinding()]
param([switch]$Once)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$logFile = Join-Path $projectRoot 'logs/agent-events.jsonl'
if (-not (Test-Path -LiteralPath $logFile)) {
    Write-Output 'No recorded agent events yet. Start an authorized agent task first.'
    exit 1
}

Write-Output 'Agent activity: selected public messages and labelled summaries; not internal reasoning or a native Codex event subscription.'
Write-Output 'Press Ctrl+C to stop watching.'
$contentOptions = @{ LiteralPath = $logFile; Encoding = 'UTF8'; Tail = 40 }
if (-not $Once) { $contentOptions['Wait'] = $true }
Get-Content @contentOptions | ForEach-Object {
    try {
        $entry = $_ | ConvertFrom-Json
        Write-Output ('[{0}] {1} -> {2} | {3} | {4}' -f $entry.timestamp_utc, $entry.from, $entry.to, $entry.model, $entry.kind)
        Write-Output ('  ' + $entry.message)
    }
    catch {
        Write-Warning 'Skipped an invalid event record.'
    }
}
