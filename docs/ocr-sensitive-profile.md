# Experimental Sensitive Local OCR Profile

Date: 2026-11-18. Status: small exposed-data punctuation improvement, available
opt-in through the existing native provider. Not accepted for all-visible-text
or live gameplay quality. No model installation, API call or security change.
Configured preference remains Sol / medium, one agent; runtime identity is not
independently attested.

## Change and Evidence

Only the pinned DB detector's pixel threshold changes from0.3 to0.2. Model bytes,
box threshold0.5, maximum side960, unclip1.6, original selected-region pixels,
two-pixel context, candidate bounds, per-request origin checks, Job containment
and deadlines remain unchanged. No spelling repair, semantic/category filtering
or replacement punctuation is introduced.

On the previously exposed six development full frames, the profile restores one
visually verified comma. Known-item exactness changes from5/9 to6/9, character
edits from24 to23, and the two completely referenced frames remain2/2 exact.
The three previously audited additional frames remain3/9 known items exact with
33 character edits. Combined diagnostic:9/18 known items exact versus8/18, with
the same7 missing small/stylized items. All6 subtitle observations now match their
assistant references; this tiny exposed sample is not general accuracy evidence.
Seven of the9 full-frame references remain incomplete, so whole-region
completeness is not established. A separate box-threshold0.35 experiment produced
no improvement and was not promoted.

The existing native18-input region fixture passes in Debug and Release with this
profile:13/13 scored references exact, zero operation failures and zero retained
gray bytes. The same9 written and4 blank references remain development evidence;
five boundary-partial cases remain unscored. These are not new PS5 observations.

Three unchanged1920x1080 source images were also submitted through the Release
C++ provider using frozen Python-output parity references. Baseline matches2/3;
sensitive matches3/3, with zero operation failures in either run. The difference
is the restored comma. These references check transport/output parity, NOT full
visible-region truth; no empty image is inferred from empty model output. The
human-verified comma is inside an otherwise partially annotated frame.

The canonical prepared configuration was separately run through the same3-case
native parity check:3/3, exit0. Its content hash is
`353204f366beb9075f8da4d99754f9fd7b9b1a6711938aadb70245ed7c1007f7`.
The18-case configuration is semantically identical but has different line endings;
those two file hashes must not be conflated. No latency improvement is claimed:
observed warm native fixture requests still take roughly1.4-1.8 s, excluding live
capture/display behavior, and initial requests include startup.

## Reproducible Preparation and Launch

`tools/ocr_local_profile.py` verifies the existing frozen streaming source/model
and finite host inventories, accepts only the reviewed baseline combination,
derives a separate configuration and verifies its output. It refuses overwriting
the baseline or an existing output/receipt. Its receipt records the sole parameter
change and explicitly leaves live acceptance/default-change flags false. It loads
no OCR model, starts no process and downloads nothing.

The private profile is already prepared on this machine. To reproduce it only
when the output does not exist:

```powershell
python tools/ocr_local_profile.py --profile sensitive --baseline D:\GameInstantTranslaterProject\build\ocr-local-20261118\stream-config.json --output D:\GameInstantTranslaterProject\build\ocr-local-20261118\stream-config-sensitive.json
```

Read-only prerequisite check, with no capture/launch:

```powershell
.\tools\start-live-ocr.ps1 -OcrEngine local -LocalProfile sensitive -ValidateOnly
```

Once a current game target is explicitly confirmed, use the same command without
`-ValidateOnly`, optionally with an explicitly selected process ID. The user draws
one complete region; the profile never chooses a smaller area. No fallback engine
is selected. `LocalProfile sensitive` requires `OcrEngine local` and cannot be
combined with a custom `LocalConfig`. Both default engine selection (Tesseract)
and default local configuration remain unchanged. The launcher identifies this as
an experimental profile; it is not automatically enabled.

## Checks and Remaining Work

Seven synthetic tests cover the one-parameter derivation, nonmutation, rejected
unreviewed combinations/worker/network policy, no overwrite, failed source binding,
and launcher engine/profile ambiguity without capture or private dependencies.
Real private evidence is under `build/ocr-region-recall-20261118/`; raw predictions,
references and host paths remain ignored. The previous nine-frame audit is retained
unchanged; new results are separate.

This is a small punctuation improvement, not a small-text recall fix. Small labels,
stylized text and monetary layout remain unresolved. Native Turkish translation
is still unconnected, and live PS5 accuracy/total delay remain unverified.
