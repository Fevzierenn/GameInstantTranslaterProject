# Isolated offline candidate backend

This opt-in Python producer implements the stage artifact contract in
[text_detector_probe.md](text_detector_probe.md). It changes no native/runtime
OCR or translation. Artifacts, references and observations stay under ignored
`build/`; public output contains numeric status/telemetry only.

## Prerequisites and freeze

Use only the already authorized, hash-inventoried local supply at
`build/ocr-candidates/ppocrv5`. Required inputs include models, local wheel-only
installation, `locks/supply-inventory.json`, `locks/preprocess-evidence.json`, and
`locks/import-origin-inventory.json`. The latter binds the existing base CPython
executable/runtime, inventoried installed module/native files and exact import
allowlist. No command below installs or downloads dependencies.

```powershell
python tests/ocr_candidate_backend_tests.py -v
python tools/ocr_candidate_backend.py freeze --output build/ocr-candidates/ppocrv5/runs/<new-id>/config.json --evidence build/ocr-candidates/ppocrv5/locks/preprocess-evidence.json --host-native-inventory build/ocr-candidates/ppocrv5/locks/host-native-inventory-20261031-v3.json
```

Freeze is create-only and binds worker, bootstrap, supervisor, preparation/scoring
helpers, model/dictionary, supply, preprocessing evidence and import inventory.
Changed source/configuration is a new candidate. Preserve every prior freeze and
result; do not overwrite artifacts or select thresholds from outputs.

The worker starts through the explicitly bound base interpreter with `-I -S`
and a fixed bootstrap. The bootstrap replaces `sys.path` with verified base
stdlib/DLL, exact local site-packages and project tools paths. It executes no
`site`, `.pth`, user-site or environment/CWD import hooks; origin, hash and hook
checks repeat after dependency imports and session creation. Windows OS DLLs
under the discovered System32/WinSxS roots form the explicit OS trust boundary.
The existing virtual-environment executable is a Windows redirector and is not
used to start the worker.

The optional host-native inventory is separate from the wheel supply. It binds
only explicitly reviewed existing host components by canonical path, exact hash,
version, signer and observed signature outcome. Freeze rechecks local
Authenticode identity; workers verify exact loaded bytes. It grants no directory
or signer-wide trust and never changes security software. A new unbound DLL
stops the diagnostic and requires provenance review before any inventory change.
The reviewed schema-3 set contains exactly `MpOAV.dll` (existing Windows Defender),
`com_antivirus.dll` and `product_info.dll` (existing third-party Kaspersky). The
Kaspersky files' Microsoft Hardware Compatibility signatures do not establish
Microsoft authorship. All three records must be inventoried; none is required to load. Unknown, duplicate,
changed or fourth records reject the inventory. Any fourth unbound host component
ends this candidate pending consolidated architecture review, with no further
iterative enrollment. The earlier single- and two-record
inventory and all prior freezes remain immutable historical artifacts.
The parent-only Authenticode query uses hidden `CREATE_NO_WINDOW`; on this host
detached PowerShell returns no signature payload. The contained worker and
Tesseract use `DETACHED_PROCESS` throughout, preserving their measured topology.

Imports may attempt Windows shell-based platform discovery. A default-deny
audit policy rejects those launches with `OSError` so the original standard
library can use its native API fallback. An exact, same-thread one-use grant
permits only the frozen direct Tesseract argv in its authorized phase, with the
verified `subprocess.Popen._execute_child` code identity and live argv/executable,
`shell=False` and detached creation flags. The observed U+0001 native audit
argument is never command-line evidence. The lease clears even after launch,
reader allocation/start, waiting or cleanup failure. The Windows Job remains
the actual process/resource containment boundary.

## Operational diagnostic before image inference

```powershell
python tools/ocr_candidate_backend.py diagnose --version-only --config build/ocr-candidates/ppocrv5/runs/<new-id>/config.json --output build/ocr-candidates/ppocrv5/runs/<new-id>/version.json
python tools/ocr_candidate_backend.py diagnose --config build/ocr-candidates/ppocrv5/runs/<new-id>/config.json --output build/ocr-candidates/ppocrv5/runs/<new-id>/operational.json
```

This command only imports dependencies, creates the two CPU sessions, validates
model schemas/dictionary and runs the existing Tesseract `--version`. It never
loads an image or executes model inference. A tiny numeric `.phase` sidecar
survives forced Job termination: 0 before bootstrap; 1 worker entry; 2 verified
configuration; 3/4 before/after version-only launch; 10 before OpenCV import;
11/12/13/14 after OpenCV/NumPy/ORT/RapidOCR;
15 verified imported origins; 20 before detector session; 21 detector loaded;
22 recognizer loaded; 23 schema/origins verified; 24 before Tesseract version;
25 version completed. A checkpoint records progress, not correctness.
Inspect both supervisor telemetry and the worker status: a clean exit carrying
`backend_error` is still an operational failure. Diagnostic-only missing-origin
details may appear in a bounded ignored `.origin.json` sidecar; never copy full
machine paths or raw diagnostics into public logs.

Private Job telemetry distinguishes notification codes 3 (active-process limit),
9 (process-memory limit), and 10 (aggregate Job-memory limit), native worker exit,
cleanup and observed private Job active-process counts. Failed allocation attempts
need not appear as successful peak committed memory. The supervisor and host are
outside the Job-memory bound.

## Image comparison only after the operational gate

```powershell
python tools/ocr_candidate_backend.py run --bundle build/<prepared>/jobs.json --config build/ocr-candidates/ppocrv5/runs/<new-id>/config.json --output build/ocr-candidates/ppocrv5/runs/<new-id>/predictions.json
```

One original integer-grayscale ROI is processed per Job. Detector preprocessing
uses pinned RapidOCR 3.10.0 BGR replicated-gray, half mean/std, max-side 960 and
upstream rounding. Every raw DB survivor retains its paired polygon/score;
one common deterministic permutation orders both. No wrapper score filter or
word repair is applied. Oracle recognition, detected-line recognition and
detected-line Tesseract are separate arms. Contour/candidate/line-width overflow
fails the case rather than truncating it.

The supervisor creates the worker suspended, assigns and verifies exact Job
membership, then resumes it. Root and sequential children use detached startup
to avoid extra console hosts. All original startup/import/session/detection/crop
work shares 30 seconds, 512 MiB aggregate Job committed memory, two active
processes and 64 KiB serialized result. CPU inference is sequential; each ORT
session uses one intra-op/inter-op thread, OpenCV/BLAS are capped at two. At most
one sequential Tesseract descendant exists. Cancel, deadline, output/Job limit,
unexpected worker exit and supervisor death terminate owned members. Limits
cannot be raised through this CLI.
The frozen worker-local environment includes both `OMP_NUM_THREADS=2` and
`OMP_THREAD_LIMIT=2`, inherited by Tesseract, plus the declared BLAS/MKL/NumExpr
limits. No global environment or PATH is changed. Version-only execution is not
evidence of recognition-time thread behavior.

The immutable initial candidate at `runs/frozen-20261030` produced six exposed
`resource_limit` failures and zero scored cases. Its original telemetry does not
identify the failure phase or distinguish the limit event; subsequent topology
diagnostics do not retroactively establish that cause. No quality result follows
from those failures. Fresh validation remains unused while feasibility fails;
the [freeze ruling](../docs/text-detector-freeze-clarification.md) requires a new
sealed confirmatory set for the changed candidate. No live/PS5 or translation
readiness claim is supported by fixture, import or version-only success.
