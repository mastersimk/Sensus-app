#!/usr/bin/env python3
"""serve.py - the local emulator page in the browser.

  python web/serve.py            then open http://127.0.0.1:8777/
  python web/serve.py 9000       another port

A plain http server for this folder, so that index.html can read stations_mobile.json (a file://
page cannot fetch it) and so that the page is same-origin with the catalog copy.
Stops with Ctrl+C."""
import http.server
import os
import socketserver
import sys
import webbrowser

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8777


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **kw):
        super().__init__(*a, directory=HERE, **kw)

    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def log_message(self, fmt, *args):
        sys.stderr.write("  %s\n" % (fmt % args))


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True


def main():
    os.chdir(HERE)
    with Server(("127.0.0.1", PORT), Handler) as httpd:
        url = "http://127.0.0.1:%d/" % PORT
        print("fmplay Radio — эмулятор страницы")
        print("  %s" % url)
        print("  Ctrl+C чтобы остановить")
        try:
            webbrowser.open(url)
        except Exception:
            pass
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("\nостановлено")


if __name__ == "__main__":
    main()
