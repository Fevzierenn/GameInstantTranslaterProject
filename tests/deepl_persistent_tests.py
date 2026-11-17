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

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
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


if __name__ == '__main__':
    unittest.main()
