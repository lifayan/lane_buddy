"""Serves this folder on http://localhost:8000 with caching off, so a reload always runs the
current page code. Web Bluetooth needs a secure origin, and localhost counts.

usage: python3 serve.py [port]
"""
import functools
import http.server
import os
import sys


class NoCache(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        super().end_headers()


port = int(sys.argv[1]) if len(sys.argv) > 1 else 8000
handler = functools.partial(NoCache, directory=os.path.dirname(os.path.abspath(__file__)))
print(f"serving on http://localhost:{port}")
http.server.ThreadingHTTPServer(("localhost", port), handler).serve_forever()
