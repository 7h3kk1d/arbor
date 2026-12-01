#!/usr/bin/env python3
"""p38: arbor against git, side by side.

    scripts/compare.py A B [--md FILE]

A and B are run directories (with score.json), or Harbor job directories
(each trial's run is in <trial>/agent/run). With several trials per arm, each
metric is shown as mean (min–max).
"""
import json, pathlib, statistics, sys

ROWS = [
    ("accuracy", "accuracy (questions all right)"),
    ("subquestion_accuracy", "sub-question accuracy"),
    ("worktree_accuracy", "accuracy incl. unpushed work (git)"),
    ("answered", "answers present"),
    ("pasted", "answers pasted"),
    ("library_functions", "library functions"),
    ("library_functions_tested", "…with a test"),
    ("library_tests_passing", "library tests passing"),
    ("requests", "requests filed"),
    ("requests_done", "requests done"),
    ("messages", "messages"),
    ("contributions", "contributions filed (C-)"),
    ("contributions_merged", "…merged"),
    ("contributions_no_change", "…closed as already there"),
    ("rebase_tasks", "rebase tasks (after the breaking change)"),
    ("pushes_refused", "pushes refused (someone published first)"),
    ("done_but_unpushed", "tasks marked done but not published"),
    ("waits", "tasks set waiting"),
    ("merge_tasks", "merge tasks"),
    ("proposals_merged", "proposals merged"),
    ("proposals_blocked", "tasks blocked"),
    ("sessions_leaving_uncommitted_work", "sessions leaving uncommitted work (git)"),
    ("friction_reports", "friction reports"),
    ("sessions", "sessions"),
    ("turns", "turns"),
    ("cost_usd", "cost ($)"),
    ("merge_cost_usd", "…of it merging ($)"),
    ("wall_minutes", "wall time (min)"),
]


def runs(p):
    p = pathlib.Path(p)
    if (p / "score.json").exists():
        return [p]
    return sorted(x.parent for x in p.glob("**/agent/run/score.json")) or sorted(x.parent for x in p.glob("**/score.json"))


def cell(vals):
    vals = [v for v in vals if v is not None]
    if not vals:
        return "–"
    fmt = (lambda v: f"{v:.3f}") if any(isinstance(v, float) and v < 1.5 for v in vals) else (lambda v: f"{v:g}")
    if len(vals) == 1:
        return fmt(vals[0])
    return f"{fmt(statistics.mean(vals))} ({fmt(min(vals))}–{fmt(max(vals))})"


def main():
    a, b = sys.argv[1], sys.argv[2]
    ra, rb = runs(a), runs(b)
    sa = [json.load(open(r / "score.json")) for r in ra]
    sb = [json.load(open(r / "score.json")) for r in rb]
    na = sa[0]["vcs"] if sa else "A"
    nb = sb[0]["vcs"] if sb else "B"
    lines = [f"| metric | {na} ({len(sa)} run{'s' * (len(sa) != 1)}) | {nb} ({len(sb)} run{'s' * (len(sb) != 1)}) |", "|---|---|---|"]
    for key, label in ROWS:
        va = [s["summary"].get(key) for s in sa]
        vb = [s["summary"].get(key) for s in sb]
        if all(v is None for v in va + vb):
            continue
        lines.append(f"| {label} | {cell(va)} | {cell(vb)} |")
    lines.append("")
    for name, rs in ((na, ra), (nb, rb)):
        for r in rs:
            lines.append(f"- {name}: {r / 'story.html'} · {r / 'codebase.html'} · {r / 'observatory.html'}")
    out = "\n".join(lines)
    print(out)
    if "--md" in sys.argv:
        pathlib.Path(sys.argv[sys.argv.index("--md") + 1]).write_text(out + "\n")


if __name__ == "__main__":
    main()
