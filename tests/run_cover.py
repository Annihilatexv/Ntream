"""Build portable thumbnail cache tests without a Switch or external network."""
from pathlib import Path
import subprocess
import tempfile
root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temp:
    work = Path(temp)
    cache = work / 'cache'
    cache.mkdir()
    binary = work / 'cover-test'
    subprocess.run(['c++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-pthread',
                    '-I' + str(root / 'core/include'), '-I' + str(root / 'app/source'),
                    '-I' + str(root / 'third_party'),
                    str(root / 'app/source/cover.cpp'), str(root / 'core/source/http.cpp'),
                    str(root / 'tests/cover_test.cpp'), '-o', str(binary)] +
                   subprocess.check_output(['pkg-config', '--cflags', '--libs', 'libcurl', 'libwebp'], text=True).split(),
                   check=True)
    subprocess.run([str(binary), str(cache)], check=True)
