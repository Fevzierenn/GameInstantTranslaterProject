# Delivery Roadmap

Updated 2026-11-18 after repository, saved-evidence and live UI review. This is an ordered plan, not evidence that future milestones have passed or authorization for new installs/accounts/live capture.

## Baseline and Working Policy

- Saved supplied-video demo: 60 samples, 42 translated observations, warm request median 251 ms (178–929 ms). Startup, OCR and display are excluded; this is not PS5 end-to-end latency.
- Native region selection and OCR exist; translation currently runs in a separate Python experiment. OCR source fidelity and product integration remain open.
- Audit checks: existing Debug build CTest 74/74 and standalone persistent-worker tests 5/5 passed. No fresh Release build or live API/capture run in that audit.
- User-selected default: GPT-6.1 Sol, medium, for coordination, design, implementation and review. No mandatory Astra manager or automatic Astra escalation. Work in one agent by default; use narrowly scoped specialists only when their value exceeds the extra cost. Configuration is not runtime attestation.
- Reuse DeepL and installed tools. Keep Gemini disabled. Avoid provider comparisons, new OCR dependencies and repeated research until current evidence justifies them.

## 1. Make the Existing Worker Reliable

Correct process containment and cleanup on every spawn/failure path. Report actual assignment and cleanup verification rather than constants or process liveness. Define the deadline boundary and cover startup, blocked writes, cancellation and exit behavior; keep UI callbacks responsive. Register the persistent suite in ordinary offline checks.

Exit evidence: focused local tests for timeout/cancel/spawn failure/restart and no surviving owned process; telemetry matches observed events. No API calls required for this stage. Keep warm request timing separate from total elapsed time.

## 2. Improve OCR Source Fidelity

Preserve all visible text inside the user-selected region, including HUD/names/punctuation; do not shrink the selection to improve scores. Subtitle-only detection is insufficient. Use the existing user-selected region. Freeze baseline outputs and references for the supplied video, including bright/dark frames, transitions, blank scenes, punctuation and two-line subtitles. Prototype adaptive/local preprocessing in Python using available tools; compare on identical frames before changing native code. Keep raw OCR and provenance. Do not guess missing words or remove speaker names as generic cleanup.

Exit evidence: report exact observations, character/word errors, missed subtitle events and false positives with full denominators; demonstrate improvement without hiding regressions. Keep development and held-out validation separate. If preprocessing fails, record the failure before proposing a new engine or install.

## 3. Connect the Product Flow

After OCR improvement is accepted, port only the proven preprocessing into C++ and connect the translation adapter to the existing region UI. Preserve portable core boundaries and frame/session identities. Bound pending work, reject stale results, handle cancellation/source changes and retain the context on/off setting. Define automatic translation eligibility explicitly; the private demo's programmatic confirmation is not a product acceptance policy.

Exit evidence: supplied-video flow from region selection to Turkish display in the actual app; stale/late responses cannot overwrite the current subtitle; meaningful native Debug/Release and adapter checks pass. No heavy service SDK or Python-specific types enter the portable core.

## 4. Validate Translation and Total Delay

Review a fixed, small set with clean English sources and Turkish quality judgments: idioms, negation, names, numbers, tone and profanity. Compare context on/off on the same sources only if needed; do not treat API success as quality. Measure capture/sample, OCR, queue, translation and display separately, including cold start, p50/p95, failures and consecutive operation. Agree an end-to-end target before claiming real-time readiness.

Exit evidence: accepted quality cases and a repeatable full-pipeline report, with limits and unresolved failures stated. Use existing private results before spending more API quota.

## 5. Verify PS5 Gameplay

Once a live game target is explicitly confirmed, reuse the existing chiaki-ng setup and test actual subtitles, TV/controller continuity, scene changes, reconnect and an extended session. Keep live PS5 results separate from supplied-video/mock evidence.

Exit evidence: observed gameplay continuity and measured PS5-to-display behavior. Only then prioritize packaging, easier setup and broader game/resolution coverage. Mobile and provider expansion remain later work.

## Single-Region Live UI Checkpoint

The user replaced the public multi-region flow with one direct, replaceable text rectangle. Implemented and rebuilt in Debug/Release, with 28 affected CTest entries each and explicit generated UI suites passing. A live Chiaki preview, user selection and English OCR delivery were observed; correctness and Turkish translation remain open. Current follow-up: the restored local model improves the saved-frame scored result to 9/9 exact, but warm offline requests still take about 1.5 s and clipped text remains open. The opt-in adapter is now implemented and passes native saved-frame fixtures, with 86/86 Debug/Release CTest. Next perform the live local-engine source check before confirmed-source DeepL integration. See [runtime results](local-ocr-runtime.md). See [OCR recovery results](ocr-local-candidate-result.md). No automatic model/provider or gameplay-quality acceptance follows.

## Earlier Offline Next Task (Superseded by the Live Trial)

Stage 1 implemented locally on 2026-11-18: persistent tests 15/15 and five affected Debug/Release CTest entries each passed; no live/API timing remeasurement. Stage 2 diagnostic completed: no adaptive candidate accepted; see [results](ocr-adaptive-probe-result.md). Full-region layout comparison completed on 18 frames with no accepted candidate; see [result](ocr-full-region-result.md). Next: current-runtime provenance review before a full-region detector/recognizer comparison using installed models. No provider replacement, new installation or live console capture is needed to start.
