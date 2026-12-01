#!/usr/bin/env python3
"""p38: the oracle for Harbor (validates the plumbing, not the swarm).

    oracle.py CONFIG RUN_DIR VCS

Sets the run up as bench.py would, then writes each answer as a term that
builds the expected line from character codes (so it is not pasted) and
reads its data, publishes it the arm's way, and leaves the scorer to it.
"""
import json, pathlib, subprocess, sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "scripts"))
import bench  # noqa: E402

cfg = json.load(open(sys.argv[1]))
run, vcs = pathlib.Path(sys.argv[2]), sys.argv[3]
b = bench.Bench(cfg, run, vcs)
b.setup()
labels = {}
for l in open(cfg["labels"]):
    x = json.loads(l)
    labels[x["id"]] = x
for pkg in cfg["packages"]:
    if not pkg.get("questions"):
        continue
    d = run / "parties" / pkg["name"]
    (d / "answers").mkdir(exist_ok=True)
    data = "data/" + next(iter(pkg["data_names"].values()))
    for q in pkg["questions"]:
        line = " ".join(f"@{a}[{v}]" for a, v in labels[q]["common_answers"])
        codes = " ++ ".join(f"#fromCode {ord(c)}" for c in line)
        (d / "answers" / f"q{q}.p38").write_text(f"let d = #length {data} in {codes}")
    if vcs == "arbor":
        b.p38(d, "describe", "oracle answers")
    else:
        b.sh(d, "git", "add", "-A", check=True)
        b.sh(d, "git", "commit", "-q", "-m", "oracle answers", check=True)
        b.sh(d, "git", "push", "-q", "origin", "main", check=True)
# an orchestrator log, so the scorer's metrics have something to read
(run / "orchestrator.jsonl").touch()
