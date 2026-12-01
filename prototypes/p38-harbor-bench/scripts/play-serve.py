#!/usr/bin/env python3
"""p37, after phase 12: play a checkout's apps, and report problems to the board.

    scripts/play-serve.py CHECKOUT BOARD [PORT]      then open http://localhost:PORT/

Builds the play page for CHECKOUT (as scripts/play.sh does) and serves it. The
page's "feedback" posts the person's note and what they did (as `p38 use`
gestures, from the app's start). A problem is filed on BOARD as a bug with
`p38 board report`, whose usage check is the replay; an improvement as a
request (REQ-n) for the package's maintainer, which its release waits for. Nothing else is served
or written. Run from anywhere; needs the player built (scripts/play.sh builds
it) and the p38 binary.
"""
import http.server
import json
import os
import re
import pathlib
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent.parent
P37 = HERE / "_build/default/bin/p38.exe"


def owner_of(party, app):
    """The package that owns an app (the innermost deps/X, else the checkout's
    package) and the app's path in that package's checkout, as p38 board
    report decides it."""
    segs, found = app.split("/"), None
    for i in range(len(segs) - 1):
        if segs[i] == "deps":
            found = (segs[i + 1], "/".join(segs[i + 2:]))
    if found:
        return found
    base = party.split(".")[0]
    return (base.split("-on-", 1)[1] if "-on-" in base else base), app


def file_request(board, r):
    """An improvement a person asked for: a task for the package's maintainer
    (role = the package; maintainers take their package's role), not a bug for
    any contributor. The package's release train, if it has not run, waits
    for it. The id is REQ-n."""
    pkg, rel = owner_of(r.get("party", ""), r.get("app", ""))
    note = (r.get("note") or "").strip()
    if not note or not pkg:
        return False, "say what you would like first"
    n = 1
    while True:
        d = board / f"REQ-{n}"
        try:
            d.mkdir()
            break
        except FileExistsError:
            n += 1
    first = re.split(r"[.!?](?:\s|$)", note.split("\n")[0])[0]
    title = first if len(first) <= 70 else first[:67] + "…"
    steps = r.get("steps") or []
    body = (f"{note}\n\nAsked for by a person using {r.get('app')} in {r.get('party')}'s play page"
            + (f" (at #{r.get('head', '')[:8]})" if r.get("head") else "") + ". This is an improvement, not a bug: "
            f"you maintain {pkg}, so it is yours to decide what it should look like. Keep it to what they asked for; "
            f"if it is unclear, or you think it would make the app worse, say why with p38 board comment REQ-{n} "
            f"'…' and finish with p38 board done REQ-{n} --no-change 'WHY' rather than guessing. Otherwise make it "
            f"in {pkg}, add a usage check under qa/ that shows it working in the browser (p38 qa --browser), keep "
            f"every test passing, and finish with p38 board done REQ-{n} 'what you changed'."
            + (("\n\nWhat they had done in the app before asking (from its start, as gestures), for context:\n\n"
                + "\n".join("  " + json.dumps(g, ensure_ascii=False) for g in steps)) if steps else ""))
    (d / "task").write_text(f"{pkg}: {title}\n{body}")
    (d / "role").write_text(pkg)
    (d / "package").write_text(pkg)
    (d / "filed-by").write_text("a person (play page)")
    # the release waits for what the person asked for
    for train in board.glob(f"R*-{pkg}"):
        if (train / "task").exists() and not (train / "done").exists():
            after = train / "after"
            ids = after.read_text().split() if after.exists() else []
            if f"REQ-{n}" not in ids:
                after.write_text(" ".join(ids + [f"REQ-{n}"]))
    return True, f"asked REQ-{n}: {pkg}: {title} (for {pkg}'s maintainer)"


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    checkout = pathlib.Path(sys.argv[1]).resolve()
    board = pathlib.Path(sys.argv[2]).resolve()
    port = int(sys.argv[3]) if len(sys.argv) > 3 else 8737
    out = pathlib.Path(tempfile.mkdtemp(prefix="p38-serve-"))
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
            try:
                report = json.loads(body)
            except Exception:
                report = {}
            if report.get("kind") == "request":
                ok, said = file_request(board, report)
                print(said, flush=True)
                reply = said.encode()
                self.send_response(200 if ok else 400)
                self.send_header("Content-Type", "text/plain; charset=utf-8")
                self.send_header("Content-Length", str(len(reply)))
                self.end_headers()
                self.wfile.write(reply)
                return
            with tempfile.NamedTemporaryFile("wb", suffix=".json", delete=False) as f:
                f.write(body)
            r = subprocess.run([str(P37), "-C", str(checkout), "board", "report", f.name],
                               capture_output=True, text=True,
                               env=dict(os.environ, ARBOR_BOARD=str(board), ARBOR_EVENTS="/dev/null"))
            os.unlink(f.name)
            said = (r.stdout + r.stderr).strip() or f"p38 exited {r.returncode}"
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
