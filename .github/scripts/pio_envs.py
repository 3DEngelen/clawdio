"""Print the PlatformIO envs of platformio.ini as a JSON list, for a GitHub Actions matrix.

Usage: python .github/scripts/pio_envs.py [path/to/platformio.ini]
"""
import configparser
import json
import sys


def list_envs(path: str) -> list[str]:
    # interpolation off: build flags contain % and $ characters
    parser = configparser.ConfigParser(interpolation=None)
    with open(path, encoding="utf-8") as f:
        parser.read_file(f)
    return [s[len("env:"):] for s in parser.sections() if s.startswith("env:")]


if __name__ == "__main__":
    print(json.dumps(list_envs(sys.argv[1] if len(sys.argv) > 1 else "platformio.ini")))
