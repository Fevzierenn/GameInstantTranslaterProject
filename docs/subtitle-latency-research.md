# Subtitle onset and OCR latency

Date: 2026-11-25. Scope: an interactive demo observation reported by the user, a reanalysis of an archived saved-video trace, and new offline crop checks. The current interactive run has no stage trace. Its perceived delay is the question, not a timed result.

## Where the time goes

The selected-region viewer offers a full crop every 250 ms when new frames are available. The OCR scheduler has one running request and one replaceable pending request for the selection. A shorter sampling interval can give an idle worker or the pending slot a fresher image. It does not increase the service rate of the running worker. Repeated cancellation is a poor default because cancelling local OCR retires the bridge stream and may require a fresh startup. See [viewer sampling](../apps/regions_debug/main.cpp) and [scheduler](../src/core/ocr_scheduler.cpp).

An identity and acquisition-time join over the archived 45-second GTA replay matched all 12 Turkish writes to their successful, nonempty OCR polls. Nearest-rank percentiles are shown below. The origin is the host's acquisition of the frame from which the result was derived. OCR poll time includes work and the wait for the viewer to observe the completion.

| Stage | n | p50 | p95 |
| --- | ---: | ---: | ---: |
| Host frame to nonempty OCR poll, all results | 14 | 2,131 ms | 2,719 ms |
| Host frame to OCR poll, eventual Turkish writes | 12 | 2,131 ms | 2,719 ms |
| Matched OCR poll to Turkish control write | 12 | 218 ms | 747 ms |
| Host frame to Turkish control write | 12 | 2,343 ms | 2,944 ms |

Join on session, generation, OCR epoch, frame sequence and region, with equal frame acquisition times and a unique OCR poll for the write. Translation source revision is not an OCR identity component. These are distributions of paired intervals; the medians do not add. The viewer saw 24 OCR polls, 14 nonempty and two short translation skips. The clip's independently annotated ten-second pilot has two fully bounded visibility intervals of 0.75–1.25 s and 1.00–1.50 s. The remaining item was already on screen at the clip boundary and was visible for 1.75–2.00 s within the pilot. The trace cannot establish which writes arrived during those intervals because it does not bind frame media time to its host clock. The two 8-byte reads excluded by the 12-byte translation policy illustrate a separate admission issue. See [replay pilot](video-validation-plan.md#first-annotated-replay-pilot).

In the earlier child instrumentation on six saved strips, the warm request median was 1,834 ms, including an import and configuration stage with a 1,787 ms median and a detection stage with a 37 ms median. Verification dominates the measured stage, and the detector's time leaves little headroom for a detector-only swap. See [stage measurements](native-latency-measurement.md#remaining-work).

## Fresh checks on the same six saved strips

The existing Release fixture ran the sensitive serial configuration and its separately frozen two-thread verification variant in serial, parallel, parallel, serial order. Each process made two passes over the same three written and three blank images. Both variants use the same detector and policy. The experimental configuration adds only its bootstrap digest. All 48 requests completed successfully, with no restart and zero retained image bytes at shutdown. Excluding the first request of each process, the nearest-rank native request results were:

| Verification | Warm requests | p50 | p95 |
| --- | ---: | ---: | ---: |
| Serial | 22 | 1,718 ms | 2,714 ms |
| Two threads | 22 | 1,515 ms | 2,018 ms |

Individual warm-run medians varied from 1,615–2,079 ms in serial and 1,367–1,534 ms in parallel. The benchmark measures native request service and does not measure a paced-viewer queue, text accuracy or PS5 latency. The earlier 24-crop check of the same frozen candidate scored 19/19 complete references exact, with five partial cases unscored. See [candidate method](native-latency-measurement.md#separately-frozen-candidate).

The installed Tesseract 5.5.3 CLI was also run twice on the same six images, using English and PSM 6. In each pass, it read 1/3 positive references exactly and produced text on 2/3 annotated blanks. Its median wall time, including process startup, was 174 ms and 156 ms by pass. There were no execution failures. The prior sensitive-profile fidelity check matched all six references. The direct Tesseract check and native worker measurements have different instrumentation and are not a viewer A/B. Speed does not justify replacing the recognizer on this evidence.

Reproduction: use `local_ocr_fixture_cli --measure` with the existing Release build, each frozen bootstrap/config pair and `build/replay-p4-reference-20261121/native-pilot.local.tsv`, with two repeats per run. The archived trace is the 45-second local-OCR/DeepL run identified in the [handoff](current-state.md). Numeric outputs for this research are under ignored `build/subtitle-latency-research-20261125/`. No new provider call, game capture, dependency installation or default change was made.

## Next experiment

1. Instrument capture offer and worker dispatch in the viewer so the queue wait can be distinguished from OCR service. Bind media presentation times to the host clock using verified per-frame timing. For each human-annotated text occurrence, count whether it was offered, processed, read exactly and displayed before it disappeared. Keep late, missed, wrong and unjudged outcomes distinct. Report onset-to-English and onset-to-Turkish p50/p95 along with on-time coverage. Do not display a result after it becomes stale.
2. Test the existing two-thread verification candidate on that comparison first. Profile the remaining sequential digest work and test a reusable buffer while keeping every required check, full digest comparison and failure ordering. Before any further change to verification, specify behavior when a file changes or disappears mid-run. Do not replace a digest check with timestamps or turn per-request checks into startup-only checks.
3. Compare the 250 ms cadence with 125 ms and an additional, rate-limited wakeup on changes in text-like structure. Keep periodic full-region submissions and an independent annotated timeline. Change detection may prioritize a frame and must not select which text reaches recognition. Preserve the running request and replace only the pending request. Track background-motion wakeups, CPU usage, pending replacements, and short, repeated, stylized, HUD and blank results. Check short-text translation admission as a separate arm.

The tracking literature supports exploiting repeated text across frames, but example research is not evidence for this game's input or these latency targets. The current detector and recognizer already use PP-OCRv5 mobile on ONNX Runtime CPU. ONNX Runtime thread tuning is a later isolated compute experiment. Windows.Media.Ocr has a separate desktop package-identity requirement in the documented contract. Tesseract's single-line mode explicitly assumes one line and is not a candidate for replacing full-region OCR. [YORO video text spotting](https://arxiv.org/abs/1903.03299), [PP-OCRv5 documentation](https://www.paddleocr.ai/latest/en/version3.x/algorithm/PP-OCRv5/PP-OCRv5.html), [ONNX Runtime thread management](https://onnxruntime.ai/docs/performance/tune-performance/threading.html), [Windows OCR documentation](https://learn.microsoft.com/en-us/uwp/api/windows.media.ocr?view=winrt-26100), [Tesseract segmentation documentation](https://tesseract-ocr.github.io/tessdoc/ImproveQuality.html).

Three isolated OpenCode jobs requested `opencode-go/glm-5.3` and returned text from generic briefs with tools denied. Returned events did not independently attest the model. Local code and timing evidence control the conclusions. In particular, visual hashes alone cannot establish text ground truth, and a research recommendation to publish late results was excluded because of the viewer's freshness requirement.
