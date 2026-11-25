# p32 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Prototype-scoped; substrate-level commitments
migrate to `docs/design/`.

The user asked (2026-11-25) for p32–p36 to be built without stopping except for design
guidance, and for a record of major decisions made without them. Entries say which:
**agreed** (the user chose or accepted it) or **made alone** (decided while building; open to
reversal).

---

### 2026-11-25 — Tests come first, as their own prototype — agreed

**Decision.** p32 is tests, before recursive data (p33), apps (p34), agent checkouts (p35) and
the swarm (p36).

**Why.** User: "tests as a first class concept with ui/system support for test reports should
come early." p31's structural variants were enough to start, so nothing blocks it.

---

### 2026-11-25 — A test is any closed term of type `Test` or `[Test]` — agreed

**Decision.** Discovery is by type, anywhere in the tree; `test/` is a convention only.

**Why.** Recommended, user agreed. A test is then identified by what it is, not where it sits,
which fits content addressing (a moved test is the same test).

**Consequence.** A test that fails to parse or link has no type and drops out of the test tree;
the release gate catches it through completeness (finding 7).

---

### 2026-11-25 — `expect` is built-in syntax — agreed

**Decision.** `expect a == b` and `expect e` (a Bool) are one keyword form, `Named.Expect` /
`Linked.Expect`, typed `Test`. Its body is checked as a Bool, so `expect a == b` is p31's `==`
with all its rules; the compiler recognises the `==` and keeps both sides.

**Why.** Recommended, user agreed. A helper `expectEq` cannot be written in the language: `==`
is marked at a type variable (p31), so a polymorphic helper would have to take the comparison
as an argument, and could not report actual and expected.

---

### 2026-11-25 — Property tests wait for p33; running a test against another commit is a stretch — agreed

---

### 2026-11-25 — `Test` is a base type; a check is a value — made alone

**Decision.** `Ty.Test` is a new base type (written `Test`). A check evaluates to
`Value.Check{code, site, ok, actual, expected, why}`. A list of checks is a test; there are no
named groups.

**Why.** p31 has no recursive types, so a richer `Test` (groups, nesting) could not be declared
in the language yet. A base type keeps the language change to one form. The check carries the
values (not their printed form) so a report can show them at any level of detail later.

**Revisit** in p33: with recursive variants, `Test` could become an ordinary declared type in a
library, with groups.

---

### 2026-11-25 — Test results are a level (`L_test`), holding only tests — made alone

**Decision.** `Translate.at(L_test)` maps each test to a `Store.Result` object and drops other
terms (directories stay). It is computed from `typed`, memoised per typed hash under
`test/<fuel>`, and placed after `value` in the level list (`derived_from` says `value`, since
that is what it reports on).

**Why.** The proposal said "a result is a level". The alternative was an aspect keyed by hash
(like `Health`'s cache). A level gets history, diffs, the timeline's rows and the level picker
for free, and the results are content-addressed objects any view can reference. The cost: a
level that is not defined for every term (non-tests are absent), the first such level.

---

### 2026-11-25 — Outcomes: pass, fail, indeterminate, broken; broken wins — made alone

**Decision.** *Broken* when the test has a type error (any mark), ran out of fuel, or made no
checks; then *fail* if any check failed; then *indeterminate* if any check (or the whole value)
could not be decided; otherwise *pass*. A broken test keeps its checks.

**Why.** A marked test still runs (p31), and its checks may even hold, but its meaning is not
the one written, so it must not count as passing. "No checks" is broken rather than a vacuous
pass so an empty list cannot open the gate. Fail beats indeterminate because a definite
failure is the more useful thing to show.

---

### 2026-11-25 — Checks are numbered on the syntax tree and quoted from the CST — made alone

**Decision.** `Named.of_stree` first numbers every `expect` node of the syntax tree in preorder
(an atom inserted into the node), then desugars. A report finds the k-th `expect` node of the
term's CST and prints it as written.

**Why.** Labels as stored strings would put variable names into hashed terms and break
α-sharing. Numbering on the named term failed on list cases, whose arms desugaring reorders.
The syntax tree's preorder is the CST's.

---

### 2026-11-25 — Reuse is typed-hash equality against the commit before — made alone

**Decision.** A test is *reused* at a commit when its typed hash equals the one at the commit's
first parent, *rerun* when it differs, *new* when absent.

**Why.** Exact and free (finding 1). Comparing result hashes instead would call a rerun that
happened to give the same result "reused".

---

### 2026-11-25 — The command line gates on tests — made alone

**Decision.** `p32 status` exits 0 only when every term is complete and every test passes;
`p32 test` exits 0 when every test passes. An empty test set passes the gate
(`Testing.gate(~need_one=false)`).

**Why.** This is the release gate the swarm plan uses. Requiring at least one test would fail
every tree without tests, including the p31 workflows.

---

### 2026-11-25 — Clicking a test shows its report without opening its term — made alone

**Decision.** A new action `Pick_test` sets the focused name without opening a tab; the report
has an "open ↗" to open the term.

**Why.** Found driving the UI: `Focus` opened the test's term in the same tab group, which hid
the tests view and so the report. (p28 finding 7, again: what you open from a view should not
cover the view.)

---

### 2026-11-25 — Smaller ones — made alone

- Files are `*.p32`; the library is `p32_substrate`; window kinds `p32/term|view|diff`.
- The demo gains a commit ("tests: the home page includes the slug"), so the demo test counts
  fifteen changes; the app's `test/tags` uses `option/withDefault`, so kit 2.0.0's upgrade
  advice now lists two renames the app uses.
- The tests view is a tab in each party's column, before the timeline.
- A history dot shows the test's outcome at each commit *up to the one the view looks at*.
