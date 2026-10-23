# chiaki-ng M0 Feasibility Test Plan

Status: **FUNCTIONAL BASELINE PASSED for the tested setup**. The user reported 30+ minutes of successful secondary-account streaming with primary-account TV/controller gameplay, controller off/on recovery, and PC input confined in practice to the secondary account without affecting the main game. The Windows PNG was opened and verified locally. See [the evidence and limits](m0-status.md); performance targets and unexecuted experiments in this plan remain open. Preserve the working setup. Account changes and dependency installation remain outside authorization.

## Functional Acceptance — All Mandatory

- Maintain one continuous Remote Play session for at least 30 minutes while the user plays normally on TV with the controller connected to the PS5.
- Preserve controller assignment and TV gameplay without input interference, reassignment or disconnection that disrupts normal play.
- Acquire usable game imagery and export/reopen one valid PNG from the Windows stream view. Record whether this is rendered-window capture or decoded pixels.
- Record the account-role/controller configuration that actually works. Secondary-account streaming and controller off/on have successful user-reported trials here. PC input is active for the secondary account without observed main-game interference; neither its universal isolation nor the necessity of a secondary account for every setup is established.
- Keep account identifiers, tokens, pairing codes and registration keys out of logs, screenshots, repository files and shared artifacts.

Failure of TV/controller continuity blocks M0 regardless of video arrival. A connection that reconnects during the 30-minute trial does not pass the uninterrupted stability gate.

## Benchmark Conditions — Fill Before Testing

| Field | Value |
| --- | --- |
| Date, operator, game and test case | 2026-10-24 user-reported trial; game title private; secondary stream / primary TV gameplay |
| CPU, installed/usable RAM | NOT RECORDED; Task 1 observations are a starting point only |
| GPUs and actual decode/capture GPU | NOT RECORDED |
| Windows version/build and display scaling | NOT RECORDED |
| PS5 firmware, chiaki-ng version/build/hash | NOT RECORDED |
| Network topology, wired/Wi-Fi links, local versus PSN route | Local topology retained only in ignored `.env`; exact route unverified; omit addresses/identifiers |
| Configured and negotiated codec, resolution, FPS, HDR/SDR | NOT RECORDED |
| TV mode; captured content dimensions; window/minimization state | PNG 1917x1077 including application chrome/overlays; video-content rectangle and TV mode not measured |
| Account roles and controller connection/assignment | Secondary account Remote Play; primary-account gameplay with wireless PS5 controller (user-reported); exact variant unspecified |
| Measurement clock, sampling method and observation interval | NOT RECORDED |

## Procedure

1. Establish a no-Remote-Play baseline: game, TV output and physical-controller assignment work normally. Record existing official Remote Play symptoms separately; no supplied evidence establishes their cause or resolution.
2. Use ordinary supported registration/sign-in mechanisms with the user handling secrets. Prefer an initial local-network test. Do not read/export local Chiaki credential storage or automatically change account/security settings.
3. Test primary-account streaming while keeping the physical controller on the PS5. Observe prompts, assignment changes, disconnects, game access and TV output when connecting and disconnecting.
4. If the primary case fails, evaluate a user-approved secondary-account case through normal platform flows. Check controller selection of the primary user, game access and stream behavior. Record failure as a valid result. Historical Linux issue #449 does not validate this setup on current Windows.
5. Test controller off/on, ordinary reconnect, PS-button/user selection, and stream start/stop. Record every reassignment or TV/gameplay interruption.
6. In a safe game menu, investigate keyboard, mouse and attached PC-controller input paths. Verify whether remote input is truly disabled or only unused. No global receive-only mode has been established. Do not use synthetic keepalive inputs to hide instability or work around platform restrictions.
7. Run the best viable configuration for 30 uninterrupted minutes with actual TV gameplay. Record stream continuity and controller interference. Forced network-loss tests belong to a separate trial; restart the stability clock after any unplanned disconnect.
8. Capture one game-only image using an approved Windows capture method. Reopen the PNG, verify dimensions and visible game content, and record the capture path. Do not capture pairing/authentication screens. No PNG encoder exists in the current mock application.
9. Separately test resize, scaling, occlusion/minimization, app closure, network interruption and reconnect behavior. Reconnect must not display stale session images/results. Do not infer continued capture while minimized.

## Performance Targets — Distinct from Functional Gates

Target sustained decoded-frame delivery of at least 30 FPS where supported. Prefer a 1080p stream trial; record unsupported configurations explicitly. Captured window dimensions and capture FPS are not negotiated stream resolution or decoded FPS. Use trusted upstream decoder counters or a later decoded adapter to assess decoded throughput.

## Experimental Measurements

Record delivery intervals, frame age/queue delay, readback/conversion and crop latency independently. Later stages add OCR, cache, translation and display timings. Record PNG encoding and disk I/O separately from acquisition/cropping, outside production callbacks. Report interval, sample count, p50/p95, drops, CPU sampling method and working-set/memory measurements. Do not invent missing measurements or label host-local elapsed time as PS5-to-display latency.

Current bootstrap supports none of these real-stream measurements. A screenshot-only feasibility run may establish image availability while leaving latency instrumentation pending; report each criterion independently.

## Risks and Result Record

Check network instability, NAT/local discovery, codec/hardware-decode quality, HDR text contrast, controller/input behavior and protected-content restrictions. Sony documents unsupported combinations including video services/disc playback; no DRM bypass is allowed. A native fork would add ownership, GPU transfer, build and upstream synchronization risks.

For each case record `PASS`, `FAIL`, `BLOCKED` or `NOT RUN`, duration, sanitized observations and evidence location outside tracked captures. Record functional outcome separately from performance-target attainment. Close M0 only after the functional gates and measurement scope have been explicitly reviewed.

Sources and revision-pinned code evidence: [Task 1 evidence](task-1-evidence.md). See [Sony troubleshooting](https://www.playstation.com/en-us/support/games/ps4-remote-play-connection-troubleshooting/) and [historical issue #449](https://github.com/chiaki-ng/chiaki-ng/issues/449).

