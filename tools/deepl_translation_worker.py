"""Single-attempt DeepL adapter; credentials and raw errors stay in this child."""
import json
from pathlib import Path
import sys
import time

# -I omits the script directory; add only this repository's trusted sibling tools.
sys.path.insert(0, str(Path(__file__).resolve().parent))

import deepl_winhttp
import translation_terms

from context_translation_worker import (SENT_FIELDS, digest, valid_text, pairs,
                                        request_fingerprint, validate_request)

ENDPOINT = 'https://api.deepl.com/v2/translate'
FREE_ENDPOINT = 'https://api-free.deepl.com/v2/translate'
ENDPOINT_HOSTS = {ENDPOINT: 'api.deepl.com', FREE_ENDPOINT: 'api-free.deepl.com'}
MODEL_TYPE = 'quality_optimized'
ACTUAL_MODEL_TYPES = {'quality_optimized', 'latency_optimized'}
KEY_FILE = Path(__file__).resolve().parents[1] / 'build/translation-context/credentials/deepl-api-key.local.txt'
MAX_BODY = 3072
MAX_EARLIER_SOURCES = 4
ERROR_CODES = {'unsupported_model_type', 'model_type_not_supported', 'invalid_content_type',
               'invalid_argument', 'quota_exceeded', 'authorization_failed', 'too_many_requests'}
SAFE_CODES = {'credential_missing', 'credential_invalid', 'input_too_long', 'invalid_output',
              'unsupported_model_type', 'auth_failed', 'rate_limited', 'quota_exhausted',
              'provider_unavailable', 'provider_http_error', 'invalid_argument',
              'request_timeout', 'network_error', 'tls_error', 'http_response_bound', 'backend_error', 'protocol_error', 'endpoint_key_mismatch'}


class DeepLError(ValueError):
    """Safe typed failure: numeric HTTP code and a fixed error enum only."""
    def __init__(self, code, **metadata):
        super().__init__(code)
        self.metadata = safe_metadata(metadata)


def safe_metadata(value):
    result = {}
    code = value.get('http_status')
    if type(code) is int and 100 <= code <= 599:
        result['http_status'] = code
    error_code = value.get('api_error_code')
    if isinstance(error_code, str) and error_code in ERROR_CODES:
        result['api_error_code'] = error_code
    native_error = value.get('winhttp_error_code')
    if type(native_error) is int and 0 <= native_error <= 0xFFFFFFFF:
        result['winhttp_error_code'] = native_error
    return result


def load_config(path):
    path = Path(path)
    if not path.is_absolute():
        raise ValueError('absolute_config_required')
    with path.open('rb') as stream:
        raw = stream.read(65537)
    if len(raw) > 65536:
        raise ValueError('config_bound')
    config = json.loads(raw, object_pairs_hook=pairs)
    required = {'schema_version', 'python_executable', 'provider_kind', 'endpoint',
                'model_type', 'key_file', 'developer_trial_confirmed'}
    if not isinstance(config, dict) or not required <= set(config) <= required | {'transport', 'context', 'terms_file'} or type(config['schema_version']) is not int or config['schema_version'] != 1 or config['provider_kind'] != 'deepl':
        raise ValueError('config_schema')
    if config.get('transport', 'oneshot') not in {'oneshot', 'persistent'}:
        raise ValueError('config_schema')
    if config.get('context', 'on') not in {'on', 'off'}:
        raise ValueError('config_schema')
    if config['endpoint'] not in ENDPOINT_HOSTS or config['model_type'] not in ACTUAL_MODEL_TYPES or config['developer_trial_confirmed'] is not True:
        raise ValueError('developer_trial_required')
    python = Path(config['python_executable'])
    if not python.is_absolute() or not python.is_file():
        raise ValueError('config_python')
    key = Path(config['key_file'])
    if not key.is_absolute() or key.resolve() != KEY_FILE.resolve():
        raise ValueError('credential_path')
    if 'terms_file' in config:
        terms = Path(config['terms_file'])
        if not terms.is_absolute():
            raise ValueError('config_schema')
        # Read once: the fingerprint and every request use the same terms.
        config['terms'] = translation_terms.load(terms)
    return config


def fingerprint(config):
    terms = {'terms': config['terms'], 'terms_policy': 'xml_ignore_v1'} if config.get('terms') else {}
    return digest({**terms, 'adapter': 'deepl_context_v1', 'provider_kind': 'deepl',
                   'endpoint': config['endpoint'], 'model_type': config['model_type'],
                   'source_language': 'EN', 'target_language': 'TR', 'text_items': 1,
                   'context_policy': 'earlier-confirmed-original-same-scene-v1',
                   'context_join': '\n', 'max_earlier_sources': MAX_EARLIER_SOURCES, 'max_body_bytes': MAX_BODY,
                   'context_mode': config.get('context', 'on'),
                   'split_sentences': 'nonewlines',
                   'actual_model_policy': sorted(ACTUAL_MODEL_TYPES), 'unknown_actual_model': 'protocol_error',
                   'show_billed_characters': True, 'runtime_policy': 'single_attempt_v1',
                   'network_deadline_seconds': 6, 'owned_deadline_seconds': 2.5, 'timeout_retry': 1,
                   'developer_trial_confirmed': config['developer_trial_confirmed'],
                   'transport': deepl_winhttp.VERSION, 'tls_validation': 'windows_native_defaults',
                   'proxy': 'none', 'redirects': 'never', 'windows_autologon': 'disabled',
                   'authentication_negotiation': 'disabled',
                   'endpoint_key_policy': 'explicit_host_suffix_match_v1'})


def request_body(source, history, model_type=MODEL_TYPE):
    return {'text': [source], 'source_lang': 'EN', 'target_lang': 'TR',
            'context': '\n'.join(history), 'model_type': model_type,
            'split_sentences': 'nonewlines', 'show_billed_characters': True}


def encode_body(body):
    return json.dumps(body, ensure_ascii=False, separators=(',', ':'), allow_nan=False).encode('utf-8')


def prepare_request(config, request):
    value = validate_request(request)
    if value['provider_fingerprint'] != fingerprint(config):
        raise ValueError('provider_changed')
    history = [item['source_text'] for item in value['context']][-MAX_EARLIER_SOURCES:]
    if config.get('context', 'on') == 'off':
        history = []
    while len(encode_body(request_body(value['source_text'], history, config['model_type']))) > MAX_BODY:
        if not history:
            raise ValueError('input_too_long')
        history.pop(0)
    prepared = {**value, 'sent_context': history, 'sent_context_sha256': digest(history),
                'sent_context_count': len(history), 'request_fingerprint': request_fingerprint(value, history)}
    if any(name in request and request[name] != prepared[name] for name in SENT_FIELDS):
        raise ValueError('sent_context_binding')
    return prepared


def transport_request(data, key, endpoint=ENDPOINT):
    if endpoint not in ENDPOINT_HOSTS:
        raise ValueError('endpoint_key_mismatch')
    return deepl_winhttp.post(data, key, timeout_seconds=6, host=ENDPOINT_HOSTS[endpoint])


def http_json(body, key, endpoint=ENDPOINT):
    """One native HTTPS POST. No redirect, proxy, retry or host fallback."""
    data = encode_body(body)
    if len(data) > MAX_BODY:
        raise ValueError('input_too_long')
    try:
        status, raw = transport_request(data, key, endpoint)
    except deepl_winhttp.WinHttpError as error:
        raise DeepLError(str(error), winhttp_error_code=error.winerror) from None
    return decode_response(status, raw)


def decode_response(status, raw):
    if len(raw) > 65536:
        raise ValueError('http_response_bound')
    if status != 200:
        code = ('auth_failed' if status in {401, 403} else
                'rate_limited' if status == 429 else
                'quota_exhausted' if status == 456 else
                'invalid_argument' if status == 400 else
                'provider_unavailable' if 500 <= status <= 599 else 'provider_http_error')
        metadata = {'http_status': status}
        try:
            error = json.loads(raw, object_pairs_hook=pairs)
            if isinstance(error, dict) and isinstance(error.get('code'), str) and error['code'] in ERROR_CODES:
                metadata['api_error_code'] = error['code']
                if error['code'] in {'unsupported_model_type', 'model_type_not_supported'}:
                    code = 'unsupported_model_type'
        except (ValueError, TypeError, UnicodeError):
            pass
        raise DeepLError(code, **metadata)
    result = json.loads(raw, object_pairs_hook=pairs)
    if not isinstance(result, dict):
        raise ValueError('invalid_output')
    return result


def read_key(config):
    """Child only. Opaque printable ASCII; never inspect key content in the parent."""
    path = Path(config['key_file'])
    if not path.is_file():
        raise ValueError('credential_missing')
    with path.open('rb') as stream:
        raw = stream.read(513)
    try:
        key = raw.decode('ascii').strip('\r\n')
    except UnicodeError:
        raise ValueError('credential_invalid') from None
    if len(raw) > 512 or not 16 <= len(key) <= 256 or any(not 33 <= ord(ch) <= 126 for ch in key):
        raise ValueError('credential_invalid')
    if config['endpoint'] not in ENDPOINT_HOSTS or key.endswith(':fx') != (config['endpoint'] == FREE_ENDPOINT):
        raise ValueError('endpoint_key_mismatch')
    return key



def output_text(text):
    """DeepL's single structured text field needs bounds, not LLM heuristics."""
    if not valid_text(text, 16384):
        raise ValueError('invalid_output')
    return text


def infer(config, request):
    request = prepare_request(config, request)
    key = read_key(config)
    started = time.monotonic()
    marked = translation_terms.mark(request['source_text'], config.get('terms', []))
    body = request_body(marked or request['source_text'], request['sent_context'], config['model_type'])
    if marked:
        body.update(tag_handling='xml', ignore_tags=[translation_terms.TAG])
        while len(encode_body(body)) > MAX_BODY and body['context']:
            body['context'] = body['context'].partition('\n')[2]
    result = http_json(body, key, config['endpoint'])
    translations = result.get('translations')
    if not isinstance(translations, list) or len(translations) != 1 or not isinstance(translations[0], dict):
        raise ValueError('invalid_output')
    translation = translations[0]
    text = output_text(translation.get('text'))
    if marked:
        text = output_text(translation_terms.unmark(text))
    model = translation.get('model_type_used')
    if not isinstance(model, str) or model not in ACTUAL_MODEL_TYPES:
        raise ValueError('protocol_error')
    metadata = {'model_type_used': model, 'model_type_requested': config['model_type']}
    if 'billed_characters' in translation:
        billed = translation['billed_characters']
        if type(billed) is not int or not 0 <= billed <= 2**63 - 1:
            raise ValueError('invalid_output')
        metadata['billed_characters'] = billed
    return {'status': 'ok', 'translation_text': text, **metadata,
            'inference_ms': round((time.monotonic() - started) * 1000)}



def usage(config):
    """Owned-child usage preflight: no source text and no plan/quota assumptions."""
    key = read_key(config)
    try:
        status, raw = deepl_winhttp.usage(key, timeout_seconds=6, host=ENDPOINT_HOSTS[config['endpoint']])
    except deepl_winhttp.WinHttpError as error:
        raise DeepLError(str(error), winhttp_error_code=error.winerror) from None
    result = decode_response(status, raw)
    count, limit = result.get('character_count'), result.get('character_limit')
    if any(type(value) is not int or not 0 <= value <= 2**63 - 1 for value in (count, limit)):
        raise ValueError('protocol_error')
    return {'status': 'ok', 'http_status': status, 'character_count': count,
            'character_limit': limit, 'remaining': max(0, limit - count)}


def handle(config, raw):
    """Process one raw JSON request and return a response dict; never raises."""
    response = {'status': 'backend_error'}
    try:
        if len(raw) > 32768:
            raise ValueError('request_bound')
        request = prepare_request(config, json.loads(raw, object_pairs_hook=pairs))
        response = {'schema_version': 1, 'binding': request['binding'], 'provider': 'deepl',
                    'provider_kind': 'deepl', 'provider_fingerprint': fingerprint(config),
                    'context_capable': True, 'context_used': False,
                    **{name: request[name] for name in SENT_FIELDS if name != 'sent_context'},
                    'status': 'backend_error'}
        try:
            response.update(infer(config, request))
            response['context_used'] = bool(request['sent_context'])
        except ValueError as error:
            response['status'] = str(error) if str(error) in SAFE_CODES else 'backend_error'
            if isinstance(error, DeepLError):
                response.update(error.metadata)
    except ValueError as error:
        response['status'] = str(error) if str(error) in SAFE_CODES else 'backend_error'
        if isinstance(error, DeepLError):
            response.update(error.metadata)
    except Exception:
        pass
    return response


def serve(config):
    """Persistent mode: one request per stdin line, one response per stdout line."""
    for line in sys.stdin.buffer:
        line = line.strip()
        if not line:
            continue
        sys.stdout.buffer.write(json.dumps(handle(config, line), ensure_ascii=False).encode('utf-8') + b'\n')
        sys.stdout.buffer.flush()
    return 0


def main():
    response = {'status': 'backend_error'}
    try:
        config = load_config(sys.argv[1])
        if Path(sys.executable).resolve() != Path(config['python_executable']).resolve():
            raise ValueError('interpreter_binding')
        if len(sys.argv) == 3 and sys.argv[2] == '--usage':
            response = usage(config)
            sys.stdout.buffer.write(json.dumps(response).encode('utf-8'))
            return 0
        if len(sys.argv) == 3 and sys.argv[2] == '--serve':
            return serve(config)
        if len(sys.argv) != 2:
            raise ValueError('protocol_error')
        raw = sys.stdin.buffer.read(32769)
        response = handle(config, raw)
    except ValueError as error:
        response['status'] = str(error) if str(error) in SAFE_CODES else 'backend_error'
        if isinstance(error, DeepLError):
            response.update(error.metadata)
    except Exception:
        pass
    sys.stdout.buffer.write(json.dumps(response, ensure_ascii=False).encode('utf-8'))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
