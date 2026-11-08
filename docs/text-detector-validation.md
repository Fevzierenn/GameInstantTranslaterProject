# Frozen Detector Validation Corpus

Date: 2026-10-30. Evidence: locally generated synthetic stills only. Implementation/evaluation requested and configured as `gpt-6.1-sol`; runtime model identity is not independently attested. This document contains no reference or recognized strings.

## Reused Freeze and Integrity

The prior session froze the fresh validation set at `2026-10-29T23:27:33.164939+00:00`, before candidate output. The current session reused it without regeneration, reference editing, geometry changes or output-driven selection. An integrity inspection with numeric-only output verified all 60 recorded members against both byte lengths and SHA256 values: 24 images, 24 references, two manifests and ten generation/QA/policy artifacts. All 60 matched. The seal's own SHA256 also matched its separate checksum file. Independently, all 24 manifest image/reference hash pairs, 24 annotation/reference line counts and 18 in-ROI line bounds matched; all 24 unique case identifiers retain split `prospective` and exposure `unseen_before_freeze`.

All text-bearing artifacts remain under ignored `build/detector-validation/`. Exact inventory and split membership are in the frozen local files:

| Artifact | SHA256 |
| --- | --- |
| `freeze.json` (matches `freeze.sha256`) | `a6b6cf1265d3637f3134a8ec92794b84d2dce1f1d2858ee2cc77b9a5352f4905` |
| `manifest.json` | `991b872ee9df6411f88e1b438a9ca840808afe2b07a6884859326fa608b169e7` |
| `annotations.json` | `1221658813b0caab516c01440258cdb62fac77e734832c5ad14f2bbdb183ac59` |
| `predeclaration.json` | `277b02bb669a6a7373e2c25ea63220710d8a938f1f28cb11afe7f94893dbcf42` |
| `holdout-policy.json` | `8c98d6afb4de1bee275a101d3b0411355663b9afdcd62ff5ca5f5ccdba1a8358` |

## Coverage and Geometry

There are 24 cases: 12 outlined positives and 12 independently seeded no-text negatives. The positives contain 18 annotated lines: six one-line and six two-line cases, six bright and six dark textures, four fonts and 24–34 pixel font sizes. Source content includes punctuation, names and numbers. Each negative uses a different deterministic texture variant built from geometric primitives without a text/glyph drawing API. Frames are 1920x1080; the fixed ROI is `[384, 810, 1152, 141]`.

Annotations use independent renderer path bounds, rounded outwards with a fixed three-pixel margin covering the two-pixel outline radius and rounding. They were not derived from candidate detections or OCR. The original frozen visual-review record reports four ROI montages inspected, 12 legible/unclipped positives, 12 negatives without intentional text, zero ambiguous cases or replacements, and no duplicate images or positive-reference hashes against six earlier manifests. That is prior-session review evidence, not a new visual or OCR check in this session.

## Release and Evaluation Boundary

The frozen local holdout policy requires coordinator-recorded source, configuration, model and dictionary freeze before releasing job images. At initial integrity verification, the historical sealed `jobs_prepared` field remained false. The coordinator subsequently recorded candidate configuration SHA256 `b7b95107a2a380d9df426ee8eda831817dec975ff75b5b40e8a853e065236738` at `build/ocr-candidates/ppocrv5/runs/frozen-20261030/config.json` and authorized preparation. Before release, this evaluator independently verified that configuration hash, all four frozen source hashes, both model hashes and the corrected detector mean/std `[0.5, 0.5, 0.5]`.

The unchanged manifest and annotations were then consumed by `text_detector_probe.py prepare`, which produced `build/detector-validation-stage-jobs/jobs.json`: 24 full-ROI images and 18 oracle lines, with no reference fields. All 42 output image hashes were verified. Bundle SHA256 is `dd68b0e8ad0c2bf7891f2e2381bce02da7ccbab2e00933c8ebaefa98296f9fe4`. Separate `release.json` records this provenance outside the original sealed artifacts. Preparation performed no inference; this evaluator has made zero candidate calls.

Fresh inference was then held by the coordinator for an import-isolation correction and explicit refreeze review before any fresh model output. Preserve the original seal and prepared bundle unchanged. The [Astra freeze clarification](text-detector-freeze-clarification.md) subsequently ruled that this set remains factually unexposed and may remain an unused reserve, but a later candidate requires a newly sealed confirmatory set under the written policy. No new generation is authorized by this record or performed while the operational gate is held. The original sealed policy is historical evidence and is not rewritten to reflect later workflow steps.

This set covers a small family of horizontal, outlined English synthetic subtitle stills at one resolution and one ROI. It establishes no natural-video event recall, cross-game coverage, arbitrary typography/layout support, PS5/controller continuity, latency feasibility, general recognition accuracy or translation readiness. Integrity, rendering and fake-backend checks are not learned-model quality results. See the [comparison decision](text-detection-decision.md) and [stage artifact contract](../tools/text_detector_probe.md).
