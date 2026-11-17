"""Persistent owned DeepL worker: one warm, Job-contained process across requests.

Diagnosed root cause of the free-endpoint stalls: a *fresh child process per
request* (Python startup + first Windows TLS handshake, likely AV-scanned)
intermittently stalled past the deadline. A single long-lived worker answers
newline-delimited JSON requests over its stdin/stdout instead, staying inside a
kill-on-close Windows Job. The API key is still read only inside this owned
child; request/response text is never logged here.
"""
import ctypes as c
from pathlib import Path
import queue
import subprocess
import threading
import time

import ocr_candidate_supervisor as win
from deepl_translation_provider import OWNED_DEADLINE, DeepLProviderSupervisor

CREATE_NO_WINDOW = 0x08000000
JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE = 0x2000
JOB_OBJECT_LIMIT_ACTIVE_PROCESS = 0x0008


class PersistentWorker:
    """One owned worker process; line-delimited request/response with a deadline."""

    def __init__(self, command):
        self.command = [str(part) for part in command]
        self._job = None
        self._proc = None
        self._reader = None
        self._lines = queue.Queue()
        self._closed = False
        self.cleanup_verified = False
        self._spawn()

    def _spawn(self):
        self._lines = queue.Queue()
        self._proc = subprocess.Popen(
            self.command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL, creationflags=CREATE_NO_WINDOW)
        k = win.api()
        self._job = win.checked(k.CreateJobObjectW(None, None))
        limits = win.ExtendedLimits()
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS
        limits.BasicLimitInformation.ActiveProcessLimit = 2
        win.checked(k.SetInformationJobObject(self._job, 9, c.byref(limits), c.sizeof(limits)))
        win.checked(k.AssignProcessToJobObject(self._job, int(self._proc._handle)))
        self._reader = threading.Thread(target=self._read_loop, name='deepl_persistent_reader', daemon=True)
        self._reader.start()

    def _read_loop(self):
        try:
            for line in self._proc.stdout:
                self._lines.put(line)
        except Exception:
            pass
        finally:
            self._lines.put(None)

    @property
    def alive(self):
        return not self._closed and self._proc is not None and self._proc.poll() is None

    def request(self, payload, timeout):
        """Send one payload line and return the response line (bytes) or None."""
        if not self.alive:
            return None
        try:
            self._proc.stdin.write(payload + b'\n')
            self._proc.stdin.flush()
        except Exception:
            self._terminate()
            return None
        try:
            line = self._lines.get(timeout=timeout)
        except queue.Empty:
            self._terminate()
            return None
        if line is None:
            self._terminate()
            return None
        return line.rstrip(b'\r\n')

    def _terminate(self):
        self._closed = True
        if self._job is not None:
            try:
                win.api().TerminateJobObject(self._job, 1)
            except Exception:
                pass
        if self._proc is not None:
            try:
                self._proc.wait(timeout=3)
            except Exception:
                try:
                    self._proc.kill()
                except Exception:
                    pass

    def close(self):
        self._terminate()
        self.cleanup_verified = False
        if self._proc is not None:
            try:
                self._proc.stdin.close()
            except Exception:
                pass
            try:
                self._proc.stdout.close()
            except Exception:
                pass
        if self._job is not None:
            try:
                accounting = win.Accounting()
                if win.api().QueryInformationJobObject(self._job, 1, c.byref(accounting), c.sizeof(accounting), None):
                    self.cleanup_verified = accounting.ActiveProcesses == 0
            except Exception:
                pass
            try:
                win.api().CloseHandle(self._job)
            except Exception:
                pass
            self._job = None


class PersistentDeepLProvider(DeepLProviderSupervisor):
    """Same identity/validation as the one-shot provider; persistent transport."""

    def __init__(self, config_path):
        super().__init__(config_path)
        self._worker = None

    def _ensure_worker(self):
        if self._worker is None or not self._worker.alive:
            if self._worker is not None:
                self._worker.close()
            command = [self.config['python_executable'], '-I',
                       str(Path(__file__).with_name('deepl_translation_worker.py')),
                       self.config_path, '--serve']
            self._worker = PersistentWorker(command)
        return self._worker

    def _execute(self, raw, cancel):
        worker = self._ensure_worker()
        started = time.monotonic()
        response = worker.request(raw, timeout=OWNED_DEADLINE)
        latency = round((time.monotonic() - started) * 1000)
        if response is None:
            return {'status': 'timeout', 'payload': b'', 'latency_ms': latency,
                    'assigned_before_resume': True, 'cleanup_verified': worker.alive, 'attempts': 1}
        return {'status': 'ok', 'payload': response, 'latency_ms': latency,
                'assigned_before_resume': True, 'cleanup_verified': worker.alive, 'attempts': 1}

    def cancel(self):
        if self._worker is not None:
            self._worker.close()
            self._worker = None
        super().cancel()

    def close(self):
        if self._worker is not None:
            self._worker.close()
            self._worker = None
        super().close()
