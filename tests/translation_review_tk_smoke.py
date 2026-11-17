"""Opt-in synthetic Tk integration, confined to its own application/widget tree.

No desktop automation, screenshots, media, network or external provider is used.
Normal CTest must not register this test: execute explicitly with --run.
"""

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def worker():
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk

    spec = importlib.util.spec_from_file_location("translation_review", ROOT / "tools/translation_review.py")
    review = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(review)
    checks = []
    failures = []
    geometry_evidence = []
    build = ROOT / "build" / "translation-prototype"
    build.mkdir(parents=True, exist_ok=True)

    def check(condition, label):
        if not condition:
            raise AssertionError(label)
        checks.append(label)

    with tempfile.TemporaryDirectory(prefix="synthetic-tk-smoke-", dir=build) as directory:
        session = Path(directory)
        sharp_row = b"\xff\x00\x00" * 640 + b"\x00\xff\x00" * 640 + b"\x00\x00\xff" * 640
        frame = b"P6\n1920 1080\n255\n" + (sharp_row * 1080)[:-3] + b"\xff\xff\xff"
        frame_sha = hashlib.sha256(frame).hexdigest()
        manifest = {"schema_version": 1, "status": "complete", "media": {"sha256": "a" * 64}, "samples": []}
        corrections = []
        source_texts = ["", "Wait here.", "Do not move."]
        for index, source_text in enumerate(source_texts):
            sample_id = f"sample_{index + 1:03d}"
            frame_file = f"{sample_id}.ppm"
            (session / frame_file).write_bytes(frame)
            raw_text = "Synthetic false positive" if index == 0 else "Wait hcre." if index == 1 else source_text
            manifest["samples"].append({"id": sample_id, "frame_file": frame_file, "frame_sha256": frame_sha,
                "roi": {"x": 230, "y": 993, "width": 1460, "height": 77}, "requested_seek_seconds": index * 5,
                "ocr": {"status": "ok", "profile": "synthetic", "raw_text": raw_text}})
            corrections.append({"sample_id": sample_id, "frame_sha256": frame_sha,
                "raw_ocr_sha256": hashlib.sha256(raw_text.encode()).hexdigest(), "source_text": source_text,
                "provenance": "Synthetic assistant image review; not user-confirmed. " * 15})
        manifest_path = session / "manifest.json"
        manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
        corrections_map = {c["sample_id"]: {"source_text": c["source_text"], "provenance": review.normalized(c["provenance"], 1024)} for c in corrections}
        prepared = review.ReviewSession(manifest, corrections=corrections_map)
        prepared.navigate(1)
        request = prepared.confirm()
        bundle = {"schema_version": 1, "manifest_sha256": review.digest(manifest), "corrections": corrections,
                  "translations": [{"binding": request["binding"], "translation_text": "Burada bekle.",
                                    "provenance": "Synthetic prepared Turkish"}]}
        bundle_path = session / "prepared.json"
        bundle_path.write_text(json.dumps(bundle, ensure_ascii=False), encoding="utf-8")

        original_tk = tk.Tk
        original_error = messagebox.showerror
        original_save = filedialog.asksaveasfilename
        original_open = filedialog.askopenfilename
        owned_windows = []
        scenario = {"changed_frame": False}
        expected_errors = []

        def unexpected_dialog(*_args, **_kwargs):
            raise AssertionError("Unexpected application dialog")

        def descendants(parent):
            result = []
            for child in parent.winfo_children():
                result.append(child)
                result.extend(descendants(child))
            return result

        def settle(window):
            import time
            deadline = time.monotonic() + 3
            stable_since = None
            previous = None
            while time.monotonic() < deadline:
                window.update()
                widgets = window._review_widgets
                geometry = tuple((widgets[name].winfo_width(), widgets[name].winfo_height())
                                 for name in ("image", "roi"))
                if geometry != previous or window._review_resize_pending():
                    stable_since = None
                elif stable_since is None:
                    stable_since = time.monotonic()
                elif time.monotonic() - stable_since >= 0.1:
                    return
                previous = geometry
                time.sleep(0.01)
            raise AssertionError("Application resize did not settle before the bounded deadline")

        def contents(widget):
            return widget.get("1.0", "end-1c")

        def in_bounds(window, widget):
            x = widget.winfo_rootx() - window.winfo_rootx()
            y = widget.winfo_rooty() - window.winfo_rooty()
            return widget.winfo_ismapped() and x >= 0 and y >= 0 and x + widget.winfo_width() <= window.winfo_width() and y + widget.winfo_height() <= window.winfo_height()

        def drive(window):
            try:
                settle(window)
                w = window._review_widgets
                source, target, raw = (w[k] for k in ("source", "target", "raw"))
                check(window.title() == "Altyaz\u0131 \u00f6rnek inceleme \u2014 g\u00fcncel g\u00f6r\u00fcn\u00fcm", "UTF-8 Turkish title preserved")
                check(w["primary"].cget("text") == "Metni onayla ve T\u00fcrk\u00e7eyi g\u00f6ster", "UTF-8 primary action preserved")
                check(contents(source) == "Wait here.", "lands on first nonempty reviewed source")
                check(contents(raw) == "Wait hcre.", "immutable raw OCR distinct from reviewed English")
                check(str(raw.cget("state")) == "disabled", "raw OCR is immutable")
                check(window._review_state.confirmed_request is None and contents(target) == "", "initial seed never confirms or displays translation")
                check(not w["details"].winfo_ismapped() and not raw.winfo_ismapped(), "advanced controls and raw OCR collapsed initially")
                w["primary"].invoke()
                check(contents(target) == "Burada bekle.", "single explicit action confirms and displays exact prepared Turkish")
                check(str(target.cget("state")) == "disabled", "Turkish is read-only")
                source.delete("1.0", "end")
                source.insert("1.0", "Unprepared change.")
                settle(window)
                check(window._review_state.confirmed_request is None and contents(target) == "", "source edit clears confirmation and Turkish")
                w["primary"].invoke()
                check(contents(target) == "" and "\u00e7eviri yok" in w["status"].get(), "exact mismatch clearly unavailable")
                w["following"].invoke()
                settle(window)
                check(contents(source) == "Do not move." and contents(target) == "" and window._review_state.confirmed_request is None, "navigation clears confirmation and translation")
                w["previous"].invoke()
                settle(window)
                check(contents(source) == "Unprepared change.", "back navigation retains local edit")
                w["details_toggle"].invoke()
                settle(window)
                check(raw.winfo_ismapped() and w["restart"].winfo_ismapped(), "details explicitly reveal raw OCR and recovery")
                w["restart"].invoke()
                settle(window)
                check(contents(source) == "Wait here." and window._review_state.scene_id == "scene_1", "restart restores initial source and scene")
                check(window._review_state.confirmed_request is None and contents(target) == "", "restart requires fresh explicit confirmation")
                w["primary"].invoke()
                check(contents(target) == "Burada bekle.", "restart recovers original prepared binding")
                w["details_toggle"].invoke()
                settle(window)
                w["previous"].invoke()
                settle(window)
                check(contents(source) == "" and contents(raw) == "Synthetic false positive", "blank observation remains navigable without hiding raw OCR")
                check(str(w["primary"].cget("state")) == "disabled" and contents(target) == "", "blank source disables primary and clears Turkish")
                w["following"].invoke()
                settle(window)
                check(window._review_state.confirmed_request is None, "return to prepared sample still unconfirmed")
                dimensions = []
                for width, height in ((1180, 784), (900, 740), (761, 700), (760, 560), (1180, 784)):
                    window.geometry(f"{width}x{height}")
                    settle(window)
                    image, roi = w["image"], w["roi"]
                    frame_width, frame_height = image.image.width(), image.image.height()
                    dimensions.append((frame_width, frame_height))
                    check(frame_width <= image.winfo_width() and frame_height <= image.winfo_height(), f"preview aspect fits current canvas ({frame_width}x{frame_height}; canvas={image.winfo_width()}x{image.winfo_height()})")
                    check(roi.image.width() <= roi.winfo_width() and roi.image.height() <= roi.winfo_height(), "subtitle strip fits current canvas")
                    check(abs(frame_width / frame_height - 16 / 9) < 0.02, "full-frame aspect retained")
                    check(image.image.get(0, 0) == (255, 0, 0) and
                          image.image.get(frame_width // 2, frame_height // 2) == (0, 255, 0) and
                          image.image.get(frame_width - 1, frame_height - 1) == (255, 255, 255),
                          "sharp fixture source regions and edges retained during resize")
                    check(roi.image.width() >= min(width - 60, 1200), "subtitle strip uses readable available width")
                    if width == 1180:
                        check(frame_width >= 640 and frame_height >= 360, "large full-frame preview at 1180x784")
                    if width == 900:
                        check(frame_width >= 480 and frame_height >= 270, "usable full-frame preview at 900x740")
                    for name in ("source", "target", "primary", "previous", "following", "details_toggle"):
                        check(in_bounds(window, w[name]), "main review control stays inside client area")
                    geometry_evidence.append(f"client={window.winfo_width()}x{window.winfo_height()}, frame={frame_width}x{frame_height}, roi={roi.image.width()}x{roi.image.height()}")
                check(dimensions[0] == dimensions[-1] and dimensions[0] != dimensions[1], "preview resizes and returns deterministically")
                for width, height in ((900, 740), (760, 560)):
                    window.geometry(f"{width}x{height}")
                    w["details_toggle"].invoke()
                    settle(window)
                    for widget in descendants(window):
                        if isinstance(widget, ttk.Button) and widget.winfo_ismapped():
                            check(in_bounds(window, widget), "expanded detail action stays inside client area")
                    check(in_bounds(window, source) and in_bounds(window, target), "expanded details preserve review editors")
                    w["details_toggle"].invoke()
                    settle(window)
                w["image"].event_generate("<Configure>")
                check(window._review_resize_pending(), "resize is pending before owned-window teardown")
            except Exception as exc:
                failures.append(f"{type(exc).__name__}: {exc}")
            finally:
                window.destroy()
                check(not window._review_resize_pending(), "owned-window teardown cancels pending resize")

        def test_tk(*args, **kwargs):
            window = original_tk(*args, **kwargs)
            owned_windows.append(window)
            window.report_callback_exception = lambda kind, _value, _traceback: failures.append(
                f"Unexpected Tk callback exception: {kind.__name__}")
            callback = drive_deepl if scenario.get("deepl") else drive_model if scenario.get("model") else drive_changed_frame if scenario["changed_frame"] else drive
            window.after_idle(lambda: window.after(100, lambda: callback(window)))
            return window

        class FakeSupervisor:
            fingerprint = "f" * 64
            provider_kind = "gemini"
            context_capable = True
            def __init__(self, _config):
                self.results, self.requests, self.cancellations = [], [], 0
                self.closed = False
                if scenario.get("deepl"):
                    self.provider_kind = "deepl"
            def start(self, request):
                self.requests.append(request)
                return True
            def prepare_request(self, request):
                if getattr(self, "preflight_error", False):
                    raise ValueError("Synthetic private diagnostic must stay hidden")
                if len(request["source_text"].encode("utf-8")) > 3072:
                    # Exercise the real bounded prompt builder without importing
                    # an external provider or making a network request.
                    sys.path.insert(0, str(ROOT / "tools"))
                    from context_translation_worker import prepare_request, fingerprint
                    config = {"provider_kind": "ollama", "model": "qwen3:4b",
                              "endpoint": "synthetic-unused", "model_digest": "sha256:" + "a" * 64}
                    value = dict(request, provider_fingerprint=fingerprint(config))
                    value.pop("binding")
                    value["binding"] = review.digest(value)
                    return prepare_request(config, value)
                request = dict(request)
                sent = [row["source_text"] for row in request["context"]]
                request.update(sent_context=sent, sent_context_count=len(sent), sent_context_sha256=review.digest(sent))
                request["request_fingerprint"] = review.digest({key: request[key] for key in
                    ("binding", "provider_fingerprint", "sent_context_sha256", "sent_context_count")})
                return request
            def poll(self):
                return self.results.pop(0) if self.results else None
            def cancel(self):
                self.cancellations += 1
            def close(self):
                self.closed = True
                self.cancel()
            def finish(self, request, text="Synthetic model output", status="ok", attempts=1):
                completion = {key: request[key] for key in ("binding", "provider_fingerprint", "sent_context_count", "sent_context_sha256", "request_fingerprint")}
                completion.update(context_used=status == "ok" and bool(request["sent_context_count"]), provider_kind=self.provider_kind,
                                  status=status, translation_text=text, elapsed_ms=42, attempt_count=attempts)
                if self.provider_kind == "deepl":
                    completion["model_type_used"] = "quality_optimized"
                self.results.append(completion)

        def drive_deepl(window):
            import time
            def complete():
                deadline = time.monotonic() + 3
                while fake.results and time.monotonic() < deadline:
                    window.update()
                    time.sleep(.01)
                check(not fake.results, "DeepL fake completion handled by actual poll callback")
            try:
                w = window._review_widgets
                controller = window._review_controller
                fake = controller.supervisor
                check("DeepL API" in window.title() and not fake.requests, "DeepL label with no implicit startup request")
                w["primary"].invoke()
                first = fake.requests[-1]
                fake.finish(first, "DeepL synthetic Turkish")
                complete()
                check("DeepL API" in w["status"].get() and "quality_optimized" in w["status"].get()
                      and "42 ms" in w["status"].get(), "DeepL actual model type and elapsed shown")
                w["following"].invoke()
                check(len(fake.requests) == 1, "DeepL navigation requires fresh explicit confirmation")
                w["primary"].invoke()
                second = fake.requests[-1]
                check(second["sent_context_count"] == 1, "DeepL only prior confirmed source enters sent context")
                fake.finish(second, "Private quota diagnostic", status="quota_exhausted")
                complete()
                check(controller.active is None and not w["target"].get("1.0", "end-1c")
                      and "kotası" in w["status"].get() and "Private" not in w["status"].get(), "DeepL quota clears old target and safely releases request")
                w["previous"].invoke()
                w["primary"].invoke()
                third = fake.requests[-1]
                check(len(fake.requests) == 3, "DeepL next explicit source works after failure without automatic retry")
                w["source"].insert("end", " Edited.")
                window.update()
                fake.finish(third, "Stale DeepL text")
                complete()
                check(not w["target"].get("1.0", "end-1c") and controller.active is None,
                      "DeepL edited-source cancellation rejects late completion")
            except Exception as exc:
                failures.append(f"{type(exc).__name__}: {exc}")
            finally:
                window.destroy()
                check(fake.closed, "DeepL window close tears down owned provider")

        def drive_model(window):
            import copy
            import time
            def wait_for(predicate):
                deadline = time.monotonic() + 3
                while not predicate() and time.monotonic() < deadline:
                    window.update()
                    time.sleep(0.01)
                check(predicate(), "bounded model/growth callback polling")
            try:
                w = window._review_widgets
                controller = window._review_controller
                fake = controller.supervisor
                check(not fake.requests, "arrivals never invoke provider automatically")
                w["source"].delete("1.0", "end")
                w["source"].insert("1.0", "An arbitrary synthetic source, with 7 maps.")
                window.update()
                w["primary"].invoke()
                check(len(fake.requests) == 1, "actual confirmation callback launches provider")
                old = fake.requests[-1]
                w["primary"].invoke()
                check(len(fake.requests) == 1, "second active model launch rejected")
                w["source"].insert("end", " Changed.")
                window.update()
                check(fake.cancellations > 0 and not controller.active, "edit cancels owned provider through callback")
                fake.finish(old, "Stale model text")
                wait_for(lambda: not fake.results)
                check(not w["target"].get("1.0", "end-1c"), "late edited-source completion stays hidden")
                w["primary"].invoke()
                current = fake.requests[-1]
                selected = window._review_state.sample["id"]
                edited = w["source"].get("1.0", "end-1c")
                for i in range(3, 20):
                    row = copy.deepcopy(manifest["samples"][1])
                    row["id"] = f"arrival_{i}"
                    # Independent observation identities can share an immutable fixture frame.
                    row["ocr"]["raw_text"] = "" if i % 2 else "Provisional"
                    row["ocr"]["status"] = "timeout" if i % 2 else "success"
                    manifest["samples"].append(row)
                manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
                wait_for(lambda: len(window._review_state.received) == 20)
                check(window._review_state.sample["id"] == selected and w["source"].get("1.0", "end-1c") == edited,
                      "growing data preserves selected frame and arbitrary editor")
                check(len(window._review_state.sources) == 13 and window._review_state.evicted == 7,
                      "actual growing callback bounds twelve pending and reports eviction")
                check(len(fake.requests) == 2, "new blank/error observations remain untranslated")
                fake.finish(current)
                wait_for(lambda: bool(w["target"].get("1.0", "end-1c")))
                check(w["target"].get("1.0", "end-1c") == "Synthetic model output", "current model completion reaches real target widget")
                check("Gemini API" in w["status"].get() and "42 ms" in w["status"].get(), "actual context capability and provider latency labels")
                w["primary"].invoke()
                fake.finish(fake.requests[-1])
                wait_for(lambda: not fake.results)
                w["primary"].invoke()
                fourth = fake.requests[-1]
                check(len(fake.requests) == 4, "fourth explicit request reached fake provider")
                fake.finish(fourth, "Private failure diagnostic", status="provider_unavailable", attempts=2)
                wait_for(lambda: not fake.results)
                check(controller.active is None and not w["target"].get("1.0", "end-1c"), "failed fourth request clears Turkish and releases controller")
                check("Gemini API" in w["status"].get() and "Gezinmeye devam" in w["status"].get()
                      and "Private failure" not in w["status"].get(), "failed fourth request shows sanitized Gemini recovery guidance")
                old_selection = window._review_state.index
                w["following"].invoke()
                check(window._review_state.index != old_selection, "navigation remains usable after fourth failure")
                w["source"].delete("1.0", "end")
                w["source"].insert("1.0", "A fresh fifth source.")
                window.update()
                w["primary"].invoke()
                fifth = fake.requests[-1]
                check(len(fake.requests) == 5 and controller.active["binding"] == fifth["binding"], "fifth fresh confirmation launches after failure")
                fake.finish(fourth, "Stale retry completion", attempts=2)
                wait_for(lambda: not fake.results)
                check(controller.active["binding"] == fifth["binding"] and not w["target"].get("1.0", "end-1c"), "old retry completion cannot replace active fifth request")
                fake.finish(fifth, attempts=2)
                wait_for(lambda: not fake.results)
                check("ikinci denemede" in w["status"].get() and "42 ms" in w["status"].get(), "successful retry reports recovery and full duration")
                oversized = "Synthetic oversized source. " * 200
                w["source"].delete("1.0", "end")
                w["source"].insert("1.0", oversized)
                window.update()
                before_rejection = len(fake.requests)
                w["primary"].invoke()
                window.update()
                check(w["source"].get("1.0", "end-1c") == oversized, "oversized prompt preserves exact source editor")
                check(len(fake.requests) == before_rejection and controller.active is None, "source-only prompt overflow never starts provider")
                check(window._review_state.confirmed_request is None and not w["target"].get("1.0", "end-1c"), "prompt rejection revokes confirmation and clears Turkish without fallback")
                check("uzunluk sınırını" in w["status"].get() and oversized not in w["status"].get(), "prompt rejection shows sanitized visible guidance")
                w["source"].delete("1.0", "end")
                w["source"].insert("1.0", "Shorter reviewed source.")
                window.update()
                fake.preflight_error = True
                w["primary"].invoke()
                window.update()
                check(len(fake.requests) == before_rejection and controller.active is None
                      and window._review_state.confirmed_request is None, "other preflight rejection remains inactive and unconfirmed")
                check("hazırlanamadı" in w["status"].get() and "private diagnostic" not in w["status"].get(), "other preflight errors use generic sanitized guidance")
                fake.preflight_error = False
                w["primary"].invoke()
                old = fake.requests[-1]
                w["following"].invoke()
                fake.finish(old, "Stale navigation text")
                wait_for(lambda: not fake.results)
                check(not w["target"].get("1.0", "end-1c"), "navigation rejects late provider completion")
                w["restart"].invoke()
                check(window._review_controller.state is window._review_state, "restart replaces controller session identity")
                w["primary"].invoke()
                request = fake.requests[-1]
                fake.finish(request, "Changed-frame result")
                selected_path = session / window._review_state.sample["frame_file"]
                selected_path.write_bytes(b"synthetic changed while model active")
                def destroyed():
                    try:
                        return not window.winfo_exists()
                    except tk.TclError:
                        return True
                wait_for(destroyed)
                check(not window._review_state.turkish, "changed pixels reject pending model result before display")
            except Exception as exc:
                failures.append(f"{type(exc).__name__}: {exc}")
            finally:
                fake = window._review_controller.supervisor
                try:
                    window.destroy()
                except tk.TclError:
                    pass
                check(fake.closed, "window close tears down owned provider")

        def drive_changed_frame(window):
            try:
                settle(window)
                w = window._review_widgets
                target_file = "sample_002.ppm" if scenario.get("current_frame") else "sample_003.ppm"
                (session / target_file).write_bytes(b"synthetic changed frame")
                w["primary" if scenario.get("current_frame") else "following"].invoke()
                try:
                    destroyed = not window.winfo_exists()
                except tk.TclError:
                    destroyed = True
                check(destroyed and len(expected_errors) == (2 if scenario.get("current_frame") else 1), "changed frame fails closed before actionable confirmation")
            except Exception as exc:
                failures.append(f"{type(exc).__name__}: {exc}")
            finally:
                try:
                    window.destroy()
                except tk.TclError:
                    pass

        tk.Tk = test_tk
        messagebox.showerror = unexpected_dialog
        filedialog.asksaveasfilename = unexpected_dialog
        filedialog.askopenfilename = unexpected_dialog
        try:
            review.run_panel(manifest_path, bundle_path)
            scenario["changed_frame"] = True
            messagebox.showerror = lambda *_args, **_kwargs: expected_errors.append("changed frame")
            review.run_panel(manifest_path, bundle_path)
            (session / "sample_003.ppm").write_bytes(frame)
            scenario["current_frame"] = True
            review.run_panel(manifest_path, bundle_path)
            (session / "sample_002.ppm").write_bytes(frame)
            scenario["model"] = True
            manifest["sampling"] = {"mode": "continuous", "count": 30, "seconds": 30, "sample_ms": 1000}
            manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
            review.run_panel(manifest_path, provider_config=session / "fake-config.json", follow=True,
                             supervisor_factory=FakeSupervisor)
            scenario["deepl"] = True
            manifest["samples"] = manifest["samples"][:3]
            manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
            for row in manifest["samples"]:
                (session / row["frame_file"]).write_bytes(frame)
            review.run_panel(manifest_path, provider_config=session / "fake-deepl-config.json", follow=True,
                             supervisor_factory=FakeSupervisor)
        finally:
            for window in owned_windows:
                try:
                    window.destroy()
                except tk.TclError:
                    pass
            tk.Tk = original_tk
            messagebox.showerror = original_error
            filedialog.asksaveasfilename = original_save
            filedialog.askopenfilename = original_open
        if failures:
            raise AssertionError("; ".join(failures))
    print(f"Synthetic app-owned Tk integration PASS ({len(checks)} assertions; {'; '.join(geometry_evidence)}); no desktop automation/capture or real media.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", action="store_true", help="Explicitly open and exercise this test's own synthetic Tk window")
    parser.add_argument("--worker", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.worker:
        worker()
        return 0
    if not args.run:
        parser.error("Explicit --run is required; this is not an ordinary headless/CTest check.")
    try:
        result = subprocess.run([sys.executable, str(Path(__file__).resolve()), "--worker"],
                                capture_output=True, text=True, timeout=30, check=False)
    except subprocess.TimeoutExpired:
        print("Synthetic Tk integration timed out; its own test process was terminated.", file=sys.stderr)
        return 2
    print(result.stdout, end="")
    if result.returncode:
        print(result.stderr, end="", file=sys.stderr)
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
