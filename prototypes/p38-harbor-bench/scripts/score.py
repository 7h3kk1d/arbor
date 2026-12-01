#!/usr/bin/env python3
"""p38: score a benchmark run. Writes RUN_DIR/score.json and prints a summary.

    scripts/score.py RUN_DIR [--reward FILE]

Accuracy is InfiAgent-DABench's closed-form scoring (eval_closed_form.py:
extract every @name[value], compare to the label exactly or as floats within
1e-6), over each analysis package's answers/qID terms on its published head:

    arbor   the maintainer's checkout (what others clone and graft)
    git     main of the package's bare repo (cloned with its submodules)

For git, the maintainer's own clone as it stands (uncommitted work included)
is scored too, as "worktree": the difference is work never pushed.

An answer whose file contains one of its expected numeric values literally
(three characters or more) counts as pasted, and scores zero. (Categories
such as "normal" are left alone: the code that chooses one names it.)

Library quality, per library on its published head: functions (terms that
are not tests), how many have at least one test, tests, tests passing.
VCS metrics come from orchestrator.jsonl and the board (see metrics()).
"""
import json, os, pathlib, re, shutil, subprocess, sys, tempfile

HERE = pathlib.Path(__file__).resolve().parent.parent
P38 = HERE / "_build/default/bin/p38.exe"


def extract_format(s):
    m = re.findall(r"@(\w+)\[(.*?)\]", s)
    return [a for a, _ in m], [b for _, b in m]


def is_equal(resp, label):
    if resp == label:
        return True
    try:
        return abs(float(resp) - float(label)) < 1e-6
    except Exception:
        return False


def is_number(v):
    try:
        float(v)
        return True
    except Exception:
        return False


def ocaml_unescape(v):
    """Value.show of a Text: "…" with OCaml's String.escaped inside."""
    if not (len(v) >= 2 and v[0] == '"' and v[-1] == '"'):
        return None
    s, out, i = v[1:-1], [], 0
    while i < len(s):
        c = s[i]
        if c == "\\" and i + 1 < len(s):
            n = s[i + 1]
            if n.isdigit() and i + 3 < len(s) + 0 and s[i + 1:i + 4].isdigit():
                out.append(chr(int(s[i + 1:i + 4])))
                i += 4
                continue
            out.append({"n": "\n", "t": "\t", "r": "\r", "b": "\b", "\\": "\\", '"': '"', "'": "'", " ": " "}.get(n, n))
            i += 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def status(d, env=None):
    r = subprocess.run([str(P38), "-C", str(d), "status", "--json"], capture_output=True, text=True,
                       env=dict(os.environ, ARBOR_EVENTS="/dev/null", P38_FUEL="200000000", **(env or {})))
    try:
        return json.loads(r.stdout)
    except Exception:
        return []


def git_published(run, pkg, tmp):
    """main of the package's bare repo, with its submodules, as a p38 checkout"""
    bare = run / "git" / f"{pkg}.git"  # mono: pkg is "mono"
    d = pathlib.Path(tmp) / pkg
    # the verifier may run as another user than the agents (Harbor: root), so
    # git must not refuse their repositories as "dubious ownership"
    # git honours safe.directory only from a global or system config
    glob = pathlib.Path(tmp) / "gitconfig"
    glob.write_text("[safe]\n\tdirectory = *\n[protocol \"file\"]\n\tallow = always\n")
    env = dict(os.environ, GIT_CONFIG_GLOBAL=str(glob))
    subprocess.run(["git", "clone", "-q", "--recurse-submodules", str(bare), str(d)], env=env, capture_output=True)
    subprocess.run([str(P38), "-C", str(d), "init", pkg], capture_output=True, env=dict(os.environ, ARBOR_EVENTS="/dev/null"))
    return d


def score_answers(terms, labels, qids):
    by_path = {t["path"]: t for t in terms}
    rows = []
    for q in qids:
        lab = {a: b for a, b in labels[q]["common_answers"]}
        t = by_path.get(f"answers/q{q}")
        resp = ocaml_unescape(t["value"]) if t and t.get("value") else None
        # a number typed into the answer (a category such as "normal" is
        # naturally in the code that chooses it, so only numbers count)
        pasted = bool(t) and any(len(v) >= 3 and is_number(v) and v in (t.get("text") or "") for v in lab.values())
        names, vals = extract_format(resp or "")
        got = dict(zip(names, vals))
        sub = {a: (not pasted) and is_equal(got.get(a), b) for a, b in lab.items()}
        rows.append({"id": q, "present": t is not None, "value": resp, "pasted": pasted,
                     "correct": all(sub.values()), "sub": sub, "status": t and t.get("status")})
    return rows


def library_quality(terms):
    own = [t for t in terms if not t["path"].startswith(("deps/", "data/"))]
    tests = [t for t in own if t.get("test")]
    funcs = [t for t in own if not t.get("test") and t.get("type") not in ("Test", "[Test]")]
    return {"functions": len(funcs), "functions_tested": sum(1 for t in funcs if t.get("tested_by")),
            "tests": len(tests), "tests_passing": sum(1 for t in tests if str(t.get("test", "")).startswith("pass")),
            "incomplete": sum(1 for t in own if not t.get("complete"))}


def refused_pushes(run):
    """pushes refused because the shared head had moved (arbor: p38 push;
    git: a rejected push), from the sessions' tool results"""
    n = 0
    for f in (run / "streams").glob("*.jsonl") if (run / "streams").exists() else []:
        for l in open(f, errors="replace"):
            if '"tool_result"' in l and ("has moved on (its head" in l or "[rejected]" in l):
                n += l.count("has moved on (its head") + l.count("[rejected]")
    return n


def metrics(run):
    """VCS and process metrics from the orchestrator's log and the board."""
    ev = []
    for l in open(run / "orchestrator.jsonl") if (run / "orchestrator.jsonl").exists() else []:
        try:
            ev.append(json.loads(l))
        except Exception:
            pass
    ends = [e for e in ev if e.get("event") == "end"]
    start = min((e["t"] for e in ev), default=0)
    stop = max((e["t"] for e in ev), default=0)
    board = run / "board"
    def tasks(prefix):
        return [p for p in board.iterdir() if p.is_dir() and p.name.startswith(prefix) and (p / "task").exists()] if board.exists() else []
    reqs = tasks("REQ-")
    friction = sum(1 for _ in open(run / "friction.jsonl")) if (run / "friction.jsonl").exists() else 0
    return {
        "cost_usd": round(sum(e.get("cost") or 0 for e in ends), 2),
        "sessions": len(ends),
        "turns": sum(e.get("turns") or 0 for e in ends),
        "wall_minutes": round((stop - start) / 60, 1),
        "merge_tasks": len(tasks("M-")),
        "merge_cost_usd": round(sum(e.get("cost") or 0 for e in ends if str(e.get("task", "")).startswith("M-")), 2),
        "proposals_merged": sum(1 for e in ev if e.get("event") == "merged"),
        "proposals_blocked": sum(1 for e in ev if e.get("event") == "blocked"),
        "requests": len(reqs), "requests_done": sum(1 for p in reqs if (p / "done").exists()),
        # v2: contributions to packages the contributor does not steward, and
        # what the disruption cost (rebase tasks), and waits
        "contributions": len(tasks("C-")),
        "contributions_merged": sum(1 for e in ev if e.get("event") == "merged" and str(e.get("task", "")).startswith("C-")),
        "contributions_no_change": sum(1 for p in tasks("C-") if (p / "done").exists() and "merged into" not in (p / "done").read_text()
                                       and not (p / "proposal").exists()),
        "rebase_tasks": len(tasks("RB-")),
        "pushes_refused": refused_pushes(run),
        "done_but_unpushed": sum(1 for e in ev if e.get("event") == "not-pushed"),
        "waits": sum(1 for e in ev if e.get("event") == "waiting"),
        "messages": sum(len([l for l in f.read_text().split("\n") if l.strip()])
                        for f in (board / "_inbox").glob("*") if not f.name.endswith(".read")) if (board / "_inbox").exists() else 0,
        "sessions_leaving_uncommitted_work": sum(1 for e in ev if e.get("event") == "uncommitted"),
        "timeouts": sum(1 for e in ev if e.get("event") == "timeout"),
        "friction_reports": friction,
    }


def main():
    run = pathlib.Path(sys.argv[1]).resolve()
    cfg = json.load(open(run / "config.json"))
    vcs = cfg.get("vcs", "arbor")
    labels = {}
    for l in open(cfg["labels"]):
        x = json.loads(l)
        labels[x["id"]] = x
    out = {"vcs": vcs, "packages": {}, "libraries": {}}
    allrows, worktree_rows = [], []
    with tempfile.TemporaryDirectory() as tmp:
        # mono: one repository, every package a directory of it
        mono = status(git_published(run, "mono", tmp)) if vcs == "mono" else None
        libs = [p["name"] for p in cfg["packages"] if not p.get("questions")]
        def mono_part(name):
            if name in libs:
                return [t for t in mono if t["path"].split("/")[0] == name]
            return [t for t in mono if t["path"].split("/")[0] not in libs]
        for pkg in cfg["packages"]:
            name = pkg["name"]
            if vcs == "mono":
                terms = mono_part(name)
            else:
                pub = run / "parties" / name if vcs == "arbor" else git_published(run, name, tmp)
                terms = status(pub)
            if pkg.get("questions"):
                rows = score_answers(terms, labels, pkg["questions"])
                allrows += rows
                entry = {"published": rows}
                if vcs in ("git", "mono"):
                    wrows = score_answers(status(run / "parties" / name), labels, pkg["questions"])
                    worktree_rows += wrows
                    entry["worktree_correct"] = sum(r["correct"] for r in wrows)
                out["packages"][name] = entry
            else:
                out["libraries"][name] = library_quality(terms)
    n = len(allrows) or 1
    subs = [v for r in allrows for v in r["sub"].values()]
    lib = out["libraries"].values()
    out["summary"] = {
        "questions": len(allrows),
        "accuracy": round(sum(r["correct"] for r in allrows) / n, 4),
        "subquestion_accuracy": round(sum(subs) / (len(subs) or 1), 4),
        "answered": sum(r["present"] for r in allrows),
        "pasted": sum(r["pasted"] for r in allrows),
        "library_functions": sum(x["functions"] for x in lib),
        "library_functions_tested": sum(x["functions_tested"] for x in lib),
        "library_tests_passing": sum(x["tests_passing"] for x in lib),
        **({"worktree_accuracy": round(sum(r["correct"] for r in worktree_rows) / n, 4)} if vcs in ("git", "mono") else {}),
        **metrics(run),
    }
    json.dump(out, open(run / "score.json", "w"), indent=1)
    print(json.dumps(out["summary"], indent=1))
    if "--reward" in sys.argv:
        f = pathlib.Path(sys.argv[sys.argv.index("--reward") + 1])
        f.parent.mkdir(parents=True, exist_ok=True)
        s = out["summary"]
        json.dump({k: v for k, v in s.items() if isinstance(v, (int, float))}, open(f, "w"))


if __name__ == "__main__":
    main()
