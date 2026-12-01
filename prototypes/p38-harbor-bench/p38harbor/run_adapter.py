#!/usr/bin/env python3
"""p38: InfiAgent-DABench as Harbor tasks, one task per workload size.

    python3 p38harbor/run_adapter.py [tiny|pilot|full ...] --out harbor-tasks

Each task is a whole swarm run: the environment is an image with p38 built
from this prototype, Claude Code, python and git, the workload's CSV files and
DABench's labels; the agent is p38harbor.swarm_agent:SwarmAgent (which runs
scripts/bench.py); the verifier is scripts/score.py, which writes Harbor's
reward.json (accuracy, sub-question accuracy, library and VCS metrics).
The oracle (solution/solve.sh) writes the expected answers as computed terms,
to check the plumbing.
"""
import json, os, pathlib, shutil, subprocess, sys

HERE = pathlib.Path(__file__).resolve().parent.parent          # the prototype
DOCS = HERE.parent.parent / "docs/prototypes/p38-harbor-bench"
DABENCH = pathlib.Path(os.environ.get("DABENCH", os.path.expanduser("~/Projects/InfiAgent/examples/DA-Agent/data")))
IN = "/opt/dabench"  # where the data is inside the image

DOCKERFILE = r"""FROM ocaml/opam:debian-12-ocaml-5.2 AS build
RUN opam install -y dune reason digestif
COPY --chown=opam arbor /home/opam/arbor
WORKDIR /home/opam/arbor/prototypes/p38-harbor-bench
RUN eval $(opam env) && dune build ./bin/p38.exe

FROM debian:12-slim
RUN apt-get update && apt-get install -y --no-install-recommends git python3 ca-certificates curl nodejs npm \
 && rm -rf /var/lib/apt/lists/* && npm install -g @anthropic-ai/claude-code
RUN useradd -m bench
COPY arbor /opt/arbor
COPY --from=build /home/opam/arbor/prototypes/p38-harbor-bench/_build/default/bin/p38.exe /opt/arbor/prototypes/p38-harbor-bench/_build/default/bin/p38.exe
COPY dabench /opt/dabench
COPY config.json /opt/bench/config.json
RUN chown -R bench /opt/arbor /opt/bench && mkdir -p /logs && chmod 777 /logs
WORKDIR /opt/arbor/prototypes/p38-harbor-bench
"""

TEST_SH = """#!/bin/bash
mkdir -p /logs/verifier
cd /opt/arbor/prototypes/p38-harbor-bench
# the agents' repositories belong to user bench; the verifier may be root
git config --global --add safe.directory '*'
if [ ! -f /logs/agent/run/config.json ]; then echo '{"accuracy": 0}' > /logs/verifier/reward.json; exit 0; fi
python3 scripts/score.py /logs/agent/run --reward /logs/verifier/reward.json
cp /logs/agent/run/score.json /logs/verifier/score.json 2>/dev/null || true
"""

SOLVE_SH = """#!/bin/bash
# the oracle: expected answers as computed terms, in the arm given by ORACLE_VCS (default arbor)
cd /opt/arbor/prototypes/p38-harbor-bench
mkdir -p /logs/agent && chown -R bench /logs/agent
su bench -c "python3 p38harbor/oracle.py /opt/bench/config.json /logs/agent/run ${ORACLE_VCS:-arbor}"
"""

TASK_TOML = """version = "1.0"

[metadata]
author_name = "InfiAgent-DABench (ICML 2024); p38 harness"
category = "data-analysis"
tags = ["dabench", "multi-agent", "version-control", "p38"]

[agent]
timeout_sec = {agent_timeout}

[verifier]
timeout_sec = 1800.0

[environment]
build_timeout_sec = 3600.0
cpus = {cpus}
memory = "{memory}"
storage = "20G"
allow_internet = true
"""


def make(size, out):
    cfg = json.loads(subprocess.run([sys.executable, str(HERE / "runs/make_dabench.py"), size],
                                    capture_output=True, text=True, check=True).stdout)
    files = sorted({f for p in cfg["packages"] for f in p.get("data", [])})
    t = out / f"dabench-p38-{size}"
    if t.exists():
        shutil.rmtree(t)
    env = t / "environment"
    # the prototype's source (no build, no runs), as the repo lays it out
    src = env / "arbor/prototypes/p38-harbor-bench"
    src.mkdir(parents=True)
    for part in ["dune-project", "src", "bin", "scripts", "p38harbor", "runs/make_dabench.py", "public/observatory.html"]:
        a, b = HERE / part, src / part
        b.parent.mkdir(parents=True, exist_ok=True)
        (shutil.copytree(a, b, ignore=shutil.ignore_patterns("__pycache__")) if a.is_dir() else shutil.copy(a, b))
    (env / "arbor/docs/prototypes/p38-harbor-bench").mkdir(parents=True)
    shutil.copy(DOCS / "agent-reference.md", env / "arbor/docs/prototypes/p38-harbor-bench/agent-reference.md")
    (env / "dabench/da-dev-tables").mkdir(parents=True)
    for f in files:
        shutil.copy(DABENCH / "da-dev-tables" / f, env / "dabench/da-dev-tables" / f)
    for f in ["da-dev-questions.jsonl", "da-dev-labels.jsonl"]:
        shutil.copy(DABENCH / f, env / "dabench" / f)
    cfg.update(data_dir=f"{IN}/da-dev-tables", labels=f"{IN}/da-dev-labels.jsonl", questions_file=f"{IN}/da-dev-questions.jsonl")
    (env / "config.json").write_text(json.dumps(cfg, indent=1))
    (env / "Dockerfile").write_text(DOCKERFILE)
    agents = len(cfg["agents"])
    (t / "task.toml").write_text(TASK_TOML.format(agent_timeout=float(cfg["minutes"] * 60 + 1800),
                                                  cpus=max(2, min(8, agents)), memory=f"{max(4, 2 * agents)}G"))
    qn = sum(len(p.get("questions", [])) for p in cfg["packages"])
    (t / "instruction.md").write_text(
        f"# InfiAgent-DABench by a swarm ({size})\n\n"
        f"{len(cfg['agents'])} agents answer {qn} DABench questions over {len(files)} CSV files, writing programs in "
        f"p38's language and sharing libraries ({', '.join(p['name'] for p in cfg['packages'] if not p.get('questions'))}). "
        f"Their tasks are on the run's board (see /opt/bench/config.json); this instruction is for the record: the agent "
        f"(p38harbor.swarm_agent:SwarmAgent) runs the swarm, in arbor or in git (--ak vcs=…).\n")
    (t / "tests").mkdir()
    (t / "tests/test.sh").write_text(TEST_SH)
    (t / "solution").mkdir()
    (t / "solution/solve.sh").write_text(SOLVE_SH)
    for f in [t / "tests/test.sh", t / "solution/solve.sh"]:
        f.chmod(0o755)
    print(f"wrote {t} ({len(cfg['agents'])} agents, {qn} questions, {len(files)} files)")


if __name__ == "__main__":
    args = sys.argv[1:]
    out = pathlib.Path(args[args.index("--out") + 1]) if "--out" in args else HERE / "harbor-tasks"
    sizes = [a for a in args if a in ("tiny", "pilot", "full")] or ["tiny", "pilot"]
    out.mkdir(parents=True, exist_ok=True)
    for s in sizes:
        make(s, out)
