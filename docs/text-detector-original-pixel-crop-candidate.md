# Original-Pixel Rectangle Crop Prototype

Date: 2026-11-08. Status: **prototype implemented; separately frozen provider passed exposed-development recognition/preservation**. See the [provider comparison result](text-detector-axis-candidate-result.md): 32/32 positive exact, negative FP0/4, no new regressions. Fresh validation and overall quality remain open. Requested/configured architecture: `gpt-6-astra`; implementation and independent review: `gpt-6.1-sol`. Runtime identities are not independently attested. User authorization covers continuing the existing local offline investigation; no install, live capture, runtime integration or translation is included.

## Evidence and decision

The [single synthetic oracle diagnostic](text-detector-synthetic-oracle-result.md) reads the whole observation exactly using original-pixel support-derived crops, while detected crops repeat a one-letter omission. Both associated support masks are geometrically wholly inside the detected crop transforms (9,195/9,195 support centers and cells). This supports crop-path sensitivity without establishing clipping, interpolation damage or an accurate deployable replacement.

Investigate **one** deterministic crop rule: original-pixel axis-aligned bounding rectangles from the existing detector polygons, without added margin or crop-stage resampling. Keep detection, model/dictionary, decoder and reading order unchanged. This changes dimensions, endpoint samples and background coverage as well as removing the perspective warp. It is not a pure interpolation ablation. Skew remains in the crop; PP-OCR's internal resize, padding and normalization remain.

The architect initially suggested exact horizontal rectangles only, then withdrew that restriction before implementation: it was an unnecessary new exclusion without evidence. The final scope accepts finite, ordered, simple, strictly convex baseline quadrilaterals, including skew. There is no angle threshold, snapping, orientation correction or alternative fallback. Axis-alignment statistics may be descriptive only; they must not select cases.

## Coordinate and ownership contract

Original-ROI detector coordinates name pixel centers. For polygon vertices `(x,y)`:

```text
left   = floor(min(x))
top    = floor(min(y))
right  = ceil(max(x)) + 1
bottom = ceil(max(y)) + 1
crop   = ROI[top:bottom, left:right]
```

These are half-open integer bounds. The `+1` converts the outward-rounded inclusive maximum sample index into the exclusive endpoint; it is not an added margin. Require `0 <= left < right <= ROI_width` and `0 <= top < bottom <= ROI_height`; otherwise return unsupported. Do not clip, repair, replicate borders, pad, rotate or silently discard the crop. Degenerate, nonfinite, self-intersecting or invalidly ordered geometry is unsupported.

Copy grayscale source bytes into an owned contiguous crop that survives mutation or disposal of its input. The caller must keep source pixels and polygon stable during the call. The standalone helper accepts packed 8-bit grayscale inputs up to 1920x1080, matching the current evidence scope; it does not claim other resolutions. Record bounds, dimensions, pixel-byte SHA256 and the translation `[[1,0,-left],[0,1,-top],[0,0,1]]`. No frame, Windows, ML or native runtime ownership enters this standalone Python prototype.

Apply the existing normalized-width formula to the rectangle dimensions before recognition: `int(48 * max(320 / 48, width / height)) <= 1920`. This formula and its truncation remain unchanged. The later composite provider must preserve the 16-candidate cap, sequential crop lifetime, two inference threads, two simultaneous Job processes, 512 MiB aggregate Job committed memory, original 30-second whole-job deadline and 64 KiB serialized result. The pure helper does not establish process containment or enforce a composite inference deadline.

## Preparation and evaluation boundary

Implement a separate stdlib-only helper and deterministic tests. Leave the frozen backend, bootstrap, supervisor, configuration and source inventory untouched. Verify endpoint inclusion, fractional bounds, skewed convex geometry, malformed geometry, ROI-edge rejection, original-byte extraction, owned lifetime and exact normalized-width boundaries. Preflight every saved retained polygon with numeric reporting and original hash bindings; do not invoke detection or recognition. An unsupported required positive blocks an end-to-end preservation claim and must not disappear from the inventory.

The helper is not a provider and has no recognition accuracy result. A later provider candidate needs a reviewed mechanism for binding the new crop code and metadata without weakening import/source identity, then a new immutable source/configuration freeze. Predeclare exactly one development inventory and job budget: all 36 unique retained cases, including natural index 0 and synthetic index 32, plus exposed stage regressions without duplicate identical jobs. No oracle calls, alternative rectangles, retries, text repair or output-selected fallback.

Development acceptance requires all retained and exposed outlined positives exact, no negative text, complete denominators and no unsupported/resource failures. Preserve original strict containment 0/4 as its own failed metric. Keep fresh validation unused until development gates pass and a separate confirmatory decision is made. Natural annotation uncertainty remains unresolved even if text improves; live PS5 continuity and translation quality require separate evidence.

## Implemented prototype verification

[Verified implementation] `tools/ocr_axis_crop.py` provides pure geometry validation and owned byte extraction, with immutable result metadata. It is not imported into the frozen backend. `tests/ocr_axis_crop_tests.py` passed 14/14 in the coordinator session; the independent Sol reviewer found no remaining blocker and separately passed the 14-test suite. Read-only adversarial checks accepted exactly the eight cyclic orders among 24 square vertex permutations. Tests include both winding orders, skew, endpoint and fractional rounding, ownership after source disposal, invalid-buffer cleanup while an exception traceback remains retained, and truncation-specific normalized-width boundaries. The coordinator found and Sol fixed a temporary memoryview export retained on an invalid-input path before finalization.

[Saved geometry, not recognition] Final preflight covers every original retained case: 36 unique cases (32 positive, four negative), 39 saved polygons. All 39 satisfy the final geometry/bounds/normalized-width scope and yield exact original-row copies; zero required positives are excluded. Twenty-six polygons have skew, demonstrating why the withdrawn axis-only rule was unsuitable. Negatives have no polygons; this preflight does not perform detection or independently establish their absence of text. The coordinator independently reconstructed all 39 byte crops and verified all 36 case bindings. No new inference was used.

Ignored final numeric report: `build/axis-crop-preflight-20261108/report-convex-final-v2.json`, SHA256 `f535bd5deeb9f811feef7e83e689c069836c7dd9eb3cc442244f437d414fa0c0`. Bound helper SHA256 `de431f3807f71e888ca5c8f422988ebfe036bd0aa83fcf5e8e0599b3f0ebb38b`; test source SHA256 `d3c3021440db8fe2ad792803b8a648ea1bd5a5cd608b50a318a471bb0f164ac7`; preflight script SHA256 `49cf163f533660a420997c897200ebd307575d9d70a065905b949702040991db`. Earlier preflight reports are superseded intermediates; do not use their source bindings.

The existing support-evaluator suite also passed 15/15. The prototype checkpoint above preceded provider implementation. A separate sibling backend/bootstrap now binds this helper without changing the old provider, and its once-only 36-job development comparison establishes the measured recognition improvement recorded in the [result](text-detector-axis-candidate-result.md). No native files or CMake changed, so native builds were not rerun. Stop tuning the successful frozen candidate; next work is newly sealed confirmatory preparation with prospective geometry and whole-text criteria.
