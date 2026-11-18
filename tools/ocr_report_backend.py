"""Opt-in PP-OCRv5 offline stage producer; no native integration or downloads.

Freeze source/configuration before exposed inference, then run reference-free
prepared bundles. All text-bearing artifacts remain under ignored build/.
"""

import argparse
import base64
from contextlib import redirect_stderr, redirect_stdout
import hashlib
import json
import math
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

import subtitle_quality as q
import text_detector_probe as probe
import ocr_report_axis_crop as axis_crop
import ocr_report_context_crop as context_crop
from ocr_candidate_supervisor import RESULT_BYTES, run_contained

SUPPLY = q.BUILD / "ocr-candidates/ppocrv5"
MODEL_HASHES = {"ch_PP-OCRv5_det_mobile.onnx": "4d97c44a20d30a81aad087d6a396b08f786c4635742afc391f6621f5c6ae78ae",
                "en_PP-OCRv5_rec_mobile.onnx": "c3461add59bb4323ecba96a492ab75e06dda42467c9e3d0c18db5d1d21924be8"}
MAX_BATCH_JOBS = 18
_warm_components = None
_stream_input = None
MAX_CANDIDATES = 16
MAX_NORMALIZED_WIDTH = 3840
THREAD_ENVIRONMENT = {key: "2" for key in
                      ("OMP_NUM_THREADS", "OMP_THREAD_LIMIT", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS")}


class CandidateFailure(Exception):
    def __init__(self, status):
        self.status = status


def check_budget(deadline):
    if time.monotonic() >= deadline:
        raise CandidateFailure("timeout")


def configure_thread_environment(policy):
    q.require(policy.get("thread_environment") == THREAD_ENVIRONMENT, "thread_configuration")
    for key, value in THREAD_ENVIRONMENT.items():
        os.environ[key] = value


def source_inventory():
    return {str(path.relative_to(q.ROOT)).replace("\\", "/"): q.sha256(path)
            for path in (Path(__file__).resolve(), Path(__file__).with_name("ocr_candidate_supervisor.py"),
                         Path(__file__).with_name("ocr_report_bootstrap.py"),
                         Path(q.__file__).resolve(), Path(probe.__file__).resolve(), Path(axis_crop.__file__).resolve(), Path(context_crop.__file__).resolve())}


def verify_preprocess_evidence(path):
    details = probe.read_json(path)
    q.require(details.get("approved_normalization") == "rapidocr_v3_10_0_bgr_half"
              and details.get("recognizer_character_sha256"), "unverified_preprocess_evidence")
    q.require(details.get("supply_inventory_sha256") == q.sha256(SUPPLY / "locks/supply-inventory.json"),
              "preprocess_supply_mismatch")
    records = details.get("source_files")
    q.require(isinstance(records, dict) and len(records) >= 13, "preprocess_sources")
    installed = SUPPLY / "venv/Lib/site-packages"
    for relative, record in records.items():
        source, member = Path(relative), Path(record["wheel_member"])
        q.require(not source.is_absolute() and source.parts[0] == "source"
                  and ".." not in source.parts and not member.is_absolute()
                  and member.parts[0] == "rapidocr" and ".." not in member.parts,
                  "preprocess_source_path")
        q.require(q.sha256(SUPPLY / source) == record["sha256"]
                  and q.sha256(installed / member) == record["sha256"], "preprocess_source_changed")
    return details


def verify_host_inventory(path, check_signature=False):
    host = json.loads(q.bounded_bytes(q.local_path(path), 64 * 1024).decode("utf-8-sig"))
    from ocr_report_bootstrap import checked_host_records, OriginFailure
    try:
        records = checked_host_records(host)
    except (OriginFailure, KeyError, TypeError, OSError):
        raise q.QualityError("host_native_identity") from None
    for record in records:
        origin = Path(record["path"]).resolve()
        if check_signature:
            literal = str(origin).replace("'", "''")
            command = ("$s=Get-AuthenticodeSignature -LiteralPath '" + literal + "';"
                       "$f=Get-Item -LiteralPath '" + literal + "';"
                       "$j=[ordered]@{status=[string]$s.Status;subject=$s.SignerCertificate.Subject;"
                       "issuer=$s.SignerCertificate.Issuer;type=[string]$s.SignatureType;"
                       "company=$f.VersionInfo.CompanyName;product=$f.VersionInfo.ProductName;description=$f.VersionInfo.FileDescription;"
                       "thumbprint=$s.SignerCertificate.Thumbprint;version=$f.VersionInfo.FileVersion}|ConvertTo-Json -Compress;"
                       "[Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($j))")
            result = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", command],
                                    stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                    timeout=10, creationflags=0x08000000, check=True)
            status = json.loads(base64.b64decode(result.stdout.strip(), validate=True).decode("utf-8"))
            q.require(status == {"status": "Valid", "subject": record["signer_subject"],
                                 "issuer": record["signer_issuer"], "type": record["signature_type"],
                                 "company": record["company"], "product": record["product"],
                                 "description": record["description"],
                                 "thumbprint": record["signer_thumbprint"], "version": record["file_version"]},
                      "host_signature_changed")
    return host


def freeze(output, evidence, host_native_inventory=None):
    """No imports of ML dependencies and no inference. Never open validation."""
    output, evidence = q.local_path(output), q.local_path(evidence)
    details = verify_preprocess_evidence(evidence)
    inventory_path = SUPPLY / "locks/import-origin-inventory.json"
    inventory = probe.read_json(inventory_path)
    q.require(inventory.get("base_executable") and inventory.get("files"), "missing_import_inventory")
    if host_native_inventory:
        host_native_inventory = q.local_path(host_native_inventory)
        verify_host_inventory(host_native_inventory, check_signature=True)
    for name, digest in MODEL_HASHES.items():
        q.require(q.sha256(SUPPLY / "models" / name) == digest, "model_hash")
    config = {"schema_version": 1, "source_hashes": source_inventory(), "model_hashes": MODEL_HASHES,
              "supply_inventory_sha256": q.sha256(SUPPLY / "locks/supply-inventory.json"),
              "preprocess_evidence_sha256": q.sha256(evidence),
              "preprocess_evidence_path": str(evidence.relative_to(q.ROOT)).replace("\\", "/"),
              "recognizer_character_sha256": details["recognizer_character_sha256"],
              "import_inventory_path": str(inventory_path.relative_to(q.ROOT)).replace("\\", "/"),
              "import_inventory_sha256": q.sha256(inventory_path),
              "interpreter_executable": inventory["base_executable"],
              "interpreter_flags": ["-I", "-S"],
              "bootstrap": "tools/ocr_report_bootstrap.py",
              "host_native_inventory_path": None if host_native_inventory is None else
                  str(host_native_inventory.relative_to(q.ROOT)).replace("\\", "/"),
              "host_native_inventory_sha256": None if host_native_inventory is None else q.sha256(host_native_inventory),
              "detector": {"channel_order": "BGR_replicated_integer_gray", "limit_type": "max", "limit_side_len": 960,
                           "mean": [.5, .5, .5], "std": [.5, .5, .5], "thresh": .3,
                           "box_thresh": .5, "max_candidates": 1000, "unclip_ratio": 1.6,
                           "use_dilation": True, "score_mode": "fast"},
              "recognizer": {"shape": [3, 48, 320], "normalization": "BGR_div255_minus0.5_div0.5",
                             "batch_size": 1, "max_normalized_width": MAX_NORMALIZED_WIDTH,
                             "decoder": "pinned_RapidOCR_CTC_embedded_character_plus_space_blank"},
              "policy": {"maximum_candidates": MAX_CANDIDATES, "wrapper_score_filter": None,
                         "raw_candidates": "all_pinned_DBPostProcess_survivors_before_wrapper_order",
                         "reading_order": "polygon_min_y_then_min_x_then_raw_index",
                         "axis_box": "floor_min_ceil_max_plus_one_clipped_to_ROI",
                         "crop": "original_ROI_axis_valid_base_plus_fixed2_context_clamp_added_only_owned_gray_no_resampling",
                         "detector_resize": "upstream_int_scaled_then_python_round_multiple32_no_padding",
                         "detector_inverse": "upstream_DBPostProcess_round_map_to_original_extent_clip_width_height_minus1",
                         "network": False, "orientation": False, "unwarping": False,
                         "threads": 2, "intra_op_threads": 1, "inter_op_threads": 1, "cpu_only": True, "execution_mode": "offline_video_report_v1", "integrity_interval_seconds": 30, "emit_tesseract_control": False, "maximum_batch_jobs": MAX_BATCH_JOBS,
                         "thread_environment": THREAD_ENVIRONMENT,
                         "job_memory_bytes": 512 * 1024 * 1024, "job_process_limit": 2,
                         "job_deadline_seconds": 30, "result_bytes": RESULT_BYTES}}
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("x", encoding="utf-8") as stream:
        json.dump(config, stream, indent=2)
    return {"frozen_config_sha256": q.sha256(output), "source_files": len(config["source_hashes"])}


_verified_configuration = None
_verified_configuration_at = 0.0
_verified_origins_at = 0.0


def verify_session_origins(force=False):
    global _verified_origins_at
    if force or time.monotonic() - _verified_origins_at >= 30:
        verify_import_origins()
        _verified_origins_at = time.monotonic()


def verify_config(path):
    global _verified_configuration, _verified_configuration_at
    identity = q.sha256(path)
    if (_verified_configuration is not None and _verified_configuration[0] == identity
            and time.monotonic() - _verified_configuration_at < 30):
        return _verified_configuration[1]
    cfg = probe.read_json(path)
    q.require(cfg.get("source_hashes") == source_inventory(), "source_changed_since_freeze")
    q.require(cfg.get("model_hashes") == MODEL_HASHES, "configuration_models")
    q.require(q.sha256(SUPPLY / "locks/supply-inventory.json") == cfg.get("supply_inventory_sha256"), "supply_changed_since_freeze")
    evidence = q.local_path(cfg["preprocess_evidence_path"])
    q.require(q.sha256(evidence) == cfg["preprocess_evidence_sha256"], "preprocess_evidence_changed")
    verify_preprocess_evidence(evidence)
    inventory = q.local_path(cfg["import_inventory_path"])
    q.require(q.sha256(inventory) == cfg["import_inventory_sha256"], "import_inventory_changed")
    if cfg.get("host_native_inventory_path"):
        host_path = q.local_path(cfg["host_native_inventory_path"])
        q.require(q.sha256(host_path) == cfg["host_native_inventory_sha256"], "host_native_inventory_changed")
        verify_host_inventory(host_path)
    for name, digest in MODEL_HASHES.items():
        q.require(q.sha256(SUPPLY / "models" / name) == digest, "model_changed_since_freeze")
    _verified_configuration = (identity, cfg)
    _verified_configuration_at = time.monotonic()
    return cfg


def read_pgm(path, digest, np):
    data = q.bounded_bytes(path, 1920 * 1080 + 100)
    q.require(hashlib.sha256(data).hexdigest() == digest, "input_hash")
    header = data.split(b"\n", 3)
    q.require(len(header) == 4 and header[0] == b"P5" and header[2] == b"255", "pgm_header")
    width, height = (int(v) for v in header[1].split())
    q.require(0 < width <= 3840 and 0 < height <= 2160 and len(header[3]) == width * height, "pgm_extent")
    return np.frombuffer(header[3], dtype=np.uint8).reshape(height, width)


def normalized_width(width, height):
    if width <= 0 or height <= 0:
        raise CandidateFailure("unsupported")
    result = int(48 * max(320 / 48, width / height))
    if result > MAX_NORMALIZED_WIDTH:
        raise CandidateFailure("unsupported")
    return result


def polygon_box(polygon, width, height):
    q.require(len(polygon) == 4 and all(len(point) == 2 for point in polygon), "polygon")
    q.require(all(math.isfinite(float(v)) for point in polygon for v in point), "polygon_finite")
    left = max(0, math.floor(min(point[0] for point in polygon)))
    top = max(0, math.floor(min(point[1] for point in polygon)))
    right = min(width, math.ceil(max(point[0] for point in polygon)) + 1)
    bottom = min(height, math.ceil(max(point[1] for point in polygon)) + 1)
    q.require(left < right and top < bottom, "polygon_bounds")
    return [left, top, right - left, bottom - top]


def assemble(index, polygons, detector_scores, width, height, oracle, recognize, crop, tesseract, deadline):
    """One sequential composite stage; injection points support non-ML tests."""
    if len(polygons) > MAX_CANDIDATES or len(oracle) > MAX_CANDIDATES:
        raise CandidateFailure("unsupported")
    boxes = [polygon_box(p, width, height) for p in polygons]
    raw_scores = None if detector_scores is None else [None if v is None else float(v) for v in detector_scores]
    probe.scores(raw_scores, len(polygons))
    selected = sorted(range(len(boxes)), key=lambda i: (min(p[1] for p in polygons[i]), min(p[0] for p in polygons[i]), i))
    result = {"index": index, "status": "ok", "raw_candidate_count": len(polygons),
              "filtered_candidate_count": 0, "raw_detected_boxes": boxes,
              "raw_detector_scores": raw_scores, "raw_polygons": polygons,
              "selected_candidate_indices": selected, "detected_boxes": [boxes[i] for i in selected],
              "detector_scores": None if raw_scores is None else [raw_scores[i] for i in selected],
              "oracle_recognizer": [], "detected_tesseract": [], "detected_recognizer": [],
              "oracle_recognizer_scores": [], "detected_recognizer_scores": [], "crop_transforms": []}
    for image in oracle:
        check_budget(deadline)
        normalized_width(image.shape[1], image.shape[0])
        text, score = recognize(image)
        result["oracle_recognizer"].append(text); result["oracle_recognizer_scores"].append(score)
    for raw_index in selected:
        check_budget(deadline)
        image, transform = crop(polygons[raw_index])
        normalized_width(image.shape[1], image.shape[0])
        text, score = recognize(image)
        result["detected_recognizer"].append(text); result["detected_recognizer_scores"].append(score)
        check_budget(deadline)
        result["detected_tesseract"].append(tesseract(image, deadline))
        result["crop_transforms"].append(transform)
        del image
    for route in probe.ROUTES:
        q.require(len("\n".join(result[route]).encode("utf-8")) <= q.MAX_TEXT, "joined_text_limit")
    return result


def no_network(*_args, **_kwargs):
    raise CandidateFailure("unsupported")


def verify_import_origins():
    # Only the isolated bootstrap may install the verified-origin callback.
    raise CandidateFailure("unsupported")


def begin_child(_command):
    pass  # Controlled dependency-free fixtures do not install the bootstrap guard.


def end_child():
    pass


def blocked_launch_count():
    return 0


def blocked_launch_details():
    return [0, 0]


def detached_child(command, deadline):
    """One direct, sequential child with the original deadline and bounded pipes."""
    import threading
    check_budget(deadline)
    process, started_readers = None, []
    begin_child(command)
    try:
        process = subprocess.Popen(command, executable=str(command[0]), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, creationflags=0x8)
        chunks, exceeded = [], threading.Event()
        def drain(pipe, keep):
            count = 0
            try:
                while block := pipe.read(4096):
                    count += len(block)
                    if count > q.MAX_TEXT:
                        exceeded.set(); process.kill(); break
                    if keep:
                        chunks.append(block)
            finally:
                pipe.close()
        readers = [threading.Thread(target=drain, args=(process.stdout, True)),
                   threading.Thread(target=drain, args=(process.stderr, False))]
        for reader in readers:
            try:
                reader.start()
            except BaseException:
                if reader.ident is not None:
                    started_readers.append(reader)
                raise
            started_readers.append(reader)
        try:
            process.wait(timeout=max(.001, deadline - time.monotonic()))
        except subprocess.TimeoutExpired:
            raise CandidateFailure("timeout") from None
        for reader in started_readers:
            reader.join()
        if exceeded.is_set():
            raise CandidateFailure("resource_limit")
        if process.returncode:
            raise CandidateFailure("backend_error")
        return b"".join(chunks)
    finally:
        try:
            try:
                if process is not None and process.poll() is None:
                    try:
                        process.kill()
                    finally:
                        process.wait()
            finally:
                try:
                    for reader in started_readers:
                        reader.join()
                finally:
                    if process is not None:
                        try:
                            process.stdout.close()
                        finally:
                            process.stderr.close()
        finally:
            # Covers launch/setup/wait/reader and cleanup exceptions. A failed
            # launch or reader allocation must never leave reusable authority.
            end_child()


def worker(bundle_path, index, config_path, deadline, progress=None, setup_only=False, version_only=False):
    def checkpoint(code):
        if progress is not None:
            q.local_path(progress).write_text(str(code), encoding="ascii")
    checkpoint(1)
    worker_started = time.monotonic()
    cfg = verify_config(config_path)
    checkpoint(2)
    if version_only:
        verify_session_origins()
        directory, _ = q.pinned_engine()
        checkpoint(3)
        detached_child([str(directory / "tesseract.exe"), "--version"], deadline)
        checkpoint(4)
        return {"index": index, "status": "ok", "completed_phase": 4,
                "blocked_launch_count": blocked_launch_count()}
    check_budget(deadline)
    global _warm_components
    configuration_identity = q.sha256(config_path)
    if _warm_components is not None:
        identity, cv2, np, detector, recognizer, TextRecInput = _warm_components
        q.require(identity == configuration_identity, "warm_config_changed")
        verify_session_origins()
        loaded = time.monotonic()
        load_seconds = 0.0
        checkpoint(23)
    else:
        # These precede all NumPy/OpenCV/ORT imports. No second inference runtime.
        configure_thread_environment(cfg["policy"])
        socket.socket.connect = no_network
        socket.socket.connect_ex = no_network
        socket.create_connection = no_network
        socket.getaddrinfo = no_network
        checkpoint(10)
        import cv2
        checkpoint(11)
        import numpy as np
        checkpoint(12)
        import onnxruntime as ort
        checkpoint(13)
        import rapidocr
        checkpoint(14)
        from rapidocr.ch_ppocr_det import TextDetector
        from rapidocr.ch_ppocr_rec import TextRecognizer, TextRecInput
        from rapidocr.utils.parse_parameters import ParseParams
        from rapidocr.utils.typings import OCRVersion, ModelType, LangRec
        from rapidocr.utils.download_file import DownloadFile
        DownloadFile.run = no_network
        cv2.setNumThreads(2)
        q.require(ort.__version__ == "1.31.1", "runtime_version")
        check_budget(deadline)
        parsed = ParseParams.load(Path(rapidocr.__file__).parent / "config.yaml")
        # Two simultaneously loaded sessions must not create independent two-thread
        # inference pools. A single caller executes each session sequentially.
        parsed.EngineConfig.onnxruntime.intra_op_num_threads = 1
        parsed.EngineConfig.onnxruntime.inter_op_num_threads = 1
        for section, model in ((parsed.Det, "ch_PP-OCRv5_det_mobile.onnx"), (parsed.Rec, "en_PP-OCRv5_rec_mobile.onnx")):
            section.model_path = str(SUPPLY / "models" / model)
            section.ocr_version = OCRVersion.PPOCRV5
            section.model_type = ModelType.MOBILE
            section.engine_cfg = parsed.EngineConfig.onnxruntime
        for key, value in cfg["detector"].items():
            if key != "channel_order":
                parsed.Det[key] = value
        parsed.Rec.lang_type = LangRec.EN
        parsed.Rec.rec_batch_num = 1
        parsed.Rec.rec_img_shape = cfg["recognizer"]["shape"]
        parsed.Rec.font_path = None
        verify_session_origins()
        checkpoint(15)
        loaded = time.monotonic()
        checkpoint(20)
        detector = TextDetector(parsed.Det)
        checkpoint(21)
        recognizer = TextRecognizer(parsed.Rec)
        checkpoint(22)
        for component in (detector, recognizer):
            q.require(component.session.session.get_providers() == ["CPUExecutionProvider"], "cpu_only")
        metadata = recognizer.session.session.get_modelmeta().custom_metadata_map
        q.require("character" in metadata and hashlib.sha256(metadata["character"].encode("utf-8")).hexdigest()
                  == cfg["recognizer_character_sha256"], "embedded_dictionary")
        rec_shape = recognizer.session.session.get_inputs()[0].shape
        q.require(len(rec_shape) == 4 and rec_shape[1] == 3 and
                  (rec_shape[2] == 48 or isinstance(rec_shape[2], str)), "recognizer_tensor_shape")
        q.require(recognizer.session.session.get_outputs()[0].shape[-1] == len(metadata["character"].splitlines()) + 2,
                  "recognizer_dictionary_output_shape")
        load_seconds = time.monotonic() - loaded
        verify_session_origins()
        checkpoint(23)
        _warm_components = (configuration_identity, cv2, np, detector, recognizer, TextRecInput)
    if setup_only:
        return {"index": index, "status": "ok", "completed_phase": 25}
    if _stream_input is not None:
        request_id, width, height, pixels = _stream_input
        q.require(len(pixels) == width * height and 0 < width <= 3840 and 0 < height <= 2160,
                  "stream_image_bounds")
        gray = np.frombuffer(pixels, dtype=np.uint8).reshape(height, width)
        job = {"roi": {"sha256": hashlib.sha256(pixels).hexdigest()}, "oracle_images": []}
    else:
        bundle_path = q.local_path(bundle_path)
        bundle = probe.read_json(bundle_path)
        job = bundle["jobs"][index]
        q.require(job.get("oracle_images") == [], "axis_candidate_no_oracle")
        q.require(job["index"] == index and bundle["normalization"] == q.NORMALIZATION, "bundle_identity")
        def image(record):
            path = q.local_path(record["path"], bundle_path.parent)
            q.require(path.parent == bundle_path.parent, "bundle_image_path")
            return read_pgm(path, record["sha256"], np)
        gray = image(job["roi"])
        height, width = gray.shape
        q.require([width, height] == bundle["roi_size"], "bundle_dimensions")
    original = cv2.cvtColor(gray, cv2.COLOR_GRAY2BGR)
    check_budget(deadline)
    detect_start = time.monotonic()
    tensor = detector.get_preprocess()(original)
    if tensor is None:
        raise CandidateFailure("unsupported")
    tensor_shape = list(tensor.shape)
    predictions = detector.session(tensor)
    # Pinned DBPostProcess truncates >1000 contours. Reject instead of silently
    # ignoring contours before candidate accounting.
    mask = predictions[0, 0] > cfg["detector"]["thresh"]
    if cfg["detector"]["use_dilation"]:
        mask = cv2.dilate(mask.astype(np.uint8), np.array([[1, 1], [1, 1]]))
    contours = cv2.findContours((mask * 255).astype(np.uint8), cv2.RETR_LIST, cv2.CHAIN_APPROX_SIMPLE)[-2]
    if len(contours) > cfg["detector"]["max_candidates"]:
        raise CandidateFailure("unsupported")
    polygons, scores = detector.postprocess_op(predictions, (height, width))
    polygons = polygons.tolist()
    detection_seconds = time.monotonic() - detect_start
    del tensor, predictions, mask, contours
    def recognize(gray_or_bgr):
        check_budget(deadline)
        bgr = cv2.cvtColor(gray_or_bgr, cv2.COLOR_GRAY2BGR) if gray_or_bgr.ndim == 2 else gray_or_bgr
        value = recognizer(TextRecInput(bgr))
        q.require(value.txts is not None and len(value.txts) == 1, "recognizer_output")
        return value.txts[0], None if value.scores is None else float(value.scores[0])
    # The helper owns unchanged source-gray bytes, with no crop-stage resampling.
    gray_bytes = gray.tobytes()
    def crop(polygon):
        check_budget(deadline)
        try:
            owned = context_crop.crop_gray(gray_bytes, width, height, polygon)
        except ValueError:
            raise CandidateFailure("unsupported") from None
        crop_gray = np.frombuffer(owned.pixels, dtype=np.uint8).reshape(owned.height, owned.width)
        return cv2.cvtColor(crop_gray, cv2.COLOR_GRAY2BGR), {
            "original_to_crop": [list(row) for row in owned.original_to_crop],
            "crop_size": [owned.width, owned.height],
            "bounds_xyxy_half_open": list(owned.bounds),
            "pixel_sha256": owned.sha256,
            "base_bounds_xyxy_half_open": list(owned.base_bounds),
            "requested_margin": owned.requested_margin,
            "effective_margins_ltrb": list(owned.effective_margins_ltrb),
            "boundary_limited_ltrb": list(owned.boundary_limited_ltrb)}
    def tesseract(bgr, deadline):
        # Runtime recognition never invokes the comparison-only control engine.
        return ""
    stages_start = time.monotonic()
    oracle = [image(record) for record in job["oracle_images"]]
    result = assemble(index, polygons, scores, width, height, oracle, recognize, crop, tesseract, deadline)
    result.update({"input_sha256": job["roi"]["sha256"], "original_dimensions": [width, height],
                   "detector_transform": {"tensor_shape": tensor_shape, "padding": [0, 0, 0, 0],
                                          "scale_xy": [tensor_shape[3] / width, tensor_shape[2] / height]},
                   "timing": {"import_and_configuration_seconds": loaded - worker_started,
                              "model_load_seconds": load_seconds, "detection_seconds": detection_seconds,
                              "all_crop_stages_seconds": time.monotonic() - stages_start}})
    return result


def read_request(stream):
    header = stream.readline(97)
    while header == b"\n":
        header = stream.readline(97)
    if not header:
        return None
    if len(header) > 96 or not header.endswith(b"\n"):
        raise ValueError("stream_header")
    values = header.rstrip(b"\n").split(b" ")
    if len(values) != 4 or any(not v.isdigit() for v in values):
        raise ValueError("stream_header")
    request_id, width, height, length = map(int, values)
    if not (0 < request_id < 2**64 and 0 < width <= 3840 and 0 < height <= 2160 and length == width * height):
        raise ValueError("stream_bounds")
    chunks, remaining = [], length
    while remaining:
        block = stream.read(min(remaining, 65536))
        if not block:
            raise ValueError("stream_eof")
        chunks.append(block)
        remaining -= len(block)
    return request_id, width, height, b"".join(chunks)


def serve(config_path):
    global _stream_input
    null = open(os.devnull, "w")
    try:
        with redirect_stdout(null), redirect_stderr(null):
            worker(None, 0, config_path, time.monotonic() + 30, setup_only=True)
        sys.stdout.buffer.write(b"READY 1\n")
        sys.stdout.buffer.flush()
        while True:
            request = read_request(sys.stdin.buffer)
            if request is None:
                verify_session_origins(force=True)
                return 0
            _stream_input = request
            response = {"request_id": request[0], "status": "backend_error", "lines": [], "boxes": []}
            try:
                with redirect_stdout(null), redirect_stderr(null):
                    result = worker(None, 0, config_path, time.monotonic() + 8)
                response.update(status="ok", lines=result["detected_recognizer"],
                                boxes=result["detected_boxes"], scores=result["detected_recognizer_scores"])
            except CandidateFailure as error:
                response["status"] = error.status
            except MemoryError:
                response["status"] = "resource_limit"
            except Exception:
                response["status"] = "backend_error"
            finally:
                _stream_input = None
            raw = json.dumps(response, ensure_ascii=False).encode("utf-8")
            if len(raw) > 65534:
                raw = json.dumps({"request_id": request[0], "status": "output_limit", "lines": [], "boxes": []}).encode()
            sys.stdout.buffer.write(raw + b"\n")
            sys.stdout.buffer.flush()
    finally:
        _stream_input = None
        null.close()


def batch_worker(bundle_path, config_path, deadline):
    bundle = probe.read_json(q.local_path(bundle_path))
    q.require(0 < len(bundle["jobs"]) <= MAX_BATCH_JOBS, "batch_bound")
    cases, elapsed = [], []
    for index in range(len(bundle["jobs"])):
        check_budget(deadline)
        started = time.monotonic()
        cases.append(worker(bundle_path, index, config_path, deadline))
        elapsed.append(time.monotonic() - started)
    return {"index": 0, "status": "ok", "cases": cases, "request_elapsed_seconds": elapsed}


def run_bundle(bundle_path, config_path, output):
    config_path, bundle_path, output = q.local_path(config_path), q.local_path(bundle_path), q.local_path(output)
    cfg = verify_config(config_path)
    q.require(not output.exists(), "output_exists")
    bundle = probe.read_json(bundle_path)
    _, control = q.pinned_engine()
    rows, telemetry = [], []
    for index in range(len(bundle["jobs"])):
        # Deadline starts in supervisor before CreateProcess, including startup.
        # Child receives an earlier conservative deadline, never a fresh crop budget.
        deadline = time.monotonic() + 30
        result = run_contained([cfg["interpreter_executable"], "-I", "-S", q.ROOT / cfg["bootstrap"],
                                "--config", config_path, "worker",
                                "--bundle", bundle_path, "--config", config_path, "--index", index,
                                "--deadline", repr(deadline)])
        if result["status"] == "ok":
            try:
                row = json.loads(result["payload"].decode("utf-8"))
                q.require(row.get("index") == index and row.get("status") in probe.STATUSES, "worker_result")
            except (ValueError, TypeError, q.QualityError):
                row = {"index": index, "status": "backend_error"}
        else:
            row = {"index": index, "status": result["status"]}
        rows.append(row)
        telemetry.append({"index": index, **{key: value for key, value in result.items() if key != "payload"}})
    artifact = {"schema_version": 1, "bundle_sha256": q.sha256(bundle_path),
                "provenance": {"detector_artifact_sha256": MODEL_HASHES["ch_PP-OCRv5_det_mobile.onnx"],
                               "recognizer_artifact_sha256": MODEL_HASHES["en_PP-OCRv5_rec_mobile.onnx"],
                               "adapter_sha256": q.sha256(Path(__file__)), "frozen_config_sha256": q.sha256(config_path),
                               "tesseract_engine_sha256": control["engine_sha256"], "tesseract_model_sha256": control["model_sha256"]},
                "cases": rows, "job_telemetry": telemetry}
    with output.open("x", encoding="utf-8") as stream:
        json.dump(artifact, stream, indent=2)
    return {"jobs": len(rows), "statuses": {status: sum(row["status"] == status for row in rows) for status in probe.STATUSES}}


def diagnose(config_path, output, version_only=False):
    config_path, output = q.local_path(config_path), q.local_path(output)
    cfg = verify_config(config_path)
    q.require(not output.exists(), "output_exists")
    progress = output.with_suffix(".phase")
    q.require(not progress.exists(), "progress_exists")
    progress.write_text("0", encoding="ascii")
    command = [cfg["interpreter_executable"], "-I", "-S", q.ROOT / cfg["bootstrap"],
                            "--config", config_path, "diagnostic", "--config", config_path,
                            "--index", "0", "--deadline", repr(time.monotonic() + 30), "--progress", progress]
    if version_only:
        command.append("--version-only")
    result = run_contained(command)
    payload = result.pop("payload")
    artifact = {"evidence": "import/session/version-only; no image inference",
                "frozen_config_sha256": q.sha256(config_path), "completed_phase": int(progress.read_text()),
                "telemetry": result}
    if result["status"] == "ok":
        artifact["worker"] = json.loads(payload)
    with output.open("x", encoding="utf-8") as stream:
        json.dump(artifact, stream, indent=2)
    return artifact


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    frozen = commands.add_parser("freeze")
    frozen.add_argument("--output", type=Path, required=True)
    frozen.add_argument("--evidence", type=Path, required=True)
    frozen.add_argument("--host-native-inventory", type=Path)
    for name in ("run", "worker", "diagnose", "diagnostic"):
        command = commands.add_parser(name)
        if name in ("run", "worker"):
            command.add_argument("--bundle", type=Path, required=name == "run")
        command.add_argument("--config", type=Path, required=True)
        if name in ("run", "diagnose"):
            command.add_argument("--output", type=Path, required=True)
            if name == "diagnose":
                command.add_argument("--version-only", action="store_true")
        else:
            if name == "worker":
                command.add_argument("--batch", action="store_true")
                command.add_argument("--serve", action="store_true")
            command.add_argument("--index", type=int, required=True)
            command.add_argument("--deadline", type=float, required=True)
            command.add_argument("--progress", type=Path)
            if name == "diagnostic":
                command.add_argument("--version-only", action="store_true")
    args = parser.parse_args()
    try:
        if args.command == "worker" and args.serve:
            return serve(args.config)
        if args.command in ("worker", "diagnostic"):
            with open(os.devnull, "w") as null, redirect_stdout(null), redirect_stderr(null):
                try:
                    if getattr(args, "batch", False):
                        result = batch_worker(args.bundle, args.config, args.deadline)
                    else:
                        result = worker(getattr(args, "bundle", None), args.index, args.config, args.deadline,
                                        args.progress, setup_only=args.command == "diagnostic",
                                        version_only=getattr(args, "version_only", False))
                except CandidateFailure as error:
                    result = {"index": args.index, "status": error.status}
                except MemoryError:
                    result = {"index": args.index, "status": "resource_limit"}
                except Exception as error:
                    result = {"index": args.index, "status": "backend_error"}
                    if args.command == "diagnostic":
                        result["blocked_launch_count"] = blocked_launch_count()
                        result["blocked_launch_details"] = blocked_launch_details()
                        result["failure_origin_sha256"] = getattr(error, "origin_token", None)
                        result["failure_origin_basename_sha256"] = getattr(error, "origin_basename_token", None)
                        result["failure_origin_kind"] = getattr(error, "origin_kind", None)
                        if args.progress and getattr(error, "origin_path", None):
                            details = q.local_path(args.progress).with_suffix(".origin.json")
                            origins = getattr(error, "origin_paths", [error.origin_path])
                            encoded = json.dumps({"origin_path": error.origin_path, "origin_paths": origins},
                                                 ensure_ascii=False).encode("utf-8")
                            if len(encoded) > RESULT_BYTES:
                                encoded = json.dumps({"origin_count": len(origins), "details_overflow": True}).encode("ascii")
                            details.write_bytes(encoded)
                        result["failure_code"] = getattr(error, "code", {
                            "ImportError": 201, "AttributeError": 202, "TypeError": 203,
                            "ValueError": 204, "QualityError": 205,
                        }.get(type(error).__name__, 299))
            serialized = json.dumps(result, ensure_ascii=False).encode("utf-8")
            if len(serialized) > RESULT_BYTES:
                serialized = json.dumps({"index": args.index, "status": "resource_limit"}).encode("ascii")
            sys.stdout.buffer.write(serialized)
            return 0
        if args.command == "freeze":
            result = freeze(args.output, args.evidence, args.host_native_inventory)
        elif args.command == "diagnose":
            result = diagnose(args.config, args.output, args.version_only)
        else:
            result = run_bundle(args.bundle, args.config, args.output)
        print(json.dumps(result))
        return 0
    except (q.QualityError, OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError):
        print(json.dumps({"error": "invalid_or_unavailable_candidate_artifact"}))
        return 1


if __name__ == "__main__":
    sys.exit(main())
