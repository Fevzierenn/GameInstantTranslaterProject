"""No real API/key access: fake HTTPS, identity and owned process fixtures."""
import copy
import ctypes as c
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import sys
import tempfile
import threading
import uuid
import unittest
from unittest.mock import patch, mock_open, Mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import context_translation_provider as factory
import context_translation_worker as common
import deepl_translation_provider as provider
import deepl_translation_worker as worker
import deepl_winhttp as native
import translation_terms
from local_translation_provider_tests import request


def config():
    return {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'deepl',
            'endpoint': worker.ENDPOINT, 'model_type': 'quality_optimized',
            'key_file': str(worker.KEY_FILE),
            'developer_trial_confirmed': True}


def bound(cfg, history=()):
    value = request(worker.fingerprint(cfg))
    value['context'] = [{'sample_id': 'earlier-' + str(i), 'frame_sha256': 'e' * 64,
                        'source_text': text, 'source_provenance': {'confirmation': 'explicit_user'}}
                       for i, text in enumerate(history)]
    value['context_sha256'] = worker.digest(value['context'])
    value['binding'] = worker.digest({k: v for k, v in value.items() if k != 'binding'})
    return value


def success():
    return {'translations': [{'text': 'Sakla.', 'model_type_used': 'quality_optimized', 'billed_characters': 18}]}


class DeepLContracts(unittest.TestCase):
    def test_config_fixed_endpoint_trial_and_private_key_path(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'; cfg = config()
            path.write_text(json.dumps(cfg), encoding='utf-8')
            self.assertEqual(worker.load_config(path), cfg)
            for field, value in [('endpoint', 'https://unknown.deepl.com/v2/translate'),
                                 ('model_type', 'prefer_quality_optimized'),
                                 ('developer_trial_confirmed', False), ('key_file', str(Path(tmp) / 'outside'))]:
                changed = {**cfg, field: value}; path.write_text(json.dumps(changed), encoding='utf-8')
                with self.subTest(field=field), self.assertRaises(ValueError): worker.load_config(path)

    def test_fingerprint_and_context_actual_originals(self):
        cfg = config(); first = worker.fingerprint(cfg)
        cfg['key_file'] += '-different'
        self.assertEqual(first, worker.fingerprint(cfg))
        value = bound(cfg, ['Original earlier sentence.'])
        prepared = worker.prepare_request(cfg, value)
        self.assertEqual(prepared['sent_context'], ['Original earlier sentence.'])
        self.assertEqual(prepared['sent_context_sha256'], worker.digest(prepared['sent_context']))
        self.assertEqual(prepared['request_fingerprint'], common.request_fingerprint(value, prepared['sent_context']))
        self.assertEqual(prepared['binding'], value['binding'])
        self.assertEqual(worker.prepare_request(cfg, prepared), prepared)
        prepared['sent_context_count'] = 0
        with self.assertRaisesRegex(ValueError, 'sent_context_binding'): worker.prepare_request(cfg, prepared)
        changed = {**cfg, 'model_type': 'latency_optimized'}
        self.assertNotEqual(first, worker.fingerprint(changed))

    def test_budget_trims_oldest_never_source(self):
        cfg = config(); value = bound(cfg, [str(i) + 'x' * 600 for i in range(8)])
        prepared = worker.prepare_request(cfg, value)
        self.assertLess(prepared['sent_context_count'], 8)
        self.assertEqual(prepared['sent_context'][-1], value['context'][-1]['source_text'])
        self.assertEqual(prepared['source_text'], value['source_text'])
        self.assertLessEqual(len(worker.encode_body(worker.request_body(value['source_text'], prepared['sent_context']))), 3072)
        value['source_text'] = 'x' * 3000
        value['binding'] = worker.digest({k: v for k, v in value.items() if k != 'binding'})
        with self.assertRaisesRegex(ValueError, 'input_too_long'): worker.prepare_request(cfg, value)

    def test_context_off_sends_no_history_and_changes_fingerprint(self):
        cfg = config(); on_fp = worker.fingerprint(cfg)
        off_cfg = {**cfg, 'context': 'off'}; off_fp = worker.fingerprint(off_cfg)
        self.assertNotEqual(on_fp, off_fp)
        on_value = bound(cfg, ['Earlier one.', 'Earlier two.'])
        self.assertEqual(worker.prepare_request(cfg, on_value)['sent_context_count'], 2)
        off_value = bound(off_cfg, ['Earlier one.', 'Earlier two.'])
        prepared_off = worker.prepare_request(off_cfg, off_value)
        self.assertEqual(prepared_off['sent_context_count'], 0)
        self.assertEqual(prepared_off['sent_context'], [])
        self.assertEqual(prepared_off['source_text'], off_value['source_text'])

    def test_config_context_policy_validation(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'
            for value, ok in [('on', True), ('off', True), ('maybe', False), (True, False)]:
                cfg = {**config(), 'context': value}
                path.write_text(json.dumps(cfg), encoding='utf-8')
                if ok:
                    self.assertEqual(worker.load_config(path)['context'], value)
                else:
                    with self.subTest(value=value), self.assertRaises(ValueError):
                        worker.load_config(path)

    def test_explicit_free_host_and_private_key_family_match(self):
        cfg = config(); free = {**cfg, 'endpoint': worker.FREE_ENDPOINT}
        self.assertNotEqual(worker.fingerprint(cfg), worker.fingerprint(free))
        for configured, key, allowed in [(cfg, b'fake-opaque-token-123:fx', False),
                                         (free, b'fake-opaque-token-123', False),
                                         (free, b'fake-opaque-token-123:fx', True)]:
            with self.subTest(endpoint=configured['endpoint']), patch.object(Path, 'is_file', return_value=True), patch.object(Path, 'open', mock_open(read_data=key)), patch.object(worker, 'http_json') as http:
                if allowed: self.assertEqual(worker.read_key(configured), key.decode('ascii'))
                else:
                    with self.assertRaisesRegex(ValueError, '^endpoint_key_mismatch$'):
                        worker.infer(configured, bound(configured))
                http.assert_not_called()
        with patch.object(native, 'post', return_value=(200, b'{}')) as post:
            worker.transport_request(b'{}', 'fake-token-123:fx', worker.FREE_ENDPOINT)
            self.assertEqual(post.call_args.kwargs['host'], 'api-free.deepl.com')
        api = NativeTransport().fake_api()
        native.post(b'{}', 'fake-token-123456789:fx', api=api, host='api-free.deepl.com')
        self.assertEqual(api.WinHttpConnect.call_args.args[1], 'api-free.deepl.com')
        with self.assertRaisesRegex(native.WinHttpError, '^endpoint_key_mismatch$'):
            native.post(b'{}', 'fake-token-123456789', api=api, host='elsewhere.example')

    def test_history_confirmation_scene_and_previous_turkish_rejected(self):
        cfg = config()
        for mutation in ('confirmation', 'scene', 'turkish'):
            value = bound(cfg, ['Original.'])
            if mutation == 'confirmation': value['context'][0]['source_provenance']['confirmation'] = 'automatic'
            if mutation == 'scene': value['context'][0]['scene_id'] = 999
            if mutation == 'turkish': value['context'][0]['translation_text'] = 'Previous output.'
            value['context_sha256'] = worker.digest(value['context'])
            value['binding'] = worker.digest({k: v for k, v in value.items() if k != 'binding'})
            with self.subTest(mutation=mutation), self.assertRaises(ValueError): worker.prepare_request(cfg, value)

    def test_exact_one_source_context_body_and_model_metadata(self):
        cfg = config(); value = bound(cfg, ['First original.', 'Second original.'])
        with patch.object(worker, 'read_key', return_value='fake.opaque:key-fixture'), patch.object(worker, 'http_json', return_value=success()) as http:
            result = worker.infer(cfg, value)
            body = http.call_args.args[0]
            self.assertEqual(body, {'text': [value['source_text']], 'source_lang': 'EN', 'target_lang': 'TR',
                                   'context': 'First original.\nSecond original.', 'model_type': 'quality_optimized',
                                   'split_sentences': 'nonewlines', 'show_billed_characters': True})
            self.assertEqual(result['billed_characters'], 18)
            self.assertEqual(result['model_type_used'], 'quality_optimized')
            self.assertEqual(http.call_count, 1)

    def test_terms_are_protected_and_plain_lines_unchanged(self):
        terms = [['Dutch', ''], ['bounty', 'ödül'], ['Van der Linde', '']]
        for source, marked in [
                ('Dutch & a Bounty', '<x>Dutch</x> &amp; a <x>ödül</x>'), ('VAN DER\nLINDE!', '<x>VAN DER\nLINDE</x>!'),
                ('dutch', None), ('Dutchman < 3', None)]:
            self.assertEqual(translation_terms.mark(source, terms), marked)
        self.assertEqual(translation_terms.unmark('<x>Dutch</x>’ı &amp; &lt;3'), 'Dutch’ı & <3')
        self.assertIsNone(translation_terms.mark('anything', []))
        cfg = config(); value = bound({**cfg, 'terms': [['Hide', '']]})
        source = value['source_text']
        for terms in ([[source.split()[0], '']], [['Absent', '']]):
            changed = {**cfg, 'terms': terms}
            self.assertNotEqual(worker.fingerprint(changed), worker.fingerprint(cfg))
            reply = success(); reply['translations'][0]['text'] = '<x>A</x> &amp; b'
            with patch.object(worker, 'read_key', return_value='fake-token'), patch.object(worker, 'http_json', return_value=reply) as http:
                text = worker.infer(changed, bound(changed))['translation_text']
            body, protected = http.call_args.args[0], terms[0][0] != 'Absent'
            self.assertEqual(body.get('ignore_tags'), ['x'] if protected else None)
            self.assertEqual(text, 'A & b' if protected else '<x>A</x> &amp; b')

    def test_actual_model_best_effort_recorded_not_retried(self):
        cfg = config()
        response = success(); response['translations'][0]['model_type_used'] = 'latency_optimized'
        with patch.object(worker, 'read_key', return_value='fake-token'), patch.object(worker, 'http_json', return_value=response) as http:
            result = worker.infer(cfg, bound(cfg))
            self.assertEqual(result['model_type_used'], 'latency_optimized')
            self.assertEqual(result['model_type_requested'], 'quality_optimized')
            self.assertEqual(http.call_count, 1)
        del response['translations'][0]['model_type_used']
        with patch.object(worker, 'read_key', return_value='fake-token'), patch.object(worker, 'http_json', return_value=response):
            with self.assertRaisesRegex(ValueError, '^protocol_error$'): worker.infer(cfg, bound(cfg))

    def test_missing_and_opaque_key_injection(self):
        cfg = config()
        with patch.object(Path, 'is_file', return_value=False), patch.object(worker, 'http_json') as http:
            with self.assertRaisesRegex(ValueError, 'credential_missing'): worker.infer(cfg, bound(cfg))
            http.assert_not_called()
        for raw, allowed in [(b'opaque.period:fake-token-123\r\n', True), (b'opaque-token\r\nInjected: value', False),
                             (b'opaque token-123456789', False), (b'x' * 257, False), (b'\xff' * 20, False)]:
            with self.subTest(length=len(raw)), patch.object(Path, 'is_file', return_value=True), patch.object(Path, 'open', mock_open(read_data=raw)):
                if allowed: self.assertEqual(worker.read_key(cfg), raw.decode('ascii').strip('\r\n'))
                else:
                    with self.assertRaisesRegex(ValueError, 'credential_invalid'): worker.read_key(cfg)

    def test_structured_text_keeps_literal_prefixes_and_markup(self):
        for text in ('Translation: literal subtitle.', '```literal subtitle```', '<think literal game text'):
            self.assertEqual(worker.output_text(text), text)
        for text in ('', 'bad\x00text', 'x' * 16385):
            with self.assertRaisesRegex(ValueError, 'invalid_output'): worker.output_text(text)

    def test_invalid_output_no_automatic_model_fallback(self):
        cfg = config()
        results = [{'translations': []}, {'translations': [{}, {}]}, {'translations': [{'text': ''}]},
                   {'translations': [{'text': 'Sakla.', 'model_type_used': 'unknown'}]},
                   {'translations': [{'text': 'Sakla.', 'model_type_used': 'quality_optimized', 'billed_characters': True}]},
                   {'translations': [{'text': 'x' * 16385, 'model_type_used': 'quality_optimized'}]}]
        for result in results:
            with self.subTest(), patch.object(worker, 'read_key', return_value='fake-token'), patch.object(worker, 'http_json', return_value=result) as http:
                with self.assertRaises(ValueError): worker.infer(cfg, bound(cfg))
                self.assertEqual(http.call_count, 1)

    def test_fixed_http_parser_no_retry_error_metadata(self):
        body = worker.request_body('Exact source.', ['Earlier.'])
        cases = [(200, 'ok'), (302, 'provider_http_error'), (403, 'auth_failed'),
                 (429, 'rate_limited'), (456, 'quota_exhausted'), (503, 'provider_unavailable')]
        for status, expected in cases:
            raw = json.dumps(success()).encode() if status == 200 else b'{"code":"invalid_argument","message":"private never propagate"}'
            with self.subTest(status=status), patch.object(worker, 'transport_request', return_value=(status, raw)) as transport:
                if status == 200: self.assertEqual(worker.http_json(body, 'fake-token'), success())
                else:
                    with self.assertRaises(worker.DeepLError) as caught: worker.http_json(body, 'fake-token')
                    self.assertEqual(str(caught.exception), expected)
                    self.assertEqual(caught.exception.metadata['http_status'], status)
                    self.assertNotIn('private', repr(caught.exception.metadata))
                self.assertEqual(transport.call_count, 1)
                self.assertEqual(json.loads(transport.call_args.args[0]), body)

    def test_transport_timeout_bound_duplicate_and_unsupported_safe_enum(self):
        for raw, expected in [(b'x' * 65537, 'http_response_bound'), (b'{"x":1,"x":2}', 'duplicate_key')]:
            with patch.object(worker, 'transport_request', return_value=(200, raw)):
                with self.assertRaisesRegex(ValueError, expected): worker.http_json({}, 'fake-token')
        with patch.object(worker, 'transport_request', side_effect=native.WinHttpError('request_timeout', 12002)) as transport:
            with self.assertRaisesRegex(worker.DeepLError, '^request_timeout$') as caught: worker.http_json({}, 'fake-token')
            self.assertEqual(caught.exception.metadata['winhttp_error_code'], 12002)
            self.assertEqual(transport.call_count, 1)
        with patch.object(worker, 'transport_request', return_value=(400, b'{"code":"unsupported_model_type","message":"private"}')):
            with self.assertRaisesRegex(worker.DeepLError, '^unsupported_model_type$') as caught: worker.http_json({}, 'fake-token')
            self.assertEqual(caught.exception.metadata['api_error_code'], 'unsupported_model_type')

    def test_usage_only_numeric_fields_no_source_and_validated_limits(self):
        cfg = {**config(), 'endpoint': worker.FREE_ENDPOINT}
        raw = b'{"character_count":12,"character_limit":500000,"message":"never expose","source":"never expose"}'
        with patch.object(worker, 'read_key', return_value='fake-token-123456789:fx'), patch.object(native, 'usage', return_value=(200, raw)) as get:
            result = worker.usage(cfg)
            self.assertEqual(result, {'status': 'ok', 'http_status': 200, 'character_count': 12,
                                      'character_limit': 500000, 'remaining': 499988})
            self.assertEqual(get.call_args.kwargs, {'timeout_seconds': 6, 'host': 'api-free.deepl.com'})
            self.assertEqual(len(get.call_args.args), 1)
        for invalid in (-1, True, 1.5, '123', None, 2**63):
            raw = json.dumps({'character_count': invalid, 'character_limit': 500000}).encode()
            with self.subTest(kind=type(invalid).__name__), patch.object(worker, 'read_key', return_value='fake-token-123456789:fx'), patch.object(native, 'usage', return_value=(200, raw)):
                with self.assertRaisesRegex(ValueError, '^protocol_error$'): worker.usage(cfg)

    def test_factory_async_snapshot_cancel_no_second_launch(self):
        cfg = config()
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'; path.write_text(json.dumps(cfg), encoding='utf-8')
            instance = factory.create_provider(path); entered = threading.Event(); release = threading.Event()
            value = bound(cfg)
            def fake(command, raw, cancel, timeout):
                self.assertEqual(timeout, 2.5)
                self.assertEqual(json.loads(raw)['source_text'], 'Keep the two keys.')
                entered.set(); release.wait(2)
                return {'status': 'cancelled', 'latency_ms': 1, 'assigned_before_resume': True, 'cleanup_verified': True}
            with patch.object(provider, 'run_contained', side_effect=fake):
                self.assertTrue(instance.start(value)); self.assertTrue(entered.wait(2))
                value['source_text'] = 'caller edited'
                self.assertFalse(instance.start(value)); instance.cancel(); release.set(); instance._thread.join(3)
                self.assertEqual(instance.poll()['status'], 'cancelled')
            instance.close(); self.assertFalse(instance.start(bound(cfg)))

    def test_completion_identity_actual_context_and_metadata(self):
        cfg = config()
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'; path.write_text(json.dumps(cfg), encoding='utf-8')
            instance = factory.create_provider(path); value = bound(cfg, ['Earlier.']); prepared = instance.prepare_request(value)
            response = {'binding': value['binding'], 'provider': 'deepl', 'provider_kind': 'deepl',
                        'provider_fingerprint': instance.fingerprint, 'context_capable': True, 'context_used': True,
                        'status': 'ok', 'translation_text': 'Sakla.', 'model_type_used': 'quality_optimized', 'model_type_requested': 'quality_optimized', 'billed_characters': 12,
                        **{k: prepared[k] for k in worker.SENT_FIELDS if k != 'sent_context'}}
            for mutation in (None, 'binding', 'sent_context_sha256', 'request_fingerprint', 'model_type_used'):
                changed = copy.deepcopy(response)
                if mutation: changed[mutation] = 'wrong'
                result = {'status': 'ok', 'payload': json.dumps(changed).encode(), 'latency_ms': 1,
                          'assigned_before_resume': True, 'cleanup_verified': True}
                with patch.object(provider, 'run_contained', return_value=result):
                    instance.start(value); instance._thread.join(3); complete = instance.poll()
                    self.assertEqual(complete['status'], 'ok' if mutation is None else 'backend_error')
                    self.assertEqual('translation_text' in complete, mutation is None)
                    if mutation is None: self.assertEqual(complete['billed_characters'], 12)
            instance.close()

    @unittest.skipUnless(os.name == 'nt', 'Windows Job')
    def test_real_missing_key_child_never_networks(self):
        # Explicit child-only fixture overrides the exact allowed key to a unique
        # absent path. It can never read a real user credential or send a request.
        cfg = config()
        absent = worker.KEY_FILE.parent / ('absent-fixture-' + uuid.uuid4().hex)
        cfg['key_file'] = str(absent)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'; path.write_text(json.dumps(cfg), encoding='utf-8')
            tools_path = str(Path(__file__).resolve().parents[1] / 'tools')
            code = ("import sys;from pathlib import Path;sys.path.insert(0," + repr(tools_path) + ");"
                    "import deepl_translation_worker as worker;worker.http_json=lambda *a,**k: (_ for _ in ()).throw(RuntimeError('network forbidden fixture'));worker.KEY_FILE=Path(" + repr(str(absent)) + ");"
                    "sys.argv=['fixture'," + repr(str(path)) + "];worker.main()")
            result = provider.run_contained([sys.executable, '-I', '-c', code],
                     json.dumps(bound(cfg)).encode('utf-8'), timeout=8)
            self.assertEqual(result['status'], 'ok')
            response = json.loads(result['payload'])
            self.assertEqual(response['status'], 'credential_missing')
            self.assertTrue(result['assigned_before_resume']); self.assertTrue(result['cleanup_verified'])
            self.assertNotIn('translation_text', response)

    def test_gemini_disable_independent_from_deepl(self):
        with patch.object(common, 'gemini_disabled', return_value=True):
            cfg = config()
            self.assertEqual(worker.prepare_request(cfg, bound(cfg))['sent_context_count'], 0)
            with self.assertRaisesRegex(ValueError, 'provider_disabled'): common.require_gemini_enabled()


class NativeTransport(unittest.TestCase):
    def fake_api(self, payload=b'{}', status=200, fail=None):
        api = Mock()
        api.options, api.closed, api.read_sizes = [], [], []
        api.handles = [0x100000001, 0x100000002, 0x100000003]
        api.WinHttpOpen.return_value = 0 if fail == 'open' else api.handles[0]
        api.WinHttpConnect.return_value = 0 if fail == 'connect' else api.handles[1]
        api.WinHttpOpenRequest.return_value = 0 if fail == 'request' else api.handles[2]
        def option(handle, name, value, size):
            api.options.append((handle, name, c.cast(value, c.POINTER(w.DWORD)).contents.value))
            return fail != 'option'
        api.WinHttpSetOption.side_effect = option
        api.WinHttpSetTimeouts.return_value = True
        api.WinHttpSendRequest.return_value = fail != 'send'
        api.WinHttpReceiveResponse.return_value = fail != 'receive'
        def headers(handle, query, name, output, size, index):
            c.cast(output, c.POINTER(w.DWORD)).contents.value = status
            return fail != 'headers'
        api.WinHttpQueryHeaders.side_effect = headers
        offset = [0]
        def read(handle, output, maximum, written):
            api.read_sizes.append(maximum)
            data = payload[offset[0]:offset[0] + maximum]
            offset[0] += len(data)
            c.memmove(output, data, len(data))
            c.cast(written, c.POINTER(w.DWORD)).contents.value = len(data)
            return fail != 'read'
        api.WinHttpReadData.side_effect = read
        api.WinHttpCloseHandle.side_effect = lambda handle: api.closed.append(handle) or True
        return api

    def test_native_fixed_host_secure_policies_single_send_and_reverse_close(self):
        api = self.fake_api(payload=b'{"fixture":true}', status=302)
        self.assertEqual(native.post(b'{}', 'fake-token-123456789', api=api), (302, b'{"fixture":true}'))
        self.assertEqual(api.WinHttpOpen.call_args.args[1:], (1, None, None, 0))
        self.assertEqual(api.WinHttpConnect.call_args.args, (api.handles[0], 'api.deepl.com', 443, 0))
        self.assertEqual(api.WinHttpOpenRequest.call_args.args,
                         (api.handles[1], 'POST', '/v2/translate', None, None, None, 0x00800000))
        self.assertEqual(api.options, [(api.handles[2], 88, 0), (api.handles[2], 77, 2), (api.handles[2], 63, 6)])
        send = api.WinHttpSendRequest.call_args.args
        self.assertIn('Authorization: DeepL-Auth-Key fake-token-123456789', send[1])
        self.assertEqual(c.string_at(send[3], send[4]), b'{}')
        self.assertEqual(api.WinHttpSendRequest.call_count, 1)
        self.assertEqual(api.closed, list(reversed(api.handles)))
        self.assertLessEqual(max(api.read_sizes), 4096)

    def test_native_usage_get_fixed_path_no_source_body(self):
        api = self.fake_api(payload=b'{"character_count":0,"character_limit":500000}')
        status, raw = native.usage('fake-token-123456789:fx', api=api, host='api-free.deepl.com')
        self.assertEqual(status, 200)
        self.assertEqual(api.WinHttpOpenRequest.call_args.args[1:3], ('GET', '/v2/usage'))
        send = api.WinHttpSendRequest.call_args.args
        self.assertEqual(send[4:6], (0, 0))
        self.assertNotIn('Content-Type', send[1])
        self.assertEqual(api.closed, list(reversed(api.handles)))
        with self.assertRaisesRegex(native.WinHttpError, '^protocol_error$'):
            native._request(b'', 'fake-token-123456789:fx', 'GET', '/v2/anything', api=api)

    def test_native_failures_close_all_acquired_handles_and_never_resend(self):
        expected = {'open': 0, 'connect': 1, 'request': 2, 'option': 3,
                    'send': 3, 'receive': 3, 'headers': 3, 'read': 3}
        for stage, count in expected.items():
            api = self.fake_api(fail=stage)
            with self.subTest(stage=stage), patch.object(native.c, 'get_last_error', return_value=12032):
                with self.assertRaisesRegex(native.WinHttpError, '^network_error$') as caught:
                    native.post(b'{}', 'fake-token-123456789', api=api)
                self.assertEqual(caught.exception.winerror, 12032)
                self.assertEqual(api.closed, list(reversed(api.handles[:count])))
                self.assertLessEqual(api.WinHttpSendRequest.call_count, 1)

    def test_native_response_bound_and_monotonic_deadline(self):
        api = self.fake_api(payload=b'x' * 65537)
        with self.assertRaisesRegex(native.WinHttpError, '^http_response_bound$'):
            native.post(b'{}', 'fake-token-123456789', api=api)
        self.assertEqual(api.closed, list(reversed(api.handles)))
        api = self.fake_api()
        with patch.object(native.time, 'monotonic', side_effect=[0, 0, 7]):
            with self.assertRaisesRegex(native.WinHttpError, '^request_timeout$'):
                native.post(b'{}', 'fake-token-123456789', api=api)
            self.assertEqual(api.closed, [api.handles[0]])
            api.WinHttpSendRequest.assert_not_called()
        for error, code in [(12002, 'request_timeout'), (12175, 'tls_error')]:
            api = self.fake_api(fail='send')
            with patch.object(native.c, 'get_last_error', return_value=error):
                with self.assertRaisesRegex(native.WinHttpError, '^' + code + '$'):
                    native.post(b'{}', 'fake-token-123456789', api=api)

    def test_native_signatures_preserve_64_bit_handles_and_trusted_loader(self):
        api = self.fake_api()
        native._configure_api(api)
        self.assertIs(api.WinHttpOpen.restype, c.c_void_p)
        self.assertIs(api.WinHttpConnect.restype, c.c_void_p)
        self.assertIs(api.WinHttpOpenRequest.restype, c.c_void_p)
        self.assertIs(api.WinHttpSendRequest.argtypes[-1], c.c_size_t)
        kernel = Mock()
        directory = r'C:\Windows\System32'
        def system_directory(output, size):
            output.value = directory
            return len(directory)
        kernel.GetSystemDirectoryW.side_effect = system_directory
        with patch.object(native.c, 'WinDLL', side_effect=[kernel, api]) as load:
            self.assertIs(native._load_api(), api)
            self.assertEqual(load.call_args_list[1].args[0], str(Path(directory) / 'winhttp.dll'))
            self.assertEqual(load.call_args_list[1].kwargs['winmode'], 0x800)


if __name__ == '__main__': unittest.main()
