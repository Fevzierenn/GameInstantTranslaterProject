"""Controlled non-ML containment and fake-stage tests; never open OCR corpora."""

import ctypes as c
import copy
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import ocr_candidate_supervisor as supervisor


def fixture_command(name, *arguments):
    return [sys.executable, str(Path(__file__).resolve()), "fixture", name, *map(str, arguments)]


def fixture(name, arguments):
    if name == "members":
        k = supervisor.api()
        buffer = c.create_string_buffer(8 + 16 * c.sizeof(c.c_size_t))
        assert k.QueryInformationJobObject(None, 3, buffer, len(buffer), None)
        count = w.DWORD.from_buffer(buffer, 4).value
        pids = list((c.c_size_t * count).from_buffer(buffer, 8))
        k.OpenProcess.argtypes, k.OpenProcess.restype = [w.DWORD, w.BOOL, w.DWORD], w.HANDLE
        k.QueryFullProcessImageNameW.argtypes = [w.HANDLE, w.DWORD, w.LPWSTR, c.POINTER(w.DWORD)]
        images = []
        for pid in pids:
            handle = k.OpenProcess(0x1000, False, pid)
            if handle:
                size, name = w.DWORD(32768), c.create_unicode_buffer(32768)
                if k.QueryFullProcessImageNameW(handle, 0, name, c.byref(size)):
                    images.append(Path(name.value).name)
                k.CloseHandle(handle)
        print(json.dumps({"pid": os.getpid(), "ppid": os.getppid(), "pids": pids, "images": images}))
    elif name == "startup":
        k = c.WinDLL("kernel32", use_last_error=True)
        k.GetCurrentProcess.restype = w.HANDLE
        k.IsProcessInJob.argtypes = [w.HANDLE, w.HANDLE, c.POINTER(w.BOOL)]
        member = w.BOOL()
        assert k.IsProcessInJob(k.GetCurrentProcess(), None, c.byref(member))
        print(json.dumps({"assigned_before_startup": bool(member.value)}))
    elif name == "marker_sleep":
        marker = Path(arguments[0])
        temporary = marker.with_suffix(".tmp")
        temporary.write_text(str(os.getpid()), encoding="ascii")
        temporary.replace(marker)
        time.sleep(10)
    elif name == "sleep":
        time.sleep(10)
    elif name == "descendant":
        subprocess.Popen(fixture_command("marker_sleep", arguments[0]), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x8)
        time.sleep(10)
    elif name == "worker_failure":
        subprocess.Popen(fixture_command("marker_sleep", arguments[0]), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x8)
        until = time.monotonic() + 2
        while not Path(arguments[0]).exists() and time.monotonic() < until:
            time.sleep(.005)
        sys.exit(17)
    elif name == "third":
        child = subprocess.Popen(fixture_command("sleep"), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x8)
        try:
            other = subprocess.Popen(fixture_command("marker_sleep", arguments[0]), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x8)
            other.wait()
        finally:
            child.kill(); child.wait()
        time.sleep(.2)
    elif name == "sequential":
        for _ in range(3):
            child = subprocess.Popen([sys.executable, "-c", "pass"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x8)
            assert child.wait() == 0
        print('{"sequential_children":3}')
    elif name == "allocation":
        k = c.WinDLL("kernel32", use_last_error=True)
        k.VirtualAlloc.argtypes = [c.c_void_p, c.c_size_t, w.DWORD, w.DWORD]
        k.VirtualAlloc.restype = c.c_void_p
        allocation = k.VirtualAlloc(None, 280 * 1024 * 1024, 0x3000, 4)
        Path(arguments[0]).write_text("accepted" if allocation else "denied", encoding="ascii")
        time.sleep(10)
    elif name == "aggregate":
        k = c.WinDLL("kernel32", use_last_error=True)
        k.VirtualAlloc.argtypes = [c.c_void_p, c.c_size_t, w.DWORD, w.DWORD]
        k.VirtualAlloc.restype = c.c_void_p
        assert k.VirtualAlloc(None, 280 * 1024 * 1024, 0x3000, 4)
        child = subprocess.Popen(fixture_command("allocation", arguments[0]), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x8)
        child.wait()
    elif name == "output":
        size = int(arguments[0]) if arguments else supervisor.RESULT_BYTES + 1
        sys.stdout.buffer.write(b"x" * size)
        sys.stdout.flush()
        if size > supervisor.RESULT_BYTES:
            time.sleep(10)
    elif name == "handle":
        k = c.WinDLL("kernel32", use_last_error=True)
        k.SetEvent.argtypes, k.SetEvent.restype = [w.HANDLE], w.BOOL
        # A child may reuse the same integer for a different handle. Only the
        # parent-owned event's state can prove that this exact object leaked.
        print(json.dumps({"set_succeeded": bool(k.SetEvent(w.HANDLE(int(arguments[0]))))}))
    elif name == "shared_deadline":
        import ocr_candidate_backend as candidate
        deadline = float(arguments[0])
        for _ in range(5):
            candidate.detached_child([sys.executable, "-c", "import time;time.sleep(.3)"], deadline)
    elif name == "detached_sequential":
        import ocr_candidate_backend as candidate
        deadline = time.monotonic() + 5
        for _ in range(3):
            candidate.detached_child([sys.executable, "-I", "-S", "-c", "import time;time.sleep(.1)"], deadline)
        directory, _ = candidate.q.pinned_engine()
        candidate.detached_child([str(directory / "tesseract.exe"), "--version"], deadline)
        print('{"sequential_children":4}')
    elif name == "bridge_checks":
        import ocr_candidate_backend as candidate
        import ocr_candidate_bootstrap as isolated
        import _winapi
        from unittest.mock import patch
        directory, _ = candidate.q.pinned_engine()
        command = [str(directory / "tesseract.exe"), "--version"]
        policy = isolated.SpawnPolicy(command[0], directory / "tessdata", candidate.SUPPLY, "diagnostic")
        sys.addaudithook(policy.audit)
        denied = 0
        for invalid in ([str(directory / "wrong.exe"), "--version"], [command[0], "unexpected"]):
            try:
                policy.begin(invalid)
            except RuntimeError:
                denied += 1
        for kind in ("flags", "args", "direct", "thread", "replay"):
            policy.begin(command)
            try:
                if kind == "thread":
                    failures = []
                    def attempt():
                        try:
                            subprocess.Popen(command, executable=command[0], creationflags=8,
                                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                        except OSError:
                            failures.append(True)
                    thread = threading.Thread(target=attempt)
                    thread.start(); thread.join()
                    assert failures == [True]
                    denied += 1
                elif kind == "direct":
                    try:
                        _winapi.CreateProcess(command[0], subprocess.list2cmdline(command), None, None,
                                              False, 8, None, None, subprocess.STARTUPINFO())
                    except OSError:
                        denied += 1
                else:
                    if kind == "replay":
                        child = subprocess.Popen(command, executable=command[0], creationflags=8,
                                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                        assert child.wait() == 0
                    try:
                        subprocess.Popen(command if kind != "args" else [command[0], "unexpected"],
                                         executable=command[0], creationflags=0 if kind == "flags" else 8,
                                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                    except OSError:
                        denied += 1
            finally:
                policy.end()
        candidate.begin_child, candidate.end_child = policy.begin, policy.end
        policy.begin(command)
        try:
            try:
                policy.begin(command)
            except RuntimeError:
                actual_reentrant_denied = True
            else:
                raise AssertionError("actual_reentrant_lease_accepted")
        finally:
            policy.end()
        with patch.object(_winapi, "CreateProcess", side_effect=OSError("fixture_native_launch_failure")):
            try:
                candidate.detached_child(command, time.monotonic() + 5)
            except OSError:
                pass
            else:
                raise AssertionError("native_failure_not_injected")
        assert policy.allowed is None and policy.owner_thread is None and not policy.popen_armed
        assert not policy.native_consumed
        candidate.detached_child(command, time.monotonic() + 5)
        print(json.dumps({"denied": denied, "stale_native_grant_cleared": True,
                          "actual_reentrant_denied": actual_reentrant_denied}))
    elif name == "launch_faults":
        import ocr_candidate_backend as candidate
        from unittest.mock import patch
        real_popen, real_event, real_thread = subprocess.Popen, threading.Event, threading.Thread
        real_start, real_join = real_thread.start, real_thread.join
        lease, processes, joined = {"active": False, "ends": 0}, [], []
        def begin(_command):
            assert not lease["active"]
            lease["active"] = True
        def end():
            lease["active"] = False
            lease["ends"] += 1
        candidate.begin_child, candidate.end_child = begin, end
        cases = ("event", "thread_first", "thread_second", "start_first", "start_second",
                 "start_then_raise", "cleanup_join", "cleanup_wait", "launch")
        for kind in cases:
            constructors, starts = [0], [0]
            def launch(*args, **kwargs):
                if kind == "launch":
                    raise OSError("fixture_launch_failure")
                process = real_popen(*args, **kwargs)
                processes.append(process)
                if kind != "cleanup_wait":
                    return process
                class ReapedWaitFailure:
                    def __getattr__(self, name):
                        return getattr(process, name)
                    def wait(self, *args, **kwargs):
                        value = process.wait(*args, **kwargs)
                        if not args and not kwargs:
                            raise RuntimeError("fixture_reaped_wait_failure")
                        return value
                return ReapedWaitFailure()
            def construct(*args, **kwargs):
                constructors[0] += 1
                if (kind == "thread_first" and constructors[0] == 1
                        or kind == "thread_second" and constructors[0] == 2):
                    raise MemoryError("fixture_thread_allocation_failure")
                return real_thread(*args, **kwargs)
            def start(reader):
                starts[0] += 1
                if (kind in ("start_first", "cleanup_wait") and starts[0] == 1
                        or kind in ("start_second", "cleanup_join") and starts[0] == 2):
                    raise RuntimeError("fixture_thread_start_failure")
                real_start(reader)
                if kind == "start_then_raise" and starts[0] == 1:
                    raise RuntimeError("fixture_after_start_failure")
            def join(reader, *args, **kwargs):
                assert reader.ident is not None
                joined.append(reader)
                real_join(reader, *args, **kwargs)
                if kind == "cleanup_join":
                    raise RuntimeError("fixture_cleanup_join_failure")
            def event():
                raise MemoryError("fixture_event_allocation_failure")
            with patch.object(candidate.subprocess, "Popen", side_effect=launch), \
                    patch.object(threading, "Thread", side_effect=construct), \
                    patch.object(real_thread, "start", start), patch.object(real_thread, "join", join):
                if kind == "event":
                    with patch.object(threading, "Event", side_effect=event):
                        try:
                            candidate.detached_child([sys.executable, "-I", "-S", "-c", "import time;time.sleep(10)"], time.monotonic() + 5)
                        except MemoryError:
                            pass
                        else:
                            raise AssertionError("event_failure_not_injected")
                else:
                    try:
                        candidate.detached_child([sys.executable, "-I", "-S", "-c", "import time;time.sleep(10)"], time.monotonic() + 5)
                    except (MemoryError, RuntimeError, OSError):
                        pass
                    else:
                        raise AssertionError("setup_failure_not_injected")
            assert not lease["active"]
            assert all(process.poll() is not None and process.stdout.closed and process.stderr.closed for process in processes)
            assert all(not reader.is_alive() for reader in joined)
            begin([])
            try:
                try:
                    begin([])
                except AssertionError:
                    pass
                else:
                    raise AssertionError("reentrant_lease_accepted")
            finally:
                end()
        candidate.detached_child([sys.executable, "-I", "-S", "-c", "pass"], time.monotonic() + 5)
        assert not lease["active"]
        print(json.dumps({"fault_cases": len(cases), "all_reaped": True, "lease_reusable": True}))
    elif name == "harness":
        supervisor.run_contained(fixture_command("descendant", arguments[0]))


if __name__ == "__main__" and len(sys.argv) > 1 and sys.argv[1] == "fixture":
    fixture(sys.argv[2], sys.argv[3:])
    sys.exit(0)


# Child fixtures avoid the test runner's imports and have no ML dependencies.
import unittest
from unittest.mock import patch
import ocr_candidate_backend as backend
import ocr_candidate_bootstrap as bootstrap


class FakeImage:
    shape = (20, 100)


class StageTests(unittest.TestCase):
    def test_frozen_thread_environment_enforces_openmp_limit_and_rejects_changes(self):
        with patch.dict(os.environ, {"OMP_THREAD_LIMIT": "99", "OMP_NUM_THREADS": "88"}):
            backend.configure_thread_environment({"thread_environment": dict(backend.THREAD_ENVIRONMENT)})
            self.assertEqual(os.environ["OMP_THREAD_LIMIT"], "2")
            self.assertTrue(all(os.environ[key] == "2" for key in backend.THREAD_ENVIRONMENT))
            changed = dict(backend.THREAD_ENVIRONMENT, OMP_THREAD_LIMIT="4")
            with self.assertRaises(backend.q.QualityError):
                backend.configure_thread_environment({"thread_environment": changed})
            self.assertEqual(os.environ["OMP_THREAD_LIMIT"], "2")

    def host_inventory(self):
        path = backend.SUPPLY / "locks/host-native-inventory-20261031-v3.json"
        if not path.exists():
            self.skipTest("Opt-in reviewed host inventory is not present")
        return json.loads(path.read_text(encoding="utf-8-sig"))

    def test_exact_finite_host_set_is_accepted(self):
        records = bootstrap.checked_host_records(self.host_inventory())
        self.assertEqual({Path(record["path"]).name for record in records},
                         {"MpOAV.dll", "com_antivirus.dll", "product_info.dll"})
        self.assertEqual({record["trust_category"] for record in records},
                         {"existing_windows_defender", "existing_third_party_kaspersky"})

    def test_changed_host_bytes_fail_closed(self):
        host = self.host_inventory()
        host["files"][0]["sha256"] = "0" * 64
        with self.assertRaises(bootstrap.OriginFailure) as context:
            bootstrap.checked_host_records(host)
        self.assertEqual(context.exception.code, 71)

    def test_duplicate_host_record_is_rejected(self):
        host = self.host_inventory()
        host["files"][1] = copy.deepcopy(host["files"][0])
        with self.assertRaises(bootstrap.OriginFailure):
            bootstrap.checked_host_records(host)

    def test_fourth_host_record_is_rejected(self):
        host = self.host_inventory()
        host["files"].append(copy.deepcopy(host["files"][0]))
        with self.assertRaises(bootstrap.OriginFailure):
            bootstrap.checked_host_records(host)

    def test_unknown_host_record_is_rejected(self):
        host = self.host_inventory()
        host["files"][1]["path"] = str(ROOT / "build/unknown.dll")
        with self.assertRaises(bootstrap.OriginFailure):
            bootstrap.checked_host_records(host)

    def test_invalid_host_signature_record_is_rejected(self):
        host = self.host_inventory()
        host["files"][1]["signature_status"] = "NotSigned"
        with self.assertRaises(bootstrap.OriginFailure):
            bootstrap.checked_host_records(host)

    def test_loaded_host_same_basename_at_changed_path_is_rejected(self):
        record = self.host_inventory()["files"][0]
        approved = str(Path(record["path"]).resolve()).replace("\\", "/")
        with self.assertRaises(bootstrap.OriginFailure) as context:
            bootstrap.verified_file(ROOT / "build" / Path(record["path"]).name, {approved: record["sha256"]})
        self.assertEqual(context.exception.code, 10)

    def test_live_host_product_version_description_or_signer_mismatch_is_rejected(self):
        host = self.host_inventory()
        record = host["files"][0]
        expected = {"status": "Valid", "subject": record["signer_subject"], "issuer": record["signer_issuer"],
                    "type": record["signature_type"], "company": record["company"], "product": record["product"],
                    "description": record["description"], "thumbprint": record["signer_thumbprint"],
                    "version": record["file_version"]}
        with tempfile.TemporaryDirectory(prefix="host-record-test-", dir=ROOT / "build") as temporary:
            path = Path(temporary) / "host.json"
            path.write_text(json.dumps(host), encoding="utf-8")
            for field in ("product", "version", "description", "subject", "issuer", "thumbprint"):
                changed = dict(expected, **{field: expected[field] + "_fixture_mismatch"})
                result = subprocess.CompletedProcess([], 0, backend.base64.b64encode(json.dumps(changed).encode("utf-8")))
                with self.subTest(field=field), patch.object(backend.subprocess, "run", return_value=result):
                    with self.assertRaises(backend.q.QualityError):
                        backend.verify_host_inventory(path, check_signature=True)

    def call(self, polygons=None, scores=None, **changes):
        parameters = dict(index=0, polygons=polygons or [], detector_scores=scores,
                          width=500, height=100, oracle=[FakeImage()],
                          recognize=lambda image: (" raw ", None), crop=lambda polygon: (FakeImage(), {"matrix": []}),
                          tesseract=lambda image, deadline: " control \n", deadline=time.monotonic() + 5)
        parameters.update(changes)
        return backend.assemble(**parameters)

    def test_empty_detector_keeps_oracle_and_absent_scores(self):
        result = self.call()
        self.assertEqual(result["oracle_recognizer"], [" raw "])
        self.assertEqual(result["detected_recognizer"], [])
        self.assertIsNone(result["raw_detector_scores"])

    def test_order_and_scores_keep_geometry_alignment(self):
        polygons = [[[30, 30], [90, 30], [90, 50], [30, 50]], [[20, 5], [80, 5], [80, 25], [20, 25]]]
        result = self.call(polygons, [.2, .8])
        self.assertEqual(result["selected_candidate_indices"], [1, 0])
        self.assertEqual(result["detector_scores"], [.8, .2])
        self.assertEqual(result["detected_boxes"][0], [20, 5, 61, 21])
        self.assertEqual(result["detected_tesseract"], [" control \n", " control \n"])
        self.assertEqual(result["filtered_candidate_count"], 0)

    def test_overflow_candidates_fail_instead_of_truncate(self):
        with self.assertRaises(backend.CandidateFailure) as context:
            self.call([[[1, 1]] * 4] * 17)
        self.assertEqual(context.exception.status, "unsupported")

    def test_width_overflow_is_unsupported(self):
        with self.assertRaises(backend.CandidateFailure):
            backend.normalized_width(1920, 20)
        self.assertEqual(backend.normalized_width(100, 20), 320)

    def test_no_crop_can_refresh_common_deadline(self):
        with self.assertRaises(backend.CandidateFailure) as context:
            self.call(deadline=time.monotonic() - 1)
        self.assertEqual(context.exception.status, "timeout")

    def test_bootstrap_rejects_uninventoried_origin(self):
        with self.assertRaises(RuntimeError):
            bootstrap.verified_file(Path(__file__), {})

    def test_bootstrap_rejects_modified_origin(self):
        path = Path(__file__).resolve()
        with self.assertRaises(RuntimeError):
            bootstrap.verified_file(path, {str(path).replace("\\", "/"): "0" * 64})

    def test_bootstrap_rejects_changed_import_path(self):
        with patch.object(sys, "path", ["unexpected"]):
            with self.assertRaises(RuntimeError):
                bootstrap.verify_hooks([])

    def test_bootstrap_rejects_changed_import_hook(self):
        standard = [bootstrap.importlib.machinery.BuiltinImporter,
                    bootstrap.importlib.machinery.FrozenImporter, bootstrap.importlib.machinery.PathFinder]
        with patch.object(sys, "meta_path", standard), patch.object(sys, "path_hooks", [lambda path: None]):
            with self.assertRaises(RuntimeError):
                bootstrap.verify_hooks(sys.path)

    def test_bootstrap_rejects_site_processing(self):
        standard = [bootstrap.importlib.machinery.BuiltinImporter,
                    bootstrap.importlib.machinery.FrozenImporter, bootstrap.importlib.machinery.PathFinder]
        clean = {name: value for name, value in sys.modules.items()
                 if name not in ("site", "sitecustomize", "usercustomize")}
        with patch.object(sys, "meta_path", standard), patch.dict(sys.modules, clean, clear=True):
            bootstrap.verify_hooks(sys.path)  # A known-clean baseline succeeds.
            with patch.dict(sys.modules, {"sitecustomize": object()}):
                with self.assertRaises(RuntimeError):
                    bootstrap.verify_hooks(sys.path)

    def test_spawn_guard_denies_shell_and_allows_only_explicit_version_phase(self):
        executable = ROOT / "build/ocr-dependencies/tesseract-5.5.3/tesseract.exe"
        policy = bootstrap.SpawnPolicy(executable, executable.parent / "tessdata", backend.SUPPLY, "diagnostic")
        with self.assertRaises(OSError):
            policy.audit("subprocess.Popen", ("cmd.exe", ["cmd.exe", "/c", "ver"], None, None))
        command = [str(executable), "--version"]
        policy.begin(command)
        for event, arguments in (("subprocess.Popen", (command[0], command, None, None)),
                                 ("subprocess.Popen", (command[0], subprocess.list2cmdline(command), None, None)),
                                 ("_winapi.CreateProcess", (command[0], subprocess.list2cmdline(command), None))):
            with self.assertRaises(OSError):
                policy.audit(event, arguments)  # Direct/unverified callers cannot arm a grant.
        with self.assertRaises(OSError):
            policy.audit("subprocess.Popen", (command[0], [command[0], "unexpected"], None, None))
        policy.end()
        with self.assertRaises(OSError):
            policy.audit("subprocess.Popen", (command[0], command, None, None))
        self.assertEqual(policy.blocked, 6)

    def test_preprocessing_source_change_is_rejected(self):
        evidence = backend.SUPPLY / "locks/preprocess-evidence.json"
        if not evidence.exists():
            self.skipTest("Opt-in supplied environment is not present")
        real_hash = backend.q.sha256
        with patch.object(backend.q, "sha256", side_effect=lambda path:
                          "0" * 64 if Path(path).name == "config.yaml" else real_hash(path)):
            with self.assertRaises(backend.q.QualityError):
                backend.verify_preprocess_evidence(evidence)

    def test_invalid_score_not_fabricated(self):
        with self.assertRaises(backend.q.QualityError):
            self.call([[[1, 1], [20, 1], [20, 20], [1, 20]]], [float("nan")])


@unittest.skipUnless(os.name == "nt", "Windows hard containment only")
class ContainmentTests(unittest.TestCase):
    def setUp(self):
        (ROOT / "build").mkdir(exist_ok=True)
        self.temporary = tempfile.TemporaryDirectory(prefix="candidate-bounds-test-", dir=ROOT / "build")
        self.marker = Path(self.temporary.name) / "marker"

    def tearDown(self):
        self.temporary.cleanup()

    def run_fixture(self, name, *arguments, **options):
        result = supervisor.run_contained(fixture_command(name, *arguments), **options)
        self.assertTrue(result["cleanup_verified"])
        return result

    def assert_dead(self, pid):
        k = supervisor.api()
        k.OpenProcess.argtypes, k.OpenProcess.restype = [w.DWORD, w.BOOL, w.DWORD], w.HANDLE
        handle = k.OpenProcess(0x100000, False, pid)
        if handle:
            try:
                self.assertEqual(k.WaitForSingleObject(handle, 1000), 0)
            finally:
                k.CloseHandle(handle)

    def test_assignment_precedes_child_startup(self):
        result = self.run_fixture("startup")
        self.assertEqual(result["status"], "ok")
        self.assertTrue(result["assigned_before_resume"])
        self.assertTrue(json.loads(result["payload"])["assigned_before_startup"])

    def fail_api(self, name, value):
        class FailedApi:
            def __getattr__(self, requested):
                return (lambda *_: value) if requested == name else getattr(kernel, requested)
        kernel = supervisor.api()
        return patch.object(supervisor, "api", return_value=FailedApi())

    def test_failed_assignment_never_executes_worker(self):
        with self.fail_api("AssignProcessToJobObject", False):
            result = self.run_fixture("marker_sleep", self.marker)
        self.assertEqual(result["status"], "unsupported")
        self.assertFalse(result["assigned_before_resume"])
        self.assertFalse(self.marker.exists())

    def test_failed_resume_never_executes_worker(self):
        with self.fail_api("ResumeThread", 0xFFFFFFFF):
            result = self.run_fixture("marker_sleep", self.marker)
        self.assertEqual(result["status"], "unsupported")
        self.assertTrue(result["assigned_before_resume"])
        self.assertFalse(self.marker.exists())

    def test_preexisting_cancel_does_not_resume_worker(self):
        cancel = threading.Event()
        cancel.set()
        result = self.run_fixture("marker_sleep", self.marker, cancel=cancel)
        self.assertEqual(result["status"], "cancelled")
        self.assertFalse(self.marker.exists())

    def test_expired_creation_budget_does_not_resume_worker(self):
        result = self.run_fixture("marker_sleep", self.marker, timeout=.000001)
        self.assertEqual(result["status"], "timeout")
        self.assertFalse(self.marker.exists())

    def test_unresponsive_child_timeout(self):
        self.assertEqual(self.run_fixture("sleep", timeout=.25)["status"], "timeout")

    def test_timeout_kills_descendant(self):
        result = self.run_fixture("descendant", self.marker, timeout=2)
        self.assertEqual(result["status"], "timeout")
        self.assertTrue(self.marker.exists())
        self.assert_dead(int(self.marker.read_text()))

    def test_cancel_kills_descendant(self):
        cancel = threading.Event()
        def cancel_after_startup():
            until = time.monotonic() + 3
            while not self.marker.exists() and time.monotonic() < until:
                time.sleep(.01)
            cancel.set()
        monitor = threading.Thread(target=cancel_after_startup)
        monitor.start()
        try:
            result = self.run_fixture("descendant", self.marker, cancel=cancel)
        finally:
            monitor.join()
        self.assertEqual(result["status"], "cancelled")
        self.assert_dead(int(self.marker.read_text()))

    def test_unexpected_worker_exit_kills_descendant(self):
        result = self.run_fixture("worker_failure", self.marker)
        self.assertEqual(result["status"], "backend_error")
        self.assert_dead(int(self.marker.read_text()))

    def test_third_process_never_executes_marker(self):
        result = self.run_fixture("third", self.marker)
        self.assertEqual(result["status"], "resource_limit")
        self.assertFalse(self.marker.exists())

    def test_sequential_children_are_admitted(self):
        result = self.run_fixture("sequential")
        self.assertEqual(result["status"], "ok")
        self.assertEqual(json.loads(result["payload"])["sequential_children"], 3)

    def test_aggregate_commit_enforced_across_two_processes(self):
        # Each request is below 512MiB; together the two processes exceed it.
        result = self.run_fixture("aggregate", self.marker, timeout=5)
        self.assertEqual(result["status"], "resource_limit")
        # Windows' peak charge counter can include an over-limit allocation
        # attempt before denial. This fixture verifies the event and cleanup;
        # it deliberately does not misreport that counter as <=the limit.
        self.assertGreater(result["peak_job_committed_bytes"], 280 * 1024 * 1024)

    def test_output_overflow_is_bounded_and_reaped(self):
        result = self.run_fixture("output")
        self.assertEqual(result["status"], "resource_limit")
        self.assertEqual(result["payload"], b"")

    def test_exact_output_boundary_is_accepted(self):
        result = self.run_fixture("output", supervisor.RESULT_BYTES)
        self.assertEqual(result["status"], "ok")
        self.assertEqual(len(result["payload"]), supervisor.RESULT_BYTES)

    def test_detached_base_worker_and_sequential_child_topology(self):
        result = self.run_fixture("detached_sequential")
        self.assertEqual(result["status"], "ok")
        self.assertEqual(json.loads(result["payload"])["sequential_children"], 4)
        self.assertLessEqual(result["peak_observed_active_processes"], 2)

    def test_detached_startup_has_exactly_one_process(self):
        result = self.run_fixture("members")
        self.assertEqual(result["status"], "ok")
        self.assertEqual(result["total_job_processes"], 1)
        self.assertEqual(result["peak_observed_active_processes"], 1)

    def test_actual_bridge_denies_wrong_exe_args_flags_thread_direct_and_replay(self):
        result = self.run_fixture("bridge_checks")
        self.assertEqual(result["status"], "ok")
        self.assertEqual(json.loads(result["payload"])["denied"], 7)
        self.assertTrue(json.loads(result["payload"])["stale_native_grant_cleared"])
        self.assertTrue(json.loads(result["payload"])["actual_reentrant_denied"])
        self.assertLessEqual(result["peak_observed_active_processes"], 2)

    def test_postlaunch_setup_failures_always_reap_close_and_clear_lease(self):
        result = self.run_fixture("launch_faults")
        self.assertEqual(result["status"], "ok")
        self.assertEqual(json.loads(result["payload"])["fault_cases"], 9)
        self.assertTrue(json.loads(result["payload"])["all_reaped"])
        self.assertTrue(json.loads(result["payload"])["lease_reusable"])
        self.assertLessEqual(result["peak_observed_active_processes"], 2)

    def test_cold_bootstrap_ignores_poisoned_environment_and_site_hooks(self):
        inventory_path = backend.SUPPLY / "locks/import-origin-inventory.json"
        if not inventory_path.exists():
            self.skipTest("Opt-in supplied import inventory is not present")
        directory = Path(self.temporary.name)
        poisoned = directory / "poisoned"
        poisoned.mkdir()
        marker = directory / "executed"
        code = "import pathlib;pathlib.Path(" + repr(str(marker)) + ").write_text('executed')\n"
        (poisoned / "sitecustomize.py").write_text(code, encoding="utf-8")
        (poisoned / "attack.pth").write_text(code, encoding="utf-8")
        config = directory / "fixture-config.json"
        backend.freeze(config, backend.SUPPLY / "locks/preprocess-evidence.json")
        cfg = json.loads(config.read_text())
        inventory = json.loads(inventory_path.read_text())
        inventory["allowlist"].append(str(poisoned.resolve()))
        fixture_inventory = directory / "fixture-inventory.json"
        fixture_inventory.write_text(json.dumps(inventory), encoding="utf-8")
        cfg["import_inventory_path"] = str(fixture_inventory.relative_to(ROOT)).replace("\\", "/")
        cfg["import_inventory_sha256"] = backend.q.sha256(fixture_inventory)
        config.write_text(json.dumps(cfg), encoding="utf-8")
        with patch.dict(os.environ, {"PYTHONPATH": str(poisoned), "PYTHONHOME": str(poisoned),
                                    "PYTHONUSERBASE": str(poisoned)}):
            result = supervisor.run_contained([cfg["interpreter_executable"], "-I", "-S",
                                               ROOT / cfg["bootstrap"], "--config", config, "--help"])
            version = supervisor.run_contained([cfg["interpreter_executable"], "-I", "-S",
                                                ROOT / cfg["bootstrap"], "--config", config, "diagnostic",
                                                "--config", config, "--index", "0", "--deadline",
                                                repr(time.monotonic() + 30), "--version-only"])
        self.assertEqual(result["status"], "ok")
        self.assertTrue(result["cleanup_verified"])
        self.assertEqual(result["peak_observed_active_processes"], 1)
        self.assertFalse(marker.exists())
        self.assertEqual(version["status"], "ok")
        self.assertEqual(json.loads(version["payload"])["status"], "ok")
        self.assertEqual(json.loads(version["payload"])["completed_phase"], 4)
        self.assertLessEqual(version["peak_observed_active_processes"], 2)

    def test_unrelated_inheritable_handle_is_not_inherited(self):
        k = supervisor.api()
        k.CreateEventW.argtypes, k.CreateEventW.restype = [c.POINTER(supervisor.Security), w.BOOL, w.BOOL, w.LPCWSTR], w.HANDLE
        security = supervisor.Security(c.sizeof(supervisor.Security), None, True)
        handle = k.CreateEventW(c.byref(security), True, False, None)
        try:
            result = self.run_fixture("handle", handle)
            self.assertEqual(result["status"], "ok")
            self.assertEqual(k.WaitForSingleObject(handle, 0), 258)
        finally:
            k.CloseHandle(handle)

    def test_sequential_calls_share_original_deadline(self):
        result = self.run_fixture("shared_deadline", time.monotonic() + .7, timeout=.7)
        self.assertIn(result["status"], ("timeout", "backend_error"))
        self.assertLess(result["elapsed_seconds"], 2)

    def test_supervisor_death_closes_job_and_kills_members(self):
        harness = subprocess.Popen(fixture_command("harness", self.marker), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            until = time.monotonic() + 3
            while not self.marker.exists() and time.monotonic() < until:
                time.sleep(.01)
            self.assertTrue(self.marker.exists())
            pid = int(self.marker.read_text())
        finally:
            harness.kill(); harness.wait()
        self.assert_dead(pid)


if __name__ == "__main__":
    unittest.main()
