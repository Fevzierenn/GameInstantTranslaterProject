"""Owner-thread review of provisional video observations and explicit local translation."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
import copy
import uuid

MAX_JSON = 2 * 1024 * 1024
MAX_SOURCE = 8192
MAX_CONTEXT = 16384
MAX_FRAME = 32 * 1024 * 1024


class ReviewError(ValueError):
    pass


def normalized(text, limit=MAX_SOURCE):
    if not isinstance(text, str):
        raise ReviewError("Text must be a string.")
    text = text.replace("\r\n", "\n").replace("\r", "\n").strip(" \t\n\r\f\v")
    try:
        size = len(text.encode("utf-8"))
    except UnicodeError as exc:
        raise ReviewError("Invalid Unicode text.") from exc
    if size > limit or any(
        ord(c) < 32 and c not in "\n\t" or ord(c) == 127 for c in text
    ):
        raise ReviewError("Text exceeds its bound or contains control characters.")
    return text


def digest(value):
    try:
        encoded = json.dumps(value, ensure_ascii=False, sort_keys=True,
                             separators=(",", ":"), allow_nan=False).encode("utf-8")
    except (UnicodeError, ValueError, TypeError, RecursionError) as exc:
        raise ReviewError("Cannot bind malformed JSON data.") from exc
    return hashlib.sha256(encoded).hexdigest()


def _pairs(items):
    result = {}
    for key, value in items:
        if key in result:
            raise ReviewError("Duplicate JSON key.")
        result[key] = value
    return result


def bounded_bytes(path, limit):
    with Path(path).open("rb") as stream:
        data = stream.read(limit + 1)
    if len(data) > limit:
        raise ReviewError("Local file exceeds its byte bound.")
    return data


def read_json(path):
    try:
        return json.loads(bounded_bytes(path, MAX_JSON).decode("utf-8-sig"), object_pairs_hook=_pairs,
                          parse_constant=lambda _: (_ for _ in ()).throw(ReviewError("Non-finite JSON number.")))
    except (UnicodeError, json.JSONDecodeError, RecursionError) as exc:
        raise ReviewError("Invalid JSON file.") from exc


def _sha(value):
    if not isinstance(value, str) or not re.fullmatch("[0-9a-f]{64}", value):
        raise ReviewError("Invalid SHA-256.")
    return value


def ppm_dimensions(data):
    # A bounded token parser accepts P6 comments without consuming raster whitespace.
    offset = 0
    tokens = []
    for _ in range(4):
        while offset < len(data):
            if data[offset] in b" \t\r\n":
                offset += 1
            elif data[offset] == 35:
                end = data.find(b"\n", offset)
                if end < 0 or end > 4096:
                    raise ReviewError("Invalid PPM header.")
                offset = end + 1
            else:
                break
        start = offset
        while offset < len(data) and data[offset] not in b" \t\r\n":
            offset += 1
        if offset > 4096 or offset == start:
            raise ReviewError("Invalid PPM header.")
        tokens.append(data[start:offset])
    if tokens[0] != b"P6" or tokens[3] != b"255":
        raise ReviewError("Only 8-bit P6 PPM is supported.")
    try:
        width, height = int(tokens[1]), int(tokens[2])
    except ValueError as exc:
        raise ReviewError("Invalid PPM dimensions.") from exc
    if not 1 <= width <= 3840 or not 1 <= height <= 2160:
        raise ReviewError("PPM dimensions exceed bounds.")
    if offset >= len(data):
        raise ReviewError("Missing PPM raster.")
    offset += 2 if data[offset:offset + 2] == b"\r\n" else 1
    if len(data) - offset != width * height * 3:
        raise ReviewError("PPM raster size mismatch.")
    return width, height


def validate_roi(roi, dimensions):
    if not isinstance(roi, dict) or not all(type(roi.get(k)) is int for k in ("x", "y", "width", "height")):
        raise ReviewError("Missing integer-pixel subtitle ROI.")
    x, y, width, height = (roi[k] for k in ("x", "y", "width", "height"))
    if x < 0 or y < 0 or width < 1 or height < 1 or x + width > dimensions[0] or y + height > dimensions[1]:
        raise ReviewError("Subtitle ROI exceeds image bounds.")
    return x, y, width, height


def load_manifest(path, follow=False, validated_samples=None):
    path = Path(path).resolve()
    document = read_json(path)
    if not isinstance(document, dict) or document.get("schema_version") != 1 or document.get("status") not in (("complete", "partial") if follow else ("complete",)):
        raise ReviewError("A complete schema_version 1 manifest is required.")
    media = document.get("media")
    if not isinstance(media, dict):
        raise ReviewError("Missing media provenance.")
    _sha(media.get("sha256"))
    samples = document.get("samples")
    sampling = document.get("sampling", {})
    if not isinstance(sampling, dict):
        raise ReviewError("Invalid sampling provenance.")
    continuous = sampling.get("mode") == "continuous"
    if follow and not continuous:
        raise ReviewError("Following requires a continuous producer session.")
    limit = 64 if continuous else 12
    if not isinstance(samples, list) or not (0 if follow and continuous else 1) <= len(samples) <= limit:
        raise ReviewError("Manifest requires 1–12 samples.")
    seen = set()
    for sample in samples:
        if not isinstance(sample, dict):
            raise ReviewError("Invalid sample.")
        sample_id = sample.get("id")
        if not isinstance(sample_id, str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", sample_id) or sample_id in seen:
            raise ReviewError("Invalid or duplicate sample id.")
        seen.add(sample_id)
        name = sample.get("frame_file")
        if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9_-]+\.ppm", name):
            raise ReviewError("Frame must be a local PPM basename.")
        frame = (path.parent / name).resolve()
        if frame.parent != path.parent or frame.stat().st_size > MAX_FRAME:
            raise ReviewError("Frame escapes session or exceeds bound.")
        if validated_samples and validated_samples.get(sample_id) == sample:
            continue
        data = bounded_bytes(frame, MAX_FRAME)
        if hashlib.sha256(data).hexdigest() != _sha(sample.get("frame_sha256")):
            raise ReviewError("Frame digest mismatch.")
        dimensions = ppm_dimensions(data)
        validate_roi(sample.get("roi"), dimensions)
        ocr = sample.get("ocr")
        if not isinstance(ocr, dict) or not isinstance(ocr.get("status"), str) or not isinstance(ocr.get("profile"), str):
            raise ReviewError("Missing OCR provenance.")
        normalized(ocr.get("raw_text"))
        normalized(ocr["status"], 128)
        normalized(ocr["profile"], 128)
    return document


def load_translations(path, manifest_sha256=None):
    document = read_json(path)
    if not isinstance(document, dict) or document.get("schema_version") != 1:
        raise ReviewError("Invalid translation schema.")
    if manifest_sha256 is not None and document.get("manifest_sha256") != manifest_sha256:
        raise ReviewError("Prepared bundle belongs to another manifest.")
    entries = document.get("translations")
    if not isinstance(entries, list) or len(entries) > 128:
        raise ReviewError("Translation entries exceed bound.")
    result = {}
    for entry in entries:
        if not isinstance(entry, dict) or set(entry) != {"binding", "translation_text", "provenance"}:
            raise ReviewError("Invalid prepared translation entry.")
        key = _sha(entry["binding"])
        translation = normalized(entry["translation_text"], MAX_CONTEXT)
        provenance = normalized(entry["provenance"], 1024)
        if not translation or not provenance or key in result:
            raise ReviewError("Empty or duplicate prepared translation.")
        result[key] = {"translation_text": translation, "provenance": provenance}
    return result


def load_corrections(path, manifest):
    document = read_json(path)
    if not isinstance(document, dict) or document.get("manifest_sha256") != digest(manifest):
        raise ReviewError("Corrections belong to another manifest.")
    corrections = document.get("corrections", [])
    if not isinstance(corrections, list) or len(corrections) > len(manifest["samples"]):
        raise ReviewError("Corrections exceed sample bound.")
    samples = {s["id"]: s for s in manifest["samples"]}
    result = {}
    for entry in corrections:
        if not isinstance(entry, dict) or set(entry) != {"sample_id", "frame_sha256", "raw_ocr_sha256", "source_text", "provenance"}:
            raise ReviewError("Invalid source correction.")
        sample_id = entry["sample_id"]
        if not isinstance(sample_id, str) or sample_id not in samples or sample_id in result:
            raise ReviewError("Unknown or duplicate correction sample.")
        sample = samples[sample_id]
        if entry["frame_sha256"] != sample["frame_sha256"] or entry["raw_ocr_sha256"] != hashlib.sha256(sample["ocr"]["raw_text"].encode("utf-8")).hexdigest():
            raise ReviewError("Source correction provenance mismatch.")
        source = normalized(entry["source_text"])
        provenance = normalized(entry["provenance"], 1024)
        if not provenance:
            raise ReviewError("Empty correction provenance.")
        result[sample_id] = {"source_text": source, "provenance": provenance}
    return result


class ReviewSession:
    """UI-independent bounded state. Every mutation is called on the Tk owner thread."""

    def __init__(self, manifest, translations=None, corrections=None, session_directory=None):
        self.manifest = copy.deepcopy(manifest)
        self.manifest_sha256 = digest(manifest)
        self.index = 0
        self.generation = 0
        self.session_id = uuid.uuid4().hex
        self.received = {}
        self.evicted = 0
        self.scene_number = 1
        self.corrections = corrections or {}
        self.sources = [self.corrections[s["id"]]["source_text"] if s["id"] in self.corrections else normalized(s["ocr"]["raw_text"]) for s in manifest["samples"]]
        self.history = []
        self.confirmed_request = None
        self.turkish = ""
        self.translations = translations or {}
        self.session_directory = Path(session_directory).resolve() if session_directory else None

    @property
    def sample(self):
        return self.manifest["samples"][self.index]

    @property
    def source(self):
        return self.sources[self.index]

    @property
    def scene_id(self):
        return f"scene_{self.scene_number}"

    def invalidate(self):
        self.generation += 1
        self.confirmed_request = None
        self.turkish = ""

    def edit(self, text):
        try:
            text = normalized(text)
        except ReviewError:
            self.invalidate()
            raise
        if text != self.source:
            self.sources[self.index] = text
            self.history = [h for h in self.history if h["sample_index"] < self.index]
            self.invalidate()

    def navigate(self, index):
        if not isinstance(index, int) or not 0 <= index < len(self.sources):
            raise ReviewError("Sample index outside bounds.")
        self.index = index
        self.history = [h for h in self.history if h["sample_index"] < index]
        self.invalidate()

    def reset_scene(self):
        self.scene_number += 1
        self.history = []
        self.invalidate()

    def _provenance(self):
        ocr = self.sample["ocr"]
        correction = self.corrections.get(self.sample["id"])
        return {"ocr_status": ocr["status"], "ocr_profile": ocr["profile"],
                "raw_ocr_sha256": hashlib.sha256(ocr["raw_text"].encode("utf-8")).hexdigest(),
                "assistant_correction_provenance": correction["provenance"] if correction else None,
                "user_edited": self.source != (correction["source_text"] if correction else normalized(ocr["raw_text"])),
                "confirmation": "explicit_user"}

    def confirm(self):
        if not self.source:
            raise ReviewError("Confirm a nonempty English source.")
        if self.confirmed_request is not None:
            return self.confirmed_request
        prior = [h for h in self.history if h["sample_index"] < self.index]
        context = [{k: v for k, v in h.items() if k != "sample_index"} for h in prior]
        request = {"schema_version": 1, "source_language": "en", "target_language": "tr",
                   "manifest_sha256": self.manifest_sha256,
                   "media_sha256": self.manifest["media"]["sha256"],
                   "sample_id": self.sample["id"], "scene_id": self.scene_id,
                   "frame_sha256": self.sample["frame_sha256"], "source_text": self.source,
                   "source_provenance": self._provenance(), "context": context,
                   "context_sha256": digest(context)}
        request["binding"] = digest(request)
        self.confirmed_request = request
        self.turkish = ""
        self.history = prior + [{"sample_index": self.index, "sample_id": self.sample["id"],
                                 "frame_sha256": self.sample["frame_sha256"], "source_text": self.source,
                                 "source_provenance": self._provenance()}]
        while len(self.history) > 8 or len(json.dumps(self.history, ensure_ascii=False).encode("utf-8")) > MAX_CONTEXT:
            self.history.pop(0)
        return request

    def translate(self):
        if self.confirmed_request is None:
            raise ReviewError("English source must be explicitly confirmed first.")
        entry = self.translations.get(self.confirmed_request["binding"])
        self.turkish = entry["translation_text"] if entry else ""
        return entry

    def ingest(self, document):
        """Append-only producer snapshots, selected observation plus 12 pending slots.

        Old pending entries are evicted; the selected editor and confirmation stay
        stable. Producer evidence remains on disk and is never rewritten here.
        """
        if document.get("media") != self.manifest.get("media") or document.get("sampling") != self.manifest.get("sampling"):
            self.invalidate()
            raise ReviewError("Growing session identity changed.")
        incoming = {s["id"]: s for s in document["samples"]}
        for sample_id, old in self.received.items():
            if incoming.get(sample_id) != old:
                self.invalidate()
                raise ReviewError("Growing observation changed or disappeared.")
        selected = self.sample["id"] if self.sources else None
        added = 0
        for sample in document["samples"]:
            if sample["id"] in self.received:
                continue
            self.received[sample["id"]] = copy.deepcopy(sample)
            self.manifest["samples"].append(copy.deepcopy(sample))
            self.sources.append(normalized(sample["ocr"]["raw_text"]))
            added += 1
            if len(self.sources) > 13:
                remove = next(i for i, row in enumerate(self.manifest["samples"]) if row["id"] != selected)
                self.sources.pop(remove)
                self.manifest["samples"].pop(remove)
                self.evicted += 1
                self.history = []
            if selected:
                self.index = next(i for i, row in enumerate(self.manifest["samples"]) if row["id"] == selected)
        return added

    def import_translations(self, path):
        # Parse before replacing state; bad files cannot partially update the panel.
        translations = load_translations(path, self.manifest_sha256)
        self.translations = translations
        self.turkish = ""

    def export_request(self, path):
        if self.confirmed_request is None:
            raise ReviewError("Confirm English source before exporting a request.")
        target = Path(path).absolute()
        build_root = (Path(__file__).resolve().parent.parent / "build").resolve()
        parent = target.parent.resolve()
        if self.session_directory is None or parent != self.session_directory or not parent.is_relative_to(build_root):
            raise ReviewError("Requests must remain inside this ignored build session directory.")
        if not re.fullmatch(r"[A-Za-z0-9_-]+\.request\.json", target.name):
            raise ReviewError("Request filename must end in .request.json.")
        # Exclusive creation rejects existing files and symlinks; no input can be overwritten.
        with target.open("x", encoding="utf-8") as stream:
            stream.write(json.dumps(self.confirmed_request, ensure_ascii=False, indent=2) + "\n")


class ModelController:
    """Owner-thread identity gate. Supervisor alone owns background subprocesses."""

    def __init__(self, state, supervisor):
        self.state, self.supervisor = state, supervisor
        self.active = None
        self.active_kind = None

    def cancel(self):
        self.active = None
        self.active_kind = None
        self.supervisor.cancel()

    def start(self):
        if self.active is not None:
            return False
        request = copy.deepcopy(self.state.confirm())
        request.pop("binding")
        request.update(request_id=uuid.uuid4().hex, generation=self.state.generation,
                       source_revision=self.state.generation,
                       session_id=self.state.session_id, provider_fingerprint=self.supervisor.fingerprint)
        request["binding"] = digest(request)
        self.state.turkish = ""
        if getattr(self.supervisor, "context_capable", False):
            request = self.supervisor.prepare_request(request)
        if not self.supervisor.start(request):
            return False
        self.active = request
        self.active_kind = getattr(self.supervisor, "provider_kind", None)
        return True

    def poll(self):
        completion = self.supervisor.poll()
        if completion is None:
            return None
        active = self.active
        if active is None or completion.get("binding") != active["binding"]:
            return None
        self.active = None
        if (self.state.confirmed_request is None or active["generation"] != self.state.generation
                or active["session_id"] != self.state.session_id
                or active["provider_fingerprint"] != self.supervisor.fingerprint
                or completion.get("provider_fingerprint") != active["provider_fingerprint"]):
            return None
        current = copy.deepcopy(self.state.confirmed_request)
        current.pop("binding")
        for key in ("request_id", "generation", "source_revision", "session_id", "provider_fingerprint"):
            current[key] = active[key]
        if digest(current) != active["binding"]:
            return None
        self.state.turkish = ""
        context_capable = getattr(self.supervisor, "context_capable", False)
        if context_capable:
            expected = ("provider_kind", "sent_context_sha256", "sent_context_count", "request_fingerprint")
            kind = getattr(self.supervisor, "provider_kind", None)
            if (kind not in ("gemini", "ollama", "deepl") or kind != self.active_kind or completion.get("provider_kind") != kind
                    or any(completion.get(key) != active.get(key) for key in expected if key != "provider_kind")
                    or type(completion.get("sent_context_count")) is not int
                    or type(completion.get("context_used")) is not bool
                    or (completion.get("status") == "ok"
                        and completion["context_used"] is not (active["sent_context_count"] > 0))):
                return None
        elif completion.get("context_used") is not False or completion.get("provider", "local_model") != "local_model":
            return None
        if completion.get("status") == "ok":
            text = normalized(completion.get("translation_text"), MAX_CONTEXT)
            if text:
                self.state.turkish = text
        return completion


def provider_label(supervisor, completion=None):
    kind = getattr(supervisor, "provider_kind", None)
    name = {"gemini": "Gemini API", "ollama": "Yerel Qwen", "deepl": "DeepL API"}.get(kind, "Yerel model")
    if completion is None:
        if getattr(supervisor, "context_capable", False):
            mode = getattr(supervisor, "config", {}).get("context", "on")
            context = "Bağlam açık" if mode == "on" else "Bağlam kapalı"
        else:
            context = "Bağlam kullanılmaz"
    else:
        context = (f"Bağlam kullanıldı ({completion['sent_context_count']})" if completion.get("context_used") else "Bağlam kullanılmadı")
    label = name + " · " + context
    latency = completion.get("elapsed_ms", completion.get("latency_ms")) if completion else None
    if type(latency) in (int, float) and 0 <= latency < 3600000:
        label += f" · {latency:.0f} ms"
    if kind == "deepl" and completion and completion.get("model_type_used") in ("quality_optimized", "latency_optimized"):
        label += " · " + completion["model_type_used"]
    if completion and completion.get("attempt_count") == 2:
        label += " · İlk deneme başarısızdı; aynı istek ikinci denemede tamamlandı."
    return label


def provider_failure_status(supervisor, completion):
    """Only known public error codes enter UI copy; diagnostics stay private."""
    name = {"gemini": "Gemini API", "ollama": "Yerel Qwen", "deepl": "DeepL API"}.get(
        getattr(supervisor, "provider_kind", None), "Yerel model")
    reason = {
        "quota_exhausted": "Kullanım kotası doldu.",
        "rate_limited": "Sağlayıcının istek hız sınırına ulaşıldı.",
        "auth_failed": "API anahtarı veya proje erişimi doğrulanamadı.",
        "credential_missing": "Yerel API anahtarı bulunamadı.",
        "credential_invalid": "Yerel API anahtarı doğrulanamadı.",
        "safety_blocked": "Sağlayıcı bu isteğe yanıt vermedi (güvenlik filtresi).",
        "provider_unavailable": "Sağlayıcı şu anda yanıt veremiyor.",
        "model_unavailable": "Seçilen model şu anda kullanılamıyor.",
        "unsupported_model_type": "Sağlayıcı seçilen model türünü desteklemiyor.",
        "request_timeout": "Ağ isteği zamanında tamamlanmadı.",
        "network_error": "Ağ bağlantısı nedeniyle istek tamamlanmadı.",
        "timeout": "Çeviri isteği zaman sınırında tamamlanmadı.",
        "input_too_long": "Metin sağlayıcının uzunluk sınırını aşıyor.",
        "output_truncated": "Sağlayıcının yanıtı eksik kaldı.",
    }.get(completion.get("status"), "Çeviri isteği tamamlanamadı.")
    return name + " · " + reason + " Gezinmeye devam edebilir, sonraki kaynağı onaylayabilirsiniz."


def run_panel(manifest_path, translations_path=None, requests_path=None, provider_config=None,
              follow=False, supervisor_factory=None):
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk

    manifest_path = Path(manifest_path).resolve()
    manifest = load_manifest(manifest_path, follow=follow)
    if manifest.get("sampling", {}).get("mode") == "continuous" and not follow:
        raise ReviewError("Continuous review requires --follow to bound pending observations.")
    if not manifest["samples"]:
        raise ReviewError("Wait for the first producer observation before opening the panel.")
    initial_translations = load_translations(translations_path, digest(manifest)) if translations_path else None
    initial_corrections = load_corrections(translations_path, manifest) if translations_path else None

    def fresh_session():
        session = ReviewSession(manifest, initial_translations, initial_corrections, manifest_path.parent)
        # A reviewed blank remains navigable; it is an unhelpful landing sample.
        session.navigate(next((i for i, text in enumerate(session.sources) if text), 0))
        if follow:
            session.received = {s["id"]: copy.deepcopy(s) for s in manifest["samples"]}
            # Bootstrap through the same bounded ingestion path for completed runs.
            if len(session.sources) > 13:
                keep = [session.index] + [i for i in range(len(session.sources)) if i != session.index][-12:]
                keep.sort()
                selected = session.sample["id"]
                session.evicted = len(session.sources) - len(keep)
                session.manifest["samples"] = [session.manifest["samples"][i] for i in keep]
                session.sources = [session.sources[i] for i in keep]
                session.index = next(i for i, row in enumerate(session.manifest["samples"]) if row["id"] == selected)
        return session

    state = fresh_session()
    supervisor = None
    controller = None
    if provider_config is not None:
        if supervisor_factory is None:
            from context_translation_provider import create_provider
            supervisor_factory = create_provider
        supervisor = supervisor_factory(provider_config)
        controller = ModelController(state, supervisor)
    window = tk.Tk()
    current_suffix = " · güncel" if getattr(supervisor, "config", {}).get("runtime_policy") == "transient_retry_v2" else ""
    window.title(provider_label(supervisor) + " — video denemesi" + current_suffix if controller else "Altyazı örnek inceleme — güncel görünüm")
    client_width = min(1180, max(1, window.winfo_screenwidth() - 64))
    client_height = min(784, max(1, window.winfo_screenheight() - 80))
    window.geometry(f"{client_width}x{client_height}")
    window.minsize(min(760, client_width), min(560, client_height))
    window.configure(bg="#13202c")
    style = ttk.Style(window)
    style.theme_use("clam")
    style.configure("TFrame", background="#13202c")
    style.configure("TLabel", background="#13202c", foreground="#eef4fa", font=("Segoe UI", 10))
    style.configure("TButton", font=("Segoe UI", 10), padding=(9, 6))
    style.configure("Primary.TButton", font=("Segoe UI", 10, "bold"), padding=(8, 10))
    outer = ttk.Frame(window, padding=14)
    outer.pack(fill="both", expand=True)
    outer.columnconfigure(0, weight=1)
    outer.rowconfigure(2, weight=1)
    ttk.Label(outer, text="Altyazı örnek inceleme", font=("Segoe UI", 20, "bold")).grid(row=0, column=0, sticky="w")
    ttk.Label(outer, text=provider_label(supervisor) + " · Açık onay gerekli" if controller else
              "Hazırlanmış örnekler · Otomatik çeviri hizmeti yok").grid(row=1, column=0, sticky="w", pady=(3, 10))

    body = ttk.Frame(outer)
    body.grid(row=2, column=0, sticky="nsew")
    body.columnconfigure(0, weight=1)
    body.columnconfigure(1, weight=0, minsize=350)
    body.rowconfigure(1, weight=1)
    sample_label = ttk.Label(body)
    sample_label.grid(row=0, column=0, sticky="w", pady=(0, 6))
    image_canvas = tk.Canvas(body, bg="#091017", highlightthickness=0, width=1, height=1)
    image_canvas.grid(row=1, column=0, sticky="nsew", padx=(0, 14))
    image_item = image_canvas.create_image(0, 0, anchor="center")

    review = ttk.Frame(body)
    review.grid(row=0, column=1, rowspan=2, sticky="nsew")
    review.columnconfigure(0, weight=1)
    review.rowconfigure(2, weight=1)
    review.rowconfigure(6, weight=1)
    ttk.Label(review, text="İngilizce kaynak", font=("Segoe UI", 12, "bold")).grid(row=0, column=0, sticky="w")
    origin = ttk.Label(review, text="")
    origin.grid(row=1, column=0, sticky="w", pady=(3, 6))
    source = tk.Text(review, name="source", height=4, width=1, wrap="word", font=("Segoe UI", 13),
                     bg="white", relief="flat", padx=10, pady=9, undo=True)
    source.grid(row=2, column=0, sticky="nsew")
    primary = ttk.Button(review, text="Metni onayla ve Türkçeyi göster", style="Primary.TButton")
    primary.grid(row=3, column=0, sticky="ew", pady=(10, 5))
    status = tk.StringVar()
    status_label = ttk.Label(review, textvariable=status)
    status_label.grid(row=4, column=0, sticky="ew", pady=(0, 10))
    ttk.Label(review, text="Türkçe · " + provider_label(supervisor) if controller else "Türkçe · hazırlanmış örnek",
              font=("Segoe UI", 12, "bold")).grid(row=5, column=0, sticky="w", pady=(0, 6))
    target = tk.Text(review, name="target", height=4, width=1, wrap="word", font=("Segoe UI", 13),
                     bg="#d9eee4", relief="flat", padx=10, pady=9, state="disabled")
    target.grid(row=6, column=0, sticky="nsew")

    ttk.Label(outer, text="Altyazı bölgesi", font=("Segoe UI", 10, "bold")).grid(row=3, column=0, sticky="w", pady=(10, 4))
    roi_canvas = tk.Canvas(outer, bg="#091017", highlightthickness=0, width=1, height=82)
    roi_canvas.grid(row=4, column=0, sticky="ew")
    roi_item = roi_canvas.create_image(0, 0, anchor="center")
    footer = ttk.Frame(outer)
    footer.grid(row=5, column=0, sticky="ew", pady=(10, 0))
    previous = ttk.Button(footer, text="← Önceki")
    previous.pack(side="left")
    following = ttk.Button(footer, text="Sonraki →")
    following.pack(side="left", padx=8)
    details_toggle = ttk.Button(footer, text="Ayrıntıları aç")
    details_toggle.pack(side="right")

    details = ttk.Frame(body, padding=(0, 4, 14, 0))
    details.columnconfigure(0, weight=1)
    ttk.Label(details, text="Ham OCR · değiştirilmez, doğrulanmamış").grid(row=0, column=0, sticky="w")
    raw = tk.Text(details, name="raw", height=3, width=1, wrap="word", font=("Segoe UI", 10),
                  bg="#e7edf2", relief="flat", padx=8, pady=6, state="disabled")
    raw.grid(row=1, column=0, sticky="ew", pady=(6, 10))
    provenance = tk.Text(details, height=3, width=1, wrap="word", font=("Segoe UI", 9),
                         bg="#e7edf2", relief="flat", padx=8, pady=6, state="disabled")
    provenance.grid(row=2, column=0, sticky="ew")
    advanced_actions = ttk.Frame(details)
    advanced_actions.grid(row=3, column=0, sticky="ew", pady=(8, 0))
    advanced_actions.columnconfigure(0, weight=1)

    updating = False
    full_picture = None
    selected_frame_stamp = None
    strip_picture = None
    resized_key = None
    resize_job = None
    details_open = False
    poll_job = None
    closed = False

    def set_text(widget, value):
        widget.configure(state="normal")
        widget.delete("1.0", "end")
        widget.insert("1.0", value)
        widget.configure(state="disabled")

    def show_target():
        set_text(target, state.turkish)

    def error(exc):
        # User text and raw parser errors are never written to logs or stdout.
        messagebox.showerror("İşlem tamamlanamadı", str(exc), parent=window)

    def update_action():
        primary.configure(state="normal" if state.source else "disabled")

    def sync_source():
        try:
            generation = state.generation
            state.edit(source.get("1.0", "end-1c"))
            if controller and generation != state.generation:
                controller.cancel()
            update_action()
            return True
        except ReviewError:
            state.invalidate()
            if controller:
                controller.cancel()
            show_target()
            primary.configure(state="disabled")
            status.set("Geçersiz kaynak. En fazla 8 KiB metin kullanın.")
            return False

    def changed(_event=None):
        if source.edit_modified():
            source.edit_modified(False)
            if not updating:
                valid = sync_source()
                show_target()
                if valid:
                    status.set("Metin değişti. Yeniden onaylayın." if state.source else "Bu karede incelenmiş altyazı yok.")

    def fit_picture(original, width, height):
        # Nearest-neighbour sampling keeps every source edge in view. Tk's combined
        # zoom/subsample rounds intermediate blocks and can overflow its canvas.
        # Cache the original raster; only the fitted bounded raster is rebuilt.
        width, height = max(1, width), max(1, height)
        scale = min(width / original.width(), height / original.height(), 2.0)
        fitted_width = max(1, min(width, int(original.width() * scale)))
        fitted_height = max(1, min(height, int(original.height() * scale)))
        offsets = [x * (original.width() - 1) // max(1, fitted_width - 1) * 3
                   for x in range(fitted_width)]
        rows = []
        previous_y, previous_row = -1, b""
        for y in range(fitted_height):
            source_y = y * (original.height() - 1) // max(1, fitted_height - 1)
            if source_y != previous_y:
                start = source_y * original.width() * 3
                row = original.raster[start:start + original.width() * 3]
                previous_row = b"".join(row[offset:offset + 3] for offset in offsets)
                previous_y = source_y
            rows.append(previous_row)
        header = f"P6\n{fitted_width} {fitted_height}\n255\n".encode("ascii")
        return tk.PhotoImage(data=header + b"".join(rows), format="PPM")

    def resize_images():
        nonlocal resize_job, resized_key
        resize_job = None
        if full_picture is None:
            return
        key = (image_canvas.winfo_width(), image_canvas.winfo_height(),
               roi_canvas.winfo_width(), roi_canvas.winfo_height())
        if key == resized_key:
            return
        resized_key = key
        for canvas, item, original in ((image_canvas, image_item, full_picture),
                                       (roi_canvas, roi_item, strip_picture)):
            width, height = max(1, canvas.winfo_width()), max(1, canvas.winfo_height())
            fitted = fit_picture(original, width, height)
            canvas.itemconfigure(item, image=fitted)
            canvas.coords(item, width / 2, height / 2)
            canvas.image = fitted
        wrap = max(160, review.winfo_width() - 4)
        status_label.configure(wraplength=wrap)
        origin.configure(wraplength=wrap)

    def schedule_resize(_event=None):
        nonlocal resize_job
        if resize_job is not None:
            window.after_cancel(resize_job)
        resize_job = window.after(75, resize_images)

    def cancel_resize(event):
        nonlocal resize_job
        if event.widget is window and resize_job is not None:
            window.after_cancel(resize_job)
            resize_job = None

    def render():
        nonlocal updating, full_picture, strip_picture, resized_key, selected_frame_stamp
        updating = True
        try:
            sample = state.sample
            # Recheck bytes only when selecting an observation, never on Configure.
            frame_path = (manifest_path.parent / sample["frame_file"]).resolve()
            if frame_path.parent != manifest_path.parent:
                raise ReviewError("Frame no longer belongs to session.")
            data = bounded_bytes(frame_path, MAX_FRAME)
            if hashlib.sha256(data).hexdigest() != sample["frame_sha256"]:
                raise ReviewError("Frame changed after manifest validation.")
            stamp = frame_path.stat()
            selected_frame_stamp = (stamp.st_size, stamp.st_mtime_ns)
            dimensions = ppm_dimensions(data)
            validate_roi(sample.get("roi"), dimensions)
            full_picture = tk.PhotoImage(data=data, format="PPM")
            full_picture.raster = data[-dimensions[0] * dimensions[1] * 3:]
            roi = sample["roi"]
            x, y, width, height = (roi[k] for k in ("x", "y", "width", "height"))
            strip_picture = tk.PhotoImage()
            strip_picture.tk.call(str(strip_picture), "copy", str(full_picture), "-from", x, y, x + width, y + height)
            strip_picture.raster = b"".join(full_picture.raster[((y + row) * dimensions[0] + x) * 3:
                                         ((y + row) * dimensions[0] + x + width) * 3] for row in range(height))
            resized_key = None
            sample_label.configure(text=(f"Gözlem {state.index + 1}/{len(state.sources)} · Gelen {len(state.received)} · Atılan {state.evicted}"
                                        if follow else f"Örnek {state.index + 1}/{len(state.sources)} · {sample.get('requested_seek_seconds', '?')} sn"))
            set_text(raw, sample["ocr"]["raw_text"])
            source.delete("1.0", "end")
            source.insert("1.0", state.source)
            source.edit_modified(False)
            show_target()
            correction = state.corrections.get(sample["id"])
            origin.configure(text="Görüntüden incelenmiş taslak · Onayınız gerekli" if correction else "Ham OCR taslağı · Onayınız gerekli")
            set_text(provenance, f"{sample['id']} · {state.scene_id}\n" +
                     (correction["provenance"] if correction else "No assistant correction; raw OCR seed."))
            status.set("Görüntüyle karşılaştırın, ardından onaylayın." if state.source else "Bu karede incelenmiş altyazı yok.")
            previous.configure(state="normal" if state.index else "disabled")
            following.configure(state="normal" if state.index + 1 < len(state.sources) else "disabled")
            update_action()
            window._review_state = state
            window._review_controller = controller
            schedule_resize()
        finally:
            updating = False

    def fail_closed(exc):
        state.invalidate()
        show_target()
        primary.configure(state="disabled")
        image_canvas.itemconfigure(image_item, image="")
        roi_canvas.itemconfigure(roi_item, image="")
        error(exc)
        window.destroy()

    def navigate(delta):
        if sync_source():
            if controller:
                controller.cancel()
            state.navigate(state.index + delta)
            try:
                render()
            except (ReviewError, OSError, tk.TclError) as exc:
                fail_closed(exc)

    def confirm_and_show():
        if sync_source():
            try:
                # Revalidate current pixels at the trust boundary as well as navigation.
                frame_path = (manifest_path.parent / state.sample["frame_file"]).resolve()
                if frame_path.parent != manifest_path.parent or hashlib.sha256(bounded_bytes(frame_path, MAX_FRAME)).hexdigest() != state.sample["frame_sha256"]:
                    raise ReviewError("Frame changed after manifest validation.")
            except (ReviewError, OSError) as exc:
                fail_closed(exc)
                return
            try:
                state.confirm()
                if controller:
                    try:
                        started = controller.start()
                    except ValueError as exc:
                        # Provider preflight may reject a valid editor source when
                        # even the source-only prompt exceeds its tighter bound.
                        # Preserve the editor, revoke confirmation, and never echo
                        # arbitrary provider diagnostics or fall back to examples.
                        controller.cancel()
                        state.invalidate()
                        show_target()
                        if exc.args == ("input_too_long",):
                            status.set("Metin sağlayıcının uzunluk sınırını aşıyor. Kısaltıp yeniden onaylayın.")
                        else:
                            status.set("Çeviri isteği hazırlanamadı. Kaynağı ve sağlayıcı ayarlarını kontrol edip yeniden onaylayın.")
                        update_action()
                        return
                    if started:
                        status.set(provider_label(supervisor) + " · Çeviri çalışıyor.")
                    else:
                        status.set("Bir \u00e7eviri zaten \u00e7al\u0131\u015f\u0131yor veya sa\u011flay\u0131c\u0131 haz\u0131r de\u011fil.")
                    show_target()
                    return
                entry = state.translate()
                show_target()
                status.set("Onaylandı · Hazırlanmış Türkçe gösteriliyor." if entry else
                           "Onaylandı. Bu metin, kare ve bağlam için hazırlanmış çeviri yok.")
            except ReviewError:
                status.set("Onaylamak için boş olmayan İngilizce gerekli.")

    def restart():
        nonlocal state, controller
        if controller:
            controller.cancel()
        state = fresh_session()
        if supervisor:
            controller = ModelController(state, supervisor)
        try:
            render()
        except (ReviewError, OSError, tk.TclError) as exc:
            fail_closed(exc)

    def export():
        if not sync_source():
            return
        path = requests_path or filedialog.asksaveasfilename(parent=window, initialdir=manifest_path.parent,
                    initialfile=f"{state.sample['id']}.request.json", defaultextension=".json", filetypes=[("JSON", "*.json")])
        if path:
            try:
                state.export_request(path)
                status.set("Onaylı istek yerel JSON dosyasına aktarıldı.")
            except (ReviewError, OSError) as exc:
                error(exc)

    def import_file():
        path = filedialog.askopenfilename(parent=window, initialdir=manifest_path.parent, filetypes=[("JSON", "*.json")])
        if path:
            try:
                if controller:
                    controller.cancel()
                state.invalidate()
                state.import_translations(path)
                show_target()
                status.set("Hazırlanmış çeviriler yüklendi. Gösterim için onaylayın.")
            except (ReviewError, OSError) as exc:
                error(exc)

    def toggle_details():
        nonlocal details_open
        details_open = not details_open
        if details_open:
            image_canvas.grid_remove()
            details.grid(row=1, column=0, sticky="nsew")
        else:
            details.grid_remove()
            image_canvas.grid()
        details_toggle.configure(text="Ayrıntıları kapat" if details_open else "Ayrıntıları aç")
        schedule_resize()

    def poll_background():
        nonlocal poll_job, selected_frame_stamp
        poll_job = None
        if closed:
            return
        try:
            frame = manifest_path.parent / state.sample["frame_file"]
            stamp = frame.stat()
            current_stamp = (stamp.st_size, stamp.st_mtime_ns)
            if current_stamp != selected_frame_stamp:
                if hashlib.sha256(bounded_bytes(frame, MAX_FRAME)).hexdigest() != state.sample["frame_sha256"]:
                    raise ReviewError("Selected frame changed.")
                selected_frame_stamp = current_stamp
            if controller:
                completion = controller.poll()
                if completion is not None:
                    # Revalidate current pixels before accepting background output.
                    frame = manifest_path.parent / state.sample["frame_file"]
                    if hashlib.sha256(bounded_bytes(frame, MAX_FRAME)).hexdigest() != state.sample["frame_sha256"]:
                        raise ReviewError("Frame changed during translation.")
                    show_target()
                    status.set(provider_label(supervisor, completion) if state.turkish else provider_failure_status(supervisor, completion))
            if follow:
                candidate = manifest_path.parent / "manifest.json"
                if not candidate.exists():
                    candidate = manifest_path.parent / "manifest.partial.json"
                try:
                    document = load_manifest(candidate, follow=True, validated_samples=state.received)
                except FileNotFoundError:
                    # Final rename precedes removal of the partial snapshot.
                    document = load_manifest(manifest_path.parent / "manifest.json", follow=True,
                                             validated_samples=state.received)
                added = state.ingest(document)
                if added:
                    sample_label.configure(text=f"G\u00f6zlem {state.index + 1}/{len(state.sources)} \u00b7 Gelen {len(state.received)} \u00b7 At\u0131lan {state.evicted}")
                    following.configure(state="normal" if state.index + 1 < len(state.sources) else "disabled")
                    previous.configure(state="normal" if state.index else "disabled")
        except (ReviewError, OSError, KeyError, TypeError) as exc:
            fail_closed(exc)
            return
        poll_job = window.after(100, poll_background)

    def shutdown(event=None):
        nonlocal closed, poll_job
        if event is not None and event.widget is not window:
            return
        if closed:
            return
        closed = True
        state.invalidate()
        if poll_job is not None:
            window.after_cancel(poll_job)
            poll_job = None
        if supervisor:
            supervisor.close()

    primary.configure(command=confirm_and_show)
    previous.configure(command=lambda: navigate(-1))
    following.configure(command=lambda: navigate(1))
    details_toggle.configure(command=toggle_details)
    ttk.Button(advanced_actions, text="Onaylı isteği dışa aktar", command=export).grid(row=0, column=0, sticky="ew")
    ttk.Button(advanced_actions, text="Hazırlanmış çeviri içe aktar", command=import_file).grid(row=1, column=0, sticky="ew", pady=(6, 0))
    restart_button = ttk.Button(advanced_actions, text="Örnek oturumunu yeniden başlat", command=restart)
    restart_button.grid(row=2, column=0, sticky="ew", pady=(6, 0))
    source.bind("<<Modified>>", changed)
    image_canvas.bind("<Configure>", schedule_resize)
    roi_canvas.bind("<Configure>", schedule_resize)
    window.bind("<Destroy>", cancel_resize, add="+")
    window.bind("<Destroy>", shutdown, add="+")
    # App-owned integration checks can inspect these exact widgets without desktop access.
    window._review_widgets = dict(source=source, target=target, raw=raw, primary=primary, previous=previous,
                                  following=following, details=details, details_toggle=details_toggle,
                                  restart=restart_button, image=image_canvas, roi=roi_canvas, status=status)
    window._review_resize_pending = lambda: resize_job is not None
    render()
    window._review_controller = controller
    poll_job = window.after(100, poll_background)
    window.mainloop()


def context_override_config(config_path, mode):
    """Return a sibling temp config with the given context policy; caller removes it."""
    config = read_json(config_path)
    config["context"] = mode
    config_path = Path(config_path)
    temporary = config_path.parent / ("context-override-" + uuid.uuid4().hex + ".json")
    temporary.write_text(json.dumps(config, ensure_ascii=False), encoding="utf-8")
    return temporary


def main():
    parser = argparse.ArgumentParser(description="Review provisional local video OCR; explicit confirmation can invoke an optional isolated local translation provider.")
    parser.add_argument("--manifest", required=True, type=Path, help="video_review_export manifest.json, or growing manifest.partial.json with --follow")
    parser.add_argument("--translations", type=Path, help="Prepared translation schema v1 JSON")
    parser.add_argument("--requests", type=Path, help="Explicit output path for the currently confirmed request")
    parser.add_argument("--provider-config", type=Path, help="Explicit provider kind/configuration; never selected automatically")
    parser.add_argument("--context", choices=["on", "off"], help="Override the provider context policy for this session (default: the config value, on)")
    parser.add_argument("--follow", action="store_true", help="Follow bounded growing continuous session")
    parser.add_argument("--validate-only", action="store_true", help="Validate bounded local files without opening Tk")
    args = parser.parse_args()
    temporary = None
    provider_config = args.provider_config
    try:
        if args.context and provider_config:
            temporary = context_override_config(provider_config, args.context)
            provider_config = temporary
        if args.validate_only:
            manifest = load_manifest(args.manifest, follow=args.follow)
            if args.translations:
                load_translations(args.translations, digest(manifest))
                load_corrections(args.translations, manifest)
            print("Local review inputs validated; no source text logged.")
        else:
            run_panel(args.manifest, args.translations, args.requests, provider_config, args.follow)
    except (ValueError, OSError, KeyError, TypeError) as exc:
        # Do not expose raw input text, paths or parser payloads in process logs.
        print(f"Review could not start ({type(exc).__name__}); check the local manifest, frames and prepared sidecar.", file=sys.stderr)
        return 2
    finally:
        if temporary is not None and temporary.exists():
            temporary.unlink()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
