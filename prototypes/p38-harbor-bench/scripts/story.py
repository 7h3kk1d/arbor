#!/usr/bin/env python3
"""p38: a run told in plain sentences, in order. Writes RUN_DIR/story.html.

    scripts/story.py RUN_DIR

The observatory draws a run; this page says what happened, one line per thing
someone did: who asked whom for what, who released what, who moved to which
release, who answered which questions (and whether the answers came out
right), merges and their conflicts, tasks reopened or blocked, and every
message between agents with its text. A task id opens the task in full (its
text, who filed it, comments, how it was closed); a session line opens that
session's final report. One agent's chips filter the page to that agent.

Read from: config.json, orchestrator.jsonl, events.jsonl (every p38 command),
board/ (tasks, filed-by, done, comments, _inbox), streams/ (each session's
final message) and score.json. In the git arm releases, merges, commits and
dependency moves come from the repositories in RUN_DIR/git (tags, merge
commits, submodule changes), since git does them, not p38.
"""
import json, pathlib, re, subprocess, sys, time

ROLE_WORDS = {"library": "library maintainer", "analysis": "analyst"}


def lines(p):
    out = []
    if p.exists():
        for l in open(p, errors="replace"):
            try:
                out.append(json.loads(l))
            except Exception:
                pass
    return out


def rd(p):
    return p.read_text(errors="replace").strip() if p.exists() else None


def clip(s, n=220):
    s = " ".join((s or "").split())
    return s if len(s) <= n else s[:n - 1] + "…"


class Story:
    def __init__(self, run):
        self.run = run
        self.cfg = json.load(open(run / "config.json"))
        self.vcs = self.cfg.get("vcs", "arbor")
        self.pkgs = {p["name"]: p for p in self.cfg.get("packages", [])}
        self.agents = {a["name"]: a for a in self.cfg.get("agents", [])}
        self.orch = lines(run / "orchestrator.jsonl")
        self.events = lines(run / "events.jsonl")
        self.board = run / "board"
        self.items = []
        score = json.load(open(run / "score.json")) if (run / "score.json").exists() else {}
        self.score = score
        self.answers = {}
        for name, p in (score.get("packages") or {}).items():
            for r in p.get("published", []):
                self.answers[int(r["id"])] = dict(r, package=name)
        ts = [e["t"] for e in self.orch + self.events if e.get("t")]
        self.t0 = min(ts) if ts else 0
        self.t1 = max(ts) if ts else 0

    # ---- who ------------------------------------------------------------------
    def agent_of(self, party):
        """a checkout's agent: its own name, or the agent of a clone named
        AGENT-on-PKG (with .TASK in the directory name)"""
        if not party:
            return None
        base = party.split("-on-")[0]
        return base if base in self.agents else (party if party in self.agents else base)

    def role(self, name):
        a = self.agents.get(name)
        if not a:
            return ""
        if a.get("title"):
            return a["title"]
        pkg = self.pkgs.get(a.get("package") or "")
        if pkg:
            kind = "library" if pkg.get("kind") == "library" or not pkg.get("questions") else "analysis"
            return ROLE_WORDS[kind]
        return ", ".join(a.get("roles") or []) or "agent"

    # ---- tasks ------------------------------------------------------------------
    def tasks(self):
        out = {}
        if not self.board.exists():
            return out
        for d in sorted(self.board.iterdir()):
            if not (d.is_dir() and (d / "task").exists()):
                continue
            text = rd(d / "task") or ""
            title, _, body = text.partition("\n")
            state = "done" if (d / "done").exists() else "proposed" if (d / "proposal").exists() \
                else "claimed" if (d / "claim").exists() else "open"
            out[d.name] = {"id": d.name, "title": title, "body": body.strip(), "role": rd(d / "role"),
                           "package": rd(d / "package"), "filed_by": rd(d / "filed-by"),
                           "claimed_by": rd(d / "claim" / "by"), "after": (rd(d / "after") or "").split(),
                           "comments": [c for c in (rd(d / "comments") or "").split("\n") if c.strip()],
                           "done": rd(d / "done"), "blocked": rd(d / "blocked"), "state": state}
        return out

    def add(self, t, who, html, kind="main", detail=None, tasks=()):
        who = [w for w in (who if isinstance(who, (list, tuple)) else [who]) if w]
        self.items.append({"t": t, "who": who, "html": html, "kind": kind, "detail": detail,
                           "tasks": list(tasks)})

    # ---- sources ------------------------------------------------------------------
    def from_orchestrator(self, T):
        streams = {}
        for s in sorted((self.run / "streams").glob("*.jsonl")) if (self.run / "streams").exists() else []:
            n = s.stem.split("-", 1)[0]
            res = None
            for e in lines(s):
                if e.get("type") == "result":
                    res = e
            streams[int(n)] = (res or {}).get("result") or ""
        starts = {}
        for e in self.orch:
            ev, t = e.get("event"), e.get("t", 0)
            a, tid = e.get("agent"), e.get("task")
            if ev == "start":
                starts[e.get("n")] = t
                title = T.get(tid, {}).get("title", "")
                self.add(t, a, f"{{a:{a}}} started {{task:{tid}}}" + (f": {esc(title)}" if title else ""),
                         kind="session", tasks=[tid])
            elif ev == "end":
                st = e.get("state")
                said = {"done": "finished", "proposed": "proposed its work on", "claimed": "stopped without finishing",
                        "open": "stopped without finishing"}.get(st, f"ended ({st})")
                mins = (e.get("seconds") or 0) / 60
                cost = e.get("cost")
                tail = f" <span class=m>({mins:.1f} min, {e.get('turns') or 0} turns" + (f", ${cost:.2f}" if cost else "") + ")</span>"
                report = streams.get(e.get("n"))
                html = f"{{a:{a}}} {said} {{task:{tid}}}" + tail
                self.add(t, a, html, kind="session", detail=("Final report", report) if report else None, tasks=[tid])
                if st == "done":
                    self.answered(t, a, tid, T)
            elif ev == "reopened":
                self.add(t, None, f"{{task:{tid}}} ended unfinished, so it goes back on the board (attempt {e.get('attempts')} of {self.cfg.get('attempts', 2)})", kind="trouble", tasks=[tid])
            elif ev == "blocked":
                why = e.get("why") or f"after {e.get('attempts')} attempts"
                self.add(t, None, f"{{task:{tid}}} is <b>blocked</b> ({esc(why)}): nobody will be given it again", kind="trouble",
                         detail=("Why", T.get(tid, {}).get("blocked")) if T.get(tid, {}).get("blocked") else None, tasks=[tid])
            elif ev == "waiting":
                on = e.get("on") or []
                self.add(t, None, f"{{task:{tid}}} now waits for " + ", ".join(f"{{task:{x}}}" for x in on)
                         + " (its agent left it open until those requests are done)", kind="trouble", tasks=[tid, *on])
            elif ev == "merge-task":
                b = e.get("batch") or []
                self.add(t, None, f"The orchestrator asks {esc(e.get('package'))}'s maintainer to merge "
                         + ", ".join(f"{{task:{x}}}" for x in b) + f" ({{task:{tid}}})", tasks=[tid, *b])
            elif ev == "merged":
                self.add(t, None, f"{{task:{tid}}} is merged into {esc(e.get('package'))} (in {{task:{e.get('batch')}}})", tasks=[tid, e.get("batch")])
            elif ev == "contained":
                self.add(t, None, f"{{task:{tid}}} closes: it was already in {esc(e.get('package'))}", tasks=[tid])
            elif ev == "uncommitted":
                self.add(t, a, f"{{a:{a}}} ended {{task:{tid}}} with {e.get('files')} file(s) changed but not committed (others cannot see them)", kind="trouble", tasks=[tid])
            elif ev == "timeout":
                self.add(t, a, f"{{a:{a}}}'s session on {{task:{tid}}} ran out of time", kind="trouble", tasks=[tid])
            elif ev == "disruption":
                self.add(t, None, f"<b>Disruption</b>: {{task:{tid}}} is put on the board", kind="trouble", tasks=[tid])
            elif ev == "rebase-asked":
                self.add(t, e.get("author"), f"{{a:{e.get('author')}}} is asked to rebase {{task:{tid}}} after {{task:{e.get('after')}}}", kind="trouble", tasks=[tid, e.get("after")])
            elif ev == "rate-limited":
                self.add(t, a, f"{{a:{a}}} hit a rate limit and pauses for ten minutes", kind="trouble")
            elif ev in ("stuck", "worker-error"):
                self.add(t, a, f"The orchestrator: {esc(ev)} " + esc(clip(json.dumps({k: v for k, v in e.items() if k not in ('t', 'event')}), 300)), kind="trouble")
            elif ev == "finished":
                self.add(t, None, "The run is over.")

    def answered(self, t, a, tid, T):
        """a finished task that holds questions: which, the values, right or wrong"""
        body = T.get(tid, {}).get("body", "")
        qs = [int(q) for q in re.findall(r"(?m)^q(\d+) \(", body)]
        qs = [q for q in dict.fromkeys(qs) if q in self.answers]
        if not qs or tid.endswith("-plan"):
            return
        rows = [self.answers[q] for q in qs]
        right = sum(r["correct"] for r in rows)
        parts = ", ".join(f"q{r['id']} <span class={'ok' if r['correct'] else 'bad'}>{'✓' if r['correct'] else '✗'}</span>" for r in rows)
        detail = "\n".join(f"q{r['id']}: {r.get('value') or '(no answer)'}  {'right' if r['correct'] else 'WRONG' + (' (pasted)' if r.get('pasted') else '')}"
                           for r in rows)
        self.add(t + 0.001, a, f"{{a:{a}}} answered {parts} <span class=m>({right} of {len(rows)} right in the end)</span>",
                 kind="answer", detail=("Final values", detail), tasks=[tid])

    def from_p38(self, T):
        """p38 commands that matter to a reader (not status, test, show, …)"""
        moved = {}
        for e in self.events:
            cmd, args, t = e.get("cmd"), e.get("args") or [], e.get("t", 0)
            if e.get("exit") not in (0, None):
                continue
            party = e.get("party")
            a = self.agent_of(party)
            if party and party not in self.agents and "-on-" not in party and a not in self.agents:
                continue  # the orchestrator's own setup
            if cmd == "board" and args:
                sub = args[0]
                if sub == "request" and e.get("request"):
                    rid = e["request"]
                    self.add(t, [a, args[1] if len(args) > 1 else None],
                             f"{{a:{a}}} asked {{a:{args[1]}}} for: {esc(clip(re.sub(r'^' + re.escape(args[1]) + r': ', '', T.get(rid, {}).get('title') or (args[2] if len(args) > 2 else '')), 160))} ({{task:{rid}}})",
                             tasks=[rid])
                elif sub == "done" and e.get("done"):
                    tid = e["done"]
                    note = T.get(tid, {}).get("done") or ""
                    nc = " (nothing needed changing)" if e.get("no_change") else ""
                    self.add(t, a, f"{{a:{a}}} closed {{task:{tid}}}{nc}: {esc(clip(note, 200))}", kind="close",
                             detail=("How it was closed", note) if len(note) > 200 else None, tasks=[tid])
                elif sub == "propose" and e.get("proposed"):
                    tid = e["proposed"]
                    pk = T.get(tid, {}).get("package")
                    self.add(t, a, f"{{a:{a}}} proposed {{task:{tid}}} for merging into {esc(pk)}", tasks=[tid])
                elif sub == "comment" and len(args) > 2:
                    text = " ".join(args[2:]) if args[2] != "-F" else "(from a file)"
                    self.add(t, a, f"{{a:{a}}} commented on {{task:{args[1]}}}: {esc(clip(text, 200))}",
                             detail=("Comment", text) if len(text) > 200 else None, tasks=[args[1]])
                elif sub == "claim" and e.get("claimed"):
                    self.add(t, a, f"{{a:{a}}} claimed {{task:{e['claimed']}}}", kind="minor", tasks=[e["claimed"]])
                elif sub == "bug":
                    self.add(t, a, f"{{a:{a}}} filed a bug: {esc(clip(' '.join(args[2:3]), 160))}")
            elif cmd == "release" and e.get("released"):
                pk = party
                tests = (e.get("tests") or {}).get("pass")
                self.add(t, a, f"{{a:{a}}} released <b>{esc(pk)} {esc(e['released'])}</b>"
                         + (f" <span class=m>({tests} tests passing)</span>" if tests is not None else ""), kind="release")
            elif cmd == "graft" and len(args) >= 2:
                path, src = args[0], args[1]
                m = re.search(r"([^/]+?)(?:@(v\d+))?$", src)
                lib, ver = (m.group(1), m.group(2)) if m else (src, None)
                key = (party, path)
                first = key not in moved
                moved[key] = ver
                what = f"{esc(lib)} {esc(ver or '(latest)')}"
                self.add(t, a, (f"{{a:{a}}} started depending on {what} <span class=m>({esc(path)})</span>" if first
                                else f"{{a:{a}}} moved {esc(path)} to {what}")
                         + (f" <span class=m>in its clone of {esc(party.split('-on-')[1].split('.')[0])}</span>" if "-on-" in (party or "") else ""),
                         kind="deps")
            elif cmd == "merge":
                conf = e.get("conflicts") or []
                broke = e.get("broke") or []
                src = args[0] if args else ""
                html = f"{{a:{a}}} merged {esc(pathlib.Path(src).name)} into {esc(party)}"
                if conf:
                    html += f": <b>{len(conf)} conflict(s)</b> ({esc(clip(', '.join(map(str, conf)), 160))})"
                if broke:
                    html += f"; it broke {len(broke)} term(s)"
                self.add(t, a, html, kind="merge" if not conf else "trouble",
                         detail=("Merge", json.dumps({"conflicts": conf, "broke": broke}, indent=1)) if conf or broke else None)
            elif cmd == "resolve":
                self.add(t, a, f"{{a:{a}}} resolved conflicts ({esc(' '.join(args))})", kind="merge")
            elif cmd == "rename" and len(args) >= 2:
                self.add(t, a, f"{{a:{a}}} renamed {esc(args[0])} to {esc(args[1])} in {esc(party)}")
            elif cmd == "rm" and args:
                self.add(t, a, f"{{a:{a}}} removed {esc(args[0])} from {esc(party)}", kind="minor")
            elif cmd == "open" and args:
                self.add(t, a, f"{{a:{a}}} unfolded {esc(args[0])} to patch its copy of the dependency")
            elif cmd == "describe" and args and args[0] != "-F":
                self.add(t, a, f"{{a:{a}}} described its change to {esc(party)}: {esc(clip(' '.join(args), 200))}", kind="minor")
            elif cmd == "friction" and args:
                text = " ".join(args)
                self.add(t, a, f"{{a:{a}}} reported friction: {esc(clip(text, 200))}", kind="friction",
                         detail=("Friction", text) if len(text) > 200 else None)

    def from_inbox(self):
        box = self.board / "_inbox"
        if not box.exists():
            return
        for f in sorted(box.iterdir()):
            if f.name.endswith(".read"):
                continue
            for m in lines(f):
                text = m.get("text") or ""
                self.add(m.get("t", 0), [m.get("from"), f.name],
                         f"{{a:{m.get('from')}}} → {{a:{f.name}}}: {esc(clip(text, 220))}", kind="msg",
                         detail=("Message", text) if len(text) > 220 else None)

    def from_git(self):
        groot = self.run / "git"
        if self.vcs == "arbor" or not groot.exists():
            return
        def git(repo, *a):
            return subprocess.run(["git", "-C", str(repo), *a], capture_output=True, text=True).stdout
        tag_of = {}  # (pkg, commit prefix) -> tag
        for repo in sorted(groot.glob("*.git")):
            pkg = repo.name[:-4]
            for l in git(repo, "for-each-ref", "--format=%(refname:short)\t%(creatordate:unix)\t%(taggername)%(authorname)\t%(*objectname)%(objectname)", "refs/tags").split("\n"):
                if not l.strip():
                    continue
                tag, ts, who, obj = l.split("\t")
                tag_of[(pkg, obj[:40])] = tag
                self.add(float(ts), who, f"{{a:{who}}} released <b>{esc(pkg)} {esc(tag)}</b> <span class=m>(git tag)</span>", kind="release")
        for repo in sorted(groot.glob("*.git")):
            pkg = repo.name[:-4]
            log = git(repo, "log", "main", "--reverse", "--format=\x01%H\t%at\t%an\t%P\t%s", "--raw", "--no-abbrev")
            for chunk in log.split("\x01")[1:]:
                head, *raw = chunk.split("\n")
                h, ts, who, parents, subj = (head.split("\t") + [""] * 5)[:5]
                if who == "orchestrator":
                    continue
                t = float(ts)
                if len(parents.split()) > 1:
                    self.add(t, who, f"{{a:{who}}} merged into {esc(pkg)}'s main: {esc(clip(subj, 200))}", kind="merge")
                else:
                    self.add(t, who, f"{{a:{who}}} committed to {esc(pkg)}: {esc(clip(subj, 200))}", kind="minor")
                for r in raw:
                    m = re.match(r":(\d+) 160000 \w+ (\w+) [AM]\t(deps/(\S+))", r)
                    if m:
                        lib = m.group(4).split("/")[0]
                        tag = tag_of.get((lib, m.group(2)[:40]))
                        verb = "started depending on" if m.group(1) == "000000" else f"moved {m.group(3)} to"
                        self.add(t, who, f"{{a:{who}}} {esc(verb)} {esc(lib)} {esc(tag or m.group(2)[:7])} <span class=m>(submodule, in {esc(pkg)})</span>", kind="deps")

    # ---- summary ------------------------------------------------------------------
    def summary(self, T):
        s = (self.score or {}).get("summary") or {}
        ends = [e for e in self.orch if e.get("event") == "end"]
        cost = sum(e.get("cost") or 0 for e in ends)
        mins = (self.t1 - self.t0) / 60
        by_role = {}
        for name, a in self.agents.items():
            pk = a.get("package")
            p = self.pkgs.get(pk or "", {})
            desc = f"{{n:{name}}}" + (f" owns {esc(pk)}" + (f" ({len(p.get('questions', []))} questions)" if p.get("questions") else "") if pk else "")
            by_role.setdefault((self.role(name), a.get("model", "sonnet")), []).append(desc)
        who = "; ".join(f"{len(v)} {esc(r)}{'s' if len(v) != 1 else ''} on {esc(m.capitalize())}: " + ", ".join(v)
                        for (r, m), v in by_role.items())
        rels = {}
        for it in self.items:
            if it["kind"] == "release":
                m = re.search(r"<b>(\S+) (v\d+)</b>", it["html"])
                if m:
                    rels.setdefault(m.group(1), []).append(m.group(2))
        rel = ", ".join(f"{k} {v[0]}–{v[-1]}" if len(v) > 1 else f"{k} {v[0]}" for k, v in sorted(rels.items()))
        req = sum(1 for t in T if t.startswith("REQ-"))
        msgs = sum(1 for it in self.items if it["kind"] == "msg")
        merges = sum(1 for it in self.items if it["kind"] == "merge" and "merged" in it["html"])
        trouble = {k: sum(1 for e in self.orch if e.get("event") == k) for k in ("reopened", "blocked", "waiting", "uncommitted", "timeout")}
        wrong = [f"q{r['id']}" for r in sorted(self.answers.values(), key=lambda r: r["id"]) if not r["correct"]]
        q = s.get("questions") or len(self.answers)
        right = round((s.get("accuracy") or 0) * q)
        out = [f"<b>{esc(self.cfg.get('name', 'A run'))}</b>, version control: <b>{esc(self.vcs)}</b>. "
               f"{len(self.agents)} agents worked for {mins:.0f} minutes in {len(ends)} sessions and spent ${cost:.2f}.",
               f"Who: {who}.",
               f"Score: <b>{right} of {q}</b> questions right ({(s.get('accuracy') or 0) * 100:.0f}%)"
               + (f"; wrong: {', '.join(wrong)}" if wrong else "") + ".",
               f"Along the way: {len(T)} tasks on the board ({req} of them requests filed by agents), {msgs} messages, "
               f"releases {rel or 'none'}, {merges} merges. "
               + ", ".join(f"{v} {k}" for k, v in trouble.items() if v)
               + ("" if not any(trouble.values()) else " (see the orange lines).")]
        return out

    def build(self):
        T = self.tasks()
        self.from_orchestrator(T)
        self.from_p38(T)
        self.from_inbox()
        self.from_git()
        self.items.sort(key=lambda i: i["t"])
        data = {"t0": self.t0, "summary": self.summary(T), "items": self.items, "tasks": T,
                "agents": [{"name": n, "role": self.role(n), "package": a.get("package"), "model": a.get("model")}
                           for n, a in self.agents.items()],
                "vcs": self.vcs, "name": self.cfg.get("name", "")}
        page = PAGE.replace("__DATA__", json.dumps(data).replace("</", "<\\/"))
        (self.run / "story.html").write_text(page)
        return data


def esc(s):
    return str(s if s is not None else "").replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


PAGE = """<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Run story</title>
<style>
:root{--bg:#fbfbfa;--panel:#fff;--line:#e4e4e0;--text:#1d1d1b;--muted:#6b6b66;--accent:#2f6fdb;--ok:#2e8b57;--bad:#c0392b;--warn:#b7791f;--code:#f4f4f1}
@media (prefers-color-scheme:dark){:root:not([data-theme=light]){--bg:#121316;--panel:#191b1f;--line:#2a2d33;--text:#e7e7e4;--muted:#9a9a94;--accent:#6ea0ff;--ok:#5cc98a;--bad:#ff7a6b;--warn:#e0b050;--code:#202329}}
:root[data-theme=dark]{--bg:#121316;--panel:#191b1f;--line:#2a2d33;--text:#e7e7e4;--muted:#9a9a94;--accent:#6ea0ff;--ok:#5cc98a;--bad:#ff7a6b;--warn:#e0b050;--code:#202329}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:14px/1.55 system-ui,-apple-system,sans-serif}
header{padding:14px 20px;border-bottom:1px solid var(--line);display:flex;gap:16px;align-items:baseline;flex-wrap:wrap}
header h1{font-size:16px;margin:0}header .m{color:var(--muted)}
main{padding:16px 20px 60px;max-width:1000px;margin:0 auto}
.card{background:var(--panel);border:1px solid var(--line);border-radius:8px;padding:14px 16px;margin-bottom:14px}
.card p{margin:0 0 6px}
.controls{position:sticky;top:0;z-index:2;background:var(--bg);padding:8px 0;border-bottom:1px solid var(--line);margin-bottom:8px}
.chips{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:6px}
.chip{border:1px solid var(--line);background:var(--panel);color:var(--text);border-radius:12px;padding:1px 10px;font:inherit;font-size:12.5px;cursor:pointer}
.chip.on{background:var(--accent);border-color:var(--accent);color:#fff}
.opts{display:flex;flex-wrap:wrap;gap:12px;font-size:12.5px;color:var(--muted);align-items:center}
.opts input[type=search]{font:inherit;padding:2px 8px;border:1px solid var(--line);border-radius:6px;background:var(--panel);color:var(--text);min-width:180px}
h2{font-size:13px;color:var(--muted);font-weight:600;margin:18px 0 4px;text-transform:uppercase;letter-spacing:.04em}
h2 small{text-transform:none;letter-spacing:0;font-weight:400}
.it{display:grid;grid-template-columns:52px 1fr;gap:10px;padding:3px 6px;border-radius:5px;border-left:3px solid transparent}
.it:hover{background:var(--code)}
.it>*,.kv>*{min-width:0;overflow-wrap:anywhere}.det{min-width:0}a.task{white-space:normal}
.it .tm{color:var(--muted);font:12px/1.9 ui-monospace,Menlo,monospace}
.it.session{color:var(--muted)}.it.session .who{color:var(--text)}
.it.trouble{border-left-color:var(--warn)}.it.release{border-left-color:var(--accent)}.it.answer{border-left-color:var(--ok)}
.it.msg .tx{font-style:normal}.it.msg{border-left-color:var(--line)}
.it.minor{font-size:13px;color:var(--muted)}
.who{font-weight:600;cursor:pointer}.who:hover{text-decoration:underline}
.role{font-weight:400;color:var(--muted)}
a.task{color:var(--accent);text-decoration:none;font:12.5px ui-monospace,Menlo,monospace;cursor:pointer;white-space:nowrap}a.task:hover{text-decoration:underline}
.more{color:var(--accent);cursor:pointer;font-size:12.5px;margin-left:6px;white-space:nowrap}
.det{grid-column:2;background:var(--panel);border:1px solid var(--line);border-radius:6px;padding:10px 12px;margin:4px 0 6px}
.det h3{margin:0 0 6px;font-size:13px}
pre{background:var(--code);padding:10px;border-radius:6px;overflow:auto;font:12.5px/1.5 ui-monospace,Menlo,monospace;margin:6px 0;white-space:pre-wrap;word-break:break-word}
.kv{display:grid;grid-template-columns:90px 1fr;gap:2px 10px;font-size:13px}.kv div:nth-child(odd){color:var(--muted)}
.ok{color:var(--ok)}.bad{color:var(--bad)}.m{color:var(--muted)}
@media (max-width:640px){main{padding:12px 16px 60px}.it{grid-template-columns:40px 1fr;gap:6px}.det{grid-column:1/-1}.kv{grid-template-columns:1fr}}
</style></head><body>
<header><h1>Run story</h1><span class="m" id="sub"></span></header>
<main>
<div class="card" id="summary"></div>
<div class="controls">
 <div class="chips" id="chips"></div>
 <div class="opts"><label><input type="checkbox" id="minor"> small steps (claims, commits, descriptions, removals)</label>
 <label><input type="checkbox" id="sessions" checked> session starts and ends</label>
 <input type="search" id="q" placeholder="search the story"><span id="count"></span></div>
</div>
<div id="tl"></div>
</main>
<script>
const D = __DATA__;
const esc = s => String(s ?? "").replace(/[&<>"]/g, c => ({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;"}[c]));
const role = {}; D.agents.forEach(a => role[a.name] = a.role);
const clock = t => { const d = new Date(t * 1000); return d.toTimeString().slice(0, 5); };
const rel = t => Math.floor((t - D.t0) / 60);
// {a:NAME} and {task:ID} in an item's html become a name and a task link
const fill = h => h.replace(/\\{n:([^}]*)\\}/g, (_, n) => `<span class="who" data-agent="${esc(n)}">${esc(n)}</span>`).replace(/\\{a:([^}]*)\\}/g, (_, n) => n && n !== "None" && n !== "null"
    ? `<span class="who" data-agent="${esc(n)}">${esc(n)}</span>${role[n] ? ` <span class="role">(${esc(role[n])})</span>` : ""}` : "someone")
  .replace(/\\{task:([^}]*)\\}/g, (_, id) => id && id !== "None" && id !== "null" ? `<a class="task" data-task="${esc(id)}">${esc(id)}</a>` : "");
document.getElementById("sub").textContent = `${D.name} · ${D.vcs}`;
document.getElementById("summary").innerHTML = D.summary.map(s => `<p>${fill(s)}</p>`).join("");
let who = null;
const chips = document.getElementById("chips");
chips.innerHTML = `<button class="chip on" data-a="">everyone</button>` + D.agents.map(a => `<button class="chip" data-a="${esc(a.name)}">${esc(a.name)} <span style="opacity:.7">${esc(a.role)}</span></button>`).join("");
chips.onclick = e => { const b = e.target.closest(".chip"); if (!b) return; setWho(b.dataset.a || null); };
function setWho(a) { who = a; chips.querySelectorAll(".chip").forEach(c => c.classList.toggle("on", (c.dataset.a || null) === who)); render(); }
function taskHtml(id) {
  const t = D.tasks[id]; if (!t) return `<span class="m">${esc(id)} is not on the board.</span>`;
  const sessions = D.items.filter(i => i.kind === "session" && i.tasks.includes(id) && /started/.test(i.html));
  return `<h3>${esc(id)} · ${esc(t.state)}</h3><div class="kv">
    <div>title</div><div>${esc(t.title)}</div>
    <div>filed by</div><div>${t.filed_by ? fill(`{a:${t.filed_by}}`) : '<span class="m">the workload (set up at the start)</span>'}</div>
    <div>for</div><div>${esc(t.role || "")}${t.package ? ` · package ${esc(t.package)}` : ""}</div>
    ${t.claimed_by ? `<div>taken by</div><div>${fill(`{a:${t.claimed_by}}`)}</div>` : ""}
    ${t.after.length ? `<div>waits for</div><div>${t.after.map(x => fill(`{task:${x}}`)).join(", ")}</div>` : ""}
    <div>sessions</div><div>${sessions.length ? sessions.map(s => clock(s.t)).join(", ") : '<span class="m">none</span>'}</div></div>
    <pre>${esc(t.body)}</pre>
    ${t.comments.map(c => `<div class="kv"><div>comment</div><div>${esc(c)}</div></div>`).join("")}
    ${t.done ? `<div class="kv"><div>closed</div><div>${esc(t.done)}</div></div>` : ""}
    ${t.blocked ? `<div class="kv"><div>blocked</div><div>${esc(t.blocked)}</div></div>` : ""}`;
}
function render() {
  const minor = document.getElementById("minor").checked, sess = document.getElementById("sessions").checked;
  const q = document.getElementById("q").value.toLowerCase();
  let html = "", bucket = null, n = 0;
  D.items.forEach((it, i) => {
    if (!minor && it.kind === "minor") return;
    if (!sess && it.kind === "session") return;
    if (who && !it.who.includes(who)) return;
    const h = fill(it.html);
    if (q && !(h + " " + (it.detail ? it.detail[1] : "")).toLowerCase().includes(q)) return;
    const b = Math.floor(rel(it.t) / 5);
    if (b !== bucket) { bucket = b; html += `<h2>minutes ${b * 5}–${b * 5 + 5} <small>(${clock(D.t0 + b * 300)})</small></h2>`; }
    n++;
    html += `<div class="it ${it.kind}" data-i="${i}"><span class="tm" title="${rel(it.t)} min in">${clock(it.t)}</span><div class="tx">${h}`
      + (it.detail ? `<span class="more" data-d="${i}">${esc(it.detail[0].toLowerCase())} ▸</span>` : "") + `</div></div>`;
  });
  document.getElementById("tl").innerHTML = html || '<p class="m">Nothing matches.</p>';
  document.getElementById("count").textContent = `${n} lines`;
}
// a click on a task id or a "more" opens the full text under its line (again: closes it)
document.getElementById("tl").onclick = e => {
  const w = e.target.closest(".who"); if (w) { setWho(w.dataset.agent); return; }
  const row = e.target.closest(".it"); if (!row) return;
  let key, html;
  const a = e.target.closest("a.task"), m = e.target.closest(".more");
  if (a) { key = "t:" + a.dataset.task; html = taskHtml(a.dataset.task); }
  else if (m) { const d = D.items[+m.dataset.d].detail; key = "d"; html = `<h3>${esc(d[0])}</h3><pre>${esc(d[1])}</pre>`; }
  else return;
  const open = row.querySelector(`:scope > .det[data-k="${CSS.escape(key)}"]`);
  row.querySelectorAll(":scope > .det").forEach(x => x.remove());
  if (open) return;
  const div = document.createElement("div"); div.className = "det"; div.dataset.k = key; div.innerHTML = html; row.appendChild(div);
};
document.getElementById("summary").onclick = e => { const w = e.target.closest(".who"); if (w) setWho(w.dataset.agent); };
["minor", "sessions"].forEach(id => document.getElementById(id).onchange = render);
document.getElementById("q").oninput = render;
render();
</script></body></html>
"""


def main():
    run = pathlib.Path(sys.argv[1]).resolve()
    d = Story(run).build()
    print(f"{run / 'story.html'}: {len(d['items'])} lines")


if __name__ == "__main__":
    main()
