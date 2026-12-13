"""Run: python tests/pio_envs_test.py"""
import os
import sys
import tempfile

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".github", "scripts"))
from pio_envs import list_envs  # noqa: E402


def write(text: str) -> str:
    f = tempfile.NamedTemporaryFile("w", suffix=".ini", delete=False, encoding="utf-8")
    f.write(text)
    f.close()
    return f.name


ini = write("[platformio]\ndefault_envs = a\n\n[env:a]\nboard = x\nbuild_flags = -DX=\"%s\"\n\n[env:b-2]\nboard = y\n")
assert list_envs(ini) == ["a", "b-2"], list_envs(ini)

repo = os.path.join(os.path.dirname(__file__), "..", "platformio.ini")
assert {"esp32-super-mini", "m5stack-core2"} <= set(list_envs(repo))
print("ok")
