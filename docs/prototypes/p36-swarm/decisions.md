# p36 — Decisions (ADR-lite)

Append-only. Entries are **agreed** or **made alone**, as in p32–p35.

---

### 2026-11-25 — The orchestrator is a script; the meta-analyzer observes only — agreed (the plan)

---

### 2026-11-25 — The board is a directory; a claim is a mkdir — made alone

**Decision.** One directory per task, one file per part; claiming creates `claim/` (atomic, so
exclusive). Not JSON.

**Why.** Every write is a whole file, so concurrent workers never corrupt it, and both the OCaml
command line and the Python orchestrator read it without a parser.

---

### 2026-11-25 — One worker invocation per task — made alone

**Decision.** The orchestrator starts a fresh `claude -p` for each task (the agent's checkout
persists between tasks; its conversation does not). An attempt that ends with its task only
claimed reopens it once, passing the last attempt's final message to the next.

**Why.** Bounded cost and a clean transcript per task; retries cover a worker that stops early
(the first tiny run's D1). A long-lived worker per agent is the alternative, worth trying when
tasks build on each other's context.

---

### 2026-11-25 — Releases are tags in the releasing party's checkout — made alone

**Decision.** `p36 release NAME` writes `.arbor/releases/NAME`; `p36 graft PATH SRC@NAME` reads
it. No registry party per package.

**Why.** The smallest thing that lets a consumer pin a version; the registry-as-a-tree of p29
is still there for a later run.

---

### 2026-11-25 — The observatory is a standalone page with the run inline — made alone

**Decision.** `public/observatory.html`, plain HTML and SVG; `swarm.py --gather` writes a copy
into each run directory with the run's data inline.

**Why.** Faster to build than Bonsai views, and a run's record is then one file that opens from
disk. (Serving the repository to a browser from this session was refused by its safety
classifier; inlining avoids the need.) Embedding it in the workbench is a later step.

---

### 2026-11-25 — Fixes the runs asked for — made alone

`p36 rm`; a usage message listing every command; `status` on a sealed dependency lists what it
offers (with types named by path); a one-letter open name is hinted as a type variable; `rename`
accepts a destination path in the same directory; events carry the exit code; the agent
reference lists reserved words and that `==` does not work on `Node`.

---

### 2026-11-25 — The plan's phased runs are not started here — made alone

**Decision.** Two tiny runs (about $0.25 each) were made to build and check the harness; the
first real phase (`runs/phase1.json`: four agents, eight tasks) is left for the user to start.

**Why.** It spends a real share of the Max allowance, which the user shares with their own work.
