"""DeepL supervisor reusing the existing immutable UI-thread request lifecycle."""
import json
from pathlib import Path
import queue
import time

from context_translation_provider import ContextProviderSupervisor
from local_translation_provider import run_contained
from deepl_translation_worker import (ACTUAL_MODEL_TYPES, SAFE_CODES, SENT_FIELDS, fingerprint,
                                       load_config, output_text, pairs, prepare_request, safe_metadata)

# Live-reliability policy: fail fast, then one fresh-connection retry. The
# transient WinHTTP/TLS hang on the free endpoint is recovered almost always by
# a second attempt; two bounded attempts stay well inside a subtitle's on-screen time.
OWNED_DEADLINE = 2.5
TIMEOUT_RETRIES = 1


class DeepLProviderSupervisor(ContextProviderSupervisor):
    """One child at a time; inherited start/cancel/poll/close remain UI-thread owned."""
    context_capable = True
    provider_kind = 'deepl'

    def __init__(self, config_path):
        self.config_path = str(Path(config_path).resolve())
        self.config = load_config(self.config_path)
        self.fingerprint = fingerprint(self.config)
        self._thread = None
        self._cancel = None
        self._results = queue.SimpleQueue()
        self._closed = False

    def prepare_request(self, request):
        return prepare_request(self.config, request)

    def _execute(self, raw, cancel):
        """One-shot transport: a fresh Job-contained child, with one timeout retry."""
        command = [self.config['python_executable'], '-I',
                   str(Path(__file__).with_name('deepl_translation_worker.py')),
                   self.config_path]
        result = run_contained(command, raw, cancel, timeout=OWNED_DEADLINE)
        attempts = 0
        while result['status'] == 'timeout' and attempts < TIMEOUT_RETRIES and not cancel.is_set():
            attempts += 1
            time.sleep(0.4)  # let a transient WinHTTP/TLS stall clear before a fresh connection
            if cancel.is_set():
                break
            result = run_contained(command, raw, cancel, timeout=OWNED_DEADLINE)
        result['attempts'] = attempts + 1
        return result

    def _run(self, raw, request, cancel):
        completion = {'binding': request['binding'], 'provider': 'deepl', 'provider_kind': 'deepl',
                      'provider_fingerprint': self.fingerprint, 'context_capable': True,
                      'context_used': False,
                      **{name: request[name] for name in SENT_FIELDS if name != 'sent_context'},
                      'status': 'backend_error'}
        try:
            result = self._execute(raw, cancel)
            completion.update({name: result[name] for name in
                               ('status', 'latency_ms', 'assigned_before_resume', 'cleanup_verified')})
            if 'attempts' in result:
                completion['attempts'] = result['attempts']
            if result['status'] == 'ok':
                response = json.loads(result['payload'], object_pairs_hook=pairs)
                for name in ('binding', 'provider', 'provider_kind', 'provider_fingerprint',
                             'context_capable', 'sent_context_sha256', 'sent_context_count', 'request_fingerprint'):
                    if type(response.get(name)) is not type(completion[name]) or response.get(name) != completion[name]:
                        raise ValueError('response_identity')
                status = response.get('status')
                if status not in SAFE_CODES | {'ok'}:
                    raise ValueError('response_status')
                if type(response.get('context_used')) is not bool or (status == 'ok' and response['context_used'] != bool(request['sent_context'])):
                    raise ValueError('response_context')
                completion['status'] = status
                completion['context_used'] = response['context_used']
                completion.update(safe_metadata(response))
                if status == 'ok':
                    if response.get('model_type_used') not in ACTUAL_MODEL_TYPES or response.get('model_type_requested') != self.config['model_type']:
                        raise ValueError('response_model')
                    completion['translation_text'] = output_text(response.get('translation_text'))
                    completion['model_type_used'] = response['model_type_used']
                    completion['model_type_requested'] = self.config['model_type']
                    if 'billed_characters' in response:
                        billed = response['billed_characters']
                        if type(billed) is not int or not 0 <= billed <= 2**63 - 1:
                            raise ValueError('response_billing')
                        completion['billed_characters'] = billed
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


ProviderSupervisor = DeepLProviderSupervisor
