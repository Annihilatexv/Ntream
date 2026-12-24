"""Optional public HTML check using the same C++ HTTPS core and parser.
No resources, credentials or response bodies are persisted or printed.
Network failure is observational, not an offline regression test failure.
"""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    binary=Path(tmp)/"public-probe"
    subprocess.run(["c++","-std=c++17","-O2","-DNTREAM_SWITCH","-I"+str(root/"core/include"),"-I"+str(root/"third_party"),
                    *[str(root/path) for path in ("core/source/http.cpp","core/source/search.cpp","core/source/site.cpp","core/source/share_link.cpp","tests/probe_public_markup.cpp")],
                    "-o",str(binary)]+subprocess.check_output(["pkg-config","--cflags","--libs","libcurl"],text=True).split(),check=True)
    subprocess.run([str(binary)],check=True,timeout=60)
