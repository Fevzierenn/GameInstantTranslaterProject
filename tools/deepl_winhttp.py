"""Fixed-host synchronous WinHTTP transport with native Windows TLS validation.

No security flags or certificate callbacks are changed. This worker-owned layer
uses no proxy, follows no redirects and never resends a failed request. The
cooperative six-second deadline is backed by the supervisor's eight-second Job.
"""
import ctypes as c
from ctypes import wintypes as w
import math
from pathlib import Path
import time

VERSION = 'windows_winhttp_native_tls_explicit_host_v2'
HOSTS = {'api.deepl.com', 'api-free.deepl.com'}
MAX_REQUEST = 3072
MAX_RESPONSE = 65536


class WinHttpError(ValueError):
    def __init__(self, code, winerror=0):
        super().__init__(code)
        self.winerror = winerror if type(winerror) is int and 0 <= winerror <= 0xFFFFFFFF else 0


def _configure_api(api):
    handle, pointer, dword_pointer = c.c_void_p, c.c_void_p, c.POINTER(w.DWORD)
    signatures = {
        'WinHttpOpen': ([w.LPCWSTR, w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD], handle),
        'WinHttpConnect': ([handle, w.LPCWSTR, w.WORD, w.DWORD], handle),
        'WinHttpOpenRequest': ([handle, w.LPCWSTR, w.LPCWSTR, w.LPCWSTR, w.LPCWSTR,
                               c.POINTER(w.LPCWSTR), w.DWORD], handle),
        'WinHttpSetOption': ([handle, w.DWORD, pointer, w.DWORD], w.BOOL),
        'WinHttpSetTimeouts': ([handle, c.c_int, c.c_int, c.c_int, c.c_int], w.BOOL),
        'WinHttpSendRequest': ([handle, w.LPCWSTR, w.DWORD, pointer, w.DWORD, w.DWORD, c.c_size_t], w.BOOL),
        'WinHttpReceiveResponse': ([handle, pointer], w.BOOL),
        'WinHttpQueryHeaders': ([handle, w.DWORD, w.LPCWSTR, pointer, dword_pointer, dword_pointer], w.BOOL),
        'WinHttpReadData': ([handle, pointer, w.DWORD, dword_pointer], w.BOOL),
        'WinHttpCloseHandle': ([handle], w.BOOL),
    }
    for name, (arguments, result) in signatures.items():
        function = getattr(api, name)
        function.argtypes, function.restype = arguments, result
    return api


def _load_api():
    # Resolve the trusted system directory through Windows, never PATH/cwd/env.
    kernel = c.WinDLL('kernel32.dll', use_last_error=True, winmode=0x800)
    kernel.GetSystemDirectoryW.argtypes = [w.LPWSTR, w.UINT]
    kernel.GetSystemDirectoryW.restype = w.UINT
    directory = c.create_unicode_buffer(32768)
    length = kernel.GetSystemDirectoryW(directory, len(directory))
    if not 0 < length < len(directory):
        raise WinHttpError('network_error', c.get_last_error())
    return _configure_api(c.WinDLL(str(Path(directory.value) / 'winhttp.dll'),
                                  use_last_error=True, winmode=0x800))


def post(data, key, timeout_seconds=6, api=None, host='api.deepl.com'):
    return _request(data, key, 'POST', '/v2/translate', timeout_seconds, api, host)


def usage(key, timeout_seconds=6, api=None, host='api.deepl.com'):
    return _request(b'', key, 'GET', '/v2/usage', timeout_seconds, api, host)


def _request(data, key, method, resource, timeout_seconds=6, api=None, host='api.deepl.com'):
    """Only the two declared host/path/method combinations are supported."""
    if (method, resource) not in {('POST', '/v2/translate'), ('GET', '/v2/usage')}:
        raise WinHttpError('protocol_error')
    if host not in HOSTS:
        raise WinHttpError('endpoint_key_mismatch')
    if not isinstance(data, bytes) or len(data) > MAX_REQUEST:
        raise WinHttpError('input_too_long')
    if not isinstance(key, str) or not 16 <= len(key) <= 256 or any(not 33 <= ord(ch) <= 126 for ch in key):
        raise WinHttpError('credential_invalid')
    if not 0 < timeout_seconds <= 6:
        raise WinHttpError('request_timeout')
    deadline = time.monotonic() + timeout_seconds
    api = _load_api() if api is None else api
    handles = []

    def checked(value):
        if not value:
            error = c.get_last_error()
            code = 'request_timeout' if error == 12002 else 'tls_error' if error == 12175 else 'network_error'
            raise WinHttpError(code, error)
        return value

    def remaining():
        seconds = deadline - time.monotonic()
        if seconds <= 0:
            raise WinHttpError('request_timeout')
        return max(1, math.ceil(seconds * 1000))

    def arm(handle):
        milliseconds = remaining()
        checked(api.WinHttpSetTimeouts(handle, milliseconds, milliseconds, milliseconds, milliseconds))

    def option(handle, name, value):
        flag = w.DWORD(value)
        checked(api.WinHttpSetOption(handle, name, c.byref(flag), c.sizeof(flag)))

    try:
        remaining()
        session = checked(api.WinHttpOpen('GameTranslationCompanion/DeepL-v1', 1, None, None, 0))
        handles.append(session)
        arm(session)
        connection = checked(api.WinHttpConnect(session, host, 443, 0))
        handles.append(connection)
        remaining()
        request = checked(api.WinHttpOpenRequest(connection, method, resource,
                                                 None, None, None, 0x00800000))
        handles.append(request)
        # REDIRECT_POLICY_NEVER; HIGH forbids default Windows credentials.
        option(request, 88, 0)
        option(request, 77, 2)
        # Also disable authentication negotiation and redirect processing.
        option(request, 63, 0x00000004 | 0x00000002)
        arm(request)
        headers = ('Content-Type: application/json\r\n' if method == 'POST' else '')
        headers += 'Authorization: DeepL-Auth-Key ' + key + '\r\n'
        buffer = c.create_string_buffer(data)
        checked(api.WinHttpSendRequest(request, headers, len(headers), buffer, len(data), len(data), 0))
        arm(request)
        checked(api.WinHttpReceiveResponse(request, None))
        arm(request)
        status, size = w.DWORD(), w.DWORD(c.sizeof(w.DWORD))
        checked(api.WinHttpQueryHeaders(request, 19 | 0x20000000, None,
                                        c.byref(status), c.byref(size), None))
        if not 100 <= status.value <= 599:
            raise WinHttpError('protocol_error')
        chunks, total = [], 0
        while total <= MAX_RESPONSE:
            arm(request)
            amount = min(4096, MAX_RESPONSE + 1 - total)
            output, count = c.create_string_buffer(amount), w.DWORD()
            checked(api.WinHttpReadData(request, output, amount, c.byref(count)))
            remaining()
            if count.value > amount:
                raise WinHttpError('protocol_error')
            if not count.value:
                break
            chunks.append(output.raw[:count.value])
            total += count.value
        if total > MAX_RESPONSE:
            raise WinHttpError('http_response_bound')
        return status.value, b''.join(chunks)
    finally:
        for handle in reversed(handles):
            api.WinHttpCloseHandle(handle)
