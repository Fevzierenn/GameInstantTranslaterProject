"""Off-UI-thread, one-request translation supervisor. No dialogue is logged.

ProviderSupervisor is owned by the UI thread. start snapshots JSON; poll returns
immutable-by-copy completion data. Cancellation kills only its owned Windows Job.
"""
import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import queue
import subprocess
import threading
import time

import ocr_candidate_supervisor as win
from local_translation_worker import digest, fingerprint, load_config, pairs, validate_request

MAX_PIPE = 65536
DEADLINE = 60


def run_contained(command, payload=b"", cancel=None, timeout=DEADLINE):
    """Translate/test request transport; its 60-second maximum is unchanged."""
    return _run_owned_process(command, payload, cancel, timeout, DEADLINE)


def _run_owned_process(command, payload=b"", cancel=None, timeout=DEADLINE,
                       timeout_cap=DEADLINE, retain_stdout=True):
    """Private owned-process primitive; service lifetimes are a separate policy.

    Shell-free creation, suspended pre-Job assignment, bounded independent pipe
    drains and verified owned cleanup are shared with the request transport.
    """
    if timeout_cap not in {DEADLINE, 900} or not 0 < timeout <= timeout_cap or len(payload) > 32768:
        raise ValueError("containment_bound")
    started = time.monotonic()
    handles, threads, job, k = [], [], None, None
    process = win.ProcessInfo()
    attributes, initialized = None, False
    overflow, io_error = threading.Event(), threading.Event()
    chunks = []
    assigned = cleanup = False
    total_job_processes = 0
    status = "unsupported"
    counts = [0, 0]
    try:
        k = win.api()
        k.WriteFile.argtypes = [w.HANDLE, c.c_void_p, w.DWORD, c.POINTER(w.DWORD), c.c_void_p]
        k.WriteFile.restype = w.BOOL
        job = win.checked(k.CreateJobObjectW(None, None)); handles.append(job)
        limits = win.ExtendedLimits()
        limits.BasicLimitInformation.LimitFlags = 0x2000 | 0x8
        limits.BasicLimitInformation.ActiveProcessLimit = 2
        win.checked(k.SetInformationJobObject(job, 9, c.byref(limits), c.sizeof(limits)))
        security = win.Security(c.sizeof(win.Security), None, True)
        pipes = []
        for _ in range(3):
            read, write = w.HANDLE(), w.HANDLE()
            win.checked(k.CreatePipe(c.byref(read), c.byref(write), c.byref(security), 4096))
            handles.extend([read.value, write.value]); pipes.append((read.value, write.value))
        stdin_read, stdin_write = pipes[0]
        for handle in (stdin_write, pipes[1][0], pipes[2][0]):
            win.checked(k.SetHandleInformation(handle, 1, 0))
        startup = win.StartupEx(); startup.StartupInfo.cb = c.sizeof(startup)
        startup.StartupInfo.dwFlags = 0x100
        startup.StartupInfo.hStdInput = stdin_read
        startup.StartupInfo.hStdOutput = pipes[1][1]
        startup.StartupInfo.hStdError = pipes[2][1]
        size = c.c_size_t()
        k.InitializeProcThreadAttributeList(None, 1, 0, c.byref(size))
        attributes = c.create_string_buffer(size.value)
        win.checked(k.InitializeProcThreadAttributeList(attributes, 1, 0, c.byref(size))); initialized = True
        inherited = (w.HANDLE * 3)(stdin_read, pipes[1][1], pipes[2][1])
        win.checked(k.UpdateProcThreadAttribute(attributes, 0, 0x20002, inherited, c.sizeof(inherited), None, None))
        startup.lpAttributeList = c.cast(attributes, c.c_void_p)
        # Explicit application name, no shell, no console window; suspended first.
        win.checked(k.CreateProcessW(str(command[0]), c.create_unicode_buffer(subprocess.list2cmdline([str(v) for v in command])),
                                     None, None, True, 0x4 | 0x8000000 | 0x80000,
                                     None, None, c.byref(startup), c.byref(process)))
        handles.extend([process.hProcess, process.hThread])
        win.checked(k.AssignProcessToJobObject(job, process.hProcess))
        member = w.BOOL()
        win.checked(k.IsProcessInJob(process.hProcess, job, c.byref(member))); win.checked(member.value)
        assigned = True
        for handle in inherited:
            k.CloseHandle(handle); handles.remove(handle)

        def drain(index, handle):
            buffer, count = c.create_string_buffer(4096), w.DWORD()
            while k.ReadFile(handle, buffer, len(buffer), c.byref(count), None):
                if not count.value:
                    return
                counts[index] += count.value
                if counts[index] > MAX_PIPE:
                    overflow.set()
                elif index == 0 and retain_stdout:
                    chunks.append(buffer.raw[:count.value])
                # Keep draining after overflow until Job teardown closes writers.
            if c.get_last_error() != 109:
                io_error.set()

        def feed():
            try:
                offset = 0
                while offset < len(payload):
                    data = payload[offset:offset + 4096]
                    written = w.DWORD()
                    if not k.WriteFile(stdin_write, data, len(data), c.byref(written), None) or not written.value:
                        return
                    offset += written.value
            finally:
                k.CloseHandle(stdin_write)

        for index in range(2):
            threads.append(threading.Thread(target=drain, args=(index, pipes[index + 1][0]), daemon=True))
        threads.append(threading.Thread(target=feed, daemon=True))
        # The writer exclusively closes its handle; remove it from owner cleanup.
        handles.remove(stdin_write)
        for thread in threads:
            thread.start()
        if cancel is not None and cancel.is_set():
            status = "cancelled"
        elif time.monotonic() - started >= timeout:
            status = "timeout"
        else:
            if k.ResumeThread(process.hThread) == 0xFFFFFFFF:
                raise win.Unsupported()
            while True:
                if cancel is not None and cancel.is_set():
                    status = "cancelled"; break
                if overflow.is_set():
                    status = "output_overflow"; break
                if time.monotonic() - started >= timeout:
                    status = "timeout"; break
                if k.WaitForSingleObject(process.hProcess, 0) == 0:
                    code = w.DWORD(); win.checked(k.GetExitCodeProcess(process.hProcess, c.byref(code)))
                    status = "ok" if code.value == 0 else "backend_error"; break
                time.sleep(.005)
    except (win.Unsupported, OSError, AttributeError):
        status = "unsupported"
    finally:
        if k is not None:
            if initialized:
                k.DeleteProcThreadAttributeList(attributes)
            if job:
                k.TerminateJobObject(job, 1)
            if process.hProcess:
                k.TerminateProcess(process.hProcess, 1)
                k.WaitForSingleObject(process.hProcess, 5000)
            if job:
                until = time.monotonic() + 5
                while time.monotonic() < until:
                    accounting = win.Accounting()
                    if not k.QueryInformationJobObject(job, 1, c.byref(accounting), c.sizeof(accounting), None):
                        break
                    if accounting.ActiveProcesses == 0:
                        total_job_processes = accounting.TotalProcesses
                        cleanup = True; break
                    time.sleep(.005)
            for thread in threads:
                thread.join(5)
                if thread.is_alive():
                    cleanup = False
            for handle in reversed(handles):
                k.CloseHandle(handle)
    if overflow.is_set():
        status = "output_overflow"
    elif io_error.is_set():
        status = "backend_error"
    if job and not cleanup:
        status = "unsupported"
    return {"status": status, "payload": b"".join(chunks) if status == "ok" else b"",
            "assigned_before_resume": assigned, "cleanup_verified": cleanup,
            "total_job_processes": total_job_processes,
            "stdout_bytes": counts[0], "stderr_bytes": counts[1],
            "latency_ms": round((time.monotonic() - started) * 1000)}


class ProviderSupervisor:
    """UI-thread API; one owned daemon supervisor thread and one child at a time."""
    def __init__(self, config_path):
        self.config_path = str(Path(config_path).resolve())
        self.config = load_config(self.config_path)
        self.fingerprint = fingerprint(self.config)
        self._thread = None
        self._cancel = None
        self._results = queue.SimpleQueue()
        self._closed = False

    @property
    def active(self):
        return self._thread is not None and self._thread.is_alive()

    def start(self, request):
        if self._closed or self.active:
            return False
        raw = json.dumps(request, ensure_ascii=False, allow_nan=False).encode("utf-8")
        if len(raw) > 32768:
            raise ValueError("request_bound")
        frozen = json.loads(raw, object_pairs_hook=pairs)
        validate_request(frozen)
        if frozen["provider_fingerprint"] != self.fingerprint:
            raise ValueError("provider_changed")
        self._cancel = threading.Event()
        self._thread = threading.Thread(target=self._run, args=(raw, frozen, self._cancel), daemon=True,
                                        name="local_translation_supervisor")
        self._thread.start()
        return True

    def _run(self, raw, request, cancel):
        completion = {"binding": request["binding"], "provider_fingerprint": self.fingerprint,
                      "provider": "local_model", "context_used": False, "status": "backend_error"}
        try:
            result = run_contained([self.config["python_executable"], "-I", str(Path(__file__).with_name("local_translation_worker.py")), self.config_path], raw, cancel)
            completion.update({key: result[key] for key in ("status", "latency_ms", "assigned_before_resume", "cleanup_verified")})
            if result["status"] == "ok":
                response = json.loads(result["payload"], object_pairs_hook=pairs)
                if response.get("binding") != request["binding"] or response.get("provider_fingerprint") != self.fingerprint or response.get("context_used") is not False or response.get("provider") != "local_model":
                    raise ValueError("response_binding")
                status = response.get("status")
                if status not in {"ok", "input_too_long", "output_truncated", "invalid_output", "backend_error"}:
                    raise ValueError("response_status")
                completion["status"] = status
                if status == "ok":
                    text = response.get("translation_text")
                    if not isinstance(text, str) or not text or len(text.encode("utf-8")) > 16384 or any(ord(ch) < 32 and ch not in "\n\t" or ord(ch) == 127 for ch in text):
                        raise ValueError("response_bound")
                    completion["translation_text"] = text
                    for key in ("model_load_ms", "inference_ms"):
                        if type(response.get(key)) is int and response[key] >= 0:
                            completion[key] = response[key]
            if cancel.is_set():
                completion.pop("translation_text", None)
                completion["status"] = "cancelled"
        except Exception:
            completion.pop("translation_text", None)
            completion["status"] = "backend_error"
        self._results.put(completion)

    def poll(self):
        try:
            return self._results.get_nowait()
        except queue.Empty:
            return None

    def cancel(self):
        if self._cancel is not None:
            self._cancel.set()

    def close(self):
        # Nonblocking for Tk. Owned thread tears down and verifies its Job.
        self._closed = True
        self.cancel()
