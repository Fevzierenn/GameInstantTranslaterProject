"""Verify/freeze independent exposed-fixture support without model-output access.

Only the fixed support/reproduction bundle and original exposed fixture inputs
are accepted. This module imports no imaging, model or numerical packages.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys


ROOT = Path(__file__).resolve().parents[1]
ALLOWED = ROOT / "build/ocr-ink-audit"
SOURCE = ROOT / "build/source-fidelity/fixtures"


def sha(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def bound_path(root: Path, relative: str) -> Path:
    if not isinstance(relative, str) or "\\" in relative:
        raise ValueError("invalid_artifact_path")
    result = (root / relative).resolve()
    if not result.is_relative_to(root.resolve()):
        raise ValueError("artifact_outside_root")
    return result


def support_stats(mask: bytes, width: int, height: int, roi: list[int]) -> dict:
    if len(mask) != width * height or set(mask) - {0, 1}:
        raise ValueError("invalid_binary_support")
    left, top, right, bottom = width, height, -1, -1
    roi_count = 0
    roi_x, roi_y, roi_width, roi_height = roi
    for y in range(height):
        row = mask[y * width:(y + 1) * width]
        first, last = row.find(b"\1"), row.rfind(b"\1")
        if first >= 0:
            left, top = min(left, first), min(top, y)
            right, bottom = max(right, last), max(bottom, y)
        if roi_y <= y < roi_y + roi_height:
            roi_count += row[roi_x:roi_x + roi_width].count(1)
    total = mask.count(1)
    if total == 0:
        raise ValueError("unsupported_empty_known_line")
    return {"support_pixels": total, "support_pixels_in_roi": roi_count,
            "support_pixels_outside_roi": total - roi_count,
            "tight_bounds_xyxy_half_open": [left, top, right + 1, bottom + 1]}


def decode_probe(path: Path, width: int, height: int) -> bytes:
    data = path.read_bytes()
    if len(data) != 54 + width * height * 4 or data[:2] != b"BM":
        raise ValueError("unexpected_probe_bmp")
    if struct.unpack_from("<I", data, 10)[0] != 54 or struct.unpack_from("<iiHHI", data, 18) != (width, height, 1, 32, 0):
        raise ValueError("unexpected_probe_format")
    # Serialized BMP rows are bottom-up. Output masks are top-first, x-fastest.
    output = bytearray(width * height)
    for y in range(height):
        start = 54 + (height - 1 - y) * width * 4
        row = data[start:start + width * 4]
        output[y * width:(y + 1) * width] = bytes(
            int(bool(row[x] or row[x + 1] or row[x + 2]))
            for x in range(0, width * 4, 4))
    return bytes(output)


def verify_and_freeze(root: Path) -> dict:
    root = root.resolve()
    if not root.is_relative_to(ALLOWED.resolve()):
        raise ValueError("output_outside_audit_root")
    freeze_path = root / "support-freeze.json"
    if freeze_path.exists():
        raise ValueError("freeze_already_exists")
    manifest_path = root / "support-manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
    if (manifest["predictions_accessed"] is not False
            or manifest["width"] != 1920 or manifest["height"] != 1080
            or manifest["roi"] != [384, 810, 1152, 141]
            or len(manifest["lines"]) != 14
            or sum(line["primary"] for line in manifest["lines"]) != 4):
        raise ValueError("unexpected_audit_contract")
    bindings = [(manifest_path, sha(manifest_path)),
                (SOURCE / "generate.ps1", manifest["renderer_sha256"]),
                (root / "reproduction/generate.ps1", manifest["renderer_sha256"]),
                (SOURCE / "rendering-metadata.json", manifest["metadata_sha256"]),
                (root / "reproduction.json", manifest["reproduction_sha256"]),
                (root / "cohort-declaration.json", manifest["cohort_declaration_sha256"]),
                (ROOT / "docs/text-detector-ink-audit-plan.md", manifest["contract_sha256"]),
                (ROOT / "tools/ocr_ink_support_audit.ps1", manifest["exporter_sha256"]),
                (Path(__file__), manifest["verifier_sha256"])]
    for item in manifest["source_manifest_sha256"]:
        if item["name"] not in {"development-manifest.json", "sealed-holdout-manifest.json"}:
            raise ValueError("unexpected_source_manifest")
        bindings.append((SOURCE / item["name"], item["sha256"]))
    original_cases = {}
    for name in ("development-manifest.json", "sealed-holdout-manifest.json"):
        for case in json.loads((SOURCE / name).read_text(encoding="utf-8-sig"))["cases"]:
            original_cases[case["id"]] = case
            for base in (SOURCE, root / "reproduction"):
                bindings.extend((bound_path(base, case[field + "_path"]), case[field + "_sha256"])
                                for field in ("image", "reference"))
    if len(original_cases) != 12:
        raise ValueError("unexpected_source_case_count")
    for path, expected in bindings:
        if sha(path) != expected:
            raise ValueError("provenance_hash_mismatch")
    results = []
    seen = set()
    for line in manifest["lines"]:
        key = (line["id"], line["line_index"])
        if key in seen:
            raise ValueError("duplicate_line")
        seen.add(key)
        case = original_cases[line["id"]]
        if line["source_image_sha256"] != case["image_sha256"] or line["reference_sha256"] != case["reference_sha256"]:
            raise ValueError("line_source_hash_mismatch")
        mask_path = bound_path(root, line["mask_path"])
        probe_path = bound_path(root, line["probe_path"])
        if mask_path.parent != root / "support" or probe_path.parent != root / "support":
            raise ValueError("unexpected_support_location")
        for path, expected in ((mask_path, line["mask_sha256"]), (probe_path, line["probe_sha256"])):
            if sha(path) != expected:
                raise ValueError("support_hash_mismatch")
        mask = mask_path.read_bytes()
        if decode_probe(probe_path, 1920, 1080) != mask:
            raise ValueError("probe_mask_decode_mismatch")
        results.append({"id": line["id"], "line_index": line["line_index"],
                        "primary": line["primary"], **support_stats(mask, 1920, 1080, manifest["roi"])})
    stats_path = root / "support-statistics.json"
    stats_path.write_text(json.dumps({"schema_version": 1, "lines": results}, indent=2) + "\n", encoding="utf-8")
    artifact_paths = [root / name for name in ("support-manifest.json", "reproduction.json", "cohort-declaration.json", "support-statistics.json")]
    artifact_paths.extend(bound_path(root, line[field]) for line in manifest["lines"] for field in ("mask_path", "probe_path"))
    frozen = {"schema_version": 1, "evidence": "independent_exposed_synthetic_support_freeze",
              "model_artifacts_accessed": False, "full_bmp_equal_count": 12,
              "line_count": len(results), "primary_line_count": 4,
              "probe_mask_exact_roundtrip_count": len(results),
              "source_and_tool_bindings": [{"path": path.relative_to(ROOT).as_posix(), "sha256": expected} for path, expected in bindings],
              "artifacts": [{"path": path.relative_to(root).as_posix(), "sha256": sha(path)} for path in artifact_paths]}
    with freeze_path.open("x", encoding="utf-8") as stream:
        stream.write(json.dumps(frozen, indent=2) + "\n")
    return {"full_bmp_equal": 12, "support_lines": 14, "primary_lines": 4,
            "probe_mask_exact_roundtrip": 14, "freeze_sha256": sha(freeze_path),
            "model_artifacts_accessed": False}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["verify-freeze"])
    parser.add_argument("--output-root", type=Path, default=ALLOWED)
    args = parser.parse_args()
    try:
        print(json.dumps(verify_and_freeze(args.output_root), sort_keys=True))
    except (ValueError, KeyError, OSError, TypeError, struct.error):
        # File contents, reference strings and raw paths stay out of diagnostics.
        print("unsupported_support_verification", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
