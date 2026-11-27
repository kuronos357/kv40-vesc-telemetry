#!/usr/bin/env python3
import http.server
import json
import os
import pathlib
import socketserver
from datetime import datetime, timezone, timedelta

PORT = 8765
HERE = pathlib.Path(__file__).resolve().parent
BIN_PATH = HERE.parent.parent / "firmware" / ".pio" / "build" / "m5stack-atoms3r-m12" / "kv40_atoms3r_merged_0x0.bin"
JST = timezone(timedelta(hours=9))


class FlasherHandler(http.server.BaseHTTPRequestHandler):
    def _send_cors(self):
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Cache-Control", "no-store, no-cache, must-revalidate")

    def do_GET(self):
        path = self.path.split("?", 1)[0]
        if path in ("/", "/index.html"):
            data = (HERE / "index.html").read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self._send_cors()
            self.end_headers()
            self.wfile.write(data)
        elif path == "/manifest.json":
            data = (HERE / "manifest.json").read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self._send_cors()
            self.end_headers()
            self.wfile.write(data)
        elif path == "/api/info":
            st = BIN_PATH.stat()
            mtime = datetime.fromtimestamp(st.st_mtime, JST).strftime("%Y-%m-%d %H:%M:%S JST")
            data = json.dumps({
                "file": BIN_PATH.name,
                "size": st.st_size,
                "mtime": mtime,
            }).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self._send_cors()
            self.end_headers()
            self.wfile.write(data)
        elif path == "/kv40_atoms3r_merged_0x0.bin":
            if not BIN_PATH.exists():
                self.send_error(404, "Binary not found")
                return
            data = BIN_PATH.read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(len(data)))
            self._send_cors()
            self.end_headers()
            self.wfile.write(data)
        else:
            self.send_error(404, "Not found")

    def log_message(self, fmt, *args):
        print(f"[flasher] {self.address_string()} - {fmt % args}", flush=True)


class ReusableTCPServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True


if __name__ == "__main__":
    os.chdir(HERE)
    with ReusableTCPServer(("0.0.0.0", PORT), FlasherHandler) as httpd:
        print(f"KV-40 Web Flasher listening on http://localhost:{PORT}/ (bin={BIN_PATH})", flush=True)
        httpd.serve_forever()
