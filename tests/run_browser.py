"""Check URL validation and applet-return handling with a host API stub.

This does not launch a Switch browser or verify website/CAPTCHA compatibility.
"""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
def run(command):
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    print(result.stdout, end='', flush=True)
    if result.returncode:
        if os.environ.get('GITHUB_ACTIONS') == 'true':
            message = result.stdout[-16000:].replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A')
            print('::error title=Browser validation failed::' + message, flush=True)
        raise subprocess.CalledProcessError(result.returncode, command)

with tempfile.TemporaryDirectory() as temporary:
    binary = Path(temporary) / 'browser-test'
    run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
         '-I' + str(root / 'tests/stubs'), '-I' + str(root / 'core/include'),
         str(root / 'core/source/share_link.cpp'), str(root / 'app/source/browser.cpp'),
         str(root / 'tests/browser_test.cpp'), '-o', str(binary)])
    run([str(binary)])
