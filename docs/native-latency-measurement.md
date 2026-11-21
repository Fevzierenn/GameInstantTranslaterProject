# Native Local OCR Latency Stage Measurement

Date: 2026-11-18. Status: offline stage measurement COMPLETE for the
opt-in local OCR native pipeline. This is provider/scheduler process
observation on one machine, not PS5-to-display latency, not recognition
accuracy, and not a real-time readiness claim. No capture, API call,
install, security change or default engine/profile switch occurred.

## Change and Scope

The Windows local OCR provider gained an opt-in timing observation API:
`LocalOcrStartupTiming` (spawn, bounded model-readiness wait, spawn
attempts) and `LocalOcrStageTiming` (request-triggered spawn, readiness
wait, pipe write, child reply wait, reply read), exposed through
`startup_timing()` and `last_request_timing()`. Recording is observation
only: request policy, deadlines, per-request integrity checks, Job
containment, cancellation and cleanup behavior are unchanged. Timings are
authored on the single OCR worker thread and read there after the
corresponding call returns; -1 marks a stage that did not run.

`local_ocr_fixture_cli` gained an explicit `--measure` mode
(`<python> <bootstrap> <config> <corpus> <repeats 1..6>`) that runs the
existing corpus under the same scheduler, waits for the worker-owned
startup, then reports per-request `submit_us` (owner-thread admission and
grayscale conversion), `queue_us` (worker pickup), provider stages and
`total_us`, plus nearest-rank min/p50/p95/max summaries over successful
requests. It never scores text and never prints recognized content. The
existing `--run` mode is behavior-identical after helper extraction.

A pre-existing fake-child test race was hardened: the child creates its
PID file before writing content, so the suite now waits for written
content instead of mere file existence. The race was observed once under
deliberately parallel CTest load in Debug and is not a product issue.

## Observed Results (Release, default baseline config)

72 requests (18-case corpus x 4 passes), zero failures, zero restarts,
zero retained bytes at shutdown. Model readiness is measured at worker
construction, before the first request, matching the product UI that
gates Start/Enter on readiness.

- Startup: process spawn 16.5 ms; model readiness wait 23155862 us
  (~23.2 s) this session.
- Warm request stages over successful requests:
  - submit: p50 363 us, p95 431 us, max 902 us
  - queue: p50 12 us, p95 25 us, max 167 us
  - pipe write: p50 365 us, p95 516 us, max 675 us
  - child reply wait: p50 2186574 us, p95 2551750 us, max 3066615 us
  - reply read: p50 3 us, max 6 us (48 of 72 requests; 24 successful
    requests returned empty text, so no reply bytes existed to read)
  - total: p50 2190793 us, p95 2566428 us, max 3073652 us

Structural conclusion: roughly 99.8% of a warm request is child-side
model processing (reply wait). The sum of all parent-side stages is
about 0.8 ms at p50, so C++ plumbing is not the optimization target;
the child detection/recognition pipeline is. Requests stayed well under
the 40 s fixture watchdog throughout.

## Session Variability and Limits

This session's model readiness (~23.2 s) and warm request totals
(p50 ~2.19 s) are substantially slower than the earlier Release fixture
observations (first request including initialization 6518 ms; warm
median 1236 ms). Same machine, different session state; absolute
values vary, and no latency improvement or regression is claimed from
them. Hardware context remains the retained historical inventory
(GTX1650/4 GiB VRAM, about 16 GiB RAM); no new inventory was taken in
this milestone. The stage split, not the absolute number, is the
deliverable.
At this session's p95 (2.56 s) the live 3500 ms acquisition/display age
cap leaves roughly 0.9-1.3 s of acquisition-plus-display headroom, so
real-time readiness remains NOT established. Translation and display
stages are not connected to the native window and were not measured.
The corpus is exposed development data, not a held-out benchmark.

## Reproduction

Explicit offline run (private paths; no capture):

```powershell
.\build\release\local_ocr_fixture_cli.exe --measure C:\Python314\python.exe D:\GameInstantTranslaterProject\tools\ocr_stream_candidate_bootstrap.py D:\GameInstantTranslaterProject\build\ocr-local-20261118\stream-config.json D:\GameInstantTranslaterProject\build\ocr-local-20261118\native-corpus.local.tsv 4
```

Private evidence: `build/native-latency-20261118/measure-release.local.log`
(raw tool output), `measure-summary.local.json` (transcribed numbers,
hashes, labels), plus post-change `--run` fixture logs for both
configurations. The stream configuration and corpus hashes match the
prior native fixture evidence exactly; only the instrumented executable
changed. Do not regenerate the canonical profile or configuration.

## Validation

- Full CTest: 92/92 passed in Debug and 92/92 in Release, run
  sequentially, including the two new `--measure` rejection tests and
  the extended fake-child timing assertions (construction startup
  recorded; warm requests do not spawn; post-cancellation restart
  records spawn timing and a second spawn attempt). The earlier 86/86
  counts remain historical; the observed suite total is now 92.
- The refactored `--run` fixture was re-executed with the real local
  model after the change: Debug and Release both scored 13/13 exact,
  zero failures, zero retained bytes, exit 0; the five boundary-partial
  cases remain unscored as before.
- The fake-child provider suite passed three consecutive standalone
  Debug repetitions after the PID-content hardening.

## Remaining Work

The original parent-side measurement locates the delay inside the child.
It includes model execution and integrity checks within the same wait.

The 2026-11-21 follow-up used the existing child timing fields on six
annotated 1864×96 saved ROI images with the sensitive profile. The five
warm requests had a 1,834 ms median total and a 1,787 ms median for
import and configuration work. The detector median was 37 ms and the
model-load median was zero. The warm import and configuration stage
includes frozen configuration, model and process-origin verification.
The individual stage medians are descriptive and do not add to a route
median. This evidence covers the saved pilot only. [Pilot scope](video-validation-plan.md#first-annotated-replay-pilot)

The follow-up profiler attributed 10.18 s of inclusive cumulative work to
module-origin verification across the six-case batch, including startup.
The verified-file helper performed 4,343 calls. Native-module verification
took 2.50 s cumulative and configuration loading and verification took
0.43 s cumulative. These profiler values overlap through callers and
callees.

A read-only diagnostic repeated all 567 observed module-file checks from
one warm scan, including repeated paths. The production verification
function and expected digests stayed the same. Four alternating runs
gave medians of 830 ms serial and 578 ms using two threads. Synthetic
negative checks rejected changed and unlisted files in both modes. A
separate 208-file digest probe found 382 ms median with allocated reads,
326 ms with a reusable per-file buffer and 253 ms with parallel allocated
reads, with matching full SHA-256 results in every pass. The measurements
cover isolated verification work. Existing worker code and configurations
stay authoritative. Detailed timings are in ignored
`build/replay-p4-reference-20261121/`.

### Separately frozen candidate

A private frozen variant checks the same module origins and cached files
in two lanes, joins the worker thread, and propagates the first failure in
input order. The original bootstrap, backend, inventories and model bytes
are unchanged. Six synthetic cases matched the original verifier, covering
valid files, missing inventory entries, changed source or cache files and
multiple failures. The native Release fidelity run matched all 19 scored
references from 24 saved crops, with five partial cases unscored, no
failures and no retained images.

In sequential Release measurement runs on those 24 crops, native request
p50 fell from 1.469 s to 1.222 s and p95 from 1.751 s to 1.505 s, with no
failures or restarts. In one matched 22-second paced GTA replay per variant,
both reached the Windows translation control five times with the simulated
provider. Uncached host-frame-to-control p50 fell from 2.066 s (four writes)
to 1.616 s (five writes). The event sets differ because their OCR request
timing differs. Neither run registered trace drops or discarded
completions. These runs do not score source visibility or real provider
latency. The experimental artifacts are ignored and the defaults are
unchanged. Live readiness requires the PS5 trial and source-to-control
timing against an agreed target.

The same comparison was repeated in reverse order on a 22-second RDR2
clip delivered from a 4K source. Serial produced no writes and eleven
expired OCR results across two runs. The candidate produced one and two
writes respectively, with no expired results; those three control writes
took 2.49–3.03 s. The ROI included a clipped, recurring watermark and
short-text eligibility differed across observations. This is repeatable
delivery evidence for the variant, with no source-to-control coverage
claim. A separate title-only crop test exposed the same narrow-region
recognition gap in both, and adding measured black padding recovered all
four references in both. [Source observations](video-validation-plan.md#second-clip-check)
