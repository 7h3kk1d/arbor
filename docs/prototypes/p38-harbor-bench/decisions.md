# p38 — Decisions (ADR-lite)

Append-only. Entries are **agreed** (with the user) or **made alone**.

---

### 2026-12-01 — An external benchmark, run through Harbor, with a git arm — agreed

**Decision.** p38 measures arbor against git on InfiAgent-DABench (ICML 2024: 257 closed-form
data-analysis questions over 52 CSV files), run through Harbor (harbor-framework/harbor).
Several agents answer the questions concurrently while building shared libraries with
dependencies between them; every library function comes with tests; the libraries are theirs
to design (no seeded code). The language is p37's in both arms, extended with what the
questions need, so the arms differ only in version control.

**Why.** p36–p37's findings say what arbor does, not that it does better: their workloads were
ours and success was judged by us. The git control group (the swarm plan's item S7) was deferred
on 2026-11-25. DABench gives objective scoring; a shared-library workload makes version control
matter (concurrent contributions, releases, dependency upgrades).

---

### 2026-12-01 — p38 is a copy of p37 — made alone

**Decision.** The benchmark's language additions and harness live in a new prototype,
`p38-harbor-bench`, copied from p37, rather than in p37.

**Why.** p37's run records (phases 10–14) were made with p37's binary and docs; additions there
would blur what those runs had.

---

### 2026-12-01 — Data files are terms — made alone

**Decision.** A checkout's `name.csv` is the term `name : Text` whose value is the file's bytes.
Its text-level object is the bytes behind a header no source can start with (a NUL byte), so it
is stored, hashed, merged and fetched like any term, parsed without lexing (one text token that
prints back exactly), and written back as `name.csv`.

**Why.** p37 had no IO; data could only be a literal, which cannot hold a newline and would be
lexed and escaped at every level. An IO built-in (`#readFile`) would make a term's value depend on
something outside its hash. A data term keeps evaluation pure and content-addressed, and in the
git arm the same file is simply a tracked file.

---

### 2026-12-01 — exp and log from fdlibm — made alone

**Decision.** `#exp`, `#log` (and `#pow` on them) are pure-OCaml ports of fdlibm's `e_exp.c` and
`e_log.c`, using only IEEE-exact operations and Int64 bit access, kept in Int32's range for
js_of_ocaml's 32-bit ints.

**Why.** p36 kept Float bit-identical on every platform and left exp and log out because libm
and JavaScript's Math disagree in the last bits. The questions need them (skewness, normality
tests, p-values). fdlibm is within an ulp of libm (it is what Java's StrictMath uses), so
results are the same natively and in the browser. `#showFixed` uses printf's rounding, which
can differ from JavaScript on exact ties: noted in its comment.

---

### 2026-12-01 — The git arm: one repo per package, submodules pinned to tags — made alone

**Decision.** In the git arm each package is a bare repository with its maintainer's clone;
contributions are pushed branches merged by the maintainer; releases are tags `vN`;
dependencies are submodules at `deps/NAME` checked out at a tag. p38 is only the compiler and
test runner over the files (each clone gets `p38 init`; `.arbor/`, `~wires` and the README are
gitignored). The board, the orchestrator, the models, the tasks and the briefs are the same in
both arms apart from one section of the brief and of the agents' README, and `Bash(git *)`.

**Why.** It is the closest traditional analogue of arbor's grafts (a package depends on another
package's release, and two versions can coexist), so the comparison is like for like.
**Caveat (the user, mid-implementation):** many teams avoid submodules and keep one repository;
a reviewer could call this arm rigged against git. A monorepo arm should be required in a later
version (open questions).

---

### 2026-12-01 — Communication stays on the board — made alone

**Decision.** Agents talk only through the board: `p38 board request PKG TITLE TEXT` (a task for
a library's maintainer, generalising phase 13's REQ-n), `p38 board msg AGENT TEXT` and
`p38 board inbox` (new messages also open the next prompt), and `p38 board all [PKG]`.

**Why.** It is VCS-neutral, recorded and replayable. Live messaging (CooperBench's Redis) is the
alternative if agents block on each other; the tiny runs did not.

---

### 2026-12-01 — Scoring — made alone

**Decision.** DABench's closed-form scorer (exact text, or floats within 1e-6) over each
analysis package's `answers/qID` terms on the published head (arbor: the maintainer's checkout;
git: `main` of its repo, cloned with submodules). For git, the maintainer's working copy is
scored too (unpushed work). An answer whose file contains an expected *number* (three
characters or more) is pasted and scores zero; categories are exempt, since the code that
chooses one names it (the tiny runs flagged a correct `"normal"`/`"not_normal"` branch).
