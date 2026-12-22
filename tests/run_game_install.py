"""Build and run offline NSP/NSZ/XCI/XCZ installer parsing tests."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temp:
    binary = Path(temp) / 'game-install-test'
    subprocess.run(['c++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(root / 'app/source'), '-I' + str(root / 'third_party'),
                    str(root / 'tests/game_install_test.cpp'), '-lzstd', '-o', str(binary)], check=True)
    subprocess.run([str(binary)], cwd=temp, check=True)
