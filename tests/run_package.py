"""Build and run offline NSP/NSZ/XCI/XCZ container inspection tests."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temp:
    binary = Path(temp) / 'package-test'
    subprocess.run(['c++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(root / 'app/source'),
                    str(root / 'tests/package_test.cpp'), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
