"""Portable cloud contract tests; no live account or credentials."""
from pathlib import Path
import subprocess
import tempfile
root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / "cloud-test"
    subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                    "-I" + str(root / "core/include"), "-I" + str(root / "third_party"),
                    str(root / "core/source/cloud.cpp"), str(root / "core/source/cloud_auth.cpp"), str(root / "core/source/download.cpp"),
                    str(root / "third_party/qrcodegen/qrcodegen.cpp"), str(root / "tests/cloud_test.cpp"),
                    "-pthread", "-o", str(binary)] + subprocess.check_output(["pkg-config", "--cflags", "--libs", "libcurl"], text=True).split(), check=True)
    subprocess.run([str(binary)], check=True)
