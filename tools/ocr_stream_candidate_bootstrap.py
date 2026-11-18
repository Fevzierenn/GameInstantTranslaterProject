"""Fixed -I -S entrypoint for the isolated, already supplied OCR candidate.

No site or .pth processing. The frozen inventory owns allowed Python/native
origins; this module never downloads or installs anything.
"""

import hashlib
import importlib.machinery
import json
from pathlib import Path
import sys
import threading

INITIAL_PATH_HOOKS = tuple(sys.path_hooks)


class SpawnPolicy:
    """A verified-source import guard; the Windows Job remains containment."""
    def __init__(self, executable, tessdata, supply, mode):
        self.executable, self.tessdata, self.supply = map(lambda p: Path(p).resolve(), (executable, tessdata, supply))
        self.mode, self.allowed, self.blocked = mode, None, 0
        self.last_blocked_event, self.last_blocked_reason = 0, 0
        import subprocess
        self.execute_child_code = subprocess.Popen._execute_child.__code__
        self.execute_child_source = Path(subprocess.__file__).resolve()
        self.execute_child_sha256 = digest(self.execute_child_source)
        self.owner_thread, self.popen_armed, self.native_consumed = None, False, False

    def begin(self, command):
        command = tuple(map(str, command))
        require(self.allowed is None and Path(command[0]).resolve() == self.executable, 60)
        version = command == (str(self.executable), "--version") and self.mode == "diagnostic"
        recognize = (len(command) == 9 and self.mode == "worker" and command[2:4] == ("stdout", "--tessdata-dir")
                     and Path(command[4]).resolve() == self.tessdata
                     and command[5:] == ("-l", "eng", "--psm", "6")
                     and Path(command[1]).resolve().is_relative_to(self.supply)
                     and Path(command[1]).suffix == ".pgm")
        require(version or recognize, 61)
        self.allowed = command
        self.owner_thread = threading.get_ident()
        self.popen_armed, self.native_consumed = False, False

    def end(self):
        self.allowed = None
        self.owner_thread, self.popen_armed, self.native_consumed = None, False, False

    def verified_callsite(self, frame):
        import subprocess
        local = frame.f_locals
        return (frame.f_code is self.execute_child_code
                and subprocess.Popen._execute_child.__code__ is self.execute_child_code
                and Path(frame.f_code.co_filename).resolve() == self.execute_child_source
                and digest(self.execute_child_source) == self.execute_child_sha256
                and local.get("shell") is False and local.get("creationflags") == 0x8
                and local.get("executable") is not None
                and Path(local["executable"]).resolve() == self.executable
                and local.get("args") == subprocess.list2cmdline(self.allowed))

    def audit(self, event, arguments):
        launches = (event in ("subprocess.Popen", "_winapi.CreateProcess", "os.system", "os.startfile",
                              "os.posix_spawn", "os.posix_spawnp")
                    or event.startswith("os.spawn") or event.startswith("os.exec"))
        if not launches:
            return
        permitted = False
        if (self.allowed is not None and threading.get_ident() == self.owner_thread
                and event in ("subprocess.Popen", "_winapi.CreateProcess")):
            import subprocess
            pinned_application = arguments[0] is not None and Path(arguments[0]).resolve() == self.executable
            callsite = self.verified_callsite(sys._getframe(1))
            if event == "subprocess.Popen":
                exact_argv = (arguments[1] == subprocess.list2cmdline(self.allowed)
                              if isinstance(arguments[1], str) else tuple(map(str, arguments[1])) == self.allowed)
                permitted = pinned_application and exact_argv and callsite and not self.popen_armed and not self.native_consumed
                if permitted:
                    self.popen_armed = True
            else:
                # This host exposes U+0001 instead of argv in the native audit
                # payload. It is never evidence of argv: the verified stdlib
                # callsite's live args and one-use same-thread grant are required.
                permitted = pinned_application and callsite and self.popen_armed and not self.native_consumed
                if permitted:
                    self.popen_armed, self.native_consumed = False, True
        if not permitted:
            self.blocked += 1
            self.last_blocked_event = {"subprocess.Popen": 1, "_winapi.CreateProcess": 2}.get(event, 9)
            self.last_blocked_reason = (1 if self.allowed is None else 2 if arguments[0] is None
                                        else 3 if Path(arguments[0]).resolve() != self.executable else 4)
            # stdlib platform's existing Windows discovery fallback handles
            # OSError and proceeds to real native version APIs.
            raise OSError(5, "offline_process_launch_denied")


class OriginFailure(RuntimeError):
    def __init__(self, code, path=None):
        self.code = code
        self.origin_path = None if path is None else str(path)
        self.origin_token = None if path is None else hashlib.sha256(str(path).encode("utf-8")).hexdigest()
        self.origin_basename_token = None if path is None else hashlib.sha256(Path(path).name.encode("utf-8")).hexdigest()
        self.origin_kind = None if path is None else {".py": 1, ".pyc": 2, ".pyd": 3, ".dll": 4}.get(Path(path).suffix.lower(), 5)


def digest(path):
    value = hashlib.sha256()
    with Path(path).open("rb") as stream:
        while block := stream.read(1024 * 1024):
            value.update(block)
    return value.hexdigest()


def require(condition, code=1):
    if not condition:
        raise OriginFailure(code)


def verified_file(path, files):
    path = Path(path).resolve()
    expected = files.get(str(path).replace("\\", "/"))
    if expected is None:
        raise OriginFailure(10, path)
    if digest(path) != expected:
        raise OriginFailure(11, path)


def checked_host_records(host):
    """Current candidate binds the same three named host components, reverified separately."""
    expected = {"MpOAV.dll": ("Microsoft Corporation", "existing_windows_defender"),
                "com_antivirus.dll": ("Kaspersky", "existing_third_party_kaspersky"),
                "product_info.dll": ("Kaspersky", "existing_third_party_kaspersky")}
    records = host.get("files")
    require(host.get("schema_version") == 4 and isinstance(records, list) and len(records) == 3, 70)
    require({Path(record["path"]).name for record in records} == set(expected), 70)
    seen = set()
    for record in records:
        path = Path(record["path"]).resolve()
        key = str(path).replace("\\", "/")
        company, category = expected[path.name]
        require(key not in seen and key == record["path"], 70)
        seen.add(key)
        require(record["company"] == company and record["trust_category"] == category
                and record.get("product") and record.get("description") and record.get("file_version")
                and record["signature_status"] == "Valid" and record["signature_type"] == "Authenticode"
                and record.get("signer_subject") and record.get("signer_issuer")
                and record.get("signer_thumbprint") and record.get("signature_verified_utc"), 70)
        require(digest(path) == record["sha256"], 71)
    return records


def verify_modules(files, source_hashes, root):
    for module in tuple(sys.modules.values()):
        spec = getattr(module, "__spec__", None)
        origin = getattr(spec, "origin", None)
        if origin in (None, "built-in", "frozen"):
            continue
        path = Path(origin).resolve()
        if path.is_relative_to(root / "tools"):
            key = str(path.relative_to(root)).replace("\\", "/")
            require(key in source_hashes and digest(path) == source_hashes[key])
        else:
            verified_file(path, files)
        cached = getattr(module, "__cached__", None)
        if cached and Path(cached).is_file():
            verified_file(cached, files)


def verify_native_modules(files):
    import ctypes as c
    from ctypes import wintypes as w
    kernel, psapi = c.WinDLL("kernel32", use_last_error=True), c.WinDLL("psapi", use_last_error=True)
    kernel.GetCurrentProcess.restype = w.HANDLE
    kernel.GetWindowsDirectoryW.argtypes = [w.LPWSTR, w.UINT]
    psapi.EnumProcessModules.argtypes = [w.HANDLE, c.POINTER(w.HMODULE), w.DWORD, c.POINTER(w.DWORD)]
    psapi.GetModuleFileNameExW.argtypes = [w.HANDLE, w.HMODULE, w.LPWSTR, w.DWORD]
    process, count = kernel.GetCurrentProcess(), w.DWORD()
    modules = (w.HMODULE * 2048)()
    require(psapi.EnumProcessModules(process, modules, c.sizeof(modules), c.byref(count)))
    require(count.value <= c.sizeof(modules))
    windows = c.create_unicode_buffer(32768)
    require(kernel.GetWindowsDirectoryW(windows, len(windows)))
    system_roots = [Path(windows.value) / "System32", Path(windows.value) / "WinSxS"]
    failures = []
    for handle in modules[:count.value // c.sizeof(w.HMODULE)]:
        name = c.create_unicode_buffer(32768)
        require(psapi.GetModuleFileNameExW(process, handle, name, len(name)))
        path = Path(name.value).resolve()
        if any(path.is_relative_to(root) for root in system_roots):
            continue
        try:
            verified_file(path, files)
        except OriginFailure as error:
            failures.append(error)
    if failures:
        first = failures[0]
        first.origin_paths = [error.origin_path for error in failures]
        raise first
    return count.value // c.sizeof(w.HMODULE)


def verify_hooks(allowlist):
    require(sys.path == allowlist, 20)
    require(sys.meta_path == [importlib.machinery.BuiltinImporter,
                              importlib.machinery.FrozenImporter, importlib.machinery.PathFinder], 21)
    require(tuple(sys.path_hooks) == INITIAL_PATH_HOOKS, 22)
    require(len(sys.path_hooks) == 2 and sys.path_hooks[0].__module__ == "zipimport"
            and sys.path_hooks[1].__module__ == "_frozen_importlib_external")
    require(not any(name in sys.modules for name in ("site", "sitecustomize", "usercustomize")), 23)


def main():
    require(sys.flags.isolated and sys.flags.no_site and sys.flags.ignore_environment)
    require(len(sys.argv) >= 3 and sys.argv[1] == "--config")
    config_path = Path(sys.argv[2]).resolve()
    root = Path(__file__).resolve().parent.parent
    cfg = json.loads(config_path.read_text(encoding="utf-8"))
    require(digest(Path(__file__)) == cfg["source_hashes"]["tools/ocr_stream_candidate_bootstrap.py"])
    inventory_path = root / cfg["import_inventory_path"]
    require(digest(inventory_path) == cfg["import_inventory_sha256"])
    inventory = json.loads(inventory_path.read_text(encoding="utf-8"))
    files = inventory["files"]
    if cfg.get("host_native_inventory_path"):
        host_path = root / cfg["host_native_inventory_path"]
        require(digest(host_path) == cfg["host_native_inventory_sha256"])
        host = json.loads(host_path.read_text(encoding="utf-8-sig"))
        files = dict(files)
        for record in checked_host_records(host):
            path = Path(record["path"]).resolve()
            files[str(path).replace("\\", "/")] = record["sha256"]
    require(Path(sys.executable).resolve() == Path(inventory["base_executable"]).resolve())
    require(Path(sys.prefix).resolve() == Path(inventory["base_prefix"]).resolve()
            and sys.prefix == sys.base_prefix)
    verified_file(sys.executable, files)
    verify_modules(files, cfg["source_hashes"], root)
    sys.path[:] = inventory["allowlist"]
    verify_hooks(inventory["allowlist"])
    require(all(Path(path).is_absolute() and Path(path).is_dir() for path in sys.path))
    sys.path_importer_cache.clear()
    sys.dont_write_bytecode = True
    sys.pycache_prefix = str(root / "build/ocr-candidates/ppocrv5/unwritten-bytecode")
    require(not Path(sys.pycache_prefix).exists())
    supply = root / "build/ocr-candidates/ppocrv5"
    engine = root / "build/ocr-dependencies/tesseract-5.5.3"
    policy = SpawnPolicy(engine / "tesseract.exe", engine / "tessdata", supply,
                         sys.argv[3] if len(sys.argv) > 3 else "")
    sys.addaudithook(policy.audit)
    import ocr_stream_candidate_backend as backend
    verify_modules(files, cfg["source_hashes"], root)
    # Runtime dependencies are verified again after import/session-only setup.
    backend.verify_import_origins = lambda: (
        verify_hooks(inventory["allowlist"]), verify_modules(files, cfg["source_hashes"], root),
        verify_native_modules(files))
    backend.begin_child, backend.end_child = policy.begin, policy.end
    backend.blocked_launch_count = lambda: policy.blocked
    backend.blocked_launch_details = lambda: [policy.last_blocked_event, policy.last_blocked_reason]
    sys.argv = [str(root / "tools/ocr_stream_candidate_backend.py"), *sys.argv[3:]]
    return backend.main()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception:
        print('{"status":"unsupported"}')
        sys.exit(1)
