"""Serve the real page with an explicit fake native bridge for browser regression checks."""
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit

root = Path(__file__).resolve().parents[1]

class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(root / 'Data/Magelight/DovahMenu'), **kwargs)

    def do_GET(self):
        path = urlsplit(self.path).path
        if path == '/harness.js':
            content = (root / 'tests/browser-harness.js').read_bytes()
            self.send_response(200)
            self.send_header('Content-Type', 'text/javascript; charset=utf-8')
            self.end_headers()
            self.wfile.write(content)
        elif path == '/views/hub/index.html' and 'test' in urlsplit(self.path).query:
            content = (root / 'Data/Magelight/DovahMenu/views/hub/index.html').read_text(encoding='utf-8-sig')
            content = content.replace('<head>', '<head><script src="/harness.js"></script>', 1).encode('utf-8')
            self.send_response(200)
            self.send_header('Content-Type', 'text/html; charset=utf-8')
            self.end_headers()
            self.wfile.write(content)
        else:
            super().do_GET()

if __name__ == '__main__':
    ThreadingHTTPServer(('127.0.0.1', 8767), Handler).serve_forever()
