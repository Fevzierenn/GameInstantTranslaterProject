"""Opt-in local still evaluation. No capture, network, installs or raw text output.

All corpus/reference/results paths resolve beneath ignored build/. Engine and
model bytes must match the existing pinned manifest. See subtitle_quality.md.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import threading
import time


ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
SPLITS = ("development", "prospective")
STRATA = ("one_line", "two_line", "bright_on_dark", "dark_on_light", "outlined",
          "backplate", "short_event", "natural_negative", "other")
NORMALIZATION = "crlf_cr_to_lf_outer_ascii_whitespace_only_v1"
MAX_TEXT = 16_384


class QualityError(Exception):
    """Fixed messages only: exceptions must never contain private paths/text."""


def require(condition, code):
    if not condition:
        raise QualityError(code)


def local_path(path, base=ROOT):
    result = (base / path).resolve()
    require(result.is_relative_to(BUILD.resolve()), "path_outside_ignored_build")
    return result


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while block := stream.read(64 * 1024):
            digest.update(block)
    return digest.hexdigest()


def bounded_bytes(path, limit):
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    require(len(data) <= limit, "file_size_limit")
    return data


def normalize(text):
    return text.replace("\r\n", "\n").replace("\r", "\n").strip(" \t\n\r\f\v")


def distance(reference, actual):
    """Levenshtein edits, including order, multiplicity and insertions."""
    previous = list(range(len(actual) + 1))
    for row, expected in enumerate(reference, 1):
        current = [row]
        for column, observed in enumerate(actual, 1):
            current.append(min(current[-1] + 1, previous[column] + 1,
                               previous[column - 1] + (expected != observed)))
        previous = current
    return previous[-1]


def measure(reference, actual):
    reference, actual = normalize(reference), normalize(actual)
    words = reference.split()
    return {"exact": reference == actual, "empty": not actual,
            "char_errors": distance(reference, actual), "reference_chars": len(reference),
            "word_errors": distance(words, actual.split()), "reference_words": len(words)}


def read_text(path, expected_hash):
    data = bounded_bytes(path, MAX_TEXT)
    require(hashlib.sha256(data).hexdigest() == expected_hash, "reference_hash_mismatch")
    text = data.decode("utf-8", errors="strict")
    require("\x00" not in text, "nul_text")
    return text


def load_manifest(path):
    path = local_path(path)
    manifest_bytes = bounded_bytes(path, 1024 * 1024)
    manifest = json.loads(manifest_bytes.decode("utf-8"))
    require(manifest.get("schema_version") == 1, "manifest_version")
    require(manifest.get("normalization") == NORMALIZATION, "normalization_not_frozen")
    require(isinstance(manifest.get("frozen_at"), str) and bool(manifest["frozen_at"]), "missing_freeze")
    roi = manifest.get("roi")
    require(isinstance(roi, list) and len(roi) == 4 and all(type(v) is int for v in roi), "roi")
    x, y, width, height = roi
    require(x >= 0 and y >= 0 and width > 0 and height > 0 and x + width <= 1920 and y + height <= 1080, "roi")
    cases = manifest.get("cases")
    require(isinstance(cases, list) and 0 < len(cases) <= 1000, "cases_count")
    ids, scene_splits, image_splits = set(), {}, {}
    for case in cases:
        require(isinstance(case, dict), "case")
        identifier = case.get("id")
        require(isinstance(identifier, str) and re.fullmatch(r"[a-zA-Z0-9_-]{1,64}", identifier), "case_id")
        require(identifier not in ids, "duplicate_case")
        ids.add(identifier)
        scene = case.get("scene_id")
        require(isinstance(scene, str) and bool(scene), "scene_id")
        split = case.get("split")
        require(split in SPLITS, "split")
        require(scene not in scene_splits or scene_splits[scene] == split, "scene_split_leakage")
        scene_splits[scene] = split
        require(case.get("exposure") == ("previously_exposed" if split == "development" else "unseen_before_freeze"), "exposure_split")
        require(case.get("evidence") in ("natural_local_video", "synthetic"), "evidence")
        require(case.get("annotation") in ("visible", "negative", "ambiguous"), "annotation")
        strata = case.get("strata")
        require(isinstance(strata, list) and bool(strata) and len(set(strata)) == len(strata)
                and all(item in STRATA for item in strata), "strata")
        require(("natural_negative" in strata) == (case["annotation"] == "negative" and case["evidence"] == "natural_local_video"), "negative_stratum")
        require("timing" in case and case["timing"] is None, "still_timing_must_be_unknown")
        image = local_path(case["image_path"], path.parent)
        require(sha256(image) == case.get("image_sha256"), "image_hash_mismatch")
        digest = case["image_sha256"]
        require(digest not in image_splits or image_splits[digest] == split, "image_split_leakage")
        image_splits[digest] = split
        if case["annotation"] == "ambiguous":
            require(case.get("reference_path") is None and case.get("reference_sha256") is None, "ambiguous_reference")
            case["_reference"] = None
        else:
            reference = local_path(case["reference_path"], path.parent)
            case["_reference"] = read_text(reference, case.get("reference_sha256"))
            visible = bool(normalize(case["_reference"]))
            require(visible == (case["annotation"] == "visible"), "annotation_text_mismatch")
            if "two_line" in strata:
                require(len(normalize(case["_reference"]).split("\n")) == 2, "two_line_reference")
        case["_image"] = image
    return manifest, hashlib.sha256(manifest_bytes).hexdigest()


def raw_pgm(image, roi, expected_hash=None):
    """Same fixed integer grayscale as scheduler, full mapped ROI including row141."""
    data = bounded_bytes(image, 54 + 1920 * 1080 * 4)
    if expected_hash is not None:
        require(hashlib.sha256(data).hexdigest() == expected_hash, "image_hash_mismatch_at_scoring")
    require(len(data) == 54 + 1920 * 1080 * 4 and data[:2] == b"BM", "bmp_extent")
    file_size, offset, info_size = struct.unpack_from("<I4xII", data, 2)
    width, height, planes, bits, compression = struct.unpack_from("<iiHHI", data, 18)
    require(file_size == len(data) and offset == 54 and info_size == 40 and width == 1920
            and height in (-1080, 1080) and planes == 1 and bits == 32 and compression == 0, "bmp_format")
    x, y, crop_width, crop_height = roi
    gray = bytearray(crop_width * crop_height)
    for row in range(crop_height):
        source_y = y + row if height < 0 else 1079 - y - row
        start = offset + (source_y * width + x) * 4
        for column in range(crop_width):
            blue, green, red = data[start + column * 4:start + column * 4 + 3]
            gray[row * crop_width + column] = (77 * red + 150 * green + 29 * blue + 128) >> 8
    return f"P5\n{crop_width} {crop_height}\n255\n".encode("ascii") + gray


def pinned_engine():
    manifest = json.loads((ROOT / "docs/ocr-engine-manifest.json").read_text(encoding="utf-8"))
    directory = BUILD / "ocr-dependencies/tesseract-5.5.3"
    for record in manifest["engine"]["runtime_files"]:
        require(sha256(directory / record["name"]) == record["sha256"], "engine_hash_mismatch")
    model = directory / "tessdata/eng.traineddata"
    require(sha256(model) == manifest["english_model"]["sha256"], "model_hash_mismatch")
    return directory, {"engine_sha256": sha256(directory / "tesseract.exe"), "model_sha256": sha256(model)}


def child(command, timeout=20):
    # Two bounded drains prevent pipe deadlock and unbounded diagnostic/text
    # buffering. Readers own their pipes; the calling thread owns child lifetime.
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               stdin=subprocess.DEVNULL,
                               creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    chunks, exceeded = [], threading.Event()

    def drain(pipe, keep):
        size = 0
        try:
            while block := pipe.read(4096):
                size += len(block)
                if size > MAX_TEXT:
                    exceeded.set()
                    process.kill()
                    return
                if keep:
                    chunks.append(block)
        finally:
            pipe.close()

    readers = [threading.Thread(target=drain, args=(process.stdout, True)),
               threading.Thread(target=drain, args=(process.stderr, False))]
    for reader in readers:
        reader.start()
    try:
        process.wait(timeout=timeout)
    except BaseException:
        process.kill()
        process.wait()
        raise
    finally:
        for reader in readers:
            reader.join()
    require(not exceeded.is_set(), "child_output_limit")
    require(process.returncode == 0, "child_failed")
    return b"".join(chunks)


def aggregate(cases, rows):
    result = {"cases": len(cases), "ambiguous_excluded": 0, "positives": 0, "exact": 0,
              "empty_on_visible": 0, "negative_samples": 0, "negative_false_positives": 0,
              "char_errors": 0, "reference_chars": 0, "word_errors": 0, "reference_words": 0,
              "failures": 0, "scored_positives": 0, "scored_negatives": 0,
              "candidate": 0, "fallback": 0}
    for case, row in zip(cases, rows, strict=True):
        if row.get("preparation"):
            result["candidate" if row["preparation"]["candidate"] else "fallback"] += 1
        if case["annotation"] == "ambiguous":
            result["ambiguous_excluded"] += 1
            continue
        positive = case["annotation"] == "visible"
        result["positives" if positive else "negative_samples"] += 1
        if row.get("failed"):
            result["failures"] += 1
            continue
        if positive:
            result["scored_positives"] += 1
            result["exact"] += int(row["exact"])
            result["empty_on_visible"] += int(row["empty"])
            for key in ("char_errors", "reference_chars", "word_errors", "reference_words"):
                result[key] += row[key]
        else:
            result["scored_negatives"] += 1
            result["negative_false_positives"] += int(not row["empty"])
    # Failed jobs are unavailable recognition, never silently scored as empty or exact.
    result["cer"] = result["char_errors"] / result["reference_chars"] if result["reference_chars"] else None
    result["wer"] = result["word_errors"] / result["reference_words"] if result["reference_words"] else None
    result["event_timing"] = "unavailable_stills_without_source_pts"
    return result


def evaluate(manifest, manifest_hash, preparer, output, profile="glyph_union_v2"):
    require(profile in ("glyph_union_v2", "glyph_mask_v3"), "preparation_profile")
    directory, provenance = pinned_engine()
    require(preparer.is_file(), "missing_native_preparer")
    # Exclusive new run directory preserves past results and the frozen manifest.
    output.mkdir(parents=True, exist_ok=False)
    provenance.update({"manifest_sha256": manifest_hash, "native_preparer_sha256": sha256(preparer),
                       "native_source_sha256": sha256(ROOT / "src/core/subtitle_preparation.cpp"),
                       "native_helper_source_sha256": sha256(ROOT / "tools/subtitle_quality_prepare.cpp"),
                       "evaluator_sha256": sha256(Path(__file__)), "psm": 6, "language": "eng",
                       "normalization": NORMALIZATION, "roi": manifest["roi"], "preparation_profile": profile})
    variants = {"raw": [], "prepared": []}
    for index, case in enumerate(manifest["cases"]):
        # Numeric filenames prevent a case label from becoming a filesystem path.
        raw = output / f"{index:04d}.raw.pgm"
        prepared = output / f"{index:04d}.prepared.pgm"
        raw.write_bytes(raw_pgm(case["_image"], manifest["roi"], case["image_sha256"]))
        preparation = None
        try:
            preparation = json.loads(child([str(preparer), str(raw), str(prepared), "--profile", profile]))
            require(type(preparation.get("candidate")) is bool, "preparer_response")
        except (QualityError, subprocess.TimeoutExpired, ValueError):
            preparation = None
        for variant, image in (("raw", raw), ("prepared", prepared)):
            row = {"index": index, "input_sha256": sha256(raw), "failed": False}
            if variant == "prepared":
                row["preparation"] = preparation
            start = time.perf_counter()
            try:
                require(variant == "raw" or preparation is not None, "preparation_failed")
                actual = child([str(directory / "tesseract.exe"), str(image), "stdout", "--tessdata-dir",
                                str(directory / "tessdata"), "-l", "eng", "--psm", "6"]).decode("utf-8", errors="strict")
                row["recognition_input_sha256"] = sha256(image)
                if case["_reference"] is not None:
                    row.update(measure(case["_reference"], actual))
            except (QualityError, subprocess.TimeoutExpired, UnicodeError):
                row["failed"] = True
            row["elapsed_ms"] = round((time.perf_counter() - start) * 1000, 3)
            variants[variant].append(row)
    summary = {variant: aggregate(manifest["cases"], rows) for variant, rows in variants.items()}
    groups = {}
    for field, values in (("split", SPLITS), ("evidence", ("natural_local_video", "synthetic")), ("strata", STRATA)):
        groups[field] = {}
        for value in values:
            selected = [i for i, case in enumerate(manifest["cases"])
                        if (value in case[field] if field == "strata" else case[field] == value)]
            groups[field][value] = {variant: aggregate([manifest["cases"][i] for i in selected], [rows[i] for i in selected])
                                   for variant, rows in variants.items()}
    (output / "metrics.json").write_text(json.dumps({"provenance": provenance, "summary": summary,
                                                    "groups": groups, "numeric_rows": variants}, indent=2), encoding="utf-8")
    # No case labels, paths, private text, or child diagnostics reach the console.
    return {"summary": summary, "groups": groups}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=True)
    parser.add_argument("--run", action="store_true", help="Explicitly run pinned OCR on local stills.")
    parser.add_argument("--native-preparer")
    parser.add_argument("--preparation-profile", choices=("glyph_union_v2", "glyph_mask_v3"), default="glyph_union_v2")
    parser.add_argument("--output")
    args = parser.parse_args()
    try:
        manifest, manifest_hash = load_manifest(args.manifest)
        if args.run:
            require(args.native_preparer is not None and args.output is not None, "missing_run_arguments")
            result = evaluate(manifest, manifest_hash, local_path(args.native_preparer), local_path(args.output), args.preparation_profile)
        else:
            result = {"validated_cases": len(manifest["cases"]), "manifest_sha256": manifest_hash,
                      "event_timing": "unavailable_stills_without_source_pts"}
        print(json.dumps(result, separators=(",", ":")))
        return 0
    except (QualityError, OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        # Arbitrary library exceptions can include paths/text, so only emit fixed codes.
        print(json.dumps({"error": str(error) if isinstance(error, QualityError) else "local_validation_failed"}))
        return 2


if __name__ == "__main__":
    sys.exit(main())
