"""Warm PP-OCRv5 worker for the live viewer.

Speaks the LocalOcrProvider pipe protocol: "READY 1", then for each
"<id> <width> <height> <bytes>" header plus packed gray pixels it answers
"<id> <status> <bytes>" plus UTF-8 text. Model hashes are checked once, at
startup. Nothing is downloaded and no image or recognized text is written.
"""

import hashlib
import json
import math
import os
from pathlib import Path
import sys
import time

ROOT = Path(__file__).resolve().parent.parent
MAX_TEXT = 16384
STATUS_OK, STATUS_FAILED, STATUS_OUTPUT_LIMIT, STATUS_MEMORY = 0, 2, 4, 5


def load_config(path):
    config = json.loads(Path(path).read_text(encoding="utf-8"))
    if config.get("schema_version") != 1 or config.get("engine") != "ppocrv5_fast":
        raise ValueError("fast_ocr_config")
    return config


def read_request(stream):
    """Return (id, width, height, pixels), or None at an orderly end of input."""
    header = stream.readline(97)
    if not header:
        return None
    values = header.rstrip(b"\n").split(b" ")
    if not header.endswith(b"\n") or len(values) != 4 or any(not v.isdigit() for v in values):
        raise ValueError("stream_header")
    request_id, width, height, length = map(int, values)
    if not (0 < request_id < 2**64 and 0 < width <= 1920 and 0 < height <= 1080 and length == width * height):
        raise ValueError("stream_bounds")
    pixels = bytearray(length)
    view, offset = memoryview(pixels), 0
    while offset < length:
        count = stream.readinto(view[offset:])
        if not count:
            raise ValueError("stream_eof")
        offset += count
    return request_id, width, height, pixels


def crop_box(polygon, width, height, margin):
    """Axis-aligned half-open box around a polygon, clipped to the image."""
    left = max(0, math.floor(min(p[0] for p in polygon)) - margin)
    top = max(0, math.floor(min(p[1] for p in polygon)) - margin)
    right = min(width, math.ceil(max(p[0] for p in polygon)) + 1 + margin)
    bottom = min(height, math.ceil(max(p[1] for p in polygon)) + 1 + margin)
    return (left, top, right, bottom) if left < right and top < bottom else None


def reading_order(boxes):
    """Group boxes into visual rows, then order rows down and words across."""
    rows = []
    for index in sorted(range(len(boxes)), key=lambda i: (boxes[i][1] + boxes[i][3], boxes[i][0])):
        left, top, right, bottom = boxes[index]
        for row in rows:
            overlap = min(bottom, row["bottom"]) - max(top, row["top"])
            if overlap > 0.5 * min(bottom - top, row["bottom"] - row["top"]):
                row["items"].append(index)
                break
        else:
            rows.append({"top": top, "bottom": bottom, "items": [index]})
    return [sorted(row["items"], key=lambda i: boxes[i][0]) for row in rows]


class Recognizer:
    def __init__(self, config):
        self.config = config
        threads = int(config["threads"])
        supply = ROOT / config["supply"]
        models = {}
        for role in ("detector", "recognizer"):
            record = config["models"][role]
            path = supply / "models" / record["file"]
            if hashlib.sha256(path.read_bytes()).hexdigest() != record["sha256"]:
                raise ValueError("model_hash")
            models[role] = path
        site = str(supply / "venv/Lib/site-packages")
        if site not in sys.path:
            sys.path.append(site)
        os.environ["OMP_NUM_THREADS"] = str(threads)

        import cv2
        import numpy as np
        import rapidocr
        from rapidocr.ch_ppocr_det import TextDetector
        from rapidocr.ch_ppocr_rec import TextRecInput, TextRecognizer
        from rapidocr.utils.parse_parameters import ParseParams
        from rapidocr.utils.typings import LangRec, ModelType, OCRVersion

        cv2.setNumThreads(threads)
        parsed = ParseParams.load(Path(rapidocr.__file__).parent / "config.yaml")
        parsed.EngineConfig.onnxruntime.intra_op_num_threads = threads
        parsed.EngineConfig.onnxruntime.inter_op_num_threads = 1
        for section, role in ((parsed.Det, "detector"), (parsed.Rec, "recognizer")):
            section.model_path = str(models[role])
            section.ocr_version = OCRVersion.PPOCRV5
            section.model_type = ModelType.MOBILE
            section.engine_cfg = parsed.EngineConfig.onnxruntime
        for key, value in config["detector"].items():
            parsed.Det[key] = value
        parsed.Rec.lang_type = LangRec.EN
        parsed.Rec.rec_batch_num = 1
        parsed.Rec.rec_img_shape = [3, 48, 320]
        parsed.Rec.font_path = None
        self.cv2, self.np, self.rec_input = cv2, np, TextRecInput
        self.detector, self.recognizer = TextDetector(parsed.Det), TextRecognizer(parsed.Rec)

    def read(self, pixels, width, height):
        cv2, np = self.cv2, self.np
        gray = np.frombuffer(pixels, dtype=np.uint8).reshape(height, width)
        # Text touching the selection edge is detected more reliably with a border.
        pad = int(self.config["border"])
        if pad:
            gray = cv2.copyMakeBorder(gray, pad, pad, pad, pad, cv2.BORDER_CONSTANT, value=0)
            height, width = gray.shape
        image = cv2.cvtColor(gray, cv2.COLOR_GRAY2BGR)
        tensor = self.detector.get_preprocess()(image)
        if tensor is None:
            return ""
        polygons, _ = self.detector.postprocess_op(self.detector.session(tensor), (height, width))
        boxes = [crop_box(p, width, height, int(self.config["crop_margin"])) for p in polygons]
        boxes = [box for box in boxes if box]
        lines = []
        for row in reading_order(boxes):
            for index in row:
                left, top, right, bottom = boxes[index]
                result = self.recognizer(self.rec_input(image[top:bottom, left:right]))
                if result.txts and result.txts[0]:
                    lines.append(result.txts[0])
        return "\n".join(lines)


def serve(config_path, source, sink):
    recognizer = Recognizer(load_config(config_path))
    # Run once so the first real frame does not pay for lazy initialization.
    recognizer.read(bytes(320 * 64), 320, 64)
    sink.write(b"READY 1\n")
    sink.flush()
    while (request := read_request(source)) is not None:
        request_id, width, height, pixels = request
        status, text = STATUS_OK, b""
        try:
            text = recognizer.read(pixels, width, height).replace("\x00", "").encode("utf-8")
            if len(text) > MAX_TEXT:
                status, text = STATUS_OUTPUT_LIMIT, b""
        except MemoryError:
            status = STATUS_MEMORY
        except Exception as error:
            print(f"request_failed {type(error).__name__}", file=sys.stderr)
            status = STATUS_FAILED
        sink.write(f"{request_id} {status} {len(text)}\n".encode("ascii") + text)
        sink.flush()


def main():
    # The provider passes "--config <path>" first; later arguments are fixed.
    if len(sys.argv) < 3 or sys.argv[1] != "--config":
        print("usage: ocr_fast_worker.py --config <path>", file=sys.stderr)
        return 2
    sys.pycache_prefix = None
    sink = sys.stdout.buffer
    # Library logging must never reach the protocol pipe.
    sys.stdout = sys.stderr
    serve(sys.argv[2], sys.stdin.buffer, sink)
    return 0


if __name__ == "__main__":
    sys.exit(main())
