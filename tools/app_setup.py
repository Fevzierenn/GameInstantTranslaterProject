"""Setup helper for the home screen. Prints key=value lines, never the key.

status [game]     offline: configuration paths, provider fingerprint, key presence
usage             one DeepL usage request with the saved key (no text is sent)
save-key          read a key from stdin, verify it with DeepL, then store it
save-terms game   read the game's names and fixed translations from stdin
history game [tr|en]  write the game's line history as a local web page
forget game       delete the game's line history and remembered translations

A game is a directory name such as p1 below config/local/profiles.
"""
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import deepl_translation_worker as worker  # noqa: E402
import deepl_winhttp  # noqa: E402
import line_records  # noqa: E402
import translation_terms  # noqa: E402

CONFIG = worker.KEY_FILE.parents[1] / 'deepl.json'
PROFILES = Path(__file__).resolve().parents[1] / 'config/local/profiles'


def default_config():
    return {'schema_version': 1, 'python_executable': sys.executable, 'provider_kind': 'deepl',
            'endpoint': worker.FREE_ENDPOINT, 'model_type': worker.MODEL_TYPE,
            'key_file': str(worker.KEY_FILE), 'developer_trial_confirmed': True,
            'transport': 'persistent', 'context': 'on'}


def profile(game):
    if not re.fullmatch('p[0-9]{1,6}', game):
        raise ValueError('setup_failed')
    return PROFILES / game


def status(game=None):
    if not CONFIG.is_file():
        return {'key': 'missing'}
    path, config = CONFIG, worker.load_config(str(CONFIG))
    if game:
        # A separate file keeps the game's terms out of the other tools.
        path = CONFIG.with_name('deepl-live.json')
        live = {**config, 'terms_file': str(profile(game) / 'terms.txt')}
        live.pop('terms', None)
        line_records.replace(path, json.dumps(live, indent=2).encode('utf-8'))
        config = worker.load_config(str(path))
    try:
        worker.read_key(config)
        key = 'present'
    except ValueError as error:
        key = 'missing' if str(error) == 'credential_missing' else 'invalid'
    return {'key': key, 'python': config['python_executable'], 'config': str(path),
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
    line_records.replace(worker.KEY_FILE, key.encode('ascii'))
    line_records.replace(CONFIG, json.dumps(config, indent=2).encode('utf-8'))
    return {'remaining': max(0, limit - count), 'limit': limit}


def save_terms(game, raw):
    if len(raw) > translation_terms.MAX_BYTES:
        raise ValueError('input_too_long')
    path = profile(game) / 'terms.txt'
    old, text = translation_terms.load(path), raw.decode('utf-8', errors='replace').replace('\r\n', '\n')
    new = translation_terms.parse(text)
    # Forget first: an interruption then costs a request, never a stale line.
    line_records.forget_changed_terms(path.with_name('memory.tsv'), old, new)
    line_records.replace(path, text.encode('utf-8'))
    return {'terms': len(new)}


def history(game, language='tr'):
    if language not in line_records.TEXTS:
        raise ValueError('setup_failed')
    directory = profile(game)
    name = directory / 'name.txt'
    title = name.read_text('utf-8').strip() if name.is_file() else game
    page = directory / 'replikler.html'
    line_records.replace(page, line_records.page(title, line_records.history(directory / 'history.tsv'), language).encode('utf-8'))
    return {'page': str(page)}


def forget(game):
    for name in ('history.tsv', 'memory.tsv', 'replikler.html'):
        (profile(game) / name).unlink(missing_ok=True)
    return {'forgotten': game}


def main():
    command, arguments = sys.argv[1] if len(sys.argv) > 1 else '', sys.argv[2:]
    try:
        if command == 'save-key':
            result = save_key(sys.stdin.buffer.read(1024))
        elif command == 'save-terms':
            result = save_terms(*arguments, sys.stdin.buffer.read(translation_terms.MAX_BYTES + 1))
        else:
            result = {'status': status, 'usage': usage, 'history': history, 'forget': forget}[command](*arguments)
    except (ValueError, KeyError, TypeError, OSError) as error:
        code = str(error)
        result = {'error': code if code in worker.SAFE_CODES else 'setup_failed'}
    sys.stdout.buffer.write(''.join(f'{name}={value}\n' for name, value in result.items()).encode('utf-8'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
