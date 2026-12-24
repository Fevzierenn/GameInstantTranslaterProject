"""Offline tests for the home-screen setup helper; DeepL is always faked."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import app_setup  # noqa: E402
import deepl_translation_worker as worker  # noqa: E402

FREE_KEY, PRO_KEY = b'0123456789abcdef:fx\r\n', b'0123456789abcdef-pro'
OK = (200, b'{"character_count": 40, "character_limit": 100}')


class SetupTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.key = Path(directory.name) / 'credentials/key.txt'
        self.config = Path(directory.name) / 'deepl.json'
        for target, name, value in ((worker, 'KEY_FILE', self.key), (app_setup, 'CONFIG', self.config)):
            patch = mock.patch.object(target, name, value)
            patch.start()
            self.addCleanup(patch.stop)

    def save(self, key, reply=OK):
        with mock.patch.object(app_setup.deepl_winhttp, 'usage', return_value=reply) as request:
            result = app_setup.save_key(key)
        return result, request.call_args.kwargs['host']

    def test_first_run_then_saved_key(self):
        self.assertEqual(app_setup.status(), {'key': 'missing'})
        self.assertEqual(self.save(FREE_KEY), ({'remaining': 60, 'limit': 100}, 'api-free.deepl.com'))
        status = app_setup.status()
        self.assertEqual(status['key'], 'present')
        self.assertRegex(status['fingerprint'], '^[0-9a-f]{64}$')
        self.assertNotIn('0123456789abcdef', ''.join(status.values()).replace(status['fingerprint'], ''))

    def test_paid_key_switches_the_endpoint(self):
        self.save(FREE_KEY)
        self.assertEqual(self.save(PRO_KEY)[1], 'api.deepl.com')
        self.assertEqual(json.loads(self.config.read_text())['endpoint'], worker.ENDPOINT)
        self.assertEqual(app_setup.status()['key'], 'present')

    def test_rejected_key_keeps_the_working_one(self):
        self.save(FREE_KEY)
        before = self.key.read_bytes(), self.config.read_bytes()
        with self.assertRaisesRegex(ValueError, 'auth_failed'):
            self.save(PRO_KEY, (403, b''))
        with self.assertRaisesRegex(ValueError, 'credential_invalid'):
            app_setup.save_key(b'too short')
        self.assertEqual((self.key.read_bytes(), self.config.read_bytes()), before)


if __name__ == '__main__':
    unittest.main()
