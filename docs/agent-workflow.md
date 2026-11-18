# Agent Models and Terminal Visibility

## Current Policy (2026-11-17)

The user selected `gpt-6.1-sol` / medium for coordination, architecture, implementation and review to reduce token cost. Prefer one agent; use scoped specialists only when needed. Astra is not a mandatory manager and requires a new user request. Main/default settings already matched; architect and reviewer role files now match too. Configuration is not proof of the active parent runtime. The table below records historical work.

## What Ran

| Responsibility | Requested/configured model | Observed evidence |
| --- | --- | --- |
| Main coordinator | User configuration selects `gpt-6.1-sol`, medium | Active parent runtime identity is not independently exposed through this task's tools. Configuration is not attestation. |
| Task 1 / M2 architect | Explicit `gpt-6-astra` | Agent confirmed Astra harness identity; accepted foundation architecture and later ADR 0003's native C ABI boundary. |
| Task 1 / M2 explorer | Inherited parent settings | Pinned upstream research and local C ABI toolchain probes completed; exact inherited runtime model was not independently established. |
| Task 2 / M2 implementation | Explicit `gpt-6.1-sol` | Worker confirmed Sol harness identity; implemented core/mock and Windows capture, tests and review improvements. |
| Task 2 / M2 reviewer | Explicit `gpt-6.1-sol`, high reasoning | Read-only reviews completed; runtime identity was not independently visible. M2 had no actionable source bug; optional CLI diagnostic assertions were implemented. |
| Tester role | Configured `gpt-6.1-sol`, medium | Available configuration only; no separate tester was needed for this milestone. |
| M3 architect | Explicit `gpt-6-astra` | Produced ADR 0004 and concrete region/UI design; child runtime model identity was not independently exposed. |
| M3 core and native UI | Two explicit `gpt-6.1-sol` workers | Separate file ownership; implemented portable processing and Win32 debug tool. Child runtime identity was not independently exposed. |
| M3 reviewer | Explicit `gpt-6.1-sol`, high | Independent read-only review found no verified actionable bug; child runtime identity was not independently exposed. |

The coordinator sends scoped assignments; agents send findings/results back. Current architecture, implementation and review use Sol / medium; past Astra assignments remain historical evidence. Agents do not automatically share private reasoning. A role name alone does not select a model. Across new sessions, use [the handoff](current-state.md) and ADRs rather than assuming old agent threads are available. M2 and M3 specialist tasks are finished; the coordinator ran final integration checks.

## Start a Terminal Session with an Explicit Model

Codex CLI `0.163.0` was verified. If `codex` is on PATH, from the repository root:

```powershell
codex --model gpt-6.1-sol --no-alt-screen
```

In the inspected environment it is not on PATH; invoke the installed executable instead:

```powershell
$codexExe = Join-Path $env:USERPROFILE '.codex\packages\standalone\releases\0.163.0-x86_64-pc-windows-msvc\bin\codex.exe'
& $codexExe --model gpt-6.1-sol --no-alt-screen
```

The path is machine-specific and changes when Codex updates. In the interactive session, `/status` displays the active model; `/model` shows available choices. `codex agents --no-alt-screen` opens the installed CLI's session browser on its shared daemon. Visibility of this app's threads depends on using the same daemon/session context; it is not promised by the local log watcher.

Use Sol / medium for a focused task. Do not spawn agents merely to satisfy a role ceremony or silently substitute another model. The architect role is an optional Sol specialist, not an Astra approval gate.

## Role Configuration and Trust

`.codex/agents/{architect,explorer,tester,reviewer}.toml` use the documented standalone schema. Every file sets `name`, `description`, `developer_instructions`, `model` and `model_reasoning_effort`. `.codex/config.toml` selects `gpt-6.1-sol` / medium for the main session, enables agents and caps concurrent subagents at three. Role instructions do not replace the parent's sandbox or approval policy.

Codex initially reported this checkout as **untrusted**, so project-local configuration was skipped. Review the files and accept the project's trust prompt in your own interactive Codex session to activate them persistently. No global trust setting was edited during bootstrap. The validation tool uses an optional trust override for its child processes only.

```powershell
python .\tools\validate-agent-config.py
python .\tools\validate-agent-config.py --check-cli --trust-for-check --codex $codexExe
```

The first checks TOML and required project fields. The second performs installed-CLI strict configuration reading without creating a thread, submitting a model turn or printing raw configuration/prompts. Under this sandbox the CLI could not locate its home; the successful check ran with narrowly approved access outside that sandbox. A normal user terminal should supply its user profile.

Standalone discovery and parsing were also checked against [the CLI's version-pinned loader](https://github.com/openai/codex/blob/rust-v0.163.0/codex-rs/agent-roles/src/loader.rs) and [role parser](https://github.com/openai/codex/blob/rust-v0.163.0/codex-rs/agent-roles/src/agent_role_config.rs). The CLI check does not expose the resolved role registry or prove a custom-role spawn. Live model-specific delegation was tested separately through this session's explicit routing interface.

References: [official subagent configuration](https://learn.chatgpt.com/docs/agent-configuration/subagents), [configuration/trust reference](https://learn.chatgpt.com/docs/config-file/config-reference), [interactive status/settings](https://learn.chatgpt.com/docs/developer-settings).

## Watch Public Agent Communication

```powershell
powershell -NoProfile -ExecutionPolicy RemoteSigned -File .\tools\watch-agents.ps1
```

This process-local execution policy allows locally written scripts without changing the system setting. Alternatively, use `Get-Content .\logs\agent-events.jsonl -Tail 40 -Wait`. `-Once` on the watcher prints a snapshot and exits. Stop continuous watching with Ctrl+C.

The coordinator records selected real public handoffs and results to ignored `logs/agent-events.jsonl`. `message` represents a selected public message; `dispatch_summary`, `result_summary` and `verification` are deliberately labelled records. Timestamps record when an entry was written, not necessarily when the original event occurred. This is a human-maintained activity mirror, not a hook into every native Codex event. Future tasks require the coordinator to keep recording public milestones.

Never pass secrets or raw prompts/configuration to the event writer. It does not automatically redact arbitrary text. Example with synthetic public text only:

```powershell
powershell -NoProfile -ExecutionPolicy RemoteSigned -File .\tools\write-agent-event.ps1 -From coordinator -To architect -Model gpt-6.1-sol -Kind dispatch_summary -Message 'Review the bounded frame ownership design.'
```

