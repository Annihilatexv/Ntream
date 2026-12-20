"""Build and run portable game discovery tests. Invoked by GitHub Actions."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
def run(command, **kwargs):
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, **kwargs)
    print(result.stdout, end='', flush=True)
    if result.returncode:
        if os.environ.get('GITHUB_ACTIONS') == 'true':
            message = result.stdout[-16000:].replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A')
            print('::error title=Search core validation failed::' + message, flush=True)
        raise subprocess.CalledProcessError(result.returncode, command)

with tempfile.TemporaryDirectory() as temporary:
    binary = Path(temporary) / 'search-test'
    run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
         '-I' + str(root / 'core/include'), '-I' + str(root / 'third_party'),
         str(root / 'core/source/search.cpp'), str(root / 'core/source/site.cpp'), str(root / 'core/source/share_link.cpp'), str(root / 'tests/search_test.cpp'),
         '-o', str(binary)])
    run([str(binary)], cwd=root)
