"""Bounded, project-local supply for the explicitly authorized PP-OCRv5 probe.

No OCR inference. Network acquisition and offline installation are separate phases.
Uses pip's vendored packaging solely to interpret wheel/requirement metadata.
"""

from __future__ import annotations

import argparse
import email.parser
import hashlib
import json
from pathlib import Path
import platform
import struct
import subprocess
import sys
import sysconfig
import urllib.request
import venv
import zipfile

from pip._vendor.packaging.markers import default_environment
from pip._vendor.packaging.requirements import Requirement
from pip._vendor.packaging.specifiers import SpecifierSet
from pip._vendor.packaging.tags import sys_tags
from pip._vendor.packaging.utils import canonicalize_name, parse_wheel_filename
from pip._vendor.packaging.version import Version


PROJECT = Path(__file__).resolve().parents[1]
ROOT = PROJECT / "build/ocr-candidates/ppocrv5"
MANIFEST = PROJECT / "docs/text-detector-supply.json"
MAX_DOWNLOAD = 256 * 1024 * 1024
MAX_DISK = 1024 * 1024 * 1024
TOP = {"rapidocr": "3.10.0", "onnxruntime": "1.31.1"}


class SupplyError(Exception):
    """Safe public failure without raw network or installer diagnostics."""


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def write_json(path: Path, value: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text(json.dumps(value, indent=2, ensure_ascii=True) + "\n", encoding="utf-8")
    temporary.replace(path)


def disk_bytes(root: Path = ROOT) -> int:
    return sum(p.stat().st_size for p in root.rglob("*") if p.is_file()) if root.exists() else 0


def write_bounded(path: Path, content: bytes) -> None:
    if not path.resolve().is_relative_to(ROOT.resolve()):
        raise SupplyError("Archive member escapes authorized root")
    previous_size = path.stat().st_size if path.is_file() else 0
    if disk_bytes() - previous_size + len(content) > MAX_DISK:
        raise SupplyError("Artifact expansion exceeds disk budget")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)


def check_host() -> dict:
    host = {"python": platform.python_version(), "platform": sysconfig.get_platform(),
            "pointer_bits": struct.calcsize("P") * 8,
            "free_threaded": bool(sysconfig.get_config_var("Py_GIL_DISABLED"))}
    if (sys.version_info[:2] != (3, 14) or host["platform"] != "win-amd64"
            or host["pointer_bits"] != 64 or host["free_threaded"]):
        raise SupplyError("Host does not match authorized standard CPython 3.14 Windows AMD64 ABI")
    return host


class Acquisition:
    """Cumulative byte accounting persists even for failed or corrupt downloads."""

    def __init__(self, root: Path = ROOT, maximum: int = MAX_DOWNLOAD):
        self.root = root
        self.maximum = maximum
        self.ledger_path = root / "locks/download-ledger.json"
        self.ledger = json.loads(self.ledger_path.read_text()) if self.ledger_path.exists() else {
            "schema_version": 1, "received_bytes": 0, "requests": []}
        # Never inherit credentials, proxy configuration or a private package index.
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    def fetch(self, url: str, relative: str, *, sha256: str | None = None,
              expected_size: int | None = None, limit: int = 4 * 1024 * 1024) -> bytes:
        path = self.root / relative
        if path.exists():
            data = path.read_bytes()
            if sha256 and digest(data) != sha256:
                raise SupplyError("Existing artifact hash mismatch: " + relative)
            if expected_size is not None and len(data) != expected_size:
                raise SupplyError("Existing artifact size mismatch: " + relative)
            return data
        remaining = self.maximum - self.ledger["received_bytes"]
        bound = min(limit, remaining)
        if expected_size is not None and expected_size > bound:
            raise SupplyError("Download budget preflight rejected: " + relative)
        if bound <= 0 or disk_bytes(self.root) + bound > MAX_DISK:
            raise SupplyError("Acquisition budget exhausted")
        if not url.startswith("https://"):
            raise SupplyError("Only explicit HTTPS sources are allowed")
        received = 0
        data = bytearray()
        try:
            with self.opener.open(urllib.request.Request(url, headers={"User-Agent": "CompanionAuthorizedSupply/1"}), timeout=60) as response:
                if not response.geturl().startswith("https://"):
                    raise SupplyError("Non-HTTPS artifact redirect")
                content_length = response.headers.get("Content-Length")
                if content_length and int(content_length) > bound:
                    raise SupplyError("Response exceeds acquisition budget")
                while True:
                    if received == bound:
                        if content_length is not None and int(content_length) == received:
                            break
                        raise SupplyError("Response reached acquisition budget without a bounded length")
                    chunk = response.read(min(65536, bound - received))
                    if not chunk:
                        break
                    received += len(chunk)
                    if received > bound:
                        raise SupplyError("Response exceeds acquisition budget")
                    data.extend(chunk)
        except SupplyError:
            raise
        except Exception as error:
            raise SupplyError("Network acquisition failed for " + relative + " (" + type(error).__name__ + ")") from None
        finally:
            self.ledger["received_bytes"] += received
            self.ledger["requests"].append({"source": url, "path": relative, "received_bytes": received})
            write_json(self.ledger_path, self.ledger)
        actual = bytes(data)
        if sha256 and digest(actual) != sha256:
            raise SupplyError("Downloaded artifact hash mismatch: " + relative)
        if expected_size is not None and len(actual) != expected_size:
            raise SupplyError("Downloaded artifact size mismatch: " + relative)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(actual)
        return actual

    def pypi(self, name: str, version: str | None = None) -> dict:
        suffix = "/" + version if version else ""
        key = name + ("-" + version if version else "-releases")
        return json.loads(self.fetch("https://pypi.org/pypi/" + name + suffix + "/json",
                                     "metadata/" + key + ".json", limit=8 * 1024 * 1024))


def compatible_wheel(files: list[dict], constraints: list[Requirement],
                     tags: list | None = None) -> dict | None:
    tag_rank = {tag: index for index, tag in enumerate(tags if tags is not None else sys_tags())}
    matches = []
    for item in files:
        if item.get("yanked") or item.get("packagetype") != "bdist_wheel":
            continue
        try:
            _, version, _, wheel_tags = parse_wheel_filename(item["filename"])
        except Exception:
            continue
        ranks = [tag_rank[tag] for tag in wheel_tags if tag in tag_rank]
        requires_python = item.get("requires_python")
        if (not ranks or any(version not in req.specifier for req in constraints)
                or (requires_python and Version(platform.python_version()) not in SpecifierSet(requires_python))):
            continue
        matches.append((min(ranks), item["filename"], item))
    return min(matches, key=lambda item: item[:2])[2] if matches else None


def active_requirements(metadata: dict) -> list[Requirement]:
    environment = default_environment()
    environment["extra"] = ""
    requirements = []
    for text in metadata.get("requires_dist") or []:
        requirement = Requirement(text)
        if requirement.marker is None or requirement.marker.evaluate(environment):
            if requirement.url or requirement.extras:
                raise SupplyError("Unsupported URL or dependency extras; stop rather than change supply route")
            requirements.append(requirement)
    return requirements


def resolve(acquisition: Acquisition) -> list[dict]:
    selected: dict[str, dict] = {}
    # Recompute the reachable closure after every selection; stale dependencies disappear.
    for _ in range(100):
        requirements = {name: [Requirement(name + "==" + version)] for name, version in TOP.items()}
        queue = list(TOP)
        reached = set()
        while queue:
            name = queue.pop(0)
            if name in reached:
                continue
            reached.add(name)
            if name not in selected:
                continue
            for requirement in active_requirements(selected[name]["metadata"]):
                child = canonicalize_name(requirement.name)
                requirements.setdefault(child, []).append(requirement)
                queue.append(child)
        selected = {name: entry for name, entry in selected.items() if name in requirements}
        changed = False
        for name in sorted(requirements):
            constraints = requirements[name]
            if name in selected and all(Version(selected[name]["version"]) in req.specifier for req in constraints):
                continue
            release_data = acquisition.pypi(name)
            versions = sorted((Version(version) for version in release_data["releases"]
                               if not Version(version).is_prerelease and not Version(version).is_devrelease), reverse=True)
            wheel = None
            for version in versions:
                if all(version in req.specifier for req in constraints):
                    wheel = compatible_wheel(release_data["releases"][str(version)], constraints)
                    if wheel:
                        break
            if wheel is None:
                raise SupplyError("No authorized ABI-compatible wheel for " + name)
            metadata = acquisition.pypi(name, str(version))["info"]
            selected[name] = {"name": name, "version": str(version), "filename": wheel["filename"],
                              "source": wheel["url"], "sha256": wheel["digests"]["sha256"],
                              "size": wheel["size"], "metadata": metadata}
            changed = True
        if not changed:
            return [selected[name] for name in sorted(selected)]
    raise SupplyError("Dependency constraints did not converge; no installation performed")


def inspect_wheel(path: Path, entry: dict, selected: dict[str, str]) -> dict:
    data = path.read_bytes()
    if digest(data) != entry["sha256"] or len(data) != entry["size"]:
        raise SupplyError("Wheel hash or size mismatch before inventory")
    with zipfile.ZipFile(path) as archive:
        names = archive.namelist()
        metadata_path = next(name for name in names if name.endswith(".dist-info/METADATA"))
        metadata = email.parser.BytesParser().parsebytes(archive.read(metadata_path))
        if canonicalize_name(metadata["Name"]) != entry["name"] or metadata["Version"] != entry["version"]:
            raise SupplyError("Wheel identity differs from resolved metadata")
        requirements = metadata.get_all("Requires-Dist", [])
        for requirement in active_requirements({"requires_dist": requirements}):
            name = canonicalize_name(requirement.name)
            if name not in selected or Version(selected[name]) not in requirement.specifier:
                raise SupplyError("Actual wheel dependency is unresolved: " + name)
        notices = []
        for name in names:
            if name.endswith("/"):
                continue
            leaf = Path(name).name.lower()
            if any(word in leaf for word in ("license", "licence", "notice", "copyright", "copying")):
                content = archive.read(name)
                notice_path = ROOT / "notices/wheels" / entry["name"] / name
                write_bounded(notice_path, content)
                notices.append({"archive_path": name, "sha256": digest(content), "bytes": len(content)})
        return {key: entry[key] for key in ("name", "version", "filename", "source", "sha256", "size")} | {
            "requires_dist": requirements, "license_expression": metadata.get("License-Expression"),
            "license_declared": metadata.get("License"),
            "license_classifiers": [value for value in metadata.get_all("Classifier", []) if value.startswith("License ::")],
            "notices": notices, "expanded_bytes": sum(item.file_size for item in archive.infolist())}


def acquire() -> None:
    host = check_host()
    existing_inventory = ROOT / "locks/supply-inventory.json"
    if existing_inventory.exists() and json.loads(existing_inventory.read_text(encoding="utf-8"))["status"].startswith("installed"):
        raise SupplyError("Installed supply is frozen; no reacquisition or replacement")
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    acquisition = Acquisition()
    entries = resolve(acquisition)
    pins = {item["file"]: item for item in manifest["artifacts"]}
    for entry in entries:
        if entry["name"] in TOP and (entry["filename"] not in pins or entry["sha256"] != pins[entry["filename"]]["sha256"]):
            raise SupplyError("Published top-level wheel differs from immutable approved pin")
    total_wheels = sum(entry["size"] for entry in entries)
    if acquisition.ledger["received_bytes"] + total_wheels > MAX_DOWNLOAD:
        raise SupplyError("Resolved wheel set exceeds total download cap")
    write_json(ROOT / "locks/resolution.json", {"host": host, "packages": entries})
    for entry in entries:
        acquisition.fetch(entry["source"], "wheelhouse/" + entry["filename"],
                          sha256=entry["sha256"], expected_size=entry["size"], limit=MAX_DOWNLOAD)
    expanded = 0
    for entry in entries:
        with zipfile.ZipFile(ROOT / "wheelhouse" / entry["filename"]) as archive:
            expanded += sum(item.file_size for item in archive.infolist())
    # Includes installation plus conservative duplicate-source/notice allowance.
    if disk_bytes() + expanded * 2 + 64 * 1024 * 1024 > MAX_DISK:
        raise SupplyError("Wheel expansion and inventory preflight exceeds disk budget")
    selected = {entry["name"]: entry["version"] for entry in entries}
    inventory = [inspect_wheel(ROOT / "wheelhouse" / entry["filename"], entry, selected) for entry in entries]
    # Same-tag package sources and license files are available read-only to the backend now.
    with zipfile.ZipFile(ROOT / "wheelhouse/rapidocr-3.10.0-py3-none-any.whl") as archive:
        for name in archive.namelist():
            if name.startswith("rapidocr/") and not name.endswith("/"):
                target = ROOT / "source" / name
                write_bounded(target, archive.read(name))
    models = []
    for pin in manifest["artifacts"]:
        if pin["id"] not in ("text_detector", "english_recognizer"):
            continue
        data = acquisition.fetch(pin["source"], "models/" + pin["file"], sha256=pin["sha256"], limit=32 * 1024 * 1024)
        models.append({"file": pin["file"], "source": pin["source"], "sha256": pin["sha256"], "size": len(data)})
    write_json(ROOT / "locks/supply-inventory.json", {"schema_version": 1, "status": "acquired_not_installed",
               "host": host, "wheels": inventory, "models": models,
               "received_bytes": acquisition.ledger["received_bytes"], "disk_bytes": disk_bytes()})
    lock = "".join(item["name"] + "==" + item["version"] + " --hash=sha256:" + item["sha256"] + "\n" for item in inventory)
    (ROOT / "locks/requirements.lock").write_text(lock, encoding="ascii")
    print(json.dumps({"status": "acquired_not_installed", "wheels": len(inventory),
                      "download_bytes": acquisition.ledger["received_bytes"], "disk_bytes": disk_bytes()}))


def install() -> None:
    check_host()
    inventory_path = ROOT / "locks/supply-inventory.json"
    inventory = json.loads(inventory_path.read_text())
    if not inventory.get("converted_model_license_evidence"):
        raise SupplyError("Converted model license evidence is not yet inventoried")
    for item in inventory["wheels"]:
        inspect_wheel(ROOT / "wheelhouse" / item["filename"], item,
                      {entry["name"]: entry["version"] for entry in inventory["wheels"]})
    for item in inventory["models"]:
        if digest((ROOT / "models" / item["file"]).read_bytes()) != item["sha256"]:
            raise SupplyError("Model hash mismatch before install")
    prospective = disk_bytes() + sum(item["expanded_bytes"] for item in inventory["wheels"]) + 64 * 1024 * 1024
    if prospective > MAX_DISK:
        raise SupplyError("Expanded environment would exceed disk budget")
    environment = ROOT / "venv"
    if environment.exists():
        raise SupplyError("Environment already exists; stop rather than mutate an installed environment")
    venv.EnvBuilder(with_pip=True, clear=False, symlinks=False).create(environment)
    command = [str(environment / "Scripts/python.exe"), "-I", "-m", "pip", "--isolated",
               "--disable-pip-version-check", "--no-input", "--no-cache-dir", "install",
               "--no-index", "--find-links", str(ROOT / "wheelhouse"), "--only-binary=:all:",
               "--require-hashes", "--no-deps", "-r", str(ROOT / "locks/requirements.lock")]
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300, check=False)
    # Raw installer output is deliberately never forwarded to public logs.
    (ROOT / "locks/offline-install.log").write_bytes(result.stdout)
    if result.returncode:
        raise SupplyError("Offline installation failed; diagnostic bytes retained only in ignored root")
    if disk_bytes() > MAX_DISK:
        raise SupplyError("Post-install disk budget exceeded")
    inventory["status"] = "installed_offline_verified_hashes_no_inference"
    inventory["disk_bytes"] = disk_bytes()
    inventory["install"] = {"offline": True, "require_hashes": True, "only_binary": True, "no_cache": True,
                            "venv_python": str(environment / "Scripts/python.exe")}
    write_json(inventory_path, inventory)
    print(json.dumps({"status": inventory["status"], "disk_bytes": disk_bytes()}))


def acquire_notices() -> None:
    """Acquire notices only; model-host declarations are distinct from code licensing."""
    acquisition = Acquisition()
    sources = [
        ("https://www.modelscope.cn/api/v1/models/RapidAI/RapidOCR", "notices/models/modelscope-repository-metadata.json"),
        ("https://www.modelscope.cn/models/RapidAI/RapidOCR/resolve/v3.10.0/README.md", "notices/models/README-v3.10.0.md"),
        ("https://www.apache.org/licenses/LICENSE-2.0.txt", "notices/wheels/flatbuffers/declared-Apache-2.0-text.txt"),
        ("https://raw.githubusercontent.com/RapidAI/RapidOCR/v3.10.0/python/rapidocr/default_models.yaml", "notices/models/default_models-v3.10.0.yaml"),
    ]
    evidence = []
    for source, relative in sources:
        data = acquisition.fetch(source, relative)
        evidence.append({"source": source, "path": relative, "sha256": digest(data), "bytes": len(data)})
    model_card = (ROOT / "notices/models/README-v3.10.0.md").read_text(encoding="utf-8")
    metadata = json.loads((ROOT / "notices/models/modelscope-repository-metadata.json").read_text(encoding="utf-8"))
    if "license: Apache License 2.0" not in model_card or metadata["Data"]["License"] != "Apache License 2.0":
        raise SupplyError("Converted model host license declarations are absent or disagree")
    local_config = ROOT / "source/rapidocr/default_models.yaml"
    if digest(local_config.read_bytes()) != evidence[-1]["sha256"]:
        raise SupplyError("Pinned hash-source configuration differs from verified package")
    inventory_path = ROOT / "locks/supply-inventory.json"
    inventory = json.loads(inventory_path.read_text(encoding="utf-8"))
    inventory["converted_model_license_evidence"] = {
        "license_declared": "Apache-2.0",
        "scope": "RapidAI/RapidOCR model-host repository containing the acquired converted ONNX files",
        "pinned_card": evidence[1], "repository_metadata": evidence[0], "pinned_hash_source": evidence[-1],
        "limitations": "Host declarations; no separate per-weight LICENSE file at pinned tag. Not inferred from PaddleOCR or RapidOCR code license. Local evaluation only; no redistribution.",
    }
    for item in inventory["wheels"]:
        if item["name"] == "flatbuffers":
            item["external_notice"] = evidence[2]
            item["notice_limitation"] = "Wheel declares Apache 2.0 but contains no LICENSE/NOTICE file; official license text retained, no artifact-specific copyright notice supplied. Local evaluation only."
        if not item["notices"] and not item.get("external_notice"):
            raise SupplyError("Dependency has no inventoried notice: " + item["name"])
    inventory["received_bytes"] = acquisition.ledger["received_bytes"]
    inventory["disk_bytes"] = disk_bytes()
    write_json(inventory_path, inventory)
    print(json.dumps({"status": "notices_inventoried", "download_bytes": acquisition.ledger["received_bytes"]}))


def freeze() -> None:
    inventory_path = ROOT / "locks/supply-inventory.json"
    inventory = json.loads(inventory_path.read_text(encoding="utf-8"))
    if inventory["status"] != "installed_offline_verified_hashes_no_inference":
        raise SupplyError("Only completed offline supply can be frozen")
    for directory, items, name_key in (("wheelhouse", inventory["wheels"], "filename"),
                                       ("models", inventory["models"], "file")):
        for item in items:
            if digest((ROOT / directory / item[name_key]).read_bytes()) != item["sha256"]:
                raise SupplyError("Post-install artifact hash mismatch")
    paths = ["locks/supply-inventory.json", "locks/requirements.lock", "locks/resolution.json",
             "locks/download-ledger.json", "source/rapidocr/default_models.yaml", "source/rapidocr/config.yaml"]
    if (ROOT / "locks/capability-inspection.json").exists():
        paths.append("locks/capability-inspection.json")
    frozen = {"schema_version": 1, "evidence": "Dependency supply only; no inference, bounded execution or quality claim",
              "approved_manifest_sha256": digest(MANIFEST.read_bytes()),
              "files": {path: digest((ROOT / path).read_bytes()) for path in paths},
              "received_bytes": inventory["received_bytes"], "disk_bytes_at_freeze": disk_bytes(),
              "capability_inspection_scope": "Imports and ORT session metadata only; process exited, not run under bounded Job, not a memory-fit claim"}
    write_json(ROOT / "locks/supply-freeze.json", frozen)
    print(json.dumps({"status": "frozen", "inventory_sha256": frozen["files"]["locks/supply-inventory.json"],
                      "freeze_sha256": digest((ROOT / "locks/supply-freeze.json").read_bytes()),
                      "disk_bytes": disk_bytes()}))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("acquire", "notices", "install", "freeze", "status"))
    arguments = parser.parse_args()
    try:
        if arguments.action == "acquire":
            acquire()
        elif arguments.action == "install":
            install()
        elif arguments.action == "notices":
            acquire_notices()
        elif arguments.action == "freeze":
            freeze()
        else:
            print(json.dumps({"host": check_host(), "disk_bytes": disk_bytes()}))
        return 0
    except SupplyError as error:
        print(json.dumps({"status": "stopped", "reason": str(error)}))
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
