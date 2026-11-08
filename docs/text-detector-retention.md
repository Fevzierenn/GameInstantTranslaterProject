# Exposed Text-Only Retention Diagnostic

Date: 2026-11-07. Status: **retention preservation failed; quality gate OPEN**. This is an offline, previously exposed still-image diagnostic, not fresh validation, PS5 evidence, runtime integration or translation readiness. Implementation was requested/configured as `gpt-6.1-sol`; architecture interpretation was requested/configured as `gpt-6-astra`. Runtime model identities are not independently attested.

## Frozen inputs and execution

[Verified local preparation] The unchanged backend configuration SHA256 is `a7e061f0ad0b35e9db1d712a313ffd20a100ba6d2fd512a21e96a9d45e81a3ee`; its five source hashes matched the frozen files. Four pinned manifest hashes matched their recorded values. The inventory contains 37 occurrences: 24 natural, 12 exposed synthetic and one generated Win32 UI still. One overlapping natural occurrence was deduplicated by identical ROI PGM and original reference byte hashes, leaving 36 unique cases. No case was selected by previous outcome. Two reference-free bundles contain 35 and one job; `oracle_images=[]` throughout. Geometry and oracle evaluation are unavailable. The final preparation SHA256 is recorded below; `inspect` revalidated all 36 job/image/reference bindings. No original image, ROI, reference, model, backend source or inference parameter was changed.

[Verified local execution] Both original bundles completed 36/36 jobs with no timeout, resource limit, unsupported, cancellation or backend error. Assignment before resume and cleanup were reported for all 36. No Job limit notification or active-process observation overflow occurred. Maximum observed simultaneous processes and private Job PID count were two; cumulative total processes reached three in seven jobs because Tesseract descendants were sequential. Maximum Job committed memory was 155,930,624 bytes; maximum per-job elapsed time was 12.3001 seconds. The configured limits remained two simultaneous processes, 512 MiB aggregate Job committed memory, 30 seconds per job and 64 KiB result. These are cold offline jobs, not subtitle latency. Telemetry and output provenance in the artifacts are claims; the coordinator observed the local command execution and separately inspected the numeric telemetry, but this is not independent OS-level attestation of every process event.

The initial scorer incorrectly treated cumulative `total_job_processes` as an active-process count and rejected seven otherwise successful jobs. Sol corrected only that scorer check: cumulative total must be a positive integer, while both active-process peaks remain at most two. The preparation was regenerated after the scorer source hash changed. The two bundle SHA256 values remained identical, so the original 36 predictions were reused without inference retry.

## Numeric results

[Coordinator independently recalculated] A separate in-memory implementation of normalization and Levenshtein distance reproduced the report aggregates without exposing reference or observation strings.

| Route | Exact positives | Character edits / reference chars | Word edits / reference words | Negative false positives | Failed jobs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Detected learned recognizer | 30/32 | 2/1264 | 2/236 | 0/4 | 0/36 |
| Detected Tesseract control | 23/32 | 73/1264 | 24/236 | 0/4 | 0/36 |

Learned-route natural unique cases were 21/22 exact with 0/1 negative false positives; exposed synthetic cases were 8/9 exact with 0/3 negative false positives; the generated UI still was 1/1 exact. The two learned-route nonexact unique positives were both **previously exact**: one `prior_natural` occurrence and one `formerly_sealed_synthetic` occurrence. This is a retained-text regression, despite the small aggregate edit count. The 13-case and 11-case natural manifests overlap by one case; their group totals must not be added as independent evidence. No empty positive or missing observation occurred. The report keeps full denominators and records geometry/oracle as not evaluated.

Ignored artifacts: final `build/retention-review-20261107-v2/preparation.json` SHA256 `313a313f5800a79c3d0e726a4cfa5dd39ddc80ff0cc6b06222a5b0fa55e2de48`; numeric `build/retention-review-20261107-v2/report.json` SHA256 `a9dd890ec5af1b2fdf2cc7987e67ffc8dabddf2f43e522d52696e7ae55a1fa79`. The superseded pre-fix preparation SHA256 `0f11d9a5f22fbcbff669a02d1257d7085907b229da655d30c0049b88542f3d2a` remains historical only. Prediction bundle SHA256 values were `c062013c4f0f9f00892d4315cd176226f83a309669600c2e1688d9dc651765ff` and `98b2a0fe20c2de0f69a9a0ed3140390a8c31cbaa1292b222aeae6b787bdb1ef1`. Reference and recognized strings remain only in ignored artifacts.

## Verification and decision boundary

[Coordinator verification] `tests/ocr_candidate_retention_probe_tests.py` passed 15/15 after the cumulative-process correction; `tests/text_detector_probe_tests.py` passed 19/19. The corrected CLI `inspect` passed for all 36 unique cases and two bundles. No native source or CMake changed, so historical native build/CTest results were not rerun. The original strict annotation containment result remains 0/4 failed. This diagnostic cannot pass geometry or fresh-validation gates, and the observed regressions directly fail retained-text preservation. Do not promote the candidate to runtime or automatic translation on these results.

[Astra requested/configured architecture interpretation; runtime identity unverified] Freeze this evidence and candidate. The independent four-line ink audit remains useful for the original geometry question, but cannot explain both new text regressions or pass the gate. Before any new inference, separately predeclare an inspection of saved regression provenance, crop geometry and outputs; keep it diagnostic and reference strings private. Do not run fresh confirmatory validation while these failures remain. New oracle calls, crop/recognizer changes or broader diagnostics need a separate scope decision.
