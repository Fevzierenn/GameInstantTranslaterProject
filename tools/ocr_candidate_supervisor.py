"""Windows-only, fail-closed containment for the opt-in offline OCR comparison.

The supervisor owns all handles. A child cannot execute until assigned to a
512 MiB aggregate-commit Job; one sequential Tesseract descendant is permitted.
Only bounded JSON stdout is retained. Diagnostics go to NUL, never public logs.
"""

import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import os
import subprocess
import threading
import time

MEMORY_BYTES = 512 * 1024 * 1024
RESULT_BYTES = 64 * 1024
DEADLINE_SECONDS = 30


class Unsupported(Exception):
    pass


class Stopped(Exception):
    def __init__(self, status):
        self.status = status


class BasicLimits(c.Structure):
    _fields_ = [("PerProcessUserTimeLimit", c.c_int64), ("PerJobUserTimeLimit", c.c_int64),
                ("LimitFlags", w.DWORD), ("MinimumWorkingSetSize", c.c_size_t),
                ("MaximumWorkingSetSize", c.c_size_t), ("ActiveProcessLimit", w.DWORD),
                ("Affinity", c.c_size_t), ("PriorityClass", w.DWORD), ("SchedulingClass", w.DWORD)]


class IoCounters(c.Structure):
    _fields_ = [(name, c.c_uint64) for name in
                ("ReadOperationCount", "WriteOperationCount", "OtherOperationCount",
                 "ReadTransferCount", "WriteTransferCount", "OtherTransferCount")]


class ExtendedLimits(c.Structure):
    _fields_ = [("BasicLimitInformation", BasicLimits), ("IoInfo", IoCounters),
                ("ProcessMemoryLimit", c.c_size_t), ("JobMemoryLimit", c.c_size_t),
                ("PeakProcessMemoryUsed", c.c_size_t), ("PeakJobMemoryUsed", c.c_size_t)]


class Accounting(c.Structure):
    _fields_ = [("TotalUserTime", c.c_int64), ("TotalKernelTime", c.c_int64),
                ("ThisPeriodTotalUserTime", c.c_int64), ("ThisPeriodTotalKernelTime", c.c_int64),
                ("TotalPageFaultCount", w.DWORD), ("TotalProcesses", w.DWORD),
                ("ActiveProcesses", w.DWORD), ("TotalTerminatedProcesses", w.DWORD)]


class Security(c.Structure):
    _fields_ = [("nLength", w.DWORD), ("lpSecurityDescriptor", c.c_void_p), ("bInheritHandle", w.BOOL)]


class Startup(c.Structure):
    _fields_ = [("cb", w.DWORD), ("lpReserved", w.LPWSTR), ("lpDesktop", w.LPWSTR),
                ("lpTitle", w.LPWSTR), ("dwX", w.DWORD), ("dwY", w.DWORD),
                ("dwXSize", w.DWORD), ("dwYSize", w.DWORD), ("dwXCountChars", w.DWORD),
                ("dwYCountChars", w.DWORD), ("dwFillAttribute", w.DWORD),
                ("dwFlags", w.DWORD), ("wShowWindow", w.WORD), ("cbReserved2", w.WORD),
                ("lpReserved2", c.c_void_p), ("hStdInput", w.HANDLE),
                ("hStdOutput", w.HANDLE), ("hStdError", w.HANDLE)]


class ProcessInfo(c.Structure):
    _fields_ = [("hProcess", w.HANDLE), ("hThread", w.HANDLE),
                ("dwProcessId", w.DWORD), ("dwThreadId", w.DWORD)]


class StartupEx(c.Structure):
    _fields_ = [("StartupInfo", Startup), ("lpAttributeList", c.c_void_p)]


class Completion(c.Structure):
    _fields_ = [("CompletionKey", c.c_void_p), ("CompletionPort", w.HANDLE)]


def api():
    if os.name != "nt":
        raise Unsupported()
    kernel = c.WinDLL("kernel32", use_last_error=True)
    signatures = {
        "CreateJobObjectW": ([c.c_void_p, w.LPCWSTR], w.HANDLE),
        "SetInformationJobObject": ([w.HANDLE, c.c_int, c.c_void_p, w.DWORD], w.BOOL),
        "QueryInformationJobObject": ([w.HANDLE, c.c_int, c.c_void_p, w.DWORD, c.c_void_p], w.BOOL),
        "AssignProcessToJobObject": ([w.HANDLE, w.HANDLE], w.BOOL),
        "IsProcessInJob": ([w.HANDLE, w.HANDLE, c.POINTER(w.BOOL)], w.BOOL),
        "TerminateJobObject": ([w.HANDLE, w.UINT], w.BOOL),
        "CreateIoCompletionPort": ([w.HANDLE, w.HANDLE, c.c_size_t, w.DWORD], w.HANDLE),
        "GetQueuedCompletionStatus": ([w.HANDLE, c.POINTER(w.DWORD), c.POINTER(c.c_size_t), c.POINTER(c.c_void_p), w.DWORD], w.BOOL),
        "CreatePipe": ([c.POINTER(w.HANDLE), c.POINTER(w.HANDLE), c.POINTER(Security), w.DWORD], w.BOOL),
        "SetHandleInformation": ([w.HANDLE, w.DWORD, w.DWORD], w.BOOL),
        "CreateFileW": ([w.LPCWSTR, w.DWORD, w.DWORD, c.POINTER(Security), w.DWORD, w.DWORD, w.HANDLE], w.HANDLE),
        "CreateProcessW": ([w.LPCWSTR, w.LPWSTR, c.c_void_p, c.c_void_p, w.BOOL, w.DWORD, c.c_void_p, w.LPCWSTR, c.c_void_p, c.POINTER(ProcessInfo)], w.BOOL),
        "InitializeProcThreadAttributeList": ([c.c_void_p, w.DWORD, w.DWORD, c.POINTER(c.c_size_t)], w.BOOL),
        "UpdateProcThreadAttribute": ([c.c_void_p, w.DWORD, c.c_size_t, c.c_void_p, c.c_size_t, c.c_void_p, c.c_void_p], w.BOOL),
        "DeleteProcThreadAttributeList": ([c.c_void_p], None),
        "ResumeThread": ([w.HANDLE], w.DWORD),
        "WaitForSingleObject": ([w.HANDLE, w.DWORD], w.DWORD),
        "GetExitCodeProcess": ([w.HANDLE, c.POINTER(w.DWORD)], w.BOOL),
        "TerminateProcess": ([w.HANDLE, w.UINT], w.BOOL),
        "ReadFile": ([w.HANDLE, c.c_void_p, w.DWORD, c.POINTER(w.DWORD), c.c_void_p], w.BOOL),
        "CloseHandle": ([w.HANDLE], w.BOOL),
        "OpenProcess": ([w.DWORD, w.BOOL, w.DWORD], w.HANDLE),
        "QueryFullProcessImageNameW": ([w.HANDLE, w.DWORD, w.LPWSTR, c.POINTER(w.DWORD)], w.BOOL),
    }
    for name, (arguments, result) in signatures.items():
        fn = getattr(kernel, name)
        fn.argtypes, fn.restype = arguments, result
    return kernel


def checked(value):
    if not value:
        raise Unsupported()
    return value


def run_contained(command, cancel=None, timeout=DEADLINE_SECONDS, memory_bytes=MEMORY_BYTES):
    """Return sanitized status plus private bounded payload and numeric telemetry.

    Optional tighter ceilings exist solely for controlled fixtures. Production
    callers cannot increase either approved bound. All descendants are reaped
    before return, including after unexpected worker exit.
    """
    started = time.monotonic()
    if not 0 < timeout <= DEADLINE_SECONDS or not 0 < memory_bytes <= MEMORY_BYTES:
        raise ValueError("invalid_containment_bound")
    deadline = started + timeout
    handles, reader, job, process = [], None, None, ProcessInfo()
    chunks, overflow, read_error, limit_event = [], threading.Event(), threading.Event(), False
    status, peak, cleanup = "unsupported", 0, False
    worker_exit_code, worker_exited_before_cleanup, total_job_processes = None, False, 0
    peak_observed_active_processes = 0
    peak_private_job_pid_count, peak_image_counts, other_image_tokens = 0, {}, set()
    active_count_overflow = False
    api_error_code = 0
    k, attributes, port, attributes_initialized = None, None, None, False
    assigned_before_resume = False
    limit_messages = set()

    def drain_events():
        nonlocal limit_event
        if not port:
            return
        message, key, overlapped = w.DWORD(), c.c_size_t(), c.c_void_p()
        while k.GetQueuedCompletionStatus(port, c.byref(message), c.byref(key), c.byref(overlapped), 0):
            if message.value in (3, 9, 10):  # Process-count, process-memory, job-memory limit.
                limit_event = True
                limit_messages.add(message.value)
    try:
        k = api()
        job = checked(k.CreateJobObjectW(None, None)); handles.append(job)
        limits = ExtendedLimits()
        limits.BasicLimitInformation.LimitFlags = 0x2000 | 0x200 | 0x8
        limits.BasicLimitInformation.ActiveProcessLimit = 2
        limits.JobMemoryLimit = memory_bytes
        checked(k.SetInformationJobObject(job, 9, c.byref(limits), c.sizeof(limits)))
        port = checked(k.CreateIoCompletionPort(w.HANDLE(-1), None, 0, 1)); handles.append(port)
        association = Completion(1, port)
        checked(k.SetInformationJobObject(job, 7, c.byref(association), c.sizeof(association)))
        security = Security(c.sizeof(Security), None, True)
        read, write = w.HANDLE(), w.HANDLE()
        checked(k.CreatePipe(c.byref(read), c.byref(write), c.byref(security), 4096))
        handles.extend([read.value, write.value])
        checked(k.SetHandleInformation(read, 1, 0))
        null = k.CreateFileW("NUL", 0xC0000000, 3, c.byref(security), 3, 0, None)
        if null == w.HANDLE(-1).value:
            raise Unsupported()
        handles.append(null)
        startup = StartupEx(); startup.StartupInfo.cb = c.sizeof(startup)
        startup.StartupInfo.dwFlags = 0x100
        startup.StartupInfo.hStdInput, startup.StartupInfo.hStdOutput, startup.StartupInfo.hStdError = null, write.value, null
        attribute_size = c.c_size_t()
        k.InitializeProcThreadAttributeList(None, 1, 0, c.byref(attribute_size))
        attributes = c.create_string_buffer(attribute_size.value)
        checked(k.InitializeProcThreadAttributeList(attributes, 1, 0, c.byref(attribute_size)))
        attributes_initialized = True
        inherited = (w.HANDLE * 2)(null, write.value)
        checked(k.UpdateProcThreadAttribute(attributes, 0, 0x20002, inherited,
                                            c.sizeof(inherited), None, None))
        startup.lpAttributeList = c.cast(attributes, c.c_void_p)
        checked(k.CreateProcessW(None, c.create_unicode_buffer(subprocess.list2cmdline([str(v) for v in command])),
                                 None, None, True, 0x4 | 0x8 | 0x80000, None, None,
                                 c.byref(startup), c.byref(process)))
        handles.extend([process.hProcess, process.hThread])
        checked(k.AssignProcessToJobObject(job, process.hProcess))
        member = w.BOOL()
        checked(k.IsProcessInJob(process.hProcess, job, c.byref(member)))
        checked(member.value)
        assigned_before_resume = True
        k.CloseHandle(write); handles.remove(write.value)

        def drain():
            total = 0
            buffer = c.create_string_buffer(4096)
            count = w.DWORD()
            while True:
                success = k.ReadFile(read, buffer, len(buffer), c.byref(count), None)
                if not success:
                    if c.get_last_error() != 109:  # ERROR_BROKEN_PIPE is normal EOF.
                        read_error.set()
                    break
                if not count.value:
                    break
                total += count.value
                if total > RESULT_BYTES:
                    overflow.set()
                    break
                chunks.append(buffer.raw[:count.value])

        reader = threading.Thread(target=drain, name="bounded_ocr_result", daemon=True)
        reader.start()
        if cancel is not None and cancel.is_set():
            raise Stopped("cancelled")
        if time.monotonic() >= deadline:
            raise Stopped("timeout")
        if k.ResumeThread(process.hThread) == 0xFFFFFFFF:
            raise Unsupported()
        status = "backend_error"
        while True:
            drain_events()
            accounting = Accounting()
            checked(k.QueryInformationJobObject(job, 1, c.byref(accounting), c.sizeof(accounting), None))
            peak_observed_active_processes = max(peak_observed_active_processes, accounting.ActiveProcesses)
            pid_buffer = c.create_string_buffer(8 + 16 * c.sizeof(c.c_size_t))
            checked(k.QueryInformationJobObject(job, 3, pid_buffer, len(pid_buffer), None))
            pid_count = w.DWORD.from_buffer(pid_buffer, 4).value
            peak_private_job_pid_count = max(peak_private_job_pid_count, pid_count)
            image_counts = {}
            for pid in (c.c_size_t * pid_count).from_buffer(pid_buffer, 8):
                handle = k.OpenProcess(0x1000, False, pid)
                if not handle:
                    continue
                try:
                    name, count = c.create_unicode_buffer(32768), w.DWORD(32768)
                    if k.QueryFullProcessImageNameW(handle, 0, name, c.byref(count)):
                        image = Path(name.value).name.lower()
                        code = {"python.exe": 1, "conhost.exe": 2, "tesseract.exe": 3}.get(image, 9)
                        image_counts[code] = image_counts.get(code, 0) + 1
                        if code == 9:
                            import hashlib
                            other_image_tokens.add(hashlib.sha256(image.encode("utf-8")).hexdigest())
                finally:
                    k.CloseHandle(handle)
            for code, count in image_counts.items():
                peak_image_counts[code] = max(peak_image_counts.get(code, 0), count)
            if accounting.ActiveProcesses > 2 or pid_count > 2:
                active_count_overflow = True
                status = "resource_limit"; break
            if cancel is not None and cancel.is_set():
                status = "cancelled"; break
            if overflow.is_set() or limit_event:
                status = "resource_limit"; break
            if read_error.is_set():
                status = "backend_error"; break
            if time.monotonic() >= deadline:
                status = "timeout"; break
            if k.WaitForSingleObject(process.hProcess, 0) == 0:
                code = w.DWORD(); checked(k.GetExitCodeProcess(process.hProcess, c.byref(code)))
                worker_exit_code, worker_exited_before_cleanup = code.value, True
                status = "ok" if code.value == 0 else "backend_error"
                break
            time.sleep(0.005)
    except Stopped as error:
        status = error.status
    except (Unsupported, OSError, AttributeError):
        api_error_code = c.get_last_error()
        status = "unsupported"
    finally:
        if k is not None:
            if attributes_initialized:
                k.DeleteProcThreadAttributeList(attributes)
            if job:
                # Includes an unexpectedly exited worker's surviving descendants.
                k.TerminateJobObject(job, 1)
            if process.hProcess:
                k.TerminateProcess(process.hProcess, 1)  # Also handles assignment failure.
                k.WaitForSingleObject(process.hProcess, 5000)
                code = w.DWORD()
                if k.GetExitCodeProcess(process.hProcess, c.byref(code)):
                    worker_exit_code = code.value
            if job:
                until = time.monotonic() + 5
                while time.monotonic() < until:
                    accounting = Accounting()
                    if not k.QueryInformationJobObject(job, 1, c.byref(accounting), c.sizeof(accounting), None):
                        break
                    if accounting.ActiveProcesses == 0:
                        total_job_processes = accounting.TotalProcesses
                        cleanup = True; break
                    time.sleep(0.005)
                telemetry = ExtendedLimits()
                if k.QueryInformationJobObject(job, 9, c.byref(telemetry), c.sizeof(telemetry), None):
                    peak = telemetry.PeakJobMemoryUsed
            if reader:
                reader.join(5)
                if reader.is_alive():
                    cleanup = False
            # A fast worker exit can race a queued limit notification. Inspect
            # once more after all members and the result drain have stopped.
            drain_events()
            for handle in reversed(handles):
                k.CloseHandle(handle)
    if overflow.is_set() or limit_event:
        status = "resource_limit"
    elif read_error.is_set():
        status = "backend_error"
    if not cleanup and job:
        status = "unsupported"
    payload = b"".join(chunks) if status == "ok" else b""
    return {"status": status, "payload": payload,
            "elapsed_seconds": time.monotonic() - started,
            "peak_job_committed_bytes": peak, "cleanup_verified": cleanup,
            "assigned_before_resume": assigned_before_resume,
            "limit_notification_codes": sorted(limit_messages),
            "worker_exit_code": worker_exit_code,
            "worker_exited_before_cleanup": worker_exited_before_cleanup,
            "total_job_processes": total_job_processes, "api_error_code": api_error_code,
            "peak_observed_active_processes": peak_observed_active_processes,
            "peak_private_job_pid_count": peak_private_job_pid_count,
            "peak_private_job_image_counts": peak_image_counts,
            "other_image_name_sha256": sorted(other_image_tokens),
            "active_process_observation_overflow": active_count_overflow,
            "memory_limit_bytes": memory_bytes, "active_process_limit": 2}
