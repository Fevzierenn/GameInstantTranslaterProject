# English-v5 beam10 comparison: deadline stop

Date: 2026-11-12. Status: **completion/resource gate FAIL; recognition comparison incomplete**. One authorized execution stopped after33 successful jobs and one timeout;33 remaining jobs were never started. No retry or tuning followed. This is exposed offline development evidence, not independent confirmation, live PS5 evidence or translation readiness.

## Scope and reviewed implementation

The user approved the [beam10 experiment](ocr-next-step-proposal.md), then explicitly approved the [two exact changed host identities](ocr-host-origin-revalidation-proposal.md) with "tamam devam et s". The earlier [singleton-policy setup stop](ocr-beam-candidate-result.md) remains preserved. The new versioned run is under ignored `build/beam-host-revalidated-20261112/`.

Schema5 trusts exactly the unchanged approved MpOAV identity and the two observed Kaspersky21.27.6.449 path/hash identities in comparison `0815fd2b0411409d0c19b27964d652393f5f5351f6b8ee4756e63e8322dfdaad`. Current hashes, sizes, canonical paths and complete Authenticode metadata were checked before/after signature inspection. No directory/signer-wide trust, replacement discovery or security-setting change occurred. Installation provenance remains an explicit unestablished third-party-host assumption.

Owner, coordinator and independent Sol reviewer passed43/43 stdlib/fake tests (32 backend,11 decoder). Five origin/native/spawn/hooks guard bodies remain AST-identical to preserved pre-revalidation sources. Decoder/model/detector/context2px/LINEAR preparation, beam10, all-class CTC, same-feed greedy controls and30s/512MiB/two-process/two-thread/64KiB limits did not change. Earlier600 exhaustive fake CTC fixtures remain algorithm evidence only. No native/CMake change; native tests were not rerun.

Manifest SHA256: `190aef86bcb71c2e89c641c12ad9938b148d0f03bba5c90b6efc4f58bf31275e`. Final configuration SHA256: `c5977e57d645b8d1ea666ca62241cd245edc9bd6967f8ffba0982f7891e6d49b`.

## Setup and execution release

Both contained no-image checks passed phase25 with CPU-only sessions, actual schema/dictionary/token identity matching the independent static438-class Softmax contract, verified native origins and Tesseract version. Discovery elapsed9.7030048s, peak137969664bytes; final confirmation6.4627736s, peak138665984bytes. Each observed at most2 processes, verified assignment/exit0/cleanup and no limit/API/overflow failure. These are setup timings, not recognition or stream latency.

Independent review and coordinator verified382/382 source/data bindings before image release. Development freeze SHA256: `37a07b3284e03fa29e9cfa227a78ea34aca1e87a24417ebf47659f2ab0b62256`. Original bundles59+1+7 contain67 unique exposed cases,51 positives/16 negatives,64 expected recognition inputs and32 eligible geometry lines. All prediction outputs/attempt ledgers were absent before release. All56 required reference codepoints were covered without changing the dictionary or references. The original sealed reserve was not opened.

## Measured stop

Bundle0 job33 (zero-based, the34th job; retained origin33) timed out. The runner stopped immediately; bundles1/2 were not launched. Its expected single recognition crop does not establish how far inference progressed. Durable attempt/result records and verified Job cleanup are preserved.

| Evidence | Result |
| --- | --- |
| Planned / launched jobs | 67 / 34 |
| Successful / failed launched jobs | 33 / 1 timeout |
| Never-started jobs | 33 |
| Primary whole-comparison quality-scored jobs | 0; all51 positives/16 negatives unscored |
| Successful returned recognition feeds | 36 |
| Failed-job recognition calls | unknown,0–1; total verified/bounded36–37 |
| New Tesseract image calls | 0; prior saved evidence joined parent-only |
| Sum of launched Job elapsed times | 236.4986495s |
| Job elapsed range | 5.1398916–43.1067759s |
| Peak aggregate committed memory | 152080384bytes |
| Maximum observed simultaneous processes | 1 |
| Assignment / cleanup | verified for all34 jobs |
| API errors / Job limit notifications / observation overflow | none |

The configured deadline was30s; the failed Job's observed total was43.1067759s, peak138760192bytes. Exit code1 followed supervisor termination; natural worker exit before cleanup was not observed. The elapsed measurement includes waiting/cleanup, and the supervisor has bounded cleanup waits. Separate deadline-detection and termination timestamps are absent: do not claim exact30s hard termination or attribute the excess solely to cleanup. The timeout's inference stage/cause is unknown; it is not proven to originate in beam decoding, model execution or memory pressure. No-image/image cold-process timings are not live subtitle latency.

## Independent recount and quality limits

The prebound independent verifier ran once with `--stopped`, without OCR. It reproduced34 consumed/completed attempts,33 valid successes, one timeout and33 unexecuted jobs. Successful records preserve36 actual input tensor hashes,36 pinned-greedy crop hashes,36 crop-byte identities and33 normalized whole-observation controls against context-v5. Detector/crop identities match; no boundary-limited successful crop was observed. Full32-line geometry acceptance was not established by this partial execution.

All33 successful beam observation arrays are identical to their saved context-v5 arrays. There is no observed recognition improvement in that completed subset; this is output-equality evidence, not a full67-case accuracy result. The primary scorer conservatively leaves the entire planned comparison quality-unscored after an incomplete/protocol/resource stop. The independent helper retains diagnostic subset edit counts privately; those are not a combined quality score or a substitute denominator. Do not publish a partial accuracy rate as candidate acceptance, call missing rows empty negatives, or report zero edits/false positives from unscored primary fields as measured correctness.

Selected immutable artifact SHA256 values:

| Artifact | SHA256 |
| --- | --- |
| predictions-000.json | afd537cf798b718c25970145e827d8704b3a6cb7d3b86af58aeab77beee4a563 |
| numeric-report.json | d278739a4b19fa218a06114b470bdf0ad02568a474af5cf8f742b78f4d1236ef |
| coordinator-stop-verification.json | 1df818391d1b870d2017c5aead6df30b565cbe8f9376dd773d546b4796b32b47 |
| execution-stop-summary.json | 7e47ba087f68678dd0ee3a0ed224d111fd450f5c62b701b992856ff9cfd804c0 |

Independent post-run source review confirmed382 unchanged bindings and the stop interpretation. Private outputs, journals, metadata and snapshots stay under ignored build directories; no recognized strings or media are reproduced here.

## Disposition

The fixed candidate failed its completion/deadline gate and is not promoted. No duration increase, optimization retry, beam-width change, output mixing or remaining-case completion is authorized by this execution. Context-v5 retains its historical, unpromoted50/51 development measurement with the unresolved one-letter error. Fresh confirmation, whole-video event recall, natural-image geometry, live latency/controller continuity and Turkish translation quality remain open.

Further recognition work requires a concrete Astra proposal based on these saved results; repeated diagnostics/evaluation alone are not a recognition improvement. No additional package/model acquisition, runtime integration, translation, capture, push or publication occurred. The user subsequently authorized local commits of the completed implementation/tests/results. Architecture was routed to Astra, implementation/review and independent recount to Sol; routing is not independent runtime service attestation.
