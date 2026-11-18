# Offline Video OCR and Turkish Report

## Scope and Evidence

The user requested all three supplied videos while PS5 access was unavailable.
This is an offline report, not PS5 capture, live acceptance or an accuracy score.
Private inputs, frozen configurations, source hashes, observations, thumbnails,
provider receipts and reports are under ignored `build/video-report-20261118/`.
Do not commit those artifacts or credentials.

The plan samples the full image every250 ms across each video's duration:
760 Franklin,3966 long GTA and2000 RDR2 observations,6726 in total. This is not
OCR of every video frame. Text visible for less than250 ms can be missed.
Original-resolution gray pixels reach the local learned detector/recognizer;
the detector applies its own960-pixel limit. Thumbnails are480 pixels wide.
Small text can therefore be missed even when a request returns `ok`. No complete
independent reference transcription exists for these videos.

No semantic/category/confidence cleanup, fuzzy source merging, spelling repair,
clipped-word completion or subtitle-only acceptance is applied by the report.
All detector survivors from the pinned pipeline are retained up to its explicit
candidate bound; an exceeded bound is an error, not silent truncation. Empty,
whitespace-only and failed observations remain distinct records. Only adjacent
exact source/status matches collapse into display intervals. Interval end is the
next sample boundary, not a measured disappearance time.

## Processing and Recovery

`video_ocr_report.py` and `video_report_segment.py` own bounded local model children
through `PersistentWorker`. The report-specific frozen backend supports up to4K
gray input and3840-pixel normalized recognition crops, without the comparison
Tesseract subprocess. It remains separate from the native opt-in stream backend.
Job assignment/limits precede resume; the child is CPU-only with no model network
access or fallback. Parent response waiting is30 s for offline processing; the
child's8 s inference budget remains. Scheduling, blocking I/O, system pauses and
cleanup mean this is not an OS-wide wall-clock guarantee.

The report mode checks complete pinned origins/configuration/models at startup,
periodically at30 s boundaries, and on orderly EOF; configuration bytes are also
bound per request. Interrupted jobs cannot claim an orderly final origin check.
Completed segment checks do not establish an uninterrupted all-video session.
Merged all-session verification flags therefore remain false when a retained
prefix was interrupted. This changes no Windows security settings.

Original flushed JSONL prefixes are preserved. Segment tasks cover the remaining
decoded ranges; separate continuation tasks cover interrupted segment tails.
The merger verifies range adjacency, unique global quarter-second sample indices
and exact expected sample-frame correspondence before accepting a report. Small
final EOF differences against a container's frame estimate are exposed explicitly;
interior gaps are never accepted. A first-version fractional-fps segment boundary
missed three Franklin samples: validation caught them, and explicit gap-fill
observations preserve their separate origin. The executed v1 source was archived privately. Its boundary calculation was
corrected after all producers finished and covered by a regression test.

Failed observations can be retried from a verified source frame. Original errors
remain in the raw archive, successful retries are separate records, and the
displayed interval names its original failure. `all-samples.local.jsonl` preserves
the original merged observations; `retries.local.jsonl` preserves retry results.

## Translation and Delivery

The existing DeepL Free configuration is used by an owned child. Only exact OCR
strings are sent, never media. The protocol labels authorization as
`user_requested_unreviewed_video_batch`; it does not impersonate per-line UI
confirmation or populate earlier-confirmed context. Requests ask for
quality_optimized, EN toTR, no previous-scene context, at most10 strings and3072
body bytes. The actual model is recorded. Batch result order follows the
[provider contract](https://developers.deepl.com/api-reference/translate/request-translation).

Only exact successful sources are reused. Provider whitespace is preserved;
malformed/empty translations are explicit per item rather than invalidating
unrelated batch items. OCR consisting only of whitespace is preserved and labelled
not applicable. Transient retries are bounded; quota/authentication failures stop
the batch without a paid upgrade or provider fallback. The normal sandbox account
failed network access; the authorized existing normal-user transport succeeded.
Keys are opened only in the owned provider child, never in the parent or logs.
Gemini remains disabled.

`video_report_render.py` emits a Turkish searchable HTML table with timestamps,
exact OCR, Turkish output, explicit statuses and lazy thumbnails. TXT files retain
the complete chronological list. Text is HTML-escaped. Local original video links
remain optional to reading the table; browser codec/container support can vary.
Partial reports carry an incomplete banner. A successful HTTP response or nonempty
OCR output is not a recognition-quality claim.

## Validation

Seven synthetic report/protocol checks,15 report-backend checks and15 persistent
lifecycle checks passed during development. They exercise framing/bounds,
authorization-before-credential access, whitespace preservation, HTML escaping,
exact grouping and coverage-gap rejection. They do not load real media/models or
call an API. Final private verification confirmed6726 unique scheduled observations,3782 display
intervals,3498 translated nonblank intervals and2789 unique translated sources.
All17 original timeouts recovered on retry; no remaining operation errors or
missing thumbnail references were found. This establishes processing completion,
not recognition fidelity. Decoded EOF differed from container estimates by1/2/1
frames respectively, retained explicitly. All-session final origin verification
remains false because interrupted prefixes were retained.
