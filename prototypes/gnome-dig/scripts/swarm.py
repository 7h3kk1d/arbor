#!/usr/bin/env python3
"""p37: the orchestrator. Runs a swarm of headless workers on a run's board.

    scripts/swarm.py RUN_CONFIG.json RUN_DIR

A run directory holds everything a run is and leaves:

    RUN_DIR/config.json        the config, copied
    RUN_DIR/board/             the task board (p37 board …)
    RUN_DIR/parties/<name>/    one checkout per agent, plus the registry
    RUN_DIR/events.jsonl       every p37 command by anyone (ARBOR_EVENTS)
    RUN_DIR/friction.jsonl     friction reports
    RUN_DIR/streams/           each worker invocation's stream-json
    RUN_DIR/orchestrator.jsonl what the orchestrator did and when
    RUN_DIR/notes.md           the meta-analyzer's entries
    RUN_DIR/run.json           everything above, gathered for the observatory

The orchestrator is a script, not an agent. It assigns a worker the next
open task its roles allow (whose prerequisites are done), runs it to the
end, and repeats; it injects scheduled disruptions as ordinary tasks when
their trigger task is done; it treats a rate limit as a pause, not a
failure; and after each phase it runs the meta-analyzer, who reads the run
directory and never talks to the workers.
"""
import json, os, re, subprocess, sys, threading, time, shutil, pathlib

HERE = pathlib.Path(__file__).resolve().parent.parent
P36 = HERE / "_build/default/bin/p37.exe"
REF = HERE.parent.parent / "docs/prototypes/p37-typed-modules/agent-reference.md"

HOST = {
    "Node": "type Node msg = Txt Text | El Text [Attr msg] [Node msg] | Canvas Int Int [Shape] | Paint Int Int [Draw]",
    "Attr": "type Attr msg = Class Text | Style Text Text | OnClick msg | OnInput (Text -> msg) | Value Text | Title Text",
    "Shape": "type Shape = Rect Int Int Int Int Text | Circle Int Int Int Text | Label Int Int Text Text",
    "Sub": "type Sub msg = Every Int msg | Keys (Text -> msg) | KeyUps (Text -> msg) | Frame (Float -> msg)",
    # gnome-dig: a painting, canvas-2D commands run in order (see src/host.re)
    "Draw": ("type Draw = Fill Text | Stroke Text | LineWidth Float | Alpha Float | Font Text | Cap Text | Join Text | Blend Text"
             " | Save | Restore | Translate Float Float | Rotate Float | Scale Float Float"
             " | Begin | MoveTo Float Float | LineTo Float Float | QuadTo Float Float Float Float"
             " | BezierTo Float Float Float Float Float Float | Arc Float Float Float Float Float"
             " | Ellipse Float Float Float Float Float Float Float | RectPath Float Float Float Float | RoundRect Float Float Float Float Float | Close"
             " | FillPath | StrokePath | Clip | FillRect Float Float Float Float | StrokeRect Float Float Float Float"
             " | FillText Text Float Float | LinearFill Float Float Float Float [Stop]"
             " | RadialFill Float Float Float Float Float Float [Stop] | Group [Draw] | Seq [Draw] | Layer Float Float ({} -> [Draw])"
             " | Pixels Float Float Float Float Int Int [Int] | Align Text | Baseline Text | TextBoxPath Text Float Float Float Float Float Float | RoundRectR Float Float Float Float Float Float Float Float | ArcBack Float Float Float Float Float"
             " | Panel [Text] Text Text Float Float Float Float Float Float Float Float Bool Float Float Float Float Float Text Text | Below [Draw] | Smooth Bool"
             " | Blit Float Float ({} -> [Draw]) Float Float Float Float Float Float Float Float | Dash Float Float | Identity | StrokeText Text Float Float | Measure Text Text (Float -> [Draw])"),
    "Stop": "type Stop = Stop Float Text",
    # after phase 3: one app shows another's view inside its own by mapping
    # its messages (the launcher rebuilt prisms' game for want of this)
    "mapAttr": """-- an attribute whose messages are passed through f
/\\a. /\\b. \\f: a -> b. \\at: Attr a. case at of {
  OnClick m -> Attr.OnClick (f m)
| OnInput g -> Attr.OnInput (\\t: Text. f (g t))
| Class c -> Attr.Class c
| Style k v -> Attr.Style k v
| Value v -> Attr.Value v
| Title t -> Attr.Title t
}""",
    "mapNode": """-- a view whose messages are passed through f: how one app shows another's view inside its own
/\\a. /\\b. \\f: a -> b.
  let rec ats = \\xs: [Attr a]. case xs of { [] -> ([] : [Attr b]) | x :: rest -> mapAttr f x :: ats rest } in
  let rec go = \\n: Node a. case n of {
    Txt t -> Node.Txt t
  | El tag xs ks ->
      let rec gos = \\ys: [Node a]. case ys of { [] -> ([] : [Node b]) | y :: more -> go y :: gos more } in
      Node.El tag (ats xs) (gos ks)
  | Canvas w h ss -> Node.Canvas w h ss
  | Paint w h ds -> Node.Paint w h ds
  } in go""",
    "mapSub": """-- a subscription whose messages are passed through f
/\\a. /\\b. \\f: a -> b. \\s: Sub a. case s of { Every n m -> Sub.Every n (f m) | Keys g -> Sub.Keys (\\k: Text. f (g k)) | KeyUps g -> Sub.KeyUps (\\k: Text. f (g k)) | Frame g -> Sub.Frame (\\t: Float. f (g t)) }""",
    "test/mapsWork": """let inner = Node.El "button" [Attr.OnClick 3, Attr.Title "t"] [Node.Txt "go"] in
let outer = mapNode (\\n: Int. n * 10) inner in
[ expect (case outer of { El tag ats ks -> case ats of { [] -> 0 | a :: rest -> case a of { OnClick m -> m | _ -> 0 } } | _ -> 0 }) == 30
, expect (case mapSub (\\n: Int. n + 1) (Sub.Every 5 1) of { Every n m -> m | _ -> 0 }) == 2
]""",
}

BRIEF = """You are one of several agents building software together in arbor, a content-addressed
code substrate. Your checkout is the current directory; README.md explains its files, the
language and the p37 command: read it first. Use only the files in this directory and the
p37 command. The shell runs only p37, one command per call: no &&, ;, pipes, loops, cd,
heredocs or redirects (they are refused and cost you a turn). Create and edit files with
your file tools. Put free text (descriptions, evidence, comments) in single quotes, or
write it to a file and pass -F FILE: an unquoted ; or ( is refused.

How this differs from git: nothing you do can overwrite anyone else's work, and nobody can
overwrite yours. Every edit is part of your current change (p37 status takes it in); use
p37 describe to say why. Breakage is visible, not blocking: a term may have marks or holes.
Names look down only; anything else is an open name, wired automatically from above.
Dependencies are other agents' checkouts, grafted at a release: p37 graft deps/NAME PATH@RELEASE.
Do not copy another package's code into yours: depend on it.

The board: p37 board shows your tasks and open ones; p37 board show ID, claim ID, comment ID
TEXT, done ID EVIDENCE (done ID --no-change WHY when nothing needed doing). Work only on a
task you have claimed. If your task changes a package you do not maintain, finish with
p37 board propose ID instead of done. You maintain: {pkg}. Merging a proposal: p37 merge
PATH 'WHY', read what it says each side did, then close both the proposal and its M- task.
Before changing what others use, p37 dependents PATH says who uses it. p37 status lists each
dependency's version and says when a newer release is out, and the open proposals to your
package. To change a record field everywhere at once: p37 rewrite FIELD TEMPLATE [PATH].
When you finish a release-worthy state of your package, run p37 release (it numbers v1, v2, …;
a release is never moved). p37 graft with no arguments lists the checkouts beside yours.
A merge or rebase may leave NAME.conflict files: resolve each by writing NAME.p37 (README.md,
"Merges and conflicts").

Apps are for people: before you propose app work, use it as one would (p37 use APP show, then
click and type), and add a usage check under qa/ for what you built (p37 qa runs them). When you
find a bug your task does not cover, file it: p37 board bug PKG TITLE TEXT.

Friction is a deliverable: whenever arbor made something harder than git would have, or you
worked around it, run p37 friction TEXT (what you tried, what happened, what you expected).
End your final message with a short FRICTION section too."""

META = """You are the meta-analyzer of a run of several agents building software in arbor. You
observe only: read the files in this directory (events.jsonl: every command anyone ran;
friction.jsonl; board/; orchestrator.jsonl; streams/ hold each worker's transcript as
stream-json; notes.md: earlier entries). Do not modify anything.

Write one entry for the phase that just ended, in markdown, with exactly these headings:
### Worked
### Didn't
### Evidence
(event lines, task ids, party names, quotes from friction or transcripts)
### Hypothesis
### Suggested change
(to the substrate, the command line, or the harness)
Be concrete and brief. Reply with the entry only."""


def now():
    return round(time.time(), 3)


class Run:
    def __init__(self, cfg, root):
        self.cfg, self.root = cfg, pathlib.Path(root).resolve()
        self.board = self.root / "board"
        self.lock = threading.Lock()
        self.busy = {}  # agent -> task id
        self.attempts = {}  # task id -> attempts so far
        self.last_words = {}  # task id -> how the last attempt ended
        self.paused_until = {}
        self.invocations = 0

    # ---- logging ----------------------------------------------------------
    def log(self, **kw):
        kw["t"] = now()
        with self.lock:
            with open(self.root / "orchestrator.jsonl", "a") as f:
                f.write(json.dumps(kw) + "\n")
        print(f"[{time.strftime('%H:%M:%S')}] " + " ".join(f"{k}={v}" for k, v in kw.items() if k != "t"), flush=True)

    def p37(self, cwd, *args, env=None):
        e = dict(os.environ, ARBOR_EVENTS=str(self.root / "events.jsonl"), ARBOR_BOARD=str(self.board))
        if env:
            e.update(env)
        # phase 8: a rebuild briefly removes the binary; wait for it rather than crash
        for _ in range(30):
            try:
                return subprocess.run([str(P36), *args], cwd=cwd, env=e, capture_output=True, text=True)
            except FileNotFoundError:
                time.sleep(1)
        return subprocess.run([str(P36), *args], cwd=cwd, env=e, capture_output=True, text=True)

    # ---- setup ----------------------------------------------------------------
    def setup(self):
        self.root.mkdir(parents=True, exist_ok=True)
        # a later phase starts from an earlier run's parties and board
        if self.cfg.get("from") and not (self.root / "parties").exists():
            src = (HERE / self.cfg["from"]).resolve() if not os.path.isabs(self.cfg["from"]) else pathlib.Path(self.cfg["from"])
            # "keep": only these parties come along (phase 9: phase 8 left dozens of per-task clones)
            keep = self.cfg.get("keep")
            shutil.copytree(src / "parties", self.root / "parties", symlinks=True,
                            ignore=(lambda d, names: [n for n in names if pathlib.Path(d) == src / "parties" and n not in keep]) if keep else None)
            shutil.copytree(src / "board", self.board)
            # p37: a p36 run's checkouts hold .p36 files; only text-level objects
            # are stored, so the stores carry over and the files are renamed
            for f in list((self.root / "parties").rglob("*.p36")):
                if ".arbor" not in f.parts:
                    f.rename(f.with_suffix(".p37"))
            # phase 9: the earlier run's finished tasks collided with this run's ids
            # (D1-D6, T1-T10), and add_task skips an id already on the board, so
            # disruptions and the release train were lost. Move them aside.
            ids = [t["id"] for t in self.cfg["tasks"]] + [d["task"]["id"] for d in self.cfg.get("disruptions", [])]
            aside = self.root / f"board-{src.name}-collisions"
            for tid in ids:
                if (self.board / tid).exists():
                    aside.mkdir(exist_ok=True)
                    shutil.move(str(self.board / tid), str(aside / tid))
                    self.log(event="config-warning", task=tid, why=f"an earlier run's task had this id; moved to {aside.name}/")
            # after phase 13 (stopped by the user before its trains): the earlier
            # run's unfinished tasks would carry over with dead workers' claims,
            # and a release waits on every bug in its package. close_leftovers
            # closes each, saying where it came from (the earlier board is the record).
            if self.cfg.get("close_leftovers"):
                for t in sorted(p.name for p in self.board.iterdir() if p.is_dir() and (p / "task").exists()):
                    if not (self.board / t / "done").exists():
                        (self.board / t / "done").write_text(f"left unfinished by {src.name}; closed when {self.root.name} began")
                        self.log(event="closed-leftover", task=t, source=src.name)
            self.log(event="seeded", source=str(src))
        (self.root / "streams").mkdir(exist_ok=True)
        self.board.mkdir(exist_ok=True)
        json.dump(self.cfg, open(self.root / "config.json", "w"), indent=2)
        bindir = self.root / ".bin"
        bindir.mkdir(exist_ok=True)
        if not (bindir / "p37").exists():
            os.symlink(P36, bindir / "p37")
        # the registry: the host's declarations, released as v1
        reg = self.root / "parties" / "registry"
        def write_host(names):
            for n in names:
                f = reg / f"{n}.p37"
                f.parent.mkdir(parents=True, exist_ok=True)
                f.write_text(HOST[n])
        if not (reg / ".arbor").exists():
            reg.mkdir(parents=True)
            write_host(HOST)
            self.p37(reg, "init", "registry")
            self.p37(reg, "describe", "the host types")
            self.p37(reg, "release", "v1")
        else:
            # a seeded registry gets what the host has gained since, as a new release
            missing = [n for n in HOST if not (reg / f"{n}.p37").exists()]
            if missing:
                self.p37(reg, "new")
                write_host(missing)
                self.p37(reg, "describe", "host: " + ", ".join(missing))
                r = self.p37(reg, "release")
                self.log(event="host-updated", added=missing, release=r.stdout.split("\n")[0])
        for a in self.cfg["agents"]:
            d = self.root / "parties" / a["name"]
            if not (d / ".arbor").exists():
                d.mkdir(parents=True)
                self.p37(d, "init", a["name"])
            shutil.copy(REF, d / "README.md")
        for t in self.cfg["tasks"] + [d["task"] for d in self.cfg.get("disruptions", [])]:
            # phase 1: a task that says graft but names no path cost three sessions
            if re.search(r"p37 graft deps/\S+ (?!\{parties\})", t["body"]):
                self.log(event="config-warning", task=t["id"], why="mentions graft but gives no path ({parties}/NAME@vN)")
            # phase 3: "Release v1" in a task went stale as parties released
            if re.search(r"[Rr]elease v\d", t["body"]):
                self.log(event="config-warning", task=t["id"], why="names a release number; say 'release' (p37 numbers it)")
        for t in self.cfg["tasks"]:
            self.add_task(t)
        self.log(event="setup", agents=[a["name"] for a in self.cfg["agents"]], tasks=len(self.cfg["tasks"]))

    def add_task(self, t):
        d = self.board / t["id"]
        if d.exists():
            return
        d.mkdir(parents=True)
        body = t["body"].replace("{run}", str(self.root)).replace("{parties}", str(self.root / "parties"))
        (d / "task").write_text(t["title"] + "\n" + body)
        (d / "role").write_text(t.get("role", "any"))
        if t.get("package"):
            (d / "package").write_text(t["package"])
        # the dependencies the task names (p37 graft deps/X …): board done
        # refuses until they are grafted (phase 1: G1 finished without one)
        req = sorted(set(re.findall(r"p37 graft (deps/\S+)", body)) | set(t.get("requires", [])))
        if req:
            (d / "requires").write_text("\n".join(req) + "\n")
        if t.get("after"):
            (d / "after").write_text(" ".join(t["after"]))
        if t.get("after_bugs"):
            (d / "after-bugs").write_text(" ".join(t["after_bugs"]))

    # ---- the board, as the orchestrator reads it -------------------------------------
    def state(self, tid):
        d = self.board / tid
        if (d / "done").exists():
            return "done"
        if (d / "proposal").exists():
            return "proposed"
        if (d / "claim").exists():
            return "claimed"
        return "open"

    def tasks(self):
        # a directory without a task file is not a task (a worker's typo must not crash the run)
        return sorted(p.name for p in self.board.iterdir() if p.is_dir() and (p / "task").exists())

    def ready(self, tid):
        after = (self.board / tid / "after")
        deps = after.read_text().split() if after.exists() else []
        # after phase 11: a task may also wait for every bug filed against some
        # packages (bugs are filed during the run, so their ids are not known)
        ab = self.board / tid / "after-bugs"
        pkgs = ab.read_text().split() if ab.exists() else []
        bugs = [t for t in self.tasks() if t.startswith("BUG-") and self.package_of(t) in pkgs]
        # done, not merely proposed: a proposal is not in its package until merged
        return all(self.state(d) == "done" for d in deps + bugs)

    def next_task(self, agent):
        roles = set(agent.get("roles", [])) | {agent["name"]}
        for tid in self.tasks():
            role = (self.board / tid / "role").read_text().strip()
            if self.state(tid) == "open" and not (self.board / tid / "blocked").exists() \
               and (role == "any" or role in roles) and self.ready(tid) \
               and tid not in self.busy.values():
                return tid
        return None

    # ---- packages, contributors and maintainers ------------------------------------
    def package_of(self, tid):
        f = self.board / tid / "package"
        return f.read_text().strip() if f.exists() else None

    def maintainer(self, pkg):
        return next((a for a in self.cfg["agents"] if a.get("package") == pkg), None)

    def checkout_for(self, agent, tid):
        """An agent's own checkout, or (for a task on a package it does not
        maintain) its own clone of that package, brought up to date first."""
        pkg = self.package_of(tid)
        # after phase 10: a rebase task works in the clone of the task it rebases
        if tid.startswith("RB-"):
            tid = tid[3:]
        if not pkg or pkg == agent.get("package"):
            return self.root / "parties" / agent["name"]
        owner = self.maintainer(pkg)
        src = self.root / "parties" / (owner["name"] if owner else pkg)
        # after phase 5: one clone per task, so a proposal holds that task's
        # work only (one clone per contributor turned each proposal into
        # everything that clone ever did); a retry reuses its task's clone
        d = self.root / "parties" / f"{agent['name']}-on-{pkg}.{tid}"
        # phase 9's dry run: a clone failed and the README copy then killed the
        # thread; retry once, and say why
        if (d / ".arbor").exists():
            self.p37(d, "rebase", str(src))
        else:
            for attempt in (1, 2):
                r = self.p37(self.root, "clone", str(src), str(d))
                if (d / ".arbor").exists():
                    break
                self.log(event="clone-failed", agent=agent["name"], task=tid, attempt=attempt,
                         why=(r.stdout + r.stderr)[-300:])
                time.sleep(2)
        if not (d / ".arbor").exists():
            raise RuntimeError(f"could not clone {src} for {tid}")
        shutil.copy(REF, d / "README.md")
        return d

    def contained(self, owner, checkout, head):
        r = self.p37(self.root / "parties" / owner["name"], "contains", checkout, head)
        return r.returncode == 0

    def merge_tasks(self):
        """A package's open proposals go to its maintainer as one batch task
        (after phase 6: one merge task per proposal cost about 10 turns of
        fixed protocol each, in a fresh session, while contributors sat
        idle). A proposal already in the package closes without one."""
        for tid in self.tasks():
            if tid.startswith("M-") or self.state(tid) != "proposed" or (self.board / tid / "blocked").exists() \
               or (self.board / tid / "hold").exists():
                continue
            pkg = self.package_of(tid)
            owner = self.maintainer(pkg) if pkg else None
            if not owner or self.in_open_batch(tid):
                continue
            checkout, head = (self.board / tid / "proposal").read_text().split()
            # after phase 10: not while one of the package's merges runs (the
            # maintainer may be merging it by hand: JED10 was closed as
            # "would change nothing" in the middle of M-jsonedit-6)
            merging = any(self.state(b) == "claimed" for b in self.batches(pkg))
            if not merging and self.contained(owner, checkout, head):
                (self.board / tid / "done").write_text(f"already in {pkg}: merging it would change nothing (closed by the orchestrator)")
                self.log(event="contained", task=tid, package=pkg)
                continue
            # join the package's batch that nobody has started, or start one
            # after phase 10: at most `batch_cap` proposals a batch (M-text-6 had 10)
            cap = self.cfg.get("batch_cap", 4)
            open_ = [b for b in self.batches(pkg) if self.state(b) == "open" and len(self.batch_items(b)) < cap]
            mid = open_[0] if open_ else f"M-{pkg}-{len(self.batches(pkg)) + 1}"
            items = self.batch_items(mid) + [tid]
            (self.board / mid).mkdir(parents=True, exist_ok=True)
            (self.board / mid / "batch").write_text("\n".join(items) + "\n")
            self.write_batch_task(mid, pkg, owner, items)
            self.log(event="merge-task", task=mid, proposed=tid, package=pkg, batch=items)

    def batches(self, pkg):
        return sorted((t for t in self.tasks() if t.startswith(f"M-{pkg}-")), key=lambda t: int(t.rsplit("-", 1)[1]))

    def batch_items(self, mid):
        f = self.board / mid / "batch"
        return [l for l in f.read_text().split() if l] if f.exists() else []

    def in_open_batch(self, tid):
        return any(tid in self.batch_items(m) and self.state(m) != "done"
                   for m in self.tasks() if m.startswith("M-"))

    def write_batch_task(self, mid, pkg, owner, items):
        lines = []
        for tid in items:
            checkout, head = (self.board / tid / "proposal").read_text().split()
            title = (self.board / tid / "task").read_text().split("\n")[0]
            by = (self.board / tid / "claim" / "by").read_text().strip() if (self.board / tid / "claim" / "by").exists() else "someone"
            lines.append(f"  {tid} ({title}), by {by}: p37 merge {checkout} '{tid}: WHY'")
        body = (f"Merge these proposals into {pkg}, one after another:\n" + "\n".join(lines) + "\n"
                f"After each merge, read what it reports (each side's changes, conflicts, and anything the merge broke) "
                f"and fix it before the next; check each proposal still does what its task asks. When all are in, p37 "
                f"status must report done; release once (p37 release); then p37 board done {mid} 'merged … as vN'. The "
                f"board closes each proposal that is in {pkg} when this task is done. To reject one, say why with p37 "
                f"board comment ID '…' and leave it out.")
        # after phase 13: a package's own merge rules (phase 14: the toolkit
        # owner reviews every ui change for reuse)
        note = self.cfg.get("merge_notes", {}).get(pkg)
        if note:
            body += "\n\n" + note
        d = self.board / mid
        (d / "task").write_text(f"merge {len(items)} proposal(s) into {pkg}\n{body}")
        (d / "role").write_text(owner["name"])
        (d / "package").write_text(pkg)

    def close_contained(self):
        """When a batch is done, each of its proposals that is now in the package
        closes; one left out goes to the next batch (blocked after two)."""
        for mid in self.tasks():
            if not mid.startswith("M-") or self.state(mid) != "done" or (self.board / mid / "settled").exists():
                continue
            (self.board / mid / "settled").write_text("")
            pkg = (self.board / mid / "package").read_text().strip() if (self.board / mid / "package").exists() else None
            owner = self.maintainer(pkg) if pkg else None
            for tid in self.batch_items(mid):
                if self.state(tid) != "proposed" or not owner:
                    continue
                checkout, head = (self.board / tid / "proposal").read_text().split()
                if self.contained(owner, checkout, head):
                    (self.board / tid / "done").write_text(f"merged into {pkg} in {mid}")
                    self.log(event="merged", task=tid, batch=mid, package=pkg)
                else:
                    n = sum(tid in self.batch_items(m) for m in self.tasks() if m.startswith("M-"))
                    if n >= 2:
                        (self.board / tid / "blocked").write_text(f"left out of {n} merge batches")
                        self.log(event="blocked", task=tid, why="left out of merge batches")

    # ---- workers ----------------------------------------------------------------
    def work(self, agent, tid):
        # a worker thread that fails says so, and leaves its task for another try
        try:
            self.work_(agent, tid)
        except Exception as e:
            self.log(event="worker-error", agent=agent["name"], task=tid, why=repr(e)[-300:])

    def work_(self, agent, tid):
        self.invocations += 1
        n = self.invocations
        d = self.checkout_for(agent, tid)
        out = self.root / "streams" / f"{n:03d}-{agent['name']}-{tid}.jsonl"
        pkg = self.package_of(tid)
        mine = agent.get("package")
        maintains = (f"{mine} (your own checkout, parties/{agent['name']})" if mine else "nothing")
        if tid.startswith("RB-"):
            maintains += (f". This task is a rebase: this checkout is your clone for {tid[3:]}, already rebased "
                          f"onto {pkg}; propose {tid[3:]} again (p37 board propose {tid[3:]}), then p37 board done {tid}")
        elif pkg and pkg != mine:
            maintains += (f". This task changes {pkg}, which you do not maintain: this checkout is your "
                          f"own clone of it; finish with p37 board propose {tid}, and {pkg}'s maintainer merges it")
        brief = BRIEF.replace("{pkg}", maintains)
        prompt = (f"Your task is {tid} on the board. Read it (p37 board show {tid}), claim it "
                  f"(p37 board claim {tid}), do it, and finish it with p37 board done {tid} EVIDENCE "
                  f"(or p37 board propose {tid} if it changes a package you do not maintain).")
        if tid in self.last_words:
            prompt += ("\n\nAn earlier attempt at this task ended without finishing it. Its last "
                       "message was:\n" + self.last_words[tid][-1500:])
        env = dict(os.environ,
                   PATH=f"{self.root / '.bin'}:{os.environ['PATH']}",
                   ARBOR_EVENTS=str(self.root / "events.jsonl"),
                   ARBOR_BOARD=str(self.board),
                   ARBOR_ROLES=",".join(agent.get("roles", [])))
        cmd = ["claude", "-p", prompt, "--model", agent.get("model", "sonnet"), "--restricted",
               "--tools", "Read,Edit,Write,Glob,Grep,Bash",
               "--allowedTools", "Read", "Edit", "Write", "Glob", "Grep", "Bash(p37 *)", "Bash(p37)",
               "--permission-prompts", "none", "--strict-mcp-config",
               "--append-system-prompt", brief, "--output-format", "stream-json", "--verbose"]
        self.log(event="start", agent=agent["name"], task=tid, n=n)
        t0 = time.time()
        with open(out, "w") as f:
            try:
                subprocess.run(cmd, cwd=d, env=env, stdout=f, stderr=subprocess.STDOUT,
                               timeout=self.cfg.get("minutes_per_task", 15) * 60)
            except subprocess.TimeoutExpired:
                self.log(event="timeout", agent=agent["name"], task=tid)
        result, tools = None, None
        for line in open(out):
            try:
                e = json.loads(line)
            except Exception:
                continue
            if e.get("type") == "system" and e.get("subtype") == "init":
                tools = e.get("tools")
            if e.get("type") == "result":
                result = e
        allowed = {"Read", "Edit", "Write", "Glob", "Grep", "Bash"}
        if tools is not None and (set(tools) - allowed):
            self.log(event="launch-check-failed", agent=agent["name"], tools=tools)
        text = (result or {}).get("result", "") or ""
        if result and result.get("is_error") and "limit" in text.lower():
            self.paused_until[agent["name"]] = time.time() + 600
            self.log(event="rate-limited", agent=agent["name"], task=tid)
        # an attempt that ends with the task still only claimed gives it back:
        # it is reopened for another attempt (at most `attempts` in all)
        # (an attempt that never claimed it counts too: phase 1 restarted one
        # without limit, a worker that kept stopping before claiming)
        if self.state(tid) in ("claimed", "open"):
            self.attempts[tid] = self.attempts.get(tid, 0) + 1
            self.last_words[tid] = text
            if self.attempts[tid] < self.cfg.get("attempts", 2):
                shutil.rmtree(self.board / tid / "claim", ignore_errors=True)
                self.log(event="reopened", task=tid, attempts=self.attempts[tid])
            else:
                (self.board / tid / "blocked").write_text(text[-1500:])
                self.log(event="blocked", task=tid, attempts=self.attempts[tid])
        # close the worker's change, so its next task starts another (phase 1:
        # a later session's describe replaced an earlier one's)
        self.p37(d, "new")
        self.log(event="end", agent=agent["name"], task=tid, n=n, seconds=round(time.time() - t0, 1),
                 state=self.state(tid), cost=(result or {}).get("total_cost_usd"),
                 turns=(result or {}).get("num_turns"))
        return text

    def ask_rebases(self, handled):
        """After phase 10: when a disruption (a breaking change) is done in a
        package, each proposal for it that no merge has started is held, and
        its author asked to rebase it (in the same clone), fix what broke and
        propose it again; it merges after that. Phase 10's maintainers fixed
        eleven stale proposals by hand, one after another."""
        for dz in self.cfg.get("disruptions", []):
            did = dz["task"]["id"]
            if did in handled or self.state(did) != "done":
                continue
            handled.add(did)
            pkg = dz["task"].get("package")
            for tid in self.tasks():
                if tid.startswith(("M-", "RB-")) or self.package_of(tid) != pkg or self.state(tid) != "proposed":
                    continue
                if any(tid in self.batch_items(m) and self.state(m) == "claimed" for m in self.batches(pkg)):
                    continue
                # out of a batch nobody started
                for m in self.batches(pkg):
                    if self.state(m) == "open" and tid in self.batch_items(m):
                        rest = [x for x in self.batch_items(m) if x != tid]
                        (self.board / m / "batch").write_text("\n".join(rest) + "\n")
                        if rest:
                            self.write_batch_task(m, pkg, self.maintainer(pkg), rest)
                        else:
                            (self.board / m / "done").write_text("emptied: its proposals were sent back to rebase")
                by = (self.board / tid / "claim" / "by").read_text().strip() if (self.board / tid / "claim" / "by").exists() else None
                if not by:
                    continue
                (self.board / tid / "hold").write_text(f"waiting for RB-{tid}")
                title = (self.board / tid / "task").read_text().split("\n")[0]
                self.add_task({"id": f"RB-{tid}", "role": by, "package": pkg,
                               "title": f"rebase {tid} ({title}) after {did}",
                               "body": (f"{pkg} changed under your proposal {tid}: {did} ({dz['task']['title']}). "
                                        f"This checkout is your clone for {tid}, already rebased onto {pkg}. Fix what the "
                                        f"change broke here (p37 status), keep every test passing, then propose it again: "
                                        f"p37 board propose {tid}. Finish with p37 board done RB-{tid} 'what you changed'.")})
                self.log(event="rebase-asked", task=tid, after=did, author=by)
        # a finished rebase releases its proposal for merging
        for tid in self.tasks():
            if tid.startswith("RB-") and self.state(tid) == "done":
                h = self.board / tid[3:] / "hold"
                if h.exists():
                    h.rename(h.with_name("hold.released"))

    def disruptions(self, fired):
        for dz in self.cfg.get("disruptions", []):
            if dz["id"] in fired:
                continue
            if self.state(dz["when_done"]) == "done":
                fired.add(dz["id"])
                self.add_task(dz["task"])
                self.log(event="disruption", id=dz["id"], task=dz["task"]["id"])

    def meta(self, phase, checkpoint=False):
        ask = (f"The phase '{phase}' is still running. Write a checkpoint entry about what has happened "
               f"since the last entry in notes.md (or since the start), so problems are caught while they are cheap."
               if checkpoint else f"The phase '{phase}' just ended. Write its entry.")
        cmd = ["claude", "-p", ask, "--model",
               self.cfg.get("meta_model", "opus"), "--restricted", "--tools", "Read,Glob,Grep",
               "--allowedTools", "Read", "Glob", "Grep", "--permission-prompts", "none",
               "--strict-mcp-config", "--append-system-prompt", META, "--output-format", "json"]
        self.log(event="meta-start", phase=phase)
        r = subprocess.run(cmd, cwd=self.root, capture_output=True, text=True, timeout=900)
        try:
            entry = json.loads(r.stdout).get("result", "")
        except Exception:
            entry = r.stdout[-2000:]
        with self.lock:
            with open(self.root / "notes.md", "a") as f:
                title = f"{phase}, checkpoint" if checkpoint else phase
                f.write(f"\n## {title} ({time.strftime('%Y-%m-%d %H:%M')})\n\n{entry}\n")
        self.log(event="meta-end", phase=phase, checkpoint=checkpoint)

    def go(self):
        self.setup()
        fired = set()
        rebased = set()
        threads = {}
        started = []  # every worker thread, for counting finished runs
        # after phase 4: the meta-analyzer also writes a checkpoint every
        # meta_every finished worker runs, while the phase runs; and at most
        # max_parallel workers run at once (bigger runs share one allowance)
        every = self.cfg.get("meta_every")
        cap = self.cfg.get("max_parallel", len(self.cfg["agents"]))
        last_meta, meta_th = 0, None
        deadline = time.time() + self.cfg.get("minutes", 60) * 60
        for phase in self.cfg.get("phases", [{"name": "all", "tasks": None}]):
            self.log(event="phase", name=phase["name"])
            want = set(phase["tasks"]) if phase.get("tasks") else None
            while time.time() < deadline:
                self.disruptions(fired)
                self.ask_rebases(rebased)
                # a finished batch settles first: its proposals close as merged,
                # before they could be taken for new ones (phase 8 closed the
                # balance passes as "already in orchard")
                self.close_contained()
                self.merge_tasks()
                pending = [t for t in self.tasks() if (want is None or t in want or t.startswith(("D", "M-", "RB-")))
                           and self.state(t) not in ("done", "proposed")]
                for a in self.cfg["agents"]:
                    name = a["name"]
                    if name in threads and threads[name].is_alive():
                        continue
                    if self.paused_until.get(name, 0) > time.time():
                        continue
                    self.busy.pop(name, None)
                    if sum(t.is_alive() for t in threads.values()) >= cap:
                        break
                    tid = self.next_task(a)
                    if tid and (want is None or tid in want or tid.startswith(("D", "M-", "RB-"))):
                        self.busy[name] = tid
                        th = threading.Thread(target=self.work, args=(a, tid), daemon=True)
                        threads[name] = th
                        started.append(th)
                        th.start()
                ended = sum(not t.is_alive() for t in started)
                if every and ended - last_meta >= every and not (meta_th and meta_th.is_alive()):
                    last_meta = ended
                    meta_th = threading.Thread(target=self.meta, args=(phase["name"], True), daemon=True)
                    meta_th.start()
                if not pending and not any(t.is_alive() for t in threads.values()):
                    break
                # after phase 12: a task for a person (role "person": someone
                # playing the apps and filing reports) is never given to an
                # agent; while one is open the run waits for it rather than
                # stopping as stuck. Whoever runs the session closes it with
                # p37 board done when the person is finished.
                person = [t for t in pending if (self.board / t / "role").read_text().strip() == "person"]
                stuck = pending and not person and not any(t.is_alive() for t in threads.values()) \
                    and all(self.next_task(a) is None for a in self.cfg["agents"])
                if stuck:
                    self.log(event="stuck", pending=pending)
                    break
                time.sleep(2)
            for th in threads.values():
                th.join()
            if meta_th:
                meta_th.join()
            if self.cfg.get("meta", True):
                self.meta(phase["name"])
        self.gather()
        self.log(event="finished")

    # ---- for the observatory ---------------------------------------------------------
    def snapshot(self, cache=None):
        """The run as the observatory reads it. With a cache (the live mode), each
        commit's grafts are asked for once, and distances again only when the
        releases or the pins change."""
        cache = cache if cache is not None else {}
        def lines(p):
            p = self.root / p
            out = []
            for l in (open(p) if p.exists() else []):
                try:
                    out.append(json.loads(l))
                except Exception:
                    pass  # a line still being written
            return out
        board = []
        for tid in self.tasks():
            d = self.board / tid
            rd = lambda f: (d / f).read_text().strip() if (d / f).exists() else None
            task = rd("task") or ""
            board.append({"id": tid, "title": task.split("\n")[0], "body": "\n".join(task.split("\n")[1:]),
                          "role": rd("role"), "claimed_by": rd("claim/by"), "proposal": rd("proposal"),
                          "done": rd("done"), "after": (rd("after") or "").split(), "state": self.state(tid),
                          "comments": (rd("comments") or "").split("\n") if rd("comments") else []})
        lanes = []
        for s in sorted((self.root / "streams").glob("*.jsonl")):
            # the transcript: what the agent said, each tool call, and the head of
            # what came back (the streams hold all of it; the page carries a trim)
            calls = []
            by_id = {}
            clip = lambda t, n: t if len(t) <= n else t[:n] + f" … ({len(t) - n} more chars)"
            for line in open(s):
                try:
                    e = json.loads(line)
                except Exception:
                    continue
                if e.get("type") == "assistant":
                    for c in e["message"].get("content", []):
                        if c.get("type") == "text" and c.get("text", "").strip():
                            calls.append({"tool": "say", "arg": clip(c["text"].strip(), 1500)})
                        if c.get("type") == "tool_use":
                            i = c.get("input", {})
                            arg = i.get("command") or i.get("file_path") or i.get("pattern") or ""
                            body = i.get("content") or i.get("new_string") or ""
                            call = {"tool": c["name"], "arg": clip(arg, 400)}
                            if body:
                                call["body"] = clip(body, 600)
                            by_id[c.get("id")] = call
                            calls.append(call)
                if e.get("type") == "user":
                    content = e.get("message", {}).get("content", [])
                    for c in content if isinstance(content, list) else []:
                        if c.get("type") == "tool_result" and c.get("tool_use_id") in by_id:
                            out = c.get("content")
                            if isinstance(out, list):
                                out = "\n".join(x.get("text", "") for x in out if isinstance(x, dict))
                            call = by_id[c["tool_use_id"]]
                            call["out"] = clip((out or "").strip(), 700)
                            if c.get("is_error"):
                                call["err"] = True
                if e.get("type") == "result":
                    calls.append({"tool": "result", "arg": (e.get("result") or "")[-1500:]})
            n, agent, tid = s.stem.split("-", 2)
            lanes.append({"n": int(n), "agent": agent, "task": tid, "calls": calls})
        events = lines("events.jsonl")
        # each party's releases, and the grafts every commit it made holds
        # (read only: p37 deps neither snapshots nor logs), for the merge and
        # propagation views
        parties = {}
        pdir = self.root / "parties"
        for d in sorted(pdir.iterdir()) if pdir.exists() else []:
            if not (d / ".arbor" / "state").exists():
                continue
            rdir = d / ".arbor" / "releases"
            rels = {f.name: f.read_text().strip() for f in sorted(rdir.iterdir())} if rdir.exists() else {}
            seen = []
            for e in events:
                if e.get("party") == d.name:
                    for h in (e.get("before"), e.get("after")):
                        if h and h not in seen:
                            seen.append(h)
            deps = cache.setdefault(("deps", d.name), {})
            ask = [h for h in seen if h not in deps]
            for args in ([], ask):
                if args == [] or ask:
                    out = subprocess.run([str(P36), "-C", str(d), "deps", "--json", *args],
                                         capture_output=True, text=True)
                    try:
                        for c in json.loads(out.stdout):
                            deps[c["commit"]] = {"change": c["change"], "grafts": c["grafts"]}
                            if args == []:
                                head = c["commit"]
                    except Exception:
                        head = None
            parties[d.name] = {"releases": rels, "deps": dict(deps), "head": head}
        # how far each pinned commit is from each release of its package, in
        # terms at the typed level (copies need not agree; distance counts
        # what actually differs)
        pinned = sorted({g["hash"] for p in parties.values() for c in p["deps"].values() for g in c["grafts"]})
        for name, p in parties.items():
            if p["releases"] and pinned:
                key = ("distance", name, tuple(sorted(p["releases"].items())), tuple(pinned))
                if key not in cache:
                    out = subprocess.run([str(P36), "-C", str(pdir / name), "distance", *pinned], capture_output=True, text=True)
                    try:
                        cache[key] = json.loads(out.stdout)
                    except Exception:
                        cache[key] = {}
                p["distance"] = cache[key]
        orch = lines("orchestrator.jsonl")
        return {"finished": any(e.get("event") == "finished" for e in orch), "config": self.cfg, "events": events, "orchestrator": orch,
                "friction": lines("friction.jsonl"), "board": board, "lanes": lanes, "parties": parties,
                "notes": (self.root / "notes.md").read_text() if (self.root / "notes.md").exists() else ""}

    def gather(self):
        run = self.snapshot()
        json.dump(run, open(self.root / "run.json", "w"), indent=1)
        # the observatory, with this run inline: one file that opens from disk
        page = (HERE / "public" / "observatory.html").read_text()
        data = json.dumps(run).replace("</", "<\\/")
        page = page.replace("<script>", f"<script>window.RUN = {data};</script>\n<script>", 1)
        (self.root / "observatory.html").write_text(page)

    def live(self, every=4):
        """Keep run.js current while a run goes on (read only: it can watch a
        run started by another process), and write live.html beside it, which
        loads run.js and loads it again every few seconds. Stops after the run
        finishes."""
        page = (HERE / "public" / "observatory.html").read_text()
        page = page.replace("<script>", "<script>window.LIVE = 'run.js';</script>\n<script>", 1)
        (self.root / "live.html").write_text(page)
        cache = {}
        while True:
            run = self.snapshot(cache)
            tmp = self.root / "run.js.tmp"
            tmp.write_text("window.RUN = " + json.dumps(run).replace("</", "<\\/") + ";\n")
            os.replace(tmp, self.root / "run.js")
            if run["finished"]:
                break
            time.sleep(every)


if __name__ == "__main__":
    cfg = json.load(open(sys.argv[1]))
    r = Run(cfg, sys.argv[2])
    if len(sys.argv) > 3 and sys.argv[3] == "--gather":
        r.gather()
    elif len(sys.argv) > 3 and sys.argv[3] == "--live":
        r.live()
    else:
        r.go()
