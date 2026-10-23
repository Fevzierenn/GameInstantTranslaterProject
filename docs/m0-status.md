# M0 Validation Status

Updated: 2026-10-24. Status: **PASS — functional feasibility for the tested Windows setup**.

Basis: user-reported 30+ minute hardware trial, successful controller reconnect and account-based input separation, plus agent-verified PNG decoding/visual inspection. This closes the initial TV/controller feasibility gate for this setup. It does not establish automated frame delivery, performance targets or universal behavior across consoles/accounts/games.

## Evidence Recorded

| Check | Status | Evidence and limits |
| --- | --- | --- |
| chiaki-ng connection to PS5 | USER-REPORTED PASS | User reports successful Remote Play using a secondary account. |
| Main-account TV gameplay with physical controller | USER-REPORTED PASS | User reports playing the main-account game with a wireless PS5 controller while the secondary-account stream is active. This clarifies the earlier informal "DualShock" description; exact controller variant remains unspecified. |
| At least 30 uninterrupted minutes | USER-REPORTED PASS | User explicitly confirmed "30+ minutes without problems" in response to the TV/controller/session/input checklist. Actual duration beyond 30 minutes was not timed by the agent. |
| No controller disconnect, account reassignment or input interference in that trial | USER-REPORTED PASS | Covered by the user's explicit response. Does not establish that every remote input path is disabled. |
| Installed/running Windows client | LOCALLY OBSERVED | Process inspection found chiaki-ng running/responding; executable reports 1.9.9.0. Process uptime is not proof of connection duration. |
| Windows PNG exported and reopened | LOCALLY VERIFIED PASS | User supplied ignored `captures/game01.png`; agent successfully decoded/viewed it and checked PNG chunk CRCs/end marker. Readable game content is visible. Capture is a rendered-window screenshot with application chrome/connection overlays, not a raw decoded frame or sanitized game-only fixture. |
| Controller off/on and deliberate reconnect behavior | USER-REPORTED PASS | User explicitly confirmed switching the controller off/on without problems in the working setup. |
| Remote input disabled versus isolated | USER-REPORTED FUNCTIONAL SEPARATION | PC input remains active for the secondary account used by Remote Play. The user reports that it does not affect the primary-account game, which is controlled by the PS5 controller. This is observed account-based separation, not a verified receive-only mode or protocol guarantee. |
| Primary account used for Remote Play login | NOT TESTED — alternative configuration | The accepted working case uses secondary login and primary gameplay. The primary account's TV/controller behavior is validated; streaming directly as that account and proving secondary-account necessity were not required to repeat the successful baseline. |
| Resolution, codec, decoded FPS and latency | NOT MEASURED | User reports "High Quality"; this does not establish numeric stream resolution, codec or FPS. Screenshot size is 1917x1077, independently of negotiated stream dimensions. |

## Recorded Conditions and Remaining Unknowns

| Condition | Recorded value |
| --- | --- |
| Game | User-reported PS5 game; title retained only in ignored local `.env` |
| Controller/link | Wireless PS5 controller; exact variant not specified |
| Input/account assignment | PS5 controller manages primary-account gameplay; PC input operates the secondary Remote Play account without observed effect on that game (user-reported) |
| Network | Local topology retained only in ignored local `.env`; band/link quality not measured |
| Quality label | "High Quality" (user-reported and visible); do not translate this label into a numeric resolution |
| Stream codec/resolution/FPS, HDR/SDR | Unknown |
| Captured file | Local ignored `captures/game01.png`, 2,316,226 bytes, 1917x1077, 8-bit RGBA PNG |
| Capture method | User-created Windows screenshot of the chiaki-ng window; exact utility not confirmed |
| PNG SHA-256 | Retained only in ignored local `.env`; original image is private |

Screenshot dimensions include the window/overlay capture and cannot identify native stream resolution. The PNG visibly contains connection information: do not transcribe it into documentation or publish the original. No account identifiers or endpoints are recorded here. Existing Task 1 hardware observations may be referenced with their inspection date; actual decode/capture GPU is not established.

## Acceptance Review and Limits

The mandatory functional baseline is satisfied for the recorded case: working PS5 stream, normal primary-account TV gameplay for 30+ minutes, controller continuity/reconnect, no observed PC-input interference, and a valid Windows PNG. Hardware outcomes are user reports; image validity was checked locally. No credentials or account identifiers were added to tracked evidence; the original screenshot remains local and ignored.

PC input is enabled, not disabled. Account-level separation in this trial does not guarantee that every keyboard shortcut, system-menu action, focus change or later reconnect is harmless. No claims are made for untested configurations; preserve the working arrangement and recheck interference during real capture integration.

Performance targets and experiments remain open: codec, negotiated resolution/FPS, decoded throughput, crop/readback/PNG timing, CPU/GPU sampling and end-to-end latency. "High Quality" and screenshot dimensions do not fill those gaps. Network-loss recovery, minimization/HDR and platform portability are later integration checks. See [the test plan](chiaki-feasibility-test-plan.md) for the full matrix; passing this baseline does not mark all matrix cases executed.

## Next Step

M1 bootstrap and the subsequent scoped M2 Windows capture spike are complete; see [M2 verification](m2-verification.md). No source adapter or dependencies were added during M0 itself. Next region work must exclude application chrome/temporary overlays and use the video-content rectangle. Do not jump to translation or mobile work.

