"""One unauthenticated QR challenge probe; no poll, no account, no credentials in output."""
from pathlib import Path
import subprocess
import tempfile
root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / "quark-probe"
    subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra",
                    "-I" + str(root / "core/include"), "-I" + str(root / "third_party"),
                    str(root / "core/source/http.cpp"), str(root / "core/source/cloud_auth.cpp"),
                    str(root / "tests/probe_quark_qr.cpp"), "-pthread", "-o", str(binary)] +
                   subprocess.check_output(["pkg-config", "--cflags", "--libs", "libcurl"], text=True).split(), check=True)
    subprocess.run([str(binary)], check=True, timeout=30)
