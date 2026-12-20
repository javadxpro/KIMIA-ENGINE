#!/usr/bin/env python3
"""Map Studio — tiny static server.

Routes:
  /            -> index.html and static files of this directory
  /ref/<name>  -> images/map-ref/<name>   (reference photos)
  /tex/<name>  -> derived/street-iran-parts/<name>  (map textures)
"""
import os
import sys
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(ROOT, "..", ".."))


def _data_dir(local_name, repo_rel):
    local = os.path.join(ROOT, local_name)
    if os.path.isdir(local):
        return local
    return os.path.join(REPO, repo_rel)


REF_DIR = _data_dir("ref", os.path.join("images", "map-ref"))
TEX_DIR = _data_dir("tex", os.path.join("build", "street-iran", "street-iran-parts"))

MIME = {
    ".html": "text/html; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".json": "application/json; charset=utf-8",
    ".png": "image/png",
    ".jpg": "image/jpeg",
    ".jpeg": "image/jpeg",
    ".svg": "image/svg+xml",
    ".obj": "text/plain; charset=utf-8",
    ".mtl": "text/plain; charset=utf-8",
    ".wasm": "application/wasm",
}


SHARE_DIR = os.path.join(ROOT, "shared")


class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *a, **kw):
        super().__init__(*a, directory=ROOT, **kw)

    def send_head(self):
        path = self.path.split("?", 1)[0].split("#", 1)[0]
        if path.startswith("/ref/") or path.startswith("/tex/"):
            name = os.path.basename(path[5:])
            base = REF_DIR if path.startswith("/ref/") else TEX_DIR
            full = os.path.join(base, name)
            if not os.path.isfile(full):
                self.send_error(404, "not found")
                return None
            ctype = MIME.get(os.path.splitext(name)[1].lower(), "application/octet-stream")
            try:
                f = open(full, "rb")
            except OSError:
                self.send_error(404, "not found")
                return None
            self.send_response(200)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(os.path.getsize(full)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            return f
        return super().send_head()

    def do_POST(self):
        path = self.path.split("?", 1)[0]
        if path != "/share":
            self.send_error(404, "not found")
            return
        try:
            n = int(self.headers.get("Content-Length", "0"))
            body = self.rfile.read(n).decode("utf-8")
            import json as _json
            data = _json.loads(body)
            os.makedirs(SHARE_DIR, exist_ok=True)
            stamp = data.get("savedAt", "").replace(":", "").replace("-", "").replace("T", "_").split(".")[0]
            written = []
            for key, ext in (("json", "json"), ("obj", "obj"), ("mtl", "mtl")):
                if key in data:
                    for name in (f"map_{stamp}.{ext}", f"latest.{ext}"):
                        p = os.path.join(SHARE_DIR, name)
                        with open(p, "w", encoding="utf-8") as f:
                            f.write(data[key])
                        written.append(name)
            resp = _json.dumps({"ok": True, "files": written}).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(resp)))
            self.end_headers()
            self.wfile.write(resp)
        except Exception as err:  # noqa: BLE001
            self.send_error(400, str(err))

    def log_message(self, fmt, *args):
        sys.stderr.write("[map-studio] %s\n" % (fmt % args))


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8096
    srv = ThreadingHTTPServer(("0.0.0.0", port), Handler)
    print(f"Map Studio on http://0.0.0.0:{port}/", flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
