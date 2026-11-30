#!/usr/bin/env python3
"""p37, after phase 12: play a checkout's apps, and report problems to the board.

    scripts/play-serve.py CHECKOUT BOARD [PORT]      then open http://localhost:PORT/

Builds the play page for CHECKOUT (as scripts/play.sh does) and serves it. The
page's "report a problem" posts the person's note and what they did (as `p37
use` gestures, from the app's start); this files it on BOARD as a bug with
`p37 board report`, whose usage check is the replay. Nothing else is served
or written. Run from anywhere; needs the player built (scripts/play.sh builds
it) and the p37 binary.
"""
import http.server
import os
import pathlib
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent.parent
P37 = HERE / "_build/default/bin/p37.exe"


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    checkout = pathlib.Path(sys.argv[1]).resolve()
    board = pathlib.Path(sys.argv[2]).resolve()
    port = int(sys.argv[3]) if len(sys.argv) > 3 else 8737
    out = pathlib.Path(tempfile.mkdtemp(prefix="p37-serve-"))
    subprocess.run([str(HERE / "scripts/play.sh"), str(checkout), str(out)], check=True,
                   env=dict(os.environ, ARBOR_EVENTS="/dev/null"))

    class Handler(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *a, **kw):
            super().__init__(*a, directory=str(out), **kw)

        def do_GET(self):
            if self.path in ("/", ""):
                self.path = "/play.html"
            # the checkout as it is now: a reload shows what has been merged
            # since (export is read only; a checkout caught mid-write is
            # tried again, then the last export is served)
            if self.path.split("?")[0] == "/party.js":
                for _ in range(3):
                    r = subprocess.run([str(P37), "-C", str(checkout), "export", str(out / "party.js.new")],
                                       capture_output=True, text=True, env=dict(os.environ, ARBOR_EVENTS="/dev/null"))
                    if r.returncode == 0:
                        os.replace(out / "party.js.new", out / "party.js")
                        break
                self.path = "/party.js"
            return super().do_GET()

        def end_headers(self):
            self.send_header("Cache-Control", "no-store")
            super().end_headers()

        def do_POST(self):
            if self.path.rstrip("/") != "/report":
                self.send_error(404)
                return
            body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
            with tempfile.NamedTemporaryFile("wb", suffix=".json", delete=False) as f:
                f.write(body)
            r = subprocess.run([str(P37), "-C", str(checkout), "board", "report", f.name],
                               capture_output=True, text=True,
                               env=dict(os.environ, ARBOR_BOARD=str(board), ARBOR_EVENTS="/dev/null"))
            os.unlink(f.name)
            said = (r.stdout + r.stderr).strip() or f"p37 exited {r.returncode}"
            print(said, flush=True)
            reply = said.encode()
            self.send_response(200 if r.returncode == 0 else 500)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.send_header("Content-Length", str(len(reply)))
            self.end_headers()
            self.wfile.write(reply)

        def log_message(self, *a):
            pass

    print(f"playing {checkout.name}, reports go to {board}: open http://localhost:{port}/", flush=True)
    http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()


if __name__ == "__main__":
    main()
