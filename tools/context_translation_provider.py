"""Context adapter using the existing bounded, pre-resume Windows Job transport."""
import json
from pathlib import Path
import queue
import re
import threading

from local_translation_provider import ProviderSupervisor as LocalProviderSupervisor, run_contained
from context_translation_worker import (SENT_FIELDS, SAFE_CODES, OLLAMA_METRICS, fingerprint, load_config,
                                        output_text, pairs, prepare_request, safe_error_metadata)


class ContextProviderSupervisor(LocalProviderSupervisor):
    """UI-thread owner; immutable snapshots and one owned child, no Tk calls."""
    context_capable = True

    def __init__(self, config_path):
        self.config_path = str(Path(config_path).resolve())
        self.config = load_config(self.config_path)
        self.provider_kind = self.config['provider_kind']
        self.fingerprint = fingerprint(self.config)
        self._thread = None
        self._cancel = None
        self._results = queue.SimpleQueue()
        self._closed = False

    def prepare_request(self, request):
        return prepare_request(self.config, request)

    def start(self, request):
        if self._closed or self.active:
            return False
        # JSON round trip isolates all caller-owned containers.
        raw = json.dumps(request, ensure_ascii=False, allow_nan=False).encode('utf-8')
        if len(raw) > 32768:
            raise ValueError('request_bound')
        frozen = self.prepare_request(json.loads(raw, object_pairs_hook=pairs))
        raw = json.dumps(frozen, ensure_ascii=False, allow_nan=False).encode('utf-8')
        if len(raw) > 32768:
            raise ValueError('request_bound')
        self._cancel = threading.Event()
        self._thread = threading.Thread(target=self._run, args=(raw, frozen, self._cancel),
                                        daemon=True, name='context_translation_supervisor')
        self._thread.start()
        return True

    def _run(self, raw, request, cancel):
        completion = {'binding': request['binding'], 'provider': self.provider_kind,
                      'provider_kind': self.provider_kind, 'provider_fingerprint': self.fingerprint,
                      'context_capable': True, 'context_used': False,
                      **{name: request[name] for name in SENT_FIELDS if name != 'sent_context'},
                      'status': 'backend_error'}
        try:
            result = run_contained([self.config['python_executable'], '-I',
                                   str(Path(__file__).with_name('context_translation_worker.py')),
                                   self.config_path], raw, cancel,
                                   timeout=8 if self.config.get('runtime_policy') == 'transient_retry_v2' else 60)
            completion.update({name: result[name] for name in
                               ('status', 'latency_ms', 'assigned_before_resume', 'cleanup_verified')})
            if result['status'] == 'ok':
                response = json.loads(result['payload'], object_pairs_hook=pairs)
                for name in ('binding', 'provider', 'provider_kind', 'provider_fingerprint',
                             'context_capable', 'sent_context_sha256',
                             'sent_context_count', 'request_fingerprint'):
                    if type(response.get(name)) is not type(completion[name]) or response.get(name) != completion[name]:
                        raise ValueError('response_identity')
                status = response.get('status')
                if status not in SAFE_CODES | {'ok', 'backend_error'}:
                    raise ValueError('response_status')
                if type(response.get('context_used')) is not bool or (status == 'ok' and response['context_used'] != bool(request['sent_context'])):
                    raise ValueError('response_context')
                completion['status'] = status
                completion['context_used'] = response['context_used']
                completion.update(safe_error_metadata(response))
                if status == 'ok':
                    completion['translation_text'] = output_text(response.get('translation_text'))
                    for name in ('model_version', 'model_digest'):
                        if name in response:
                            if name == 'model_digest' and response[name] != self.config.get('model_digest'):
                                raise ValueError('response_model_digest')
                            if not isinstance(response[name], str) or not re.fullmatch(r'[A-Za-z0-9_.:/-]{1,160}', response[name]):
                                raise ValueError('response_metadata')
                            completion[name] = response[name]
                    for name in OLLAMA_METRICS:
                        if name in response:
                            metric = response[name]
                            if type(metric) is not int or not 0 <= metric <= 2**63 - 1:
                                raise ValueError('response_metric')
                            completion[name] = metric
                    if type(response.get('inference_ms')) is int and response['inference_ms'] >= 0:
                        completion['inference_ms'] = response['inference_ms']
            if cancel.is_set():
                completion.pop('translation_text', None)
                completion['status'] = 'cancelled'
        except Exception:
            completion.pop('translation_text', None)
            completion['status'] = 'backend_error'
        completion['elapsed_ms'] = completion.get('latency_ms', 0)
        self._results.put(completion)


def create_provider(config_path):
    """Select explicit context kind; preserve legacy Argos configuration support."""
    with Path(config_path).open('rb') as stream:
        raw = stream.read(65537)
    if len(raw) > 65536:
        raise ValueError('config_bound')
    config = json.loads(raw, object_pairs_hook=pairs)
    if config.get('provider_kind') == 'deepl':
        if config.get('transport') == 'persistent':
            from deepl_persistent import PersistentDeepLProvider
            return PersistentDeepLProvider(config_path)
        from deepl_translation_provider import DeepLProviderSupervisor
        return DeepLProviderSupervisor(config_path)
    if 'provider_kind' not in config:
        return LocalProviderSupervisor(config_path)
    return ContextProviderSupervisor(config_path)


ProviderSupervisor = ContextProviderSupervisor
