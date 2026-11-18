# Phase-1 Live Demo and OCR Noise Diagnosis

Latest scope: the user requires all visible text inside their region, including HUD/names. Subtitle-only negative counts below cannot justify discarding other real text. See [full-region results](ocr-full-region-result.md).

Correction (2026-11-18): [direct crop inspection and the adaptive comparison](ocr-adaptive-probe-result.md) found only four target-subtitle positives in the twelve frames. In particular 63-64 contain no subtitle; later crops include an off-target HUD label. Earlier descriptions below of those frames as unreadable subtitles are superseded. No tested adaptive candidate improved both positive fidelity and negative rejection, so none was ported. Semantic cleanup/word repair remains unimplemented and must not erase genuine source text. Historical warm translation timing alone also does not establish transport reliability.

Checkpoint: 2026-11-17. Translation is fast and reliable (~250 ms, persistent worker); the actual bottleneck for live use is **OCR source quality**, not translation. This document records the live demo, the diagnosis, and the exact next step.

## Phase-1 live demo

`build/translation-prototype/live_demo.local.py` (private/ignored) runs end to end:

1. Spawns `build/debug/video_review_export.exe --continuous` on the GTA5 arguing video, 60-120 s, 1 s sampling, fixed ROI `230,993,1460,77`.
2. Polls the growing `manifest.partial.json`, then `manifest.json`.
3. Deduplicates consecutive identical subtitles and skips empty/garbage lines.
4. Auto-translates each new subtitle through `tools/deepl_persistent.py` (context-free, one subtitle at a time).
5. Prints a live `[time] English -> Turkish` timeline and writes `live-timeline.local.json`.

Result: 42 distinct subtitles, median ~250 ms per translation, no transport timeout. The coherent dialogue (e.g. "Cheap and fucking easy." -> "Ucuz ve lanet olasıca kolay.") is fluent. But noisy frames carry garbage into Turkish.

Private session: `build/translation-prototype/live-demo-20261117231221/`.

## Important framing

The app's real flow lets the **user select the region(s)** to translate (`apps/regions_debug`, the existing Win32 UI). The demo used a fixed wide ROI only as a simplification. Any OCR improvement must run **inside the user-selected crop**, and the region should stay user-chosen rather than auto-detected (see below).

## OCR noise diagnosis

Same 12 frames (60-71 s) exported twice: `--profile baseline` and `--profile glyph_mask_v3` (`build/translation-prototype/ocr-profile-baseline-20261117`, `ocr-profile-v3-20261117`).

ROI brightness statistics (`roi-stats.local.json`):

| Seek | OCR result | ROI mean | bright% (>200) | Note |
| --- | --- | --- | --- | --- |
| 60 s | "My job." readable | 76 | 13 | dark scene, OK |
| 61 s | garbage | 111 | 31 | transition/mixed |
| 62 s | "Get your own." barely | 228 | 96.5 | bright scene |
| 63 s | garbage | 228 | 96.7 | bright scene |
| 64 s | garbage | 228 | 96.5 | bright scene |
| 65-67 s | empty | 33-37 | 0 | no subtitle |
| 68-71 s | garbage | 28-39 | 0 | dark but fragments/tag/position |

Findings:

1. **Bright backgrounds hurt most.** When ~96% of the ROI is near-white (mean ~228), the white subtitle text loses contrast; only the thin dark outline survives, so Tesseract misreads (63-64 fully garbage, 62 barely).
2. **Dark frames also fail** for other reasons: partial reads, the trailing speaker tag `Pa`, incorrect subtitle position, or transitions.
3. **`glyph_mask_v3` does not help here.** It produced byte-identical OCR for every frame: it falls back to the original ROI for this content's polarity, so its background masking never engages.
4. **Automated tight-box detection fails.** Cropping by edge density returned the whole ROI (box `0,0,1460,77`) because background edges dominate; `tight-ocr.local.json` shows no clean gain.
5. **A single global threshold is mixed.** Threshold 110 fixed the bright frame 62 ("Gist" -> "Get your own.") but broke the dark frame 60 ("My job." -> ""). One threshold cannot serve both polarities.

## Conclusion and next step

- The region must come from the **user** (they see the subtitle and can pick a tight box), not from automation; this matches the existing `regions_debug` UX.
- Inside the user-selected crop, apply **adaptive/local preprocessing** (not a single global threshold) plus **text cleanup** (speaker tags such as `Pa`, leading `|`, trailing symbols, merged letters).
- Next concrete step: a Python adaptive-preprocessing + cleanup prototype measured on the same frames versus baseline; if it improves, port it to the C++ OCR pipeline (Task 5 / `src/core` + Windows provider). Then confirm a real PS5/chiaki target for a live trial.

Evidence remains private under `build/` and is not committed. No PS5 target, media upload, new install or native change was part of this experiment.
