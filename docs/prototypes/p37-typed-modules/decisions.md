# p37 — Decisions (ADR-lite)

Append-only. Entries are **agreed** or **made alone**, as in p32–p36.

---

### 2026-11-25 — Scope: parametric types and functors; comparators explicit — agreed

**Decision.** p37 adds abstract type constructors in sigs, and functors. Generic code keeps
taking comparison functions (or a module holding one) as arguments: no type classes, no
equality types.

**Why.** Phase 9's standard library needed `type map v` behind a seal and a way to build one map
per key type; nothing else was blocking.

---

### 2026-11-25 — Abstract types stay hash paths — agreed

**Decision.** An abstract type is a path through the hash of the term that holds the module
(`#h.t`), as in p31. A functor's result gets its identity the same way: from the hash of the
term that applies it.

**Why.** It needs no new mechanism, and content addressing already gives the useful sharing:
identical applications are one term. Generative functors (a fresh type per application, even
for equal text) would need minting, which p36's harness does not have.

---

### 2026-11-25 — Type functions and applications, β on construction — made alone

**Decision.** A parametric manifest is `Fun(n, body)`, de Bruijn. An applied constructor is
`Ap(head, args)`, built through `Ty.ap`, which reduces a `Fun` of matching arity at once. An
abstract constructor (`Ap` of a path or of a rank variable) is invariant in its arguments.

**Why.** Reducing at construction means every other part of the checker meets either an
abstract `Ap` or the type a manifest stands for, never a redex. Variance would need
annotations in sigs; invariance is sound and was enough for maps and sets.

---

### 2026-11-25 — A functor's parameter is decided from its annotation as written — made alone

**Decision.** `\O: S. e` binds a module (a term variable plus an open) exactly when `S` is a
written `sig { … }` or an alias of one. The pipeline (linking) and the checker decide it the
same way, so they agree on de Bruijn indices.

**Why.** Linking has to know whether `O.t` is a path through a parameter before any type is
checked. Inference over whether a parameter is a module is out of scope.

---

### 2026-11-25 — Applying a functor substitutes per component, not per head — made alone

**Decision.** `F M` replaces each `HOpen(0).l` in `F`'s result with what `M`'s strengthened sig
says `l` is, not with a path through a head chosen for `M`.

**Why.** One rule covers a module named by hash, an opened module, a functor's own parameter
(a functor applying another to its parameter) and a transparent component. A component that has
no name outside is marked, the same avoidance `open` already does.

---

### 2026-11-25 — `Opaque(0)` keeps its hash tag — made alone

**Decision.** An opaque type with no parameters hashes as before p37; `Opaque(n)` for n > 0,
`Ap`, `Fun` and `Pi` get new tags.

**Why.** Records and seeds from p36's runs keep their hashes.

---

### 2026-11-25 — Revised: a bare named type also binds a module — made alone

**Decision.** Replaces "decided from its annotation as written" above. A lambda binds a module
when its *linked* annotation is a sig or a bare named type (`Data(#h or free, [])`,
`Ty.module_binder`). Pipeline and checker apply this one predicate to the same linked
annotation. When the name turns out not to be a sig (`\c: Color.`), the checker gives the
body an empty open, and the lambda checks as before.

**Why.** A helper in `collections/map/` reaches `collections/Map` as an open name, which is
wired only after linking. The linker cannot know then that `Map` is a sig, so deciding by "is
it an alias of a sig" made `\M: Map.` an ordinary variable there. Recording the decision in
the linked term instead would touch about 80 match sites. The cost of the predicate: a term's
hash changes only where a lambda annotated with a named type sits inside an `open` and
refers to it.

---

### 2026-11-25 — A strengthened constructor keeps its arity — made alone (a bug)

**Decision.** Strengthening a module named `#h` turns its opaque `type map v` into
`type map a = #h.map a` (a `Fun` around the applied path), not the bare path `#h.map`.

**Why.** Sig matching counts a witness's parameters, and a bare path has none, so `IntMap`
failed to match a `Map` sig declaring `type map v`. Found by trying phase 9's workload shape
before a run.

---

### 2026-11-25 — During phase 10: three fixes — made alone (mid-run, as bugs)

The binary was built in a separate directory and moved in with an atomic rename, as in phase 9.

- **Module members merge by name.** A struct's or sig's members, and a record's fields, are
  unordered. Two proposals adding different members anywhere is now a union: ours in ours'
  order, then theirs'. A member one side removed and the other left alone is dropped. Two
  different members under one name, or a removed member the other side changed, is a
  conflict. The positional sequence merge also appended a second member with the same name,
  which was a bug. COL01 (`remove`, inserted mid-struct) against COL02 (`min`/`max`)
  conflicted, and then crashed.
- **The crash.** A conflicted `Map` alias is not a sig, so `\M: Map.` took the not-a-sig path.
  Its written `M.key` annotations still mentioned the parameter, and lowering the open index
  made `HOpen(-1)`. Such mentions now become unknown, and `whnf` treats a negative open as
  unknown.
- **`map_metas` and `strip_inferred` skipped `Ap`/`Fun`/`Pi`.** A let-bound `map ?0` was never
  resolved to `map Text`, so it was generalized, and `let ki = map/toList IntMap m in …`
  failed.
- **Docs:** `let M = MakeMap K in …` names M's values but not its types. The reference now
  says `open MakeMap K as M in …`, which works inside a functor too.

---

### 2026-11-25 — A name may hold a term and a directory — agreed

**Decision.** A namespace entry's identity is its name and its kind: term, or slot (a child
or graft). `json/parse` can be a term while `json/parse/number` sits in a directory `parse/`.
Entries are sorted by name, a term first, so a namespace that does not use this hashes as
before. Lookups say which they mean:

- a path's intermediate steps take the slot;
- a path's last step takes the term if there is one, else the slot.

The merge works per (name, kind), so the two never meet. Draft items and checkout reading
are keyed the same way. On disk, `parse.p37` and `parse/` already sit side by side.

**Why.** In phase 10, four contributors wrote that layout independently, and the merge
dropped the directory, with only a note. A conflict would have been cheaper to build, but
workers would keep hitting it. Unison lets a name be a term and a namespace too.

---

### 2026-11-25 — A text merge that does not check is a conflict — made alone (proposed to the user)

**Decision.** `merge` and `pick` (rebase) record every term merged from both sides' text. For
each one, they compare the merged term's type errors in the merged tree with each side's term
in its own tree. If the merged term has errors that neither side had, they merge again with
text merging off at that path. The term is then an ordinary conflict, with both sides, and a
note saying the text merged but did not check, naming the error. A text merge that checks
stays clean.

**Why.** Phase 10: COL01's `remove`, written against the AVL tree, merged by name beside the
red-black tree as a "clean" merge. Treemerge is textual by design. The check costs one
type-check of the merged tree, which the merge's own report does anyway.

---

### 2026-11-25 — Constructors and case arms merge by name — made alone (proposed to the user)

**Decision.** A declaration's constructors are keyed by name, and so are a `case`'s arms, by
the constructor or pattern each matches. They merge as struct and sig members do: additions
from both sides are a union, ours first. Two different changes to one constructor or arm are
still a conflict. A `case`'s new arms go before a trailing `_` arm, so the catch-all shadows
none of them.

This reverses a p33 behaviour, where both sides adding a constructor made the declaration a
conflict. p33's own principle was that a new constructor is marks, not a conflict, and the
merged declaration now marks every `case` that misses a constructor.

**Why.** Phase 10's editors: two proposals each adding a `Msg` constructor and its update arm
conflicted on the whole type and the whole `app`. These were the most expensive merges
(137 turns).

---

### 2026-11-25 — Orchestrator after phase 10 — made alone (proposed to the user)

- **A breaking change sends proposals back to their authors.** When a disruption is done in
  a package, each open proposal for it is held, unless it is in a merge that has started (one
  in a batch nobody started is taken out). Its author gets `RB-<task>`, in the same clone,
  rebased: fix what broke, propose again. Its merge waits for that. Phase 10's maintainers
  fixed eleven stale proposals by hand, one after another.
- **A batch holds at most four proposals** (`batch_cap`).
- **A proposal is not closed as "already in the package" while one of the package's merges
  is running**, since the maintainer may be merging it by hand.

---

### 2026-11-25 — After phase 11: add-field, shorter output, messages about abstract types — made alone (proposed to the user)

- **`p37 rewrite add-field TYPE FIELD VALUE`.** Every record literal whose labels are exactly
  TYPE's labels other than FIELD gains `FIELD = VALUE`, after its last field, laid out like
  it. TYPE is a record alias's path or a record type written out. Records are matched by
  their labels, not their types; the command type-checks the result and reports what it
  fixed and broke. Phase 11's `csv/Table` field was otherwise added by hand in every
  dependent.
- **`status` and `test` show your own terms and tests.** Dependencies' terms collapse to a
  count (`--deps` lists them). Values are clipped to 100 characters. "Tested by" lists your
  own tests, the first three. The result line still counts dependencies. The launcher's
  `status` went from 201 KB to 7 KB, and csvedit's `test` from 727 KB to 16 KB.
- **Messages.** `(==)` on an applied abstract type, or on a record holding one, names the
  abstract type and says to compare with the module's own operation (or its `toList`).
  When two types hold one abstract type's name through two different modules, the
  mismatch says they are two copies of one module and to graft one release wherever both
  are used.

---

### 2026-11-26 — Constructor pattern arity; comments merge by line — made alone (proposed to the user)

- **A constructor pattern that names fewer fields than the constructor has is marked**
  ("A has 2 field(s), the pattern names 1: name each (`_` for one you do not use)"). The
  checker counts the chain of `_0`, `_1`, … projections that desugaring makes from the arm's
  payload, which no one else can name, so the stored form and hashes are unchanged. A
  pattern with no names (`A -> …`) is left alone. No term in phases 9–11 had too few names.
- **Comments merge line by line.** When both sides changed the comments before one token,
  and neither side kept them as they were:
  - both appended to the same lines: base, then ours' additions, then theirs';
  - both added whole lines after the base's: ours', then theirs';
  - anything else is still a conflict, and so are two spacing changes.
  Phase 11: every proposal extended jsonedit's one-line doc comment on `Model`, and every
  merge conflicted there.

---

### 2026-11-30 — Real use of the play page: `--browser`, and people's reports — agreed (the user: "do both")

The user played phase 12's apps in the play page and found it unusable in ways no check had
caught: a ticking game could not be left, and a text box lost the focus after one key (both the
player's own bugs, fixed the same day: it now patches the view in place). Phase 12's QA agents
had used the apps through `p37 use`, which sends each gesture's message straight to the app, so
nothing between a person and the app was ever exercised. The user asked for "more real feedback
into the system".

- **`p37 use --browser` / `p37 qa --browser`.** The same gestures go through the play page in
  headless Chrome (`scripts/use-browser.mjs`): a click is a mouse press where the button is
  drawn (it must be visible, uncovered, and reach the app), typing goes in key by key (the box
  must take the cursor and hold the text after), `show` saves a screenshot. Timers are paused
  and only `tick N` moves them (exactly N firings), as in `p37 use`, so a check gives the same
  result every run; `--live` lets them run on their own, for exploring a game as a person plays
  it. (A side agent pointed out that live timers would make game checks flaky and testers would
  file timing noise as bugs; first measured: `tick 3` lets 3 firings through paused, and 33 fire
  over the same gestures live.) What a gesture means is one function, `Use.resolve`, used by both, so a check
  means the same thing either way; only what can go wrong between the person and the app
  differs. The reference tells agents that `--browser` passing is what a person gets.
- **"Report a problem" in the play page.** The page records the session as gestures from the
  app's start (`Use.gesture_of_click` / `gesture_of_type`; typing into one box and runs of ticks
  coalesce). The report is the person's note plus that replay. Served by
  `scripts/play-serve.py CHECKOUT BOARD`, the page posts it and `p37 board report` files a bug
  for the package that owns the app, with the replay command and the usage check to add (an
  `expect` for what the person expected is left to the fixer). From disk, the page saves the
  report as a file to file with the same command.

First run, on phase 12's final jsonedit: `p37 qa` passes 18 of 18; `p37 qa --browser` fails 4.
Both causes are real: the "new key" box is given the value `""` on every render (`app.p37:47`),
so a person cannot type a key name; and typing records one undo step per key, so Undo after
typing `{"n": 4}` gives `{"n": 4` rather than the previous document.
