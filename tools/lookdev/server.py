import http.server, os, re, sys
from urllib.parse import urlparse, parse_qs

ROOT = sys.argv[1]
OUT = os.path.join(ROOT, "out")
os.makedirs(OUT, exist_ok=True)


class H(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k):
        super().__init__(*a, directory=ROOT, **k)

    def do_POST(self):
        q = parse_qs(urlparse(self.path).query)
        name = q.get("name", ["img"])[0]
        if not re.fullmatch(r"[a-z0-9_-]{1,64}", name):
            self.send_error(400)
            return
        n = int(self.headers.get("Content-Length", 0))
        data = self.rfile.read(n)
        with open(os.path.join(OUT, name + ".png"), "wb") as fh:
            fh.write(data)
        self.send_response(200)
        self.end_headers()
        self.wfile.write(b"ok")

    def log_message(self, *a):
        pass


http.server.ThreadingHTTPServer(("127.0.0.1", 18432), H).serve_forever()
