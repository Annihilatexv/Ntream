"""Run the HTTP core against a local TLS server, without external services."""
import http.server
import os
from pathlib import Path
import ssl
import subprocess
import tempfile
import threading

root = Path(__file__).resolve().parents[1]
class Handler(http.server.BaseHTTPRequestHandler):
    _flaky_ranges_failed = set()
    _flaky_lock = threading.Lock()
    def do_GET(self):
        if self.headers.get('Cookie'):
            self.send_error(403)
            return
        if self.path in ('/interrupted', '/continued', '/changed'):
            size = 512 * 1024
            total = 3 * size
            value = self.headers.get('Range')
            if not value:
                self.send_error(400)
                return
            start, end = map(int, value.removeprefix('bytes=').split('-'))
            if end and self.path == '/continued' and start < size:
                self.send_error(416)
                return
            self.send_response(206)
            self.send_header('ETag', '"other"' if self.path == '/changed' else '"same"')
            self.send_header('Content-Range', f'bytes {start}-{end}/{total}')
            self.send_header('Content-Length', str(end-start+1))
            self.end_headers()
            if self.path == '/interrupted' and start >= size:
                # Drop the response after half a segment, including on retry.
                end = min(end, (start // size) * size + size // 2 - 1)
            if end >= start:
                self.wfile.write(bytes([65 + start // size]) * (end-start+1))
            return
        if self.path == '/windows':
            total = 49 * 1024 * 1024 + 7
            value = self.headers.get('Range')
            if not value:
                self.send_error(400)
                return
            start, end = map(int, value.removeprefix('bytes=').split('-'))
            length = end - start + 1
            if length > 16 * 1024 * 1024 or end >= total:
                self.send_error(416)
                return
            self.send_response(206)
            self.send_header('Content-Range', f'bytes {start}-{end}/{total}')
            self.send_header('Content-Length', str(length))
            self.end_headers()
            block = bytes(range(256)) * 257
            while length:
                n = min(length, 65536)
                self.wfile.write(block[start % 256:start % 256 + n])
                start += n
                length -= n
            return
        if self.path == '/requires-referer' and self.headers.get('Referer') != 'https://pan.quark.cn/':
            self.send_error(403)
            return
        if self.path == '/range-flaky':
            data = b'0123456789abcdef' * 65536
            value = self.headers.get('Range')
            if not value:
                self.send_error(400)
                return
            start, end = map(int, value.removeprefix('bytes=').split('-'))
            fail_this = False
            with Handler._flaky_lock:
                # Only fail a real multi-byte lane range once; the single-byte
                # probe (bytes=0-0) must pass so range probing succeeds.
                if end > start and (start, end) not in Handler._flaky_ranges_failed:
                    Handler._flaky_ranges_failed.add((start, end))
                    fail_this = True
            if fail_this:
                # First request to the lowest range fails once, exercising the
                # per-lane resume retry in downloadRanges.
                self.send_error(500)
                return
            self.send_response(206)
            self.send_header('Content-Range', f'bytes {start}-{end}/{len(data)}')
            self.send_header('ETag', '"fixture-v1"')
            self.send_header('Content-Length', str(end - start + 1))
            self.end_headers()
            try:
                self.wfile.write(data[start:end + 1])
            except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                pass
            return
        if self.path in ('/range', '/range-ignored', '/range-invalid', '/range-two', '/range-six', '/range-etag-mismatch'):
            data = b'0123456789abcdef' * 65536
            value = self.headers.get('Range')
            if self.path in ('/range', '/range-two', '/range-six', '/range-etag-mismatch') and not value:
                self.send_error(400)
                return
            if value and self.path != '/range-ignored':
                start, end = map(int, value.removeprefix('bytes=').split('-'))
                if self.path == '/range-two' and 1 < end - start + 1 < len(data) // 2:
                    self.send_error(416)
                    return
                self.send_response(206)
                declared_end = end + int(self.path == '/range-invalid' and end != 0)
                self.send_header('Content-Range', f'bytes {start}-{declared_end}/{len(data)}')
                self.send_header('ETag', '"fixture-wrong"' if self.path == '/range-etag-mismatch' else '"fixture-v1"')
                data = data[start:end + 1]
            else:
                self.send_response(200)
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            try:
                self.wfile.write(data)
            except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                pass
            return
        code = 302 if self.path in ('/redirect', '/downgrade') else 404 if self.path == '/missing' else 200
        self.send_response(code)
        if code == 302:
            self.send_header('Location', 'http://localhost/' if self.path == '/downgrade' else '/')
        self.send_header('Content-Type', 'application/json; charset=UTF-8' if self.path=='/json' else 'application/x-fixture; private=test' if self.path=='/other' else 'Text/HTML; charset=UTF-8')
        self.send_header('Content-Length', str(len(b'Ntream fixture')))
        self.end_headers()
        self.wfile.write(b'Ntream fixture')
    def log_message(self, *args):
        pass

with tempfile.TemporaryDirectory() as temporary:
    work = Path(temporary)
    cert, key, binary = work / 'cert.pem', work / 'key.pem', work / 'http-test'
    subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
                    '-keyout', str(key), '-out', str(cert), '-days', '1',
                    '-subj', '/CN=localhost', '-addext', 'subjectAltName=DNS:localhost'],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    subprocess.run(['c++', '-std=c++17', '-Wl,--wrap=ftruncate', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(root / 'core/include'), '-I' + str(root / 'third_party'), str(root / 'core/source/http.cpp'), str(root / 'core/source/download.cpp'), str(root / 'core/source/cloud_auth.cpp'), '-pthread',
                    str(root / 'tests/http_test.cpp'), '-o', str(binary)] +
                   subprocess.check_output(['pkg-config', '--cflags', '--libs', 'libcurl'], text=True).split(), check=True)
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)
    server.socket = context.wrap_socket(server.socket, server_side=True)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        environment = os.environ.copy()
        environment['NO_PROXY'] = environment['no_proxy'] = 'localhost,127.0.0.1'
        subprocess.run([str(binary), f'https://localhost:{server.server_port}/', str(cert), str(work)],
                       check=True, env=environment)
    finally:
        server.shutdown()
        server.server_close()
        thread.join()
