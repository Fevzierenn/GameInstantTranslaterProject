"""Warm DeepL process transport; payloads and credentials are never logged.

Fresh-process stalls motivated reuse; their exact TLS/antivirus cause is unproved.
The supervisor thread owns request I/O and teardown. UI cancellation only signals.
"""
import ctypes as c
from ctypes import wintypes as w
import msvcrt
import os
from pathlib import Path
import queue
import subprocess
import threading
import time

import ocr_candidate_supervisor as win
from deepl_translation_provider import OWNED_DEADLINE, DeepLProviderSupervisor

MAX_RESPONSE = 65536
CLEANUP_SECONDS = 3


class PersistentWorker:
    """Sequential requests only. close runs on an owner/cleanup thread, never Tk."""

    def __init__(self, command, *, memory_bytes=None, process_limit=2, max_request_bytes=32768):
        if (memory_bytes is not None and not 1 <= memory_bytes <= 512 * 1024 * 1024
                or process_limit not in (1, 2) or not 1 <= max_request_bytes <= 9 * 1024 * 1024):
            raise ValueError('worker_bounds')
        self.memory_bytes = memory_bytes
        self.process_limit = process_limit
        self.max_request_bytes = max_request_bytes
        self.command = [str(part) for part in command]
        self._job = None
        self._process = win.ProcessInfo()
        self._handles = []
        self._streams = []
        self._threads = []
        self._lines = queue.Queue(maxsize=2)
        self._overflow = threading.Event()
        self._closed = False
        self.cleanup_verified = False
        self.assigned_before_resume = False
        self.last_status = 'backend_error'
        self._k = win.api()
        try:
            self._spawn()
        except Exception:
            self.close()
            raise

    def _spawn(self):
        k = self._k
        self._job = win.checked(k.CreateJobObjectW(None, None))
        limits = win.ExtendedLimits()
        limits.BasicLimitInformation.LimitFlags = 0x2000 | 0x8
        limits.BasicLimitInformation.ActiveProcessLimit = self.process_limit
        if self.memory_bytes is not None:
            limits.BasicLimitInformation.LimitFlags |= 0x200
            limits.JobMemoryLimit = self.memory_bytes
        win.checked(k.SetInformationJobObject(self._job, 9, c.byref(limits), c.sizeof(limits)))
        security = win.Security(c.sizeof(win.Security), None, True)
        pipes = []
        for _ in range(2):
            read, write = w.HANDLE(), w.HANDLE()
            win.checked(k.CreatePipe(c.byref(read), c.byref(write), c.byref(security), 4096))
            self._handles.extend([read.value, write.value])
            pipes.append((read.value, write.value))
        parent_in, parent_out = pipes[0][1], pipes[1][0]
        for handle in (parent_in, parent_out):
            win.checked(k.SetHandleInformation(handle, 1, 0))
        # Explicit inheritance list; diagnostics go to NUL, never into responses.
        nul = k.CreateFileW('NUL', 0x40000000, 3, c.byref(security), 3, 0, None)
        if nul in (None, c.c_void_p(-1).value):
            raise win.Unsupported()
        self._handles.append(nul)
        startup = win.StartupEx()
        startup.StartupInfo.cb = c.sizeof(startup)
        startup.StartupInfo.dwFlags = 0x100
        startup.StartupInfo.hStdInput = pipes[0][0]
        startup.StartupInfo.hStdOutput = pipes[1][1]
        startup.StartupInfo.hStdError = nul
        size = c.c_size_t()
        k.InitializeProcThreadAttributeList(None, 1, 0, c.byref(size))
        attributes = c.create_string_buffer(size.value)
        win.checked(k.InitializeProcThreadAttributeList(attributes, 1, 0, c.byref(size)))
        try:
            inherited = (w.HANDLE * 3)(pipes[0][0], pipes[1][1], nul)
            win.checked(k.UpdateProcThreadAttribute(attributes, 0, 0x20002, inherited, c.sizeof(inherited), None, None))
            startup.lpAttributeList = c.cast(attributes, c.c_void_p)
            win.checked(k.CreateProcessW(self.command[0], c.create_unicode_buffer(subprocess.list2cmdline(self.command)),
                                         None, None, True, 0x4 | 0x8000000 | 0x80000,
                                         None, None, c.byref(startup), c.byref(self._process)))
        finally:
            k.DeleteProcThreadAttributeList(attributes)
        win.checked(k.AssignProcessToJobObject(self._job, self._process.hProcess))
        member = w.BOOL()
        win.checked(k.IsProcessInJob(self._process.hProcess, self._job, c.byref(member)))
        win.checked(member.value)
        self.assigned_before_resume = True
        for handle in inherited:
            k.CloseHandle(handle)
            self._handles.remove(handle)
        for handle, mode, flags in ((parent_in, 'wb', os.O_WRONLY), (parent_out, 'rb', os.O_RDONLY)):
            fd = msvcrt.open_osfhandle(handle, flags | os.O_BINARY)
            self._handles.remove(handle)  # fd now owns it
            self._streams.append(os.fdopen(fd, mode, buffering=0))
        self._reader = threading.Thread(target=self._read_loop, daemon=True, name='deepl_reader')
        self._reader.start()
        self._threads.append(self._reader)
        if k.ResumeThread(self._process.hThread) == 0xFFFFFFFF:
            raise win.Unsupported()

    def _read_loop(self):
        try:
            while True:
                line = self._streams[1].readline(MAX_RESPONSE + 2)
                if not line:
                    break
                if len(line) > MAX_RESPONSE or not line.endswith(b'\n'):
                    self._overflow.set()
                    break
                try:
                    self._lines.put_nowait(line)
                except queue.Full:
                    self._overflow.set()
                    break
        except (OSError, ValueError):
            pass
        finally:
            try:
                self._lines.put_nowait(None)
            except queue.Full:
                pass

    @property
    def alive(self):
        return (not self._closed and bool(self._process.hProcess)
                and self._k.WaitForSingleObject(self._process.hProcess, 0) == 258)

    def request(self, payload, timeout, cancel=None):
        """Deadline includes pipe writes; teardown has a separate bounded budget."""
        if len(payload) > self.max_request_bytes or timeout <= 0:
            raise ValueError('request_bound')
        deadline = time.monotonic() + timeout
        self.last_status = 'backend_error'
        if not self.alive:
            self.close()
            return None
        written = threading.Event()
        failed = threading.Event()

        def feed():
            try:
                data = payload + b'\n'
                offset = 0
                while offset < len(data):
                    count = self._streams[0].write(data[offset:])
                    if not count:
                        raise OSError('pipe_write')
                    offset += count
            except (OSError, ValueError):
                failed.set()
            finally:
                written.set()

        writer = threading.Thread(target=feed, daemon=True, name='deepl_writer')
        self._threads.append(writer)
        writer.start()
        pending = None
        while True:
            if cancel is not None and cancel.is_set():
                self.last_status = 'cancelled'
                break
            if time.monotonic() >= deadline:
                self.last_status = 'timeout'
                break
            if self._overflow.is_set():
                self.last_status = 'output_overflow'
                break
            if failed.is_set():
                break
            if pending is None:
                try:
                    pending = self._lines.get(timeout=min(.01, max(.0001, deadline - time.monotonic())))
                except queue.Empty:
                    continue
                if pending is None:
                    if self._overflow.is_set():
                        self.last_status = 'output_overflow'
                    break
            if not written.is_set():
                time.sleep(.005)
                continue
            if failed.is_set():
                break
            writer.join()
            self._threads.remove(writer)
            self.last_status = 'ok'
            return pending.rstrip(b'\r\n')
        self.close()
        return None

    def close(self):
        if self._closed:
            return
        self._closed = True
        k = self._k
        until = time.monotonic() + CLEANUP_SECONDS
        if self._job:
            k.TerminateJobObject(self._job, 1)
        if self._process.hProcess:
            k.TerminateProcess(self._process.hProcess, 1)  # also handles failed assignment
            k.WaitForSingleObject(self._process.hProcess, int(max(0, until - time.monotonic()) * 1000))
        empty = False
        if self._job:
            while time.monotonic() < until:
                accounting = win.Accounting()
                if not k.QueryInformationJobObject(self._job, 1, c.byref(accounting), c.sizeof(accounting), None):
                    break
                if accounting.ActiveProcesses == 0:
                    empty = True
                    break
                time.sleep(.005)
        for thread in self._threads:
            thread.join(max(0, until - time.monotonic()))
        joined = all(not thread.is_alive() for thread in self._threads)
        exited = not self._process.hProcess or k.WaitForSingleObject(self._process.hProcess, 0) == 0
        self.cleanup_verified = empty and exited and joined
        # Do not close an I/O handle underneath a still-running I/O thread.
        if joined:
            for stream in self._streams:
                stream.close()
        for handle in self._handles:
            k.CloseHandle(handle)
        self._handles.clear()
        for handle in (self._process.hThread, self._process.hProcess, self._job):
            if handle:
                k.CloseHandle(handle)
        self._process = win.ProcessInfo()
        self._job = None


class PersistentDeepLProvider(DeepLProviderSupervisor):
    """UI calls signal; the supervisor/retirement thread owns blocking cleanup."""

    def __init__(self, config_path):
        super().__init__(config_path)
        self._worker = None
        self._worker_lock = threading.Lock()
        self._worker_cancel = None

    def _execute(self, raw, cancel):
        started = time.monotonic()
        with self._worker_lock:
            worker = self._worker
            self._worker_cancel = cancel
        status, response = 'cancelled', None
        if not cancel.is_set():
            if worker is None or not worker.alive:
                if worker is not None:
                    worker.close()
                command = [self.config['python_executable'], '-I',
                           str(Path(__file__).with_name('deepl_translation_worker.py')),
                           self.config_path, '--serve']
                worker = PersistentWorker(command)
                with self._worker_lock:
                    self._worker = worker
                    self._worker_cancel = cancel
            remaining = OWNED_DEADLINE - (time.monotonic() - started)
            if cancel.is_set() or remaining <= 0:
                status = 'cancelled' if cancel.is_set() else 'timeout'
                worker.close()
            else:
                response = worker.request(raw, remaining, cancel)
                status = worker.last_status
        if cancel.is_set() and worker is not None:
            worker.close()
            status, response = 'cancelled', None
        if worker is not None and not worker.alive:
            with self._worker_lock:
                if self._worker is worker:
                    self._worker = None
        return {'status': status, 'payload': response or b'',
                'latency_ms': round((time.monotonic() - started) * 1000),
                'assigned_before_resume': bool(worker and worker.assigned_before_resume),
                # A warm successful worker has intentionally NOT been cleaned up.
                'cleanup_verified': bool(worker and worker.cleanup_verified), 'attempts': 1}

    def cancel(self):
        super().cancel()
        thread, cancel = self._thread, self._cancel

        def retire():
            # Also covers cancellation just after _execute's final event check.
            if thread is not None and thread.is_alive():
                thread.join()
            with self._worker_lock:
                # A subsequent request may already own the warm worker.
                if thread is not None and self._worker_cancel is not cancel:
                    return
                worker, self._worker = self._worker, None
            if worker is not None:
                worker.close()

        threading.Thread(target=retire, daemon=True, name='deepl_retire').start()

    def close(self):
        self._closed = True
        self.cancel()
