"""Finite owned Ollama service; protocol telemetry only, never raw service logs.

This standalone wrapper owns its environment and Windows Job. Each translation
still has the separate public transport's 60-second maximum. Stop via Ctrl+C or
create build/translation-context/ollama-server.stop; expiry is at most 900s.
"""
import argparse
import json
import os
from pathlib import Path
import socket
import threading
import time

from local_translation_provider import _run_owned_process

ROOT = Path(__file__).resolve().parents[1]
RUN = ROOT / 'build' / 'translation-context'
EXECUTABLE = Path(r'C:\Users\ASUS\AppData\Local\Programs\Ollama\ollama.exe')
STATUS = RUN / 'ollama-server-status.json'
RESULT = RUN / 'ollama-server-result.json'
STOP = RUN / 'ollama-server.stop'


def write_safe(path, value):
    temporary = path.with_suffix('.tmp')
    temporary.write_text(json.dumps(value, sort_keys=True), encoding='utf-8')
    temporary.replace(path)


def listening():
    try:
        with socket.create_connection(('127.0.0.1', 11439), timeout=.15):
            return True
    except OSError:
        return False


def run_service(executable, lifetime=900):
    """Standalone wrapper only: environment changes never affect a parent process."""
    if Path(executable).resolve() != EXECUTABLE.resolve() or not EXECUTABLE.is_file():
        raise ValueError('service_executable')
    if not 0 < lifetime <= 900:
        raise ValueError('service_lifetime')
    RUN.mkdir(parents=True, exist_ok=True)
    if STOP.exists() or listening():
        raise ValueError('service_precondition')
    environment = {'OLLAMA_HOST': '127.0.0.1:11439', 'OLLAMA_MODELS': str(RUN / 'models'),
                   'OLLAMA_MAX_LOADED_MODELS': '1', 'OLLAMA_NUM_PARALLEL': '1', 'OLLAMA_MAX_QUEUE': '1',
                   'OLLAMA_NO_CLOUD': '1'}
    os.environ.update(environment)
    cancel = threading.Event()
    outcome = {}
    def own():
        outcome.update(_run_owned_process([str(EXECUTABLE), 'serve'], cancel=cancel,
                       timeout=lifetime, timeout_cap=900, retain_stdout=False))
    thread = threading.Thread(target=own, name='owned_ollama_service', daemon=False)
    write_safe(STATUS, {'status': 'starting', 'lifetime_seconds': lifetime, 'wrapper_pid': os.getpid()})
    started = time.monotonic()
    thread.start()
    ready = False
    stop_reason = 'process_finished'
    try:
        while thread.is_alive():
            if STOP.exists():
                stop_reason = 'stop_requested'
                cancel.set()
                break
            if not ready and listening():
                ready = True
                write_safe(STATUS, {'status': 'ready', 'readiness': 'loopback_tcp_accept',
                           'lifetime_seconds': lifetime, 'wrapper_pid': os.getpid()})
            time.sleep(.05)
    except KeyboardInterrupt:
        stop_reason = 'keyboard_interrupt'
        cancel.set()
    finally:
        # The underlying finite primitive enforces expiry and bounded cleanup.
        # Do not report completion before its actual Job cleanup telemetry exists.
        while thread.is_alive():
            try:
                thread.join(.1)
            except KeyboardInterrupt:
                cancel.set()
        safe = {name: value for name, value in outcome.items() if name != 'payload'}
        safe.update({'ready_observed': ready, 'readiness': 'loopback_tcp_accept',
                     'stop_reason': stop_reason, 'service_lifetime_seconds': lifetime,
                     'wrapper_elapsed_ms': round((time.monotonic() - started) * 1000)})
        write_safe(RESULT, safe)
        write_safe(STATUS, {'status': 'finished', 'cleanup_verified': safe.get('cleanup_verified', False)})
    return safe


def main():
    parser = argparse.ArgumentParser(description='Finite owned private loopback Ollama service')
    parser.add_argument('--executable', required=True)
    parser.add_argument('--lifetime', type=float, default=900)
    arguments = parser.parse_args()
    try:
        result = run_service(arguments.executable, arguments.lifetime)
        return 0 if result.get('cleanup_verified') else 1
    except Exception:
        RUN.mkdir(parents=True, exist_ok=True)
        write_safe(STATUS, {'status': 'service_setup_failed'})
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
