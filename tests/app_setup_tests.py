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
        for target, name, value in ((worker, 'KEY_FILE', self.key), (app_setup, 'CONFIG', self.config),
                                    (app_setup, 'PROFILES', Path(directory.name) / 'profiles')):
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

    def test_terms_belong_to_one_game(self):
        self.save(FREE_KEY)
        plain = app_setup.status()['fingerprint']
        self.assertEqual(app_setup.status('p1')['fingerprint'], plain)
        self.assertEqual(app_setup.save_terms('p1', 'Dutch\r\nbounty = ödül\n# note\n'.encode()), {'terms': 2})
        status = app_setup.status('p1')
        self.assertNotEqual(status['fingerprint'], plain)
        self.assertEqual(worker.load_config(status['config'])['terms'], [['Dutch', ''], ['bounty', 'ödül']])
        self.assertEqual({app_setup.status()['fingerprint'], app_setup.status('p2')['fingerprint']}, {plain})
        for name in ('../p1', 'p', ''):
            with self.assertRaises(ValueError):
                app_setup.profile(name)

    def test_changed_term_forgets_only_affected_lines(self):
        memory = app_setup.PROFILES / 'p1/memory.tsv'
        app_setup.save_terms('p1', b'Micah')
        lines = [b'Hi Micah.\ta\n', b'A Bounty!\tb\n', b'Get down!\tc\n']
        memory.write_bytes(b''.join(lines))
        app_setup.save_terms('p1', 'Micah\nbounty = ödül'.encode())
        self.assertEqual(memory.read_bytes(), lines[0] + lines[2])
        app_setup.save_terms('p1', 'bounty = ödül'.encode())
        self.assertEqual(memory.read_bytes(), lines[2])

    def test_history_page_escapes_and_forget_removes(self):
        directory = app_setup.PROFILES / 'p1'
        directory.mkdir(parents=True)
        (directory / 'name.txt').write_text('Oyun <1>', encoding='utf-8')
        (directory / 'history.tsv').write_bytes(
            '1700000000000\t300\tdeepl\t<b>a\\nb\tçeviri\n1700000001000\t0\tmissed\tlate\t\nbroken\n'.encode())
        page = Path(app_setup.history('p1')['page']).read_text('utf-8')
        for text in ('Oyun &lt;1&gt;', '&lt;b&gt;a\nb', 'çeviri', '2 replik', '0,3 sn', 'Yetişmedi'):
            self.assertIn(text, page)
        self.assertNotIn('<b>', page)
        english = Path(app_setup.history('p1', 'en')['page']).read_text('utf-8')
        for text in ('<html lang="en">', 'çeviri', 'Lines: 2', '0.3 s', 'Too late', 'Line history'):
            self.assertIn(text, english)
        self.assertNotIn('Yetişmedi', english)
        self.assertRaises(ValueError, app_setup.history, 'p1', 'de')
        app_setup.forget('p1')
        self.assertEqual([item.name for item in directory.iterdir()], ['name.txt'])


if __name__ == '__main__':
    unittest.main()
