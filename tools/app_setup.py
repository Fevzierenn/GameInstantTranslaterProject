"""Setup helper for the home screen. Prints key=value lines, never the key.

status    offline: configuration paths, provider fingerprint, key presence
usage     one DeepL usage request with the saved key (no text is sent)
save-key  read a key from stdin, verify it with DeepL, then store it
"""
import json
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import deepl_translation_worker as worker  # noqa: E402
import deepl_winhttp  # noqa: E402

CONFIG = worker.KEY_FILE.parents[1] / 'deepl.json'


def default_config():
    return {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'deepl',
            'endpoint': worker.FREE_ENDPOINT, 'model_type': worker.MODEL_TYPE,
            'key_file': str(worker.KEY_FILE), 'developer_trial_confirmed': True,
            'transport': 'persistent', 'context': 'on'}


def write(path, data):
    """Replace a file in one step, so an interruption keeps the old content."""
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + '.new.local.txt')
    temporary.write_bytes(data)
    os.replace(temporary, path)


def status():
    if not CONFIG.is_file():
        return {'key': 'missing'}
    config = worker.load_config(str(CONFIG))
    try:
        worker.read_key(config)
        key = 'present'
    except ValueError as error:
        key = 'missing' if str(error) == 'credential_missing' else 'invalid'
    return {'key': key, 'python': config['python_executable'], 'config': str(CONFIG),
            'bootstrap': str(Path(worker.__file__).resolve()),
            'fingerprint': worker.fingerprint(config), 'context': config.get('context', 'on')}


def usage():
    result = worker.usage(worker.load_config(str(CONFIG)))
    return {'remaining': result['remaining'], 'limit': result['character_limit']}


def save_key(raw):
    key = raw.decode('ascii', errors='replace').strip()
    if not 16 <= len(key) <= 256 or any(not 33 <= ord(char) <= 126 for char in key):
        raise ValueError('credential_invalid')
    config = worker.load_config(str(CONFIG)) if CONFIG.is_file() else default_config()
    config['endpoint'] = worker.FREE_ENDPOINT if key.endswith(':fx') else worker.ENDPOINT
    try:
        code, body = deepl_winhttp.usage(key, timeout_seconds=6, host=worker.ENDPOINT_HOSTS[config['endpoint']])
    except deepl_winhttp.WinHttpError as error:
        raise ValueError(str(error)) from None
    result = worker.decode_response(code, body)
    count, limit = int(result['character_count']), int(result['character_limit'])
    write(worker.KEY_FILE, key.encode('ascii'))
    write(CONFIG, json.dumps(config, indent=2).encode('utf-8'))
    return {'remaining': max(0, limit - count), 'limit': limit}


def main():
    command = sys.argv[1] if len(sys.argv) == 2 else ''
    try:
        if command == 'save-key':
            result = save_key(sys.stdin.buffer.read(1024))
        else:
            result = {'status': status, 'usage': usage}[command]()
    except (ValueError, KeyError, TypeError, OSError) as error:
        code = str(error)
        result = {'error': code if code in worker.SAFE_CODES else 'setup_failed'}
    sys.stdout.buffer.write(''.join(f'{name}={value}\n' for name, value in result.items()).encode('utf-8'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
