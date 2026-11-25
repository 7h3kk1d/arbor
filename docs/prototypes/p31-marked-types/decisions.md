# p31 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Prototype-scoped; substrate-level commitments
migrate to `docs/design/`.

---

### 2026-11-24 — Total bidirectional typing with marks (the marked lambda calculus)

**Decision.** The checker is bidirectional and total: every subterm that is wrong is wrapped in
a mark and given `?`; nothing is rejected. Marks are part of the `typed` object, so they are
hashed and cached with it.

**Why.** The user proposed it (2026-11-24). It is arbor's commit-and-report posture applied to
types, and it answers the open question p9 left (its `Ill_typed` rejected ingest, against Zhao
et al.'s totality result; see `docs/related-work/02-structure-editors.md`).

**Consequence.** No unification: unannotated parameters are `?`, and System F is explicit.

---

### 2026-11-24 — Merge conflicts, wiring clashes and broken references are typed holes

**Decision.** At `linked`, a conflict term becomes a hole holding every side (each linked), a
name wired to a clash becomes a clash hole, and a name bound to a failed term becomes a broken
hole. Holes have type `?`, or the sides' common type for a conflict that agrees; they evaluate
to an indeterminate value only if reached.

**Why.** p30 failed the whole term at `linked`, and every term using it. With a total checker,
a hole is the natural home for "undecided": the user asked for "typed holes for conflicts".

**Consequence.** Values may be indeterminate; tests that asserted a failure now assert an
indeterminate value. Cycles and parse errors are still failures.

---

### 2026-11-24 — System F and first-class modules both, in this prototype

**Decision.** Explicit System F (p13) and p17's translucent modules (`struct`, `sig`, `:>` with
width, projection, local `open`) are in p31, not deferred.

**Why.** The user wants both soon (2026-11-24), and the module design interacts with wiring and
hashing, which only this substrate can test.

---

### 2026-11-24 — Abstract types are hash paths, not mints

**Decision.** A module reached by a ref `@h` exposes its opaque type `t` as the path `@h.t`. Its
type is strengthened at the ref, so clients may write `M.t` and project freely. Local module
expressions use `open e as M in b` (paths `%openN.t`, marked if they escape).

**Why.** After wiring, a module name is a content hash and terms are pure, so the hash names the
abstraction: applicative by content, with no minted identity and no top-level `open` gesture
(p17 minted an `Abstract` per open, in the hashed bytes). This is a choice between generative
and applicative abstraction, made here for the simpler one; whether arbor ever needs
generativity is an open question.

---

### 2026-11-24 — Compile to per-term, content-addressed stack code; run on a VM

**Decision.** `typed → code` erases types, converts closures (explicit capture lists), and
emits structured stack code; a ref compiles to `Global(code hash)`. `code → value` runs it on a
VM. A reference interpreter on typed terms exists for differential tests only.

**Why.** The user asked for "whatever limited form of compilation makes sense". Per-term code
objects keep compilation a level like the others (content-addressed, memoised per hash,
incremental for free); closure conversion and erasure are the parts that change representation
without needing an optimiser.

---

### 2026-11-24 — Infer the type holes (Zhao et al. §4), per term

**Decision.** Unannotated parameters and `let rec`s, and type arguments the checker inserts where
a polymorphic value is applied, are metavariables during a first marking pass, in which they act
as `?`. The constraints met there are unified afterwards (first order, carrying on past
failures); solutions become `Ty.Inferred` annotations and inserted type applications, and the
filled term is checked again without inference. A meta asked to be two inconsistent things is
not filled: its binder gets one mark listing what it was asked to be, and no use is blamed.

**Why.** The user chose inference (2026-11-24) after using p31 showed that a missing annotation
silently switched checking off (`let double = \n. n * 2 in double true` had no mark). Zhao et
al. layer constraint solving over the bidirectional core for exactly this, keeping localisation
local; Chen, Porter and Omar (TFP, 2025 in Zotero) §6.3 propose inserting type applications and
solving them the same way, incomplete in general but enough for applying library functions.

**Consequence.** The typed term carries what was inferred, and `Linked.unmark` erases it (marks,
inferred annotations, inserted type applications), so marking and inference only add. Inference
stays inside a term: a term's type depends on its text and its refs' types, never on its uses,
so the typed level is still memoised per hash. A "cannot infer" mark runs (it compiles to the
term inside it). No generalization: `\f x. f (f x)` is `(? -> ?) -> ? -> ?`.

---

### 2026-11-24 — Renaming keeps its uses: wires move by default, text on request

**Decision.** Renaming an entry retargets every wire aimed at it and, for a use that found it by
looking down, adds a wire in the directory above (a root term, with no container, has its text
rewritten). On request (⇧↵) the callers' text is rewritten instead, Unison-style, and the wires
renamed with it. A name can also be wired by hand from the editor.

**Why.** User (2026-11-24): renaming should be configurable — wires by default, with a way to
change the text and a wiring UI. p30's wiring is what lets a rename leave callers' text alone.

---

### 2026-11-24 — Merge commits keep their parents in order (ours first)

**Decision.** A merge commit's parents are `[ours, theirs]`, no longer sorted by hash.

**Why.** With sorted parents, the history strip and diffs followed whichever parent's hash was
smaller, so after a merge the app's own line could disappear from its strip. The user chose
ordered parents knowing the cost below.

**Consequence.** p29/p30's convergence is lost: two parties who merge each other's work get the
same tree in two different merge commits (tests now assert "same tree, different commits").
Merging those merges makes two more; convergence then needs a fast-forward.

---

### 2026-11-24 — An indeterminate value is a status of its own

**Decision.** A term that type-checks but whose value reached a hole or a mark (its own or one in
a term it uses) shows an `indet` status, with the reason, not `ok`.

**Why.** Using p31, a smoke test depending on a broken caller, an unresolved conflict or an
unparseable term showed green while its value was `?(…)`.

---

### 2026-11-24 — A merge's change id is ordered too (ours first)

**Decision.** A merge commit's change id is `merge(ours,theirs)`, in parent order, no longer
sorted.

**Why.** With ordered parents, two parties who merge each other's work make two commits. A
sorted id gave both the same change id: a divergent change in jj's terms, and `Change` finds a
change's commit by id, so it could pick either. Ordering the id matches the parents.

**Revisit if** many agents syncing pairwise multiply merge commits (see open-questions, "Merge
convergence vs. history order"). The alternative then is a symmetric hash with "ours" recorded
outside it, which keeps both convergence and readable history.

---

### 2026-11-24 — "Complete" is a status: a term and everything it uses

**Decision.** `Health.of_wired` gives a term's *own* gaps (marks, holes — empty, conflict,
clash, broken — and types the checker could not know: a `?` in its type, or binders left `?`
after inference) and the terms it uses, directly or through others, that have gaps of their own
(named as sources, not as the chain). The UI shows, in order: marked, indeterminate value,
*partial* (own gaps, ◐), *relies* (gaps only in what it uses, a dimmed dot), *complete* (✓, a
solid dot). Partial and relies are not error colours.

**Why.** User (2026-11-24): "we need to know when something and its dependencies work … maybe
it's distinct whether this term has holes directly vs indirectly". Totality made "it ran"
mean less: a function holding an unreached hole, or a term using one, showed ok.

**Consequence.** A lambda checked against a known type now records that type as an inferred
annotation (erased by `unmark`), so an analysed parameter is not mistaken for an unknown one.

---

### 2026-11-24 — `==` is structural, at any type without functions

**Decision.** `(==) : forall a. a -> a -> Bool`, its type argument inferred like any other;
marked (`MNotComparable`) when that type has a function (or a polymorphic value or a module) in
it. The VM compares Nat, Bool, Text, lists, records and variants structurally.

**Why.** Using p31, `\s. if s == "a" …` marked the text literal: `==` was Nat-only, and
inference then decided `s` was a Nat. One equality is simpler than one per type.

**Open.** Abstract types are comparable, so a client can test two `Counter.t`s for equality and
learn about the representation (ML restricts `=` to equality types for this reason).

---

### 2026-11-24 — `==` only where the type is known to have no functions (revises the entry above)

**Decision.** `(==)` is marked when the type it compares is a type variable or an abstract type,
as well as when it has a function in it: either might be a function underneath. A comparison
whose type is still unknown is never generalized, so it stays gradual (`\x y. x == y` is
`? -> ? -> Bool`, partial). Generic code takes the comparison as an argument
(`contains : (a -> b -> Bool) -> a -> [b] -> Bool`).

**Why.** User (2026-11-24): "don't let someone use it polymorphically since we don't know the
types are not functions. List functions can require a predicate"; implicits only if this turns
out to be a big issue. It also closes the abstract-type leak recorded above.

---

### 2026-11-24 — Generalization: let-polymorphism, and at a term's top

**Decision.** At each `let`, unannotated `let rec`, and at the top of every term, metas still
unsolved in the bound type are generalized when they were made there, at that depth, are in no
variable in scope, and were never compared by `==` or used in a way no constraint describes
(projected from, cased on, type-applied, opened). The term is wrapped in an inserted
abstraction (`Linked.Gen(k, e)`, erased by `unmark`) and its type in k foralls; uses instantiate
it as before. A generalized `let rec f = e in b` becomes `let f = Gen(let rec f = e in f) in b`
(recursion inside e stays monomorphic, as in ML). An inserted type argument nothing constrains
is not counted as a gap (parametricity).

**Why.** Agreed with the user (2026-11-24): without it, ordinary helpers (`compose`, a list
length used on `[]`) showed as partial. Still per term: no term's type depends on its uses.

---

### 2026-11-24 — Records and variants are not inferred from their uses

**Decision.** A parameter used only by field access or `case` stays `?` (and is never
generalized); the user annotates it. The status says so ("annotate it: a record or variant is
not inferred from field access or case").

**Why.** User (2026-11-24): fine for those to require annotations. It keeps inference to plain
first-order unification (no row variables or "at least these fields" constraints).

---

### 2026-11-25 — For agents: a status query and a command line

**Decision.** `Report.term` gives a term's status as data — failed / open / marked /
indeterminate / partial / relies / complete, its type (modules named by path), value, each mark
with the subterm it is on (as written, names restored), its gaps, what incomplete terms it relies
on, its open names with a "did you mean", and every name it takes from outside its directory with
what it reaches, where it is wired and whether it is an alias. JSON or one line per term.
`bin/p31.exe status DIR [--json] [--fuel N]` reads a directory of `*.p31` files as one snapshot
(a batch of edits is checked together), wires it as the editor does, and exits 0 only when
everything is complete; `p31 rename DIR FROM TO` rewrites callers' text and moves the files.

**Why.** User (2026-11-25): mostly agents are working. An agent needs the status line as data,
and a place to point at; files hold no wiring, so the command line renames by rewriting text.

---

### 2026-11-25 — Numbers are integers

**Decision.** The number type is `Int` (written so; the internal constructor keeps the name
`Nat`). Subtraction is integer subtraction: `2 - 5` is `-3`.

**Why.** `2 - 5` was silently `0`. The user ruled out an indeterminate value (not recoverable),
allowing an option/result or integers; nothing depended on naturals, and integers keep every
arithmetic operation total.

---

### 2026-11-25 — Tail calls, and fuel in the cache key

**Decision.** The VM makes calls in tail position (nothing after them but dropping locals,
through `if`, `case` and list-case branches) in a loop. The step limit is 10 million
applications and is part of the value level's cache key (`run/<limit>`).

---

### 2026-11-25 — A let-bound module with abstract types is opened

**Decision.** `let M = e in b`, where e is a module with abstract types and no name (not a ref),
is checked as `open e as M in b`: `M.t` is usable in b and marked if it escapes. The term stays a
`let` (erasure unchanged).

---

### 2026-11-25 — Aliases are shown, and can be normalized; upgrades advise on renames

**Decision.** A name a wire sends somewhere its spelling does not say is an *alias*: the status
says `↪ lib/limit means util/limit (wired in /)`, and "normalize names" rewrites every alias to
the path it means. Upgrading a dependency compares the two versions: an entry whose unchanged text
moved to a new path is a rename. For each one this tree uses, the editor offers to rewrite the
callers or keep the old name wired to the new one — recommending rewriting when the new version
reuses the old name for something else (an alias would then make one spelling mean two things).
Renaming a directory moves its parent's wires for it.

**Why.** User (2026-11-25): agreed to show aliases and normalize; asked for these as options on
upgrading a dependency, advising by whether names exist and would conflict.

---

### 2026-11-25 — Small ones

Names cannot be keywords (`Syntax.is_name`). Types show modules by path, not hash
(`Ty.with_names`). A renamed term's tab is retitled. `Working.set_texts` / `Set_texts` make
several edits one snapshot.
