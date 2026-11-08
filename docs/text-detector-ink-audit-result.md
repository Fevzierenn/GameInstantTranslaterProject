# Independent Exposed Ink-Support Audit Result

Date: 2026-11-07. Status: diagnostic completed for four primary exposed lines; **original strict reference-rectangle containment remains 0/4 failed**. This is not fresh validation, a revised acceptance metric, runtime integration or translation readiness. Preparation/evaluation implementation was requested/configured as `gpt-6.1-sol`; runtime model identity is not independently attested.

[Verified local preparation] The existing original-renderer reproduction matched all 12 serialized full BMPs and all 12 reference hashes. The independent white-on-black replay exported 14 binary line-support masks from the nine predeclared positive fixtures. The Python verifier reproduced each probe-to-mask roundtrip and froze the cohort and source hashes. Four lines were primary; ten secondary lines were predeclared but have no saved stage output/line association and were reported unavailable. The frozen support artifact SHA256 is `30235e930dbccd860939b9082d6a35735c339a58bbc33bfe9479a848884b7737`. Preparation did not access model outputs.

[Verified saved-output evaluation] The evaluator bound frozen masks, original fixtures, stage bundle, unchanged backend config, saved predictions, original annotations and source hashes. It replayed the frozen IoU association before looking at support coverage and used each saved `original_to_crop` transform without repair. All four primary support masks were wholly inside the original ROI. Transform-aware counts:

| Primary line | Support pixels | Center definite inside | Cell definite inside | Outside / boundary uncertain / invalid |
| --- | ---: | ---: | ---: | ---: |
| 1 | 10,832 | 10,832 | 10,832 | 0 |
| 2 | 7,939 | 7,939 | 7,939 | 0 |
| 3 | 10,446 | 10,446 | 10,446 | 0 |
| 4 | 9,286 | 9,286 | 9,286 | 0 |
| **Total** | **38,503** | **38,503** | **38,503** | **0** |

The original shared `MeasureString` envelopes still fail strict containment in all four lines. The independent masks show that the declared raster support is geometrically inside the saved crop transforms for these four exposed lines; this does not change the original criterion. Center/cell inclusion does not prove cubic interpolation sampled every support pixel or preserved intensity. It also does not explain the two retained-text regressions found in the [separate retention diagnostic](text-detector-retention.md).

[Coordinator verification] Final ignored numeric report `build/ocr-ink-audit/support-evaluation-final.json` has SHA256 `890087e21c72f36b4c00148f5cab66587812fa41e7610d0bc798cf58e52ac794` and binds the final evaluator source hash. `tests/ocr_ink_support_evaluate_tests.py` passed 15/15 in the coordinator session. No new inference, install, native change or acceptance promotion occurred.
