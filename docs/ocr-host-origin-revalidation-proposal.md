# Revalidate the two observed host origins

Date: 2026-11-12. Status: explicitly authorized exact3 policy implemented/reviewed, both no-image setups passed; the single comparison stopped on its34th job timeout, with33 unexecuted. See [result and stop disposition](ocr-beam-comparison-result.md). No retry is authorized. Versioned artifacts are under `build/beam-host-revalidated-20261112/`; the earlier singleton attempt is preserved. Architecture routed/configured to `gpt-6-astra`, also reported by that child session's metadata; not independent service attestation. Implementation/review routed to Sol, no model substitution.

## Decision and existing evidence

Prepare an exact, reviewable identity comparison for the **two origins already reported by the stopped worker**, then ask the user to authorize those specific identities before expanding host trust or restarting setup. Preserve the beam10 experiment and its existing quality/resource gates.

The [saved result](ocr-beam-candidate-result.md) establishes that the singleton-policy discovery stopped at phase14, origin code10, after dependency imports but before model construction. The observed basenames are `com_antivirus.dll` and `product_info.dll`, in a different Kaspersky directory from the historical records. The old paths were absent. Names and directory association do not establish authentic vendor identity, equivalence to the old bytes, or installation provenance.

The sanitized stop summary is SHA256 `46a4be4214ed0daa02bb099082b10438be037478f5e08d38006472ab1570b6c4`; the discovery result is `ea688f85435436c4f1a1e702d02bd5d14f9a61e154b90dc60eb7bc3ef3f49e31`. Bind the associated private origin report before using its two paths. There were zero model constructors and zero image calls. All67 comparison cases remain unexecuted; no final configuration or development freeze exists.

## Bounded read-only evidence, before approval

The coordinator may collect this evidence now as ordinary read-only preparation under the resumed task. It does not enroll files, restart setup, import ML dependencies or imply approval of new trust. This design task itself performs no collection.

1. Verify the saved result/stop hashes and their association with the private origin report; freeze that report's hash. Require exactly the two observed nonduplicate origins with the expected basenames. Use their exact canonical paths from the report, never a directory search, guessed version or replacement lookup. Keep full paths in ignored private artifacts; public summaries use basename, path-change status and identity hashes.
2. For each exact file, collect canonical resolved path, size, SHA256, file/company/product/description/version metadata and full existing Authenticode identity: status, signature type, signer subject/issuer/thumbprint. Use streaming reads and bounded hidden metadata commands, with no DLL loading or execution. Hash before and after metadata inspection and require unchanged canonical path/size/hash. Missing, unreadable or changing files stop the evidence pass; do not substitute another path. Do not alter security software, certificate stores, trust settings or system configuration.
3. Compare every field to the corresponding record in the hash-verified historical three-file manifest `722eb2995f34b8d7bf3f4b911febb172447a2c89d93b02fb94b6465aec06788c`. Report each equality/difference, including path, bytes, version and signer. Revalidate the existing MpOAV identity separately at its already approved exact path. Record UTC, tool identity and hashes of the reports; retain originals.
4. Classify evidence honestly: unchanged bytes at a new path; changed bytes/version under the same verified signer; or unresolved identity. A Valid Authenticode signature authenticates signed bytes under that certificate, not their safety or installation history. The worker report proves the origins were observed in that process; it does not establish why/how the software was installed. Do not invent missing installation provenance. Continued trust would remain an explicit finite third-party-host assumption.

Required eligibility for a concrete trust request: both files remain stable and readable; signature status is Valid and type Authenticode; company/product/description remain consistent with the corresponding historical component; signer subject, issuer and thumbprint match the historical verified signer. All changed file hashes/versions must be displayed explicitly in the private comparison and summarized for user review. A changed signer, invalid/unavailable signature, ambiguous component identity or unexpected third origin ends this proposal unsupported. No automatic signer substitution or broader discovery follows. Even complete equality except path still requires authorization of the new path identities.

## Collected identity evidence

The coordinator completed the exact-path read-only pass. Private full-path/metadata comparison: `build/beam-candidate-20261112/host-origin-identity-comparison.json`, SHA256 `0815fd2b0411409d0c19b27964d652393f5f5351f6b8ee4756e63e8322dfdaad`. The saved origin and stop hashes were checked first; no directory search, module execution, enrollment or setup occurred.

| Observed component | Bytes | Version | SHA256 |
| --- | --- | --- | --- |
| com_antivirus.dll | 2286784 | 21.27.6.449 | b5f8fa52d23c4f29e75e971b8133564ca5846ecbb0fa02db5d0b4923db5b202e |
| product_info.dll | 439784 | 21.27.6.449 | b2cd35c9650f1fbdebbf243767197f70c50a0689ab84f6459fb765f99c5dd450 |

Both canonical paths and bytes differ from the historical21.26 records. Before/after hashes and sizes were stable. Both signatures are Valid/Authenticode; signer subject, issuer and thumbprint exactly match the corresponding historical signer. Company/product/component description also match. The existing MpOAV record was separately rechecked: same path/hash/version, stable bytes and matching Valid Authenticode identity. All stated identity eligibility gates pass. Installation history and general safety remain unestablished; this evidence supports a finite explicit trust request, not automatic enrollment.

## Approval boundary and bounded continuation

After evidence collection, present the exact two file sizes/hashes/versions, signer comparison, path-change finding and any remaining provenance limitation. Ask once for **additional trust in those two exact observed path/hash identities**, plus the corresponding isolated Sol policy change/review, contained discovery/final no-image setup and continuation of the already selected single67-case beam10 comparison. Approval of this proposal's design or read-only checks alone does not authorize enrollment or setup. The earlier singleton attempt remains stopped and preserved.

After that specific approval, create a new versioned manifest/configuration policy containing exactly the unchanged approved MpOAV identity and the two approved observed identities. Bind historical manifest, failed discovery/origin reports and new evidence hashes. Preserve old sources/manifests/configurations and failure artifacts; change only beam sibling policy handling and focused tests. No basename-only, directory-wide, signer-wide or optional extra-component allowance. Verify exact file hashes and metadata again at freeze; changes invalidate the proposed identities rather than refreshing expected values.

Require independent Sol review and fake tests for forged provenance, extra/duplicate records, path/hash/signer changes, absent files and unknown loaded modules. Preserve native-module enumeration, import origins, spawn restrictions, hook checks and current resource controls at all existing checkpoints. Then run initial no-image discovery and final schema-bound confirmation under the same fixed three-record policy. Any new/changed origin, guard error or resource failure stops; no iterative enrollment, security disabling or policy-changing retry.

Only after setup and a new full source/config/input freeze pass, execute the original **one67-case comparison, at most64 new recognition calls**, once per case. No image calls have yet been consumed. Existing English-v5/C438, beam10, all-class CTC, detector/context2px/LINEAR, greedy/input parity, 51/51 exact + FP0/16, geometry gates and 30s/512MiB/two-process/two-thread/64KiB Job limits remain fixed. Reuse saved Tesseract evidence; no new model, package, oracle call, parameter sweep or fresh-validation claim. See the [beam proposal](ocr-next-step-proposal.md) for the unchanged full contract.

This is a host-origin trust revision enabling the same unexecuted recognition experiment, not a new recognizer comparison. It authorizes no install, media upload, live PS5/runtime integration, translation, commit or push. A further unknown module or identity drift requires stopping and reporting the concrete blocker; this document provides no standing permission to expand trust again.
