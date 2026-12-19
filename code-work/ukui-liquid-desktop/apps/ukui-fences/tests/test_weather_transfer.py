"""Exercise the 5.12 compatibility transport without contacting a weather service."""
import http.server
import os
from pathlib import Path
import ssl
import subprocess
import sys
import tempfile
import threading
import time


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.headers.get('Accept-Language') != 'zh-CN':
            self.send_error(400)
            return
        if self.path in ('/redirect', '/downgrade'):
            self.send_response(302)
            self.send_header('Location', '/ok' if self.path == '/redirect' else 'http://localhost:1/')
            self.end_headers()
            return
        if self.path == '/slow':
            time.sleep(4)
            return
        data = b'x' * 90 if self.path in ('/large', '/stream') else b'ok'
        self.send_response(404 if self.path == '/missing' else 200)
        if self.path != '/stream':
            self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp, http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
        cert = str(Path(tmp)/'localhost.crt')
        key = str(Path(tmp)/'localhost.key')
        subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '1',
                        '-subj', '/CN=localhost', '-addext', 'subjectAltName=DNS:localhost',
                        '-out', cert, '-keyout', key], check=True, stderr=subprocess.DEVNULL)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        server.socket = context.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        env = dict(HOME=tmp, PATH='/usr/bin:/bin', NO_PROXY='*', CURL_CA_BUNDLE=cert)
        result = subprocess.run([sys.argv[1], 'https://localhost:%s/' % server.server_port],
                                env=env, stderr=subprocess.PIPE, timeout=15)
        server.shutdown()
        assert result.returncode == 0, (result.returncode, result.stderr)
        assert b'SSL_in_init' not in result.stderr and b'Destroyed while process' not in result.stderr, result.stderr
