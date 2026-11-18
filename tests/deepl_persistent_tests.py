"""Persistent worker transport tests: line protocol, timeout, cleanup, factory.

No real DeepL API call: the line-protocol/timeout/cleanup tests use a local echo
or sleep child. Windows-only because they exercise the owned Windows Job.
"""
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import threading
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import deepl_persistent as transport
import deepl_translation_worker as worker
import context_translation_provider as factory
from deepl_persistent import PersistentWorker, PersistentDeepLProvider

ECHO = [sys.executable, '-I', '-c',
        "import sys\nfor line in sys.stdin.buffer:\n    sys.stdout.buffer.write(line)\n    sys.stdout.buffer.flush()"]
SILENT = [sys.executable, '-I', '-c', "import time\ntime.sleep(60)"]


def persistent_config(path):
    return {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'deepl',
            'endpoint': worker.FREE_ENDPOINT, 'model_type': 'quality_optimized',
            'key_file': str(worker.KEY_FILE), 'developer_trial_confirmed': True,
            'transport': 'persistent'}


class FactorySelection(unittest.TestCase):
    def test_transport_persistent_selects_persistent_provider(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'
            path.write_text(json.dumps(persistent_config(path)), encoding='utf-8')
            instance = factory.create_provider(path)
            try:
                self.assertIsInstance(instance, PersistentDeepLProvider)
            finally:
                instance.close()

    def test_transport_absent_selects_one_shot_provider(self):
        from deepl_translation_provider import DeepLProviderSupervisor
        with tempfile.TemporaryDirectory() as tmp:
            cfg = persistent_config(Path(tmp) / 'config.json')
            cfg.pop('transport')
            path = Path(tmp) / 'config.json'
            path.write_text(json.dumps(cfg), encoding='utf-8')
            instance = factory.create_provider(path)
            try:
                self.assertIsInstance(instance, DeepLProviderSupervisor)
                self.assertNotIsInstance(instance, PersistentDeepLProvider)
            finally:
                instance.close()


@unittest.skipUnless(os.name == 'nt', 'owned Windows Job')
class PersistentWorkerTransport(unittest.TestCase):
    def test_line_roundtrip_multiple_requests(self):
        worker_ = PersistentWorker(ECHO)
        try:
            for payload in (b'first', b'second', b'third'):
                self.assertEqual(worker_.request(payload, timeout=5), payload)
                self.assertTrue(worker_.alive)
        finally:
            worker_.close()

    def test_timeout_kills_worker(self):
        worker_ = PersistentWorker(SILENT)
        try:
            self.assertIsNone(worker_.request(b'x', timeout=0.5))
            self.assertFalse(worker_.alive)
        finally:
            worker_.close()

    def test_close_verifies_job_cleanup(self):
        worker_ = PersistentWorker(ECHO)
        worker_.request(b'ping', timeout=5)
        worker_.close()
        self.assertTrue(worker_.cleanup_verified)


@unittest.skipUnless(os.name == 'nt', 'owned Windows Job')
class PersistentLifecycle(unittest.TestCase):
    def test_blocked_stdin_is_inside_deadline(self):
        child = PersistentWorker(SILENT)
        started = time.monotonic()
        self.assertIsNone(child.request(b'x' * 32768, .15))
        self.assertEqual(child.last_status, 'timeout')
        self.assertLess(time.monotonic() - started, 2)
        self.assertTrue(child.cleanup_verified)

    def test_cancel_during_request_verifies_cleanup(self):
        child = PersistentWorker(SILENT)
        cancel = threading.Event()
        timer = threading.Timer(.1, cancel.set)
        timer.start()
        try:
            self.assertIsNone(child.request(b'x', 5, cancel))
            self.assertEqual(child.last_status, 'cancelled')
            self.assertTrue(child.cleanup_verified)
        finally:
            timer.join()
            child.close()

    def test_oversized_response_is_bounded(self):
        child = PersistentWorker([sys.executable, '-I', '-c',
                                  "import sys; sys.stdin.buffer.readline(); sys.stdout.buffer.write(b'x'*70000); sys.stdout.buffer.flush()"])
        try:
            self.assertIsNone(child.request(b'x', 5))
            self.assertEqual(child.last_status, 'output_overflow')
            self.assertTrue(child.cleanup_verified)
        finally:
            child.close()

    def test_assignment_failure_never_resumes_and_cleans_process(self):
        kernel = transport.win.api()
        class FailingAssignment:
            def __getattr__(self, name):
                return getattr(kernel, name)
            def AssignProcessToJobObject(self, *args):
                return 0
            def ResumeThread(self, *args):
                raise AssertionError('uncontained child resumed')
        child = PersistentWorker.__new__(PersistentWorker)
        with patch.object(transport.win, 'api', return_value=FailingAssignment()):
            with self.assertRaises(transport.win.Unsupported):
                child.__init__(SILENT)
        self.assertFalse(child.assigned_before_resume)
        self.assertTrue(child.cleanup_verified)
        self.assertFalse(child.alive)

    def test_exit_is_backend_error_not_timeout(self):
        child = PersistentWorker([sys.executable, '-I', '-c', 'pass'])
        self.assertIsNone(child.request(b'x', 5))
        self.assertEqual(child.last_status, 'backend_error')
        self.assertTrue(child.cleanup_verified)

    def test_provider_timing_restart_and_warm_cleanup_metadata(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'
            path.write_text(json.dumps(persistent_config(path)), encoding='utf-8')
            provider = PersistentDeepLProvider(path)
            spawned = []
            def spawn(command):
                time.sleep(.08)
                child = PersistentWorker(ECHO)
                spawned.append(child)
                return child
            try:
                with patch.object(transport, 'PersistentWorker', side_effect=spawn):
                    result = provider._execute(b'x', threading.Event())
                    self.assertEqual(result['status'], 'ok')
                    self.assertGreaterEqual(result['latency_ms'], 75)
                    self.assertTrue(result['assigned_before_resume'])
                    self.assertFalse(result['cleanup_verified'])
                    self.assertEqual(provider._execute(b'y', threading.Event())['payload'], b'y')
                    self.assertEqual(len(spawned), 1)
                    spawned[0].close()
                    self.assertEqual(provider._execute(b'z', threading.Event())['status'], 'ok')
                    self.assertEqual(len(spawned), 2)
            finally:
                provider.close()
                for child in spawned:
                    until = time.monotonic() + 4
                    while not child.cleanup_verified and time.monotonic() < until:
                        time.sleep(.01)
                    self.assertTrue(child.cleanup_verified)

    def test_cancel_after_execute_before_supervisor_exit_retires_warm_worker(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'
            path.write_text(json.dumps(persistent_config(path)), encoding='utf-8')
            provider = PersistentDeepLProvider(path)
            child = PersistentWorker(ECHO)
            cancel = threading.Event()
            provider._cancel = cancel
            provider._worker = child
            provider._worker_cancel = cancel
            release = threading.Event()
            provider._thread = threading.Thread(target=lambda: release.wait(3))
            provider._thread.start()
            try:
                provider.cancel()
            finally:
                release.set()
                provider._thread.join(4)
            until = time.monotonic() + 4
            while not child.cleanup_verified and time.monotonic() < until:
                time.sleep(.01)
            self.assertTrue(child.cleanup_verified)
            self.assertIsNone(provider._worker)
            provider.close()

    def test_spawn_failure_releases_job(self):
        child = PersistentWorker.__new__(PersistentWorker)
        with self.assertRaises(transport.win.Unsupported):
            child.__init__([str(Path(tempfile.gettempdir()) / 'nonexistent-companion-worker.exe')])
        self.assertTrue(child.cleanup_verified)
        self.assertIsNone(child._job)

    def test_spawn_time_consumes_request_budget_and_next_request_restarts(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'
            path.write_text(json.dumps(persistent_config(path)), encoding='utf-8')
            provider = PersistentDeepLProvider(path)
            children = []
            def spawn(command):
                time.sleep(.08)
                child = PersistentWorker(ECHO)
                children.append(child)
                return child
            try:
                with patch.object(transport, 'PersistentWorker', side_effect=spawn):
                    with patch.object(transport, 'OWNED_DEADLINE', .03):
                        result = provider._execute(b'x', threading.Event())
                    self.assertEqual(result['status'], 'timeout')
                    self.assertTrue(result['cleanup_verified'])
                    self.assertIsNone(provider._worker)
                    self.assertEqual(provider._execute(b'y', threading.Event())['status'], 'ok')
                    self.assertEqual(len(children), 2)
            finally:
                # _execute is invoked directly in this test, so cleanup has no UI owner.
                for child in children:
                    child.close()
                provider.close()

    def test_cancel_during_spawn_is_nonblocking(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'
            path.write_text(json.dumps(persistent_config(path)), encoding='utf-8')
            provider = PersistentDeepLProvider(path)
            entered, release = threading.Event(), threading.Event()
            children, results = [], []
            cancel = threading.Event()
            provider._cancel = cancel
            def spawn(command):
                entered.set()
                release.wait(3)
                child = PersistentWorker(SILENT)
                children.append(child)
                return child
            provider._thread = threading.Thread(target=lambda: results.append(provider._execute(b'x', cancel)))
            with patch.object(transport, 'PersistentWorker', side_effect=spawn):
                provider._thread.start()
                try:
                    self.assertTrue(entered.wait(2))
                    started = time.monotonic()
                    provider.close()
                    self.assertLess(time.monotonic() - started, .2)
                finally:
                    release.set()
                    provider._thread.join(6)
            self.assertFalse(provider.active)
            self.assertEqual(results[0]['status'], 'cancelled')
            self.assertTrue(children[0].cleanup_verified)
            self.assertIsNone(provider._worker)


if __name__ == '__main__':
    unittest.main()
