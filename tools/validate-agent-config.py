"""Validate project agent TOML and optionally probe the installed Codex loader.

No model turn is submitted. Raw prompts/configuration are never printed or saved.
"""

import argparse
import json
import os
from pathlib import Path
import queue
import shutil
import subprocess
import threading
import tomllib


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--codex", default=shutil.which("codex"))
    parser.add_argument("--check-cli", action="store_true")
    parser.add_argument("--trust-for-check", action="store_true",
                        help="Trust this checkout for child processes only; no user config edit.")
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    settings = tomllib.loads((root / ".codex/config.toml").read_text(encoding="utf-8"))
    expected = {"architect", "explorer", "tester", "reviewer"}
    roles = []
    for path in sorted((root / ".codex/agents").glob("*.toml")):
        role = tomllib.loads(path.read_text(encoding="utf-8"))
        for key in ("name", "description", "developer_instructions", "model", "model_reasoning_effort"):
            if not isinstance(role.get(key), str) or not role[key].strip():
                raise ValueError(f"{path.name}: missing/non-string {key}")
        roles.append(role)
    if {role["name"] for role in roles} != expected or len(roles) != len(expected):
        raise ValueError("Expected exactly architect/explorer/tester/reviewer")
    if settings["agents"]["max_concurrent_threads_per_session"] > 3:
        raise ValueError("Project permits at most three concurrent subagents")
    print("TOML validation: PASS (four roles; syntax and required project fields)")
    for role in roles:
        print(f"  {role['name']}: {role['model']} / {role['model_reasoning_effort']}")
    if not args.check_cli:
        print("CLI loader/runtime routing: NOT CHECKED")
        return
    if not args.codex:
        raise ValueError("Codex not on PATH; provide --codex with its executable path")
    command = [args.codex]
    if args.trust_for_check:
        project_key = json.dumps(os.path.normcase(str(root)))
        command += ["-c", f'projects.{project_key}.trust_level="trusted"']
    process = subprocess.Popen(
        command + ["--strict-config", "app-server", "--stdio"], cwd=root,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
        text=True, encoding="utf-8", errors="replace",
    )
    incoming = queue.Queue()
    notifications = []

    def read_lines():
        for line in process.stdout:
            incoming.put(line)
        incoming.put(None)

    reader = threading.Thread(target=read_lines, daemon=True)
    reader.start()

    def send(payload):
        process.stdin.write(json.dumps(payload) + "\n")
        process.stdin.flush()

    def response(request_id):
        # Limit notifications as well as idle time; validation cannot hang forever.
        import time
        deadline = time.monotonic() + 15
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("Codex configuration probe timed out")
            line = incoming.get(timeout=remaining)
            if line is None:
                raise RuntimeError("Codex exited before replying; inspect project trust/CLI compatibility")
            data = json.loads(line)
            if "method" in data:
                notifications.append(data)
            if data.get("id") == request_id:
                if "error" in data:
                    raise RuntimeError("Codex rejected the configuration probe")
                return data.get("result", {})

    try:
        send({"id": 1, "method": "initialize", "params": {
            "clientInfo": {"name": "companion-config-check", "version": "0.1.0"}}})
        response(1)
        send({"method": "initialized", "params": {}})
        send({"id": 2, "method": "config/read", "params": {
            "cwd": str(root), "includeLayers": True}})
        result = response(2)
        # Origins prove that project configuration was loaded rather than silently skipped.
        serialized = json.dumps(result).replace("\\\\", "/").replace("\\", "/").lower()
        if ".codex/config.toml" not in serialized:
            raise RuntimeError("Project configuration not loaded; trust the checkout explicitly")
        print("Installed CLI strict config/read: PASS (project layer present)")
        if "Ignoring malformed agent role definition" in json.dumps(notifications):
            raise RuntimeError("Codex reported a malformed agent definition")
    finally:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=5)
        reader.join(timeout=2)
        process.stdin.close()
        # A descendant may retain the pipe after the app server exits. Closing a
        # buffered reader while its daemon thread is reading can deadlock. This
        # standalone process lets the OS reclaim that pipe if it is still held.
        if not reader.is_alive():
            process.stdout.close()

    print("Standalone role discovery/parsing is supported by the version-pinned upstream loader.")
    print("CLI does not expose its resolved role registry through this check; no role spawn asserted.")
    print("No model turn submitted. Effective runtime routing requires a live routed agent.")


if __name__ == "__main__":
    main()
