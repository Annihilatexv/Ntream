"""Build and run offline Quark share-save parser tests."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temp:
    binary = Path(temp) / 'share-save-test'
    subprocess.run(['c++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(root / 'core/include'), '-I' + str(root / 'third_party'),
                    str(root / 'core/source/share_save.cpp'), str(root / 'core/source/cloud_auth.cpp'),
                    str(root / 'core/source/share_link.cpp'), str(root / 'core/source/cloud.cpp'),
                    str(root / 'core/source/download.cpp'),
                    str(root / 'tests/share_save_test.cpp'), '-o', str(binary)] +
                   subprocess.check_output(['pkg-config', '--cflags', '--libs', 'libcurl'], text=True).split(),
                   check=True)
    subprocess.run([str(binary)], cwd=temp, check=True)
