# ClawdIO

Firmware (`src/`, PlatformIO) and Daemon (`daemon/`, Python) in one repo.

- Changing a feature: [CONTRIBUTING.md](CONTRIBUTING.md) has the per-area recipes (new state, new language, Status payload, sprites).
- Understanding the design: [docs/architecture.md](docs/architecture.md).
- Daemon tests and lint: from `daemon/`, `uv run pytest` and `uvx ruff check .`.
- Firmware host tests: `bash tests/run_host_tests.sh` (the `host-tests` CI job runs the same script).
