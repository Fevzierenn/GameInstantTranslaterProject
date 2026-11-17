"""Fake HTTP protocol and actual bounded Windows transport; no model/API calls."""
import copy
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import context_translation_worker as worker
import context_translation_provider as provider
from local_translation_provider_tests import request, Containment
import local_translation_provider as transport


def config():
    return {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'ollama',
            'model': 'qwen3:4b', 'endpoint': worker.LOCAL_ENDPOINT, 'model_digest': 'sha256:' + 'a' * 64}


def bound(cfg=None, history=()):
    cfg = cfg or config()
    value = request(worker.fingerprint(cfg))
    value['context'] = [{'sample_id': 'earlier-' + str(i), 'frame_sha256': 'e' * 64,
                         'source_text': text, 'source_provenance': {'confirmation': 'explicit_user'}}
                        for i, text in enumerate(history)]
    value['context_sha256'] = worker.digest(value['context'])
    value['binding'] = worker.digest({k: v for k, v in value.items() if k != 'binding'})
    return value


class ContextContracts(unittest.TestCase):
    def setUp(self):
        self.disabled_patch = patch.object(worker, 'gemini_disabled', return_value=False)
        self.disabled_patch.start()
        self.addCleanup(self.disabled_patch.stop)

    def test_disabled_gemini_blocks_config_prepare_key_and_network(self):
        cfg = {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'gemini',
               'model': 'gemini-3.1-flash-lite', 'endpoint': worker.GEMINI_ENDPOINT,
               'key_file': 'never-read', 'free_project_confirmed': True}
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'; path.write_text(json.dumps(cfg), encoding='utf-8')
            with patch.object(worker, 'gemini_disabled', return_value=True):
                with self.assertRaisesRegex(ValueError, '^provider_disabled$'): worker.load_config(path)
                with self.assertRaisesRegex(ValueError, '^provider_disabled$'): provider.create_provider(path)
                with patch.object(Path, 'open') as key_read, patch.object(worker, 'http_json') as http:
                    with self.assertRaisesRegex(ValueError, '^provider_disabled$'):
                        worker.infer(cfg, bound(cfg))
                    key_read.assert_not_called(); http.assert_not_called()
                with patch.object(worker.http.client, 'HTTPSConnection') as connection:
                    with self.assertRaisesRegex(ValueError, '^provider_disabled$'):
                        worker.http_json('gemini', '/v1beta/models/gemini-3.1-flash-lite:generateContent', {})
                    connection.assert_not_called()
                self.assertEqual(worker.prepare_request(config(), bound())['sent_context_count'], 0)
        with tempfile.TemporaryDirectory() as tmp:
            cfg['key_file'] = str(Path(__file__).resolve().parents[1] / 'build/translation-context/credentials/never-read')
            path = Path(tmp) / 'config.json'; path.write_text(json.dumps(cfg), encoding='utf-8')
            instance = provider.create_provider(path)
            with patch.object(worker, 'gemini_disabled', return_value=True), patch.object(provider, 'run_contained') as run:
                with self.assertRaisesRegex(ValueError, '^provider_disabled$'): instance.start(bound(cfg))
                run.assert_not_called()
            instance.close()

    def test_service_policy_never_relaxes_request_deadline(self):
        for timeout in (60.01, 900):
            with self.subTest(timeout=timeout), self.assertRaisesRegex(ValueError, 'containment_bound'):
                transport.run_contained([sys.executable], timeout=timeout)
        with self.assertRaisesRegex(ValueError, 'containment_bound'):
            transport._run_owned_process([sys.executable], timeout=901, timeout_cap=900)
        with self.assertRaisesRegex(ValueError, 'containment_bound'):
            transport._run_owned_process([sys.executable], timeout=1000, timeout_cap=1000)

    @unittest.skipUnless(os.name == 'nt', 'Windows Job')
    def test_real_service_primitive_discards_output(self):
        result = transport._run_owned_process([sys.executable, '-I', '-c',
                 "import sys;sys.stdout.write('fixture');sys.stderr.write('fixture')"],
                 timeout=5, timeout_cap=900, retain_stdout=False)
        self.assertEqual(result['status'], 'ok')
        self.assertEqual(result['payload'], b'')
        self.assertEqual(result['stdout_bytes'], 7)
        self.assertEqual(result['stderr_bytes'], 7)
        self.assertTrue(result['assigned_before_resume'])
        self.assertTrue(result['cleanup_verified'])

    def test_exact_context_prompt_and_trim(self):
        cfg = config(); value = bound(cfg, ['earlier ' + 'x' * 600] * 8)
        actual = worker.prepare_request(cfg, value)
        self.assertLess(actual['sent_context_count'], 8)
        self.assertGreater(actual['sent_context_count'], 0)
        self.assertEqual(actual['sent_context_sha256'], worker.digest(actual['sent_context']))
        self.assertEqual(actual['binding'], value['binding'])
        self.assertEqual(actual['request_fingerprint'], worker.request_fingerprint(value, actual['sent_context']))
        self.assertEqual(worker.prepare_request(cfg, actual), actual)
        value['source_text'] = 'z' * 3000
        value['binding'] = worker.digest({k: v for k, v in value.items() if k != 'binding'})
        with self.assertRaisesRegex(ValueError, 'input_too_long'):
            worker.prepare_request(cfg, value)

    def test_context_provenance_and_scene_fail_closed(self):
        for mutation in ('confirmation', 'translation', 'scene', 'current'):
            value = bound(history=['Original line.'])
            if mutation == 'confirmation': value['context'][0]['source_provenance']['confirmation'] = 'automatic'
            if mutation == 'translation': value['context'][0]['translation_text'] = 'previous Turkish'
            if mutation == 'scene': value['context'][0]['scene_id'] = 999
            if mutation == 'current': value['context'][0]['sample_id'] = value['sample_id']
            value['context_sha256'] = worker.digest(value['context'])
            value['binding'] = worker.digest({k: v for k, v in value.items() if k != 'binding'})
            with self.subTest(mutation=mutation), self.assertRaises(ValueError):
                worker.prepare_request(config(), value)

    def test_fake_ollama_exact_wire_and_digest(self):
        cfg = config(); value = bound(cfg, ['Do not leave.'])
        calls = []
        def fake(kind, path, body=None, key=None):
            calls.append((kind, path, body))
            if path == '/api/tags': return {'models': [{'name': cfg['model'], 'digest': cfg['model_digest']}]}
            return {'model': cfg['model'], 'done': True, 'done_reason': 'stop', 'eval_count': 8,
                    'message': {'role': 'assistant', 'content': 'Ã„Â°ki anahtarÃ„Â± sakla.'}}
        with patch.object(worker, 'http_json', side_effect=fake):
            self.assertEqual(worker.infer(cfg, value)['status'], 'ok')
        body = calls[-1][2]
        self.assertIs(body['think'], False); self.assertIs(body['stream'], False)
        self.assertEqual(body['options'], worker.OPTIONS)
        self.assertEqual(body['keep_alive'], '60s')
        self.assertEqual(json.loads(body['messages'][1]['content']),
                         {'earlier_confirmed_sources': ['Do not leave.'], 'current_source': value['source_text']})
        with patch.object(worker, 'http_json', return_value={'models': []}):
            with self.assertRaisesRegex(ValueError, 'model_digest_changed'): worker.infer(cfg, value)

    def test_local_metrics_exact_and_invalid_rejected(self):
        cfg = config(); value = bound(cfg)
        base = {'model': cfg['model'], 'done': True, 'done_reason': 'stop', 'eval_count': 5,
                'message': {'role': 'assistant', 'content': 'Sakla.'}}
        metrics = {name: i + 5 for i, name in enumerate(worker.OLLAMA_METRICS)}
        with patch.object(worker, 'http_json', side_effect=[
                {'models': [{'name': cfg['model'], 'digest': cfg['model_digest']}]}, {**base, **metrics}]):
            result = worker.infer(cfg, value)
            for name, expected in metrics.items(): self.assertEqual(result[name], expected)
        for invalid in (-1, True, 1.5, float('nan'), '10'):
            with self.subTest(invalid_type=type(invalid).__name__), patch.object(worker, 'http_json', side_effect=[
                    {'models': [{'name': cfg['model'], 'digest': cfg['model_digest']}]},
                    {**base, 'load_duration': invalid}]), self.assertRaisesRegex(ValueError, 'invalid_output'):
                worker.infer(cfg, value)

    def test_truncated_extra_and_empty_outputs(self):
        cfg = config(); value = bound(cfg)
        good = {'model': cfg['model'], 'done': True, 'done_reason': 'stop', 'eval_count': 5,
                'message': {'role': 'assistant', 'content': 'Sakla.'}}
        for field, change in [('done_reason', 'length'), ('eval_count', 512), ('done', False),
                              ('message', {'role': 'assistant', 'content': ''}),
                              ('message', {'role': 'assistant', 'content': 'Sakla.', 'tool_calls': [{}]})]:
            result = {**good, field: change}
            with self.subTest(field=field), patch.object(worker, 'http_json', side_effect=[
                    {'models': [{'name': cfg['model'], 'digest': cfg['model_digest']}]}, result]), self.assertRaises(ValueError):
                worker.infer(cfg, value)

    def test_gemini_missing_key_no_request_and_exact_body(self):
        cfg = {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'gemini',
               'model': 'gemini-3.1-flash-lite', 'endpoint': worker.GEMINI_ENDPOINT,
               'key_file': str(Path(__file__).resolve().parents[1] / 'build/translation-context/credentials/absent-test-key'),
               'free_project_confirmed': True}
        value = bound(cfg)
        with patch.object(worker, 'http_json') as http, patch.object(Path, 'is_file', return_value=False):
            with self.assertRaisesRegex(ValueError, 'credential_missing'): worker.infer(cfg, value)
            http.assert_not_called()
        response = {'modelVersion': 'gemini-3.1-flash-lite', 'candidates': [{'finishReason': 'STOP', 'content': {'parts': [{'text': 'Ã„Â°ki anahtarÃ„Â± sakla.'}]}}]}
        with patch.object(Path, 'is_file', return_value=True), patch.object(Path, 'open', unittest.mock.mock_open(read_data=b'fake_key_12345678901234567890')), patch.object(worker, 'http_json', return_value=response) as http:
            self.assertEqual(worker.infer(cfg, value)['status'], 'ok')
            body = http.call_args.args[2]
            self.assertNotIn('tools', body)
            self.assertEqual(body['generationConfig'], {'temperature': 0, 'maxOutputTokens': 512, 'candidateCount': 1})
        original = worker.fingerprint(cfg); cfg['key_file'] += '-other'
        self.assertEqual(worker.fingerprint(cfg), original)

    def test_opaque_gemini_key_and_header_injection(self):
        cfg = {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'gemini',
               'model': 'gemini-3.1-flash-lite', 'endpoint': worker.GEMINI_ENDPOINT,
               'key_file': 'unused-fixture', 'free_project_confirmed': True}
        response = {'modelVersion': cfg['model'], 'candidates': [{'finishReason': 'STOP',
                    'content': {'parts': [{'text': 'Sakla.'}]}}]}
        opaque = b'AQ.fake-period.opaque-fixture-token'
        with patch.object(Path, 'is_file', return_value=True), patch.object(Path, 'open', unittest.mock.mock_open(read_data=opaque + b'\r\n')), patch.object(worker, 'http_json', return_value=response) as http:
            self.assertEqual(worker.infer(cfg, bound(cfg))['status'], 'ok')
            self.assertEqual(http.call_args.args[3], opaque.decode('ascii'))
        for invalid in (b'AQ.fake-period.opaque\r\nInjected: value', b'AQ.fake-period.opaque token',
                        b'AQ.fake-period.opaque\t', b' ' + opaque, b'a' * 257):
            with self.subTest(length=len(invalid)), patch.object(Path, 'is_file', return_value=True), patch.object(Path, 'open', unittest.mock.mock_open(read_data=invalid)), patch.object(worker, 'http_json') as http:
                with self.assertRaisesRegex(ValueError, '^credential_invalid$'):
                    worker.infer(cfg, bound(cfg))
                http.assert_not_called()

    def test_gemini_finish_and_parts_reject(self):
        cfg = {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'gemini',
               'model': 'gemini-3.1-flash-lite', 'endpoint': worker.GEMINI_ENDPOINT,
               'key_file': 'unused-fixture', 'free_project_confirmed': True}
        cases = [
            {'finishReason': 'MAX_TOKENS', 'content': {'parts': [{'text': 'partial'}]}},
            {'finishReason': 'SAFETY', 'content': {'parts': [{'text': 'blocked'}]}},
            {'finishReason': 'STOP', 'content': {'parts': [{'text': 'one'}, {'text': 'two'}]}},
            {'finishReason': 'STOP', 'content': {'parts': [{'text': 'one', 'thought': True}]}},
            {'finishReason': 'STOP', 'content': {'parts': [{'text': ''}]}},
            {'finishReason': 'STOP', 'content': {'parts': [{'functionCall': {}}]}},
        ]
        for candidate in cases:
            with self.subTest(reason=candidate['finishReason']), patch.object(Path, 'is_file', return_value=True), patch.object(Path, 'open', unittest.mock.mock_open(read_data=b'fake_key_12345678901234567890')), patch.object(worker, 'http_json', return_value={'modelVersion': cfg['model'], 'candidates': [candidate]}):
                with self.assertRaises(ValueError): worker.infer(cfg, bound(cfg))

    def test_safe_status_codes_and_turkish_labels(self):
        for status, expected in [(429, 'quota_exhausted'), (401, 'auth_failed'), (403, 'auth_failed'),
                                 (404, 'model_unavailable'), (503, 'provider_unavailable')]:
            with self.subTest(status=status), patch.object(worker.http.client, 'HTTPConnection') as conn:
                response = conn.return_value.getresponse.return_value
                response.status = status
                response.read.return_value = b'{}'
                with self.assertRaisesRegex(ValueError, '^' + expected + '$'):
                    worker.http_json('ollama', '/api/chat', {})
                response.read.assert_called_once_with(65537)
                self.assertEqual(conn.return_value.request.call_count, 1)
        for text in ('\u00c7eviri: Sakla.', 'T\u00fcrk\u00e7e \u00e7eviri: Sakla.'):
            with self.assertRaisesRegex(ValueError, 'invalid_output'): worker.output_text(text)

    def test_error_metadata_bounded_sanitized_and_safety_distinct(self):
        with patch.object(worker.http.client, 'HTTPConnection') as conn:
            response = conn.return_value.getresponse.return_value
            response.status = 503
            response.read.return_value = b'{"error":{"code":503,"status":"UNAVAILABLE","message":"private dialogue and secret"}}'
            with self.assertRaises(worker.SafeProviderError) as caught:
                worker.http_json('ollama', '/api/chat', {})
            self.assertEqual(str(caught.exception), 'provider_unavailable')
            self.assertEqual(caught.exception.metadata, {'http_status': 503, 'api_error_status': 'UNAVAILABLE'})
            self.assertNotIn('private', repr(caught.exception.metadata))
            response.read.assert_called_once_with(65537)
            response.read.return_value = b'x' * 65537
            with self.assertRaises(worker.SafeProviderError) as caught:
                worker.http_json('ollama', '/api/chat', {})
            self.assertEqual(caught.exception.metadata, {'http_status': 503})
        cfg = {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'gemini',
               'model': 'gemini-3.1-flash-lite', 'endpoint': worker.GEMINI_ENDPOINT,
               'key_file': 'unused-fixture', 'free_project_confirmed': True}
        for response in ({'promptFeedback': {'blockReason': 'PROHIBITED_CONTENT'}},
                         {'candidates': [{'finishReason': 'SAFETY'}]}):
            with patch.object(Path, 'is_file', return_value=True), patch.object(Path, 'open', unittest.mock.mock_open(read_data=b'fake_key_12345678901234567890')), patch.object(worker, 'http_json', return_value=response) as http:
                with self.assertRaises(worker.SafeProviderError) as caught:
                    worker.infer(cfg, bound(cfg))
                self.assertEqual(str(caught.exception), 'safety_blocked')
                self.assertEqual(caught.exception.metadata['http_status'], 200)
                self.assertIn(caught.exception.metadata['safety_reason'], worker.SAFETY_REASONS)
                self.assertEqual(http.call_count, 1)

    def test_retry_v2_identical_payload_and_budget(self):
        clock = [100.0]; calls = []
        body = {'contents': [{'parts': [{'text': 'fixed fixture'}]}]}
        snapshot = copy.deepcopy(body)
        def fake(kind, path, sent, key, deadline=None):
            calls.append((copy.deepcopy(sent), deadline))
            clock[0] += .2
            if len(calls) == 1:
                raise worker.SafeProviderError('provider_unavailable', http_status=503, api_error_status='UNAVAILABLE')
            return {'fixture': True}
        with patch.object(worker.time, 'monotonic', side_effect=lambda: clock[0]), patch.object(worker.time, 'sleep', side_effect=lambda seconds: clock.__setitem__(0, clock[0] + seconds)), patch.object(worker, 'http_json', side_effect=fake):
            result, telemetry = worker.gemini_request(body, 'fake-token', 'transient_retry_v2')
        self.assertTrue(result['fixture'])
        self.assertEqual([call[0] for call in calls], [snapshot, snapshot])
        self.assertEqual(body, snapshot)
        self.assertEqual(telemetry['attempt_count'], 2)
        self.assertEqual(telemetry['attempt_status'], ['provider_unavailable', 'ok'])
        self.assertEqual(telemetry['attempt_ms'], [200, 200])
        self.assertAlmostEqual(calls[0][1], 103.5)
        self.assertAlmostEqual(calls[1][1], 103.95)

    def test_retry_v2_exclusions_timeout_and_cancel(self):
        for code, status in [('quota_exhausted', 429), ('auth_failed', 401), ('auth_failed', 403),
                             ('model_unavailable', 404), ('provider_unavailable', 501),
                             ('invalid_output', 200), ('output_truncated', 200), ('safety_blocked', 200)]:
            with self.subTest(code=code, status=status), patch.object(worker, 'http_json', side_effect=worker.SafeProviderError(code, http_status=status)) as http:
                with self.assertRaises(worker.SafeProviderError) as caught:
                    worker.gemini_request({}, 'fake-token', 'transient_retry_v2')
                self.assertEqual(http.call_count, 1)
                self.assertEqual(caught.exception.metadata['attempt_count'], 1)
        for api_status in ('RESOURCE_EXHAUSTED', 'PERMISSION_DENIED', 'UNAUTHENTICATED'):
            with self.subTest(api_status=api_status), patch.object(worker, 'http_json', side_effect=worker.SafeProviderError('provider_unavailable', http_status=503, api_error_status=api_status)) as http:
                with self.assertRaises(worker.SafeProviderError):
                    worker.gemini_request({}, 'fake-token', 'transient_retry_v2')
                self.assertEqual(http.call_count, 1)
        clock = [0.0]; deadlines = []
        def timeout(kind, path, body, key, deadline=None):
            deadlines.append(deadline); clock[0] = deadline
            raise worker.SafeProviderError('request_timeout')
        with patch.object(worker.time, 'monotonic', side_effect=lambda: clock[0]), patch.object(worker.time, 'sleep', side_effect=lambda seconds: clock.__setitem__(0, clock[0] + seconds)), patch.object(worker, 'http_json', side_effect=timeout):
            with self.assertRaisesRegex(worker.SafeProviderError, '^request_timeout$') as caught:
                worker.gemini_request({}, 'fake-token', 'transient_retry_v2')
            self.assertEqual(deadlines, [3.5, 7.25])
            self.assertEqual(caught.exception.metadata['attempt_ms'], [3500, 3500])
            self.assertLessEqual(clock[0], 8)
        import threading
        cancel = threading.Event(); cancel.set()
        with patch.object(worker, 'http_json') as http:
            with self.assertRaisesRegex(worker.SafeProviderError, '^cancelled$'):
                worker.gemini_request({}, 'fake-token', 'transient_retry_v2', cancel)
            http.assert_not_called()
        cancel.clear()
        def fail_then_cancel(*args, **kwargs):
            cancel.set()
            raise worker.SafeProviderError('provider_unavailable', http_status=500)
        with patch.object(worker, 'http_json', side_effect=fail_then_cancel) as http:
            with self.assertRaisesRegex(worker.SafeProviderError, '^cancelled$'):
                worker.gemini_request({}, 'fake-token', 'transient_retry_v2', cancel)
            self.assertEqual(http.call_count, 1)

    def test_runtime_fingerprint_default_preserved_and_v2_bound(self):
        cfg = config(); cfg['provider_kind'] = 'gemini'; cfg['model'] = 'gemini-3.1-flash-lite'
        cfg['endpoint'] = worker.GEMINI_ENDPOINT
        baseline = worker.fingerprint(cfg)
        cfg['runtime_policy'] = 'single_attempt_v1'
        self.assertEqual(worker.fingerprint(cfg), baseline)
        cfg['runtime_policy'] = 'transient_retry_v2'
        self.assertNotEqual(worker.fingerprint(cfg), baseline)

    def test_http_timeout_safe_code_without_retry(self):
        with patch.object(worker.http.client, 'HTTPConnection') as conn:
            conn.return_value.getresponse.side_effect = TimeoutError('private diagnostics')
            with self.assertRaisesRegex(ValueError, '^request_timeout$'):
                worker.http_json('ollama', '/api/chat', {})
            self.assertEqual(conn.return_value.request.call_count, 1)
            conn.return_value.close.assert_called_once()
            self.assertIn('request_timeout', worker.SAFE_CODES)

    def test_http_no_redirect_and_read_cap(self):
        for status, raw in [(302, b'{}'), (200, b'x' * 65537), (200, b'{"x":1,"x":2}')]:
            with patch.object(worker.http.client, 'HTTPConnection') as conn:
                response = conn.return_value.getresponse.return_value
                response.status = status; response.read.return_value = raw
                with self.assertRaises(ValueError): worker.http_json('ollama', '/api/chat', {'x': 1})
                self.assertEqual(conn.return_value.request.call_count, 1)
                conn.return_value.close.assert_called_once()

    def test_supervisor_strict_actual_context_binding(self):
        with tempfile.TemporaryDirectory() as tmp:
            cfg = config(); path = Path(tmp) / 'config.json'; path.write_text(json.dumps(cfg), encoding='utf-8')
            instance = provider.create_provider(path); value = bound(cfg, ['Earlier.'])
            prepared = instance.prepare_request(value)
            for wrong in (False, True):
                response = {'binding': value['binding'], 'provider': 'ollama', 'provider_kind': 'ollama',
                            'provider_fingerprint': instance.fingerprint, 'context_capable': True,
                            'context_used': True, 'status': 'ok', 'load_duration': 1234, 'translation_text': 'Ã„Â°ki anahtarÃ„Â± sakla.',
                            **{k: prepared[k] for k in worker.SENT_FIELDS if k != 'sent_context'}}
                if wrong: response['sent_context_count'] = 0
                result = {'status': 'ok', 'payload': json.dumps(response).encode(), 'latency_ms': 1,
                          'assigned_before_resume': True, 'cleanup_verified': True}
                with patch.object(provider, 'run_contained', return_value=result):
                    self.assertTrue(instance.start(value)); instance._thread.join(3)
                    complete = instance.poll()
                    self.assertEqual(complete['status'], 'backend_error' if wrong else 'ok')
                    self.assertEqual('translation_text' in complete, not wrong)
                    if not wrong: self.assertEqual(complete['load_duration'], 1234)
            instance.close(); self.assertFalse(instance.start(value))

    def test_v2_supervisor_parent_budget_and_error_metadata(self):
        cfg = {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'gemini',
               'model': 'gemini-3.1-flash-lite', 'endpoint': worker.GEMINI_ENDPOINT,
               'key_file': str(Path(__file__).resolve().parents[1] / 'build/translation-context/credentials/absent-test-key'),
               'free_project_confirmed': True, 'runtime_policy': 'transient_retry_v2'}
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'; path.write_text(json.dumps(cfg), encoding='utf-8')
            instance = provider.create_provider(path); value = bound(cfg, ['Earlier.'])
            prepared = instance.prepare_request(value)
            response = {'binding': value['binding'], 'provider': 'gemini', 'provider_kind': 'gemini',
                        'provider_fingerprint': instance.fingerprint, 'context_capable': True,
                        'context_used': False, 'status': 'provider_unavailable', 'http_status': 503,
                        'api_error_status': 'UNAVAILABLE', 'raw_message': 'never propagate',
                        'runtime_policy': 'transient_retry_v2', 'attempt_count': 2,
                        'attempt_ms': [100, 100], 'attempt_status': ['provider_unavailable'] * 2,
                        **{k: prepared[k] for k in worker.SENT_FIELDS if k != 'sent_context'}}
            result = {'status': 'ok', 'payload': json.dumps(response).encode(), 'latency_ms': 1,
                      'assigned_before_resume': True, 'cleanup_verified': True}
            with patch.object(provider, 'run_contained', return_value=result) as run:
                instance.start(value); instance._thread.join(3); complete = instance.poll()
                self.assertEqual(run.call_args.kwargs['timeout'], 8)
                self.assertEqual(complete['http_status'], 503)
                self.assertEqual(complete['api_error_status'], 'UNAVAILABLE')
                self.assertEqual(complete['attempt_count'], 2)
                self.assertNotIn('raw_message', complete)
                self.assertNotIn('translation_text', complete)
            response['binding'] = '0' * 64
            result['payload'] = json.dumps(response).encode()
            with patch.object(provider, 'run_contained', return_value=result):
                instance.start(value); instance._thread.join(3)
                self.assertEqual(instance.poll()['status'], 'backend_error')
            instance.close()

    @unittest.skipUnless(os.name == 'nt', 'Windows Job')
    def test_real_worker_missing_credentials(self):
        if (Path(__file__).resolve().parents[1] / 'build/translation-context/gemini.disabled').exists():
            self.skipTest('Real Gemini stop switch remains in place')
        root = Path(__file__).resolve().parents[1]
        cfg = {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'gemini',
               'model': 'gemini-3.1-flash-lite', 'endpoint': worker.GEMINI_ENDPOINT,
               'key_file': str(root / 'build/translation-context/credentials/absent-test-key'),
               'free_project_confirmed': True}
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'config.json'; path.write_text(json.dumps(cfg), encoding='utf-8')
            instance = provider.create_provider(path)
            instance.start(bound(cfg)); instance._thread.join(10)
            self.assertFalse(instance.active)
            result = instance.poll()
            self.assertEqual(result['status'], 'credential_missing')
            self.assertTrue(result['assigned_before_resume']); self.assertTrue(result['cleanup_verified'])
            self.assertFalse(result['context_used'])


if __name__ == '__main__': unittest.main()
