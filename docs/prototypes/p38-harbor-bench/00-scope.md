# p38-harbor-bench — scope

**Question.** On an external, objectively scored workload, does a swarm of agents that keeps
its work in arbor do better or worse than the same swarm keeping it in git?

p36–p37 ran swarms on workloads we designed and judged ourselves; the git control group was
deferred on 2026-11-25. p38 copies p37 and adds:

- **A workload**: InfiAgent-DABench (ICML 2024, `~/Projects/InfiAgent/examples/DA-Agent/data`):
  257 data-analysis questions over 52 CSV files, each answered by one closed-form line
  (`@mean_fare[34.65]`), scored exactly or as floats within 1e-6.
- **Shared libraries with dependencies.** Library agents maintain `csv`, `table`, `stats` (and
  `ml` in the full size), empty at the start; one analyst per dataset maintains an analysis
  package holding its data and answers (`answers/qID : Text`). Analysts ask the libraries for
  what they need (`p38 board request`) or contribute it with tests; maintainers design, test,
  merge and release.
- **Two arms** behind one orchestrator (`scripts/bench.py`, which subclasses swarm.py's
  scheduler): arbor (parties, proposals and `p38 merge`, `p38 release`, grafts) and git (bare
  repos, pushed branches and `git merge`, tags, submodules at `deps/NAME`). Only one section of
  the agents' brief and README differs, and the shell allows `git` in the git arm.
- **Harbor**: `p38harbor/run_adapter.py` writes a Harbor task per workload size (an image with p38
  built from source, Claude Code, python, git and the data; `tests/test.sh` runs
  `scripts/score.py` into Harbor's `reward.json`; an oracle for the plumbing), and
  `p38harbor.swarm_agent:SwarmAgent` runs a whole swarm as one trial (`--ak vcs=arbor|git`).

## The language additions (core features only)

- `name.csv` in a checkout is the term `name : Text`, the file's bytes (`src/datafile.re`).
- `#exp`, `#log` (fdlibm ports, bit-identical natively and under js_of_ocaml), `#pow`, `#absF`,
  `#isNaN`, `#showFixed d x`, and native `#split sep t` and `#lines t` (`src/flt.re`,
  `src/builtins.re`). `P38_FUEL` sets the default step budget (the harness uses 200M).
- 131 tests (4 new: fdlibm within an ulp of libm, the built-ins, data terms round-tripping
  through files, a 2 MB table summed in the default fuel). A real 2.2 MB DABench file is read in
  0.3 s.

## The harness

```
python3 runs/make_dabench.py tiny|pilot|full > runs/dabench-SIZE.json
python3 scripts/bench.py runs/dabench-SIZE.json RUN_DIR --vcs arbor|git   # a run (then score + codebase)
python3 scripts/bench.py runs/dabench-SIZE.json RUN_DIR --vcs arbor --live # live.html beside it
python3 scripts/score.py RUN_DIR          # score.json: accuracy, library quality, VCS metrics
python3 scripts/codebase.py RUN_DIR       # codebase.html: every package's final code, linked
python3 scripts/compare.py RUN_A RUN_B    # the two arms side by side (also Harbor job dirs)
python3 p38harbor/run_adapter.py tiny pilot             # Harbor tasks in harbor-tasks/
PYTHONPATH=. harbor run -p harbor-tasks/dabench-p38-pilot -a p38harbor.swarm_agent:SwarmAgent --ak vcs=git
```

Sizes: tiny (4 questions, 1 dataset, csv + stats; 3 agents), pilot (46 questions, 4 datasets,
csv + table + stats; 7 agents), full (257 questions, 52 datasets, + ml; 56 agents).

Tasks per analysis package: `PKG-plan` (read the questions, request library functions), then
`PKG-qA-B` (three questions at a time, after every library's plan), `PKG-final` (move to the
final releases, publish). Per library: `K-LIB-plan` (design from the requests, first release),
`K-LIB-tidy` (no duplicates, every function tested, release). REQ-n and merge tasks appear
during the run. Agents talk only on the board (`board request`, `board msg`, `board inbox`,
`board all`).

## Runs

- **Oracle in Harbor** (tiny, both arms): the image builds (OCaml 5.2, p38 from source) and the
  verifier gives accuracy 1.0, so the plumbing works end to end.
- **Tiny, local** (`runs/tiny-arbor`, `runs/tiny-git`): both arms 4/4 right, about $2 each, 5
  minutes, 10 sessions; no merges happened (the analyst never contributed to a library), so
  version control barely mattered. Friction both arms shared (no way to list every task or a
  package's requests; libraries could not see the datasets) was fixed before the pilot.
- **Pilot, local** (`runs/pilot-arbor`, `runs/pilot-git`, `runs/pilot-compare.md`): see Findings.

## Findings

Pilot, one run per arm (`runs/pilot-compare.md`): 46 questions, 7 agents, about 25 minutes and
$13–15 an arm.

1. **The arms tied: 40 of 46 right in each (0.870; sub-questions 0.918).** The six wrong answers
   are the same six in both arms, mostly with the same wrong values (q133, q137, q516, q521,
   q523, q722: the ML questions, a skewness convention, a binning boundary). They are the
   model's or the libraries' mistakes, not version control's.
2. **Version control was hardly exercised.** No analyst contributed code to a library in either
   arm: every library function came through a request (18 in arbor, 19 in git, all done), and
   each maintainer wrote its own package alone. So there were no proposals, no merge tasks and
   no conflicts; the only cross-package traffic was releases and dependency upgrades (grafts or
   submodules), which both arms handled. The workload as designed lets ownership remove
   concurrency. To compare version control, contributions to shared code have to happen
   (next steps below).
3. **Cost and effort are close.** arbor $14.56, 46 sessions, 1197 turns; git $12.89, 41 sessions,
   1338 turns. One git session left work uncommitted; none lost work that was scored.
4. **The libraries came out alike in size and shape.** arbor: csv 17, table 28, stats 64
   functions; git: 8, 30, 79. Tests pass in all of them. (The "with a test" count credits a
   function with any test that reaches it, which flatters coverage; it should count direct
   tests.)
5. **The harness needed one fix mid-run.** An analyst waiting for its own requests was blocked
   after two attempts (both arms, five tasks). A watcher applied the fix to both boards alike
   (`runs/pilot-interventions.md`); the orchestrator now makes such a task wait for the requests.

**Next, to make version control matter:** analysts add what they need to the libraries
themselves (no request-only path), several analysts per dataset share a package, and a
library maintainer makes a breaking change mid-run (a disruption, as in p36–p37), so merges,
conflicts and propagation happen in both arms; plus the monorepo git arm.

## Limits

- One trial per arm so far; no variance.
- The git arm uses one repository per package with submodules; a monorepo arm, which many teams
  prefer, is not run (open questions). A "better than git" claim needs it.
- The Harbor runs need `ANTHROPIC_API_KEY` in the container; the swarm runs so far are local
  with the same orchestrator.
- Accuracy is for programs in p38's language, not comparable to published Python DABench numbers.
- The pasted-answer check catches a number typed into an answer, not into a helper it calls.
