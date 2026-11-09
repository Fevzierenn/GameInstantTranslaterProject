# Uniform Two-Pixel Context Candidate

Date: 2026-11-09. Status: **implemented and evaluated once: geometry32/32 PASS, text50/51 FAIL with a new regression**. See the [context candidate result](text-detector-context-candidate-result.md). Architecture requested/configured as `gpt-6-astra`; implementation, review and saved-artifact inspection as `gpt-6.1-sol`. Runtime identities are not independently attested. This follows the [failed newly sealed confirmation](text-detector-fresh-confirmation-result.md); it does not change that result. The specification and preflight below describe the prospective design before that run.

## Evidence and single hypothesis

Zero-inference inspection covered all 18 saved positive lines. Three lines lose declared support only at the bottom: case/line 0/0 by two source pixels (20 outside), 3/0 by two (12 outside), and 8/1 by one (five outside). The other 15 require no expansion for support containment. Existing and diagnostic minimum-expanded rectangles include no other line's actual support and fit the normalized-width cap. Rectangle overlap and actual support inclusion were reported separately.

Both learned text mismatches were inspected without publishing strings. Case 3 line 0 substitutes one letter with another (37 characters remain 37) and has support exclusion. Case 9 line 1 deletes one internal space (37 to 36 characters), while both of its lines have complete support coverage. Expected/output newline counts agree. Clipping therefore cannot explain all text errors. A margin change is not claimed to fix the internal-space deletion.

Saved numeric inspection hashes: `saved-inspection.json` = `d19ba913a1d914cb85626c314e8ebec3d9ef25f4427eabcc7465b64e074e8751`; `all-line-saved-inspection.json` = `edb7cdfc96d854c59c62db1302e91331ae114d472e5daaf8c997b27386516656`, both under ignored `build/fresh-confirmation-evaluator-20261109/`.

Choose exactly **two original-resolution pixels on every side of every detected rectangle**, derived from the largest measured exposed support deficit. This is openly geometry-derived tuning on exposed data, not independent confirmation. No per-line 0/1/2 choice, asymmetric bottom-only crop, sweep, text repair, mask-driven runtime crop or output-selected fallback.

## Final global boundary rule

First validate the original finite, ordered, strictly convex polygon and unchanged base half-open bounds `[L,T,R,B)` under the original floor-min/ceil-max-plus-one rule. Require the original bounds wholly inside the source ROI; an invalid original polygon or base rectangle remains unsupported.

For valid input, compute the single context rule:

```text
L2 = max(0, L - 2)
T2 = max(0, T - 2)
R2 = min(ROI_width, R + 2)
B2 = min(ROI_height, B + 2)
```

Prove the entire original rectangle remains inside this expanded rectangle. Copy original pixels only, without warp, synthetic padding or replicated borders. Record requested margin 2, four effective margins and four boundary-limited flags for every crop. At an ROI edge, full two-pixel context is unavailable; do not imply completeness of source text outside the input ROI.

The initial strict expansion proposal rejected any requested context outside the ROI. Its zero-OCR preflight showed that rule would necessarily reject an already exact generated-UI crop (retained index 35, crop 1). Preserve that preflight as superseded design evidence, not an executed candidate failure. The revised rule globally clamps only newly requested context, never original geometry. There is no case-ID exception or runtime fallback between two crop modes.

Add **no overlap rejection**. Expanded rectangles may intersect only on background; do not shrink, merge or drop crops based on adjacent boxes or annotations. Whole-observation scoring must expose contamination or duplication. Both recognizers receive the same crop; detector/model/dictionary/decoder/ordering and recognizer-internal preprocessing remain unchanged. Keep the existing 16-candidate, normalized-width 1920 and resource/deadline/identity bounds.

## Feasibility and pending implementation

The exact ROI-byte/dimension plus original-reference-hash deduplicated development union is **67 cases: 51 positive and 16 negative**, retaining all memberships: 36 retained cases, 24 newly exposed confirmation cases and seven agreed GTA cases. Five unsupported GTA source samples remain in their original study's 12-case accounting; they do not acquire invented references in this union.

The strict proposal preflight checked all 64 saved crops; one original-ROI boundary rejection, no normalized-width rejection. Twelve directed expanded-rectangle versus other-original-rectangle intersections are diagnostic only. Ignored `global-margin2-preflight.json` SHA256 `dfaa10540f7f601f0f5c2208f30aceb9a0171767c5f168b80b6af01f5b95ed07` preserves it.

The revised added-context clamp preflight checked the same 67 cases and 64 crops: **zero unsupported bounds/width cases**, original rectangles wholly preserved, exactly one boundary-limited crop. Source-byte hashes were computed without recognition. Ignored `global-margin2-context-clamp-preflight.json` SHA256 `3a82385b9ae26d4a7651ce5faddfcb736ca500c1a11719fbb8c76c4433bc069b`. No new OCR/model call occurred in either preflight.

Next implement one separately bound helper/backend/bootstrap candidate and meaningful boundary, ownership and effective-margin tests. Preserve all six `9b7d…` sources and its old results unchanged. Review and freeze one new source/configuration plus exact union inventory before a single serial development pass (at most 67 jobs, 2,010 summed whole-job deadline seconds, 1,072 learned and 1,072 sequential Tesseract evaluations, empty oracle arrays, zero retries). Require every positive exact, all negatives text-free, no failures and measured support containment on independently annotated lines. This will be exposed development evidence. A successful new candidate still requires another newly sealed confirmation; do not rerun the failed 24 as fresh or use the old reserve to substitute for it. No runtime/translation integration is included.
