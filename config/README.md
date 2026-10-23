# Configuration Boundary

The current mock CLI has no application configuration parser and requires no credentials. Its tiny synthetic frame layout and outstanding-frame limit are defined in the mock adapter for deterministic validation.

Future configuration should use sanitized, documented examples. Put machine-specific files under ignored `config/local/`; keep PSN identifiers, authentication tokens, registration keys, local Chiaki settings and API credentials outside tracked files and logs. Do not copy real Chiaki profiles into this directory.

Agent settings live in `.codex/`, separately from product configuration. No production authentication, subscription or cloud configuration is included.

## Private Local Context

The ignored root `.env` holds private benchmark context such as local paths, machine details and screenshot hashes. The application does not load it. Never source it, print it in logs, or copy it into a public issue. Leave authentication and registration data in Chiaki's own credential storage.

All captured images/videos, logs and build output are ignored. Keep private Markdown under `docs/private/` or use a `*.private.md` filename. Tracked Markdown must contain sanitized engineering information only. Review the staged diff before every commit; `.gitignore` does not protect a file that is already tracked.

