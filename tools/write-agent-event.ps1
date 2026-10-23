[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$From,
    [Parameter(Mandatory = $true)][string]$To,
    [Parameter(Mandatory = $true)][string]$Model,
    [Parameter(Mandatory = $true)]
    [ValidateSet('dispatch_summary', 'message', 'result_summary', 'verification')]
    [string]$Kind,
    [Parameter(Mandatory = $true)][string]$Message
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$logDirectory = Join-Path $projectRoot 'logs'
New-Item -ItemType Directory -Path $logDirectory -Force | Out-Null
$entry = [ordered]@{
    timestamp_utc = [DateTime]::UtcNow.ToString('o')
    from = $From
    to = $To
    model = $Model
    kind = $Kind
    message = $Message
}
# Record only public, deliberately selected orchestration messages. Never pass secrets.
$entry | ConvertTo-Json -Compress | Add-Content -LiteralPath (Join-Path $logDirectory 'agent-events.jsonl') -Encoding UTF8

