# ClawdIO

Firmware (`src/`, PlatformIO) and Daemon (`daemon/`, Python) in one repo.

- Changing a feature: [CONTRIBUTING.md](CONTRIBUTING.md) has the per-area recipes (new state, new language, Status payload, sprites).
- Understanding the design: [docs/architecture.md](docs/architecture.md).
- Daemon tests and lint: from `daemon/`, `uv run pytest` and `uvx ruff check .`.
- Firmware host tests: the `g++` commands in the `host-tests` job of [.github/workflows/build-firmware.yml](.github/workflows/build-firmware.yml).
