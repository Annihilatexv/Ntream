"""Build and run portable game discovery tests. Invoked by GitHub Actions."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temporary:
    binary = Path(temporary) / 'search-test'
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(root / 'core/include'), '-I' + str(root / 'third_party'),
                    str(root / 'core/source/search.cpp'), str(root / 'tests/search_test.cpp'),
                    '-o', str(binary)], check=True)
    subprocess.run([str(binary)], cwd=root, check=True)
