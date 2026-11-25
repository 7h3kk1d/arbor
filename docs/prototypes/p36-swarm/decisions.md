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

---

### 2026-11-25 — Type aliases, transparent — agreed (the user: "you can do type aliases if you want"); details made alone

**Decision.** `type alias Name params = ty`, a whole entry like a declaration (`alias` is a word
only after `type`, not reserved). Linked `Alias(n, body)`, parameters `Var(n-1)..Var(0)`. A use
`Dict Int` is `Ty.Data(HRef(h), [Int])` like a declared type, but `whnf` unfolds an alias to its
body at its arguments, so it is transparent everywhere types are compared: a `Dict Int` *is*
`[{key: Int, value: Int}]`, and an alias of a declared type compares with that type. An alias
that refers to itself is marked (declare a type instead).

**Why.** Phase 1's core agent wanted to name its dict's type and had to choose between a
one-constructor wrapper and exposing the raw type. Transparent aliases need no identity of their
own, so they change nothing about hashing: two trees with differently named aliases of one type
agree.

---

### 2026-11-25 — Before phase 2 — made alone

Negative literals (`-3` where an operand starts: after whitespace, an opening bracket or an
operator); `#show` (any value as text, so views can be compared); `board done` refuses while the
task's named dependencies are not grafted; `describe` notes a replaced description and the
orchestrator closes each worker's change after a task; contributors work in their own clone of a
package and propose, and a proposal makes a merge task for the maintainer; prerequisites and
disruptions wait for done; a phase can start from an earlier run.

---

### 2026-11-25 — A conflicted term is a file with its sides — made alone

**Decision.** A checkout writes a term holding a Conflict object as `name.conflict` rather than
`name.sealed`. Its first line is `conflict <hash>` (read back as the entry, so an untouched file
keeps the conflict). After that come instructions and each side's text with what it was before.
A removed side is labelled as such, and when a term elsewhere has the base's text it is named
as a possible rename. Writing `name.p36` beside it resolves the conflict: the text wins on read,
and the `.conflict` file is pruned. `p36 rm` drops the term. `status` reports a conflicted term
as *failed* ("conflict"), so the result line is not done while one remains. `merge` and `rebase`
name the file to edit.

**Why.** Phase 2 is the first run where a maintainer merges contributors' work, and two of its
tasks change `ui/button`. Before this, a conflict reached the files as a hash only, and `status`
did not list it at all, so the maintainer could neither see the sides nor resolve them. No
marker syntax: the store's Conflict already holds every side as text, so the file shows them
and the resolution is ordinary text.

Also before phase 2: the agent reference gains "Working with others" (dependencies, releases,
the board, merges and conflicts), and the brief and reference spell out the shell rule (one
`p36` command per call; no `&&`, pipes, loops, `cd`, heredocs or redirects), which cost every
phase 1 session a turn.

---

### 2026-11-25 — After phase 2 — agreed (the user: "do all your suggestions"); details made alone

- **A catch-all arm**, `_ -> e`, in a variant `case`. It is a tag arm labelled `_` that binds
  the whole scrutinee, at the scrutinee's type, under a name that cannot be written, and makes
  the case exhaustive. It has no rows: `_` against a tag literal's one-tag type still marks the
  other arms' tags. It is not allowed in a list case.
- **Free text from a file.** `describe`, `board comment`, `board done` and `friction` take
  `-F FILE`. The brief and reference say to single-quote free text.
- **`board done ID --no-change WHY`** closes a task that needed nothing. Closing a proposal or
  its `M-` task reminds you of the other.
- **A merge with a message is always a merge commit** carrying it, even where it would
  fast-forward (git's `--no-ff -m`). Without one, the merge fast-forwards as before, and says how
  to record a reason.
- **`merge` and `rebase` first print what each side did since they parted**, and name the terms
  one side added that the other side's work never saw. This is a hint about the proposal's
  intent ("every widget"), not a check.
- **`p36 dependents [PATH]`** lists the checkouts beside this one that graft it, at which
  release, and which of their terms use PATH. It follows grafts of grafts. A commit is this
  party's if it is a release, in its history, or carries one of its change ids (an amended or
  moved release). `release` lists the dependents.

**Why.** The phase 2 meta-analyzer's suggestions, and the friction behind them: three sessions
lost to unquoted text, D3's comment route, a fast-forward that could not be described, a clean
merge that missed a widget, and D1 with no way to ask who uses the dict.

---

### 2026-11-25 — The observatory's merge and propagation views — agreed (the user: "do the observatory"); details made alone

**Decision.**
- **Merges** are drawn from events alone: the head before and after each command, clones,
  proposals, merges with their conflicts, and releases. Merge events now also record what each
  side did.
- **Propagation** needs the grafts of every commit. Gather asks each party with a read-only
  `p36 deps --json`. A pin resolves to a package and version by release hash, else by the
  change id of the commit, which shows as "not a release".
- **Pin states** use the reserved status colours, with a glyph and a word.
- **A sixth agent takes categorical slot 7 (violet).** In dark mode, slot 6 is the same green
  as the "good" status, which these views use for a state. The six colours pass the palette
  validator on the observatory's surface.

**Why.** Phase 2 was the first run with merges. Its stale pins (ui on an orphaned core) were
invisible until asked for. These views would have shown them at a glance.

---

### 2026-11-25 — After phase 3: rename by occurrence; status says versions; the host maps — agreed (the user: "do the suggested fixes", and "use the AST and CST to do the renames"); details made alone

- **Rename finds occurrences through the parser's own scoping.**
  - Every CST identifier token is numbered.
  - Use positions are a variable, a type name, the module of a type path, and the type of a
    qualified constructor.
  - A use of `from` is free exactly when it stays free after it is renamed to a fresh name
    together with every non-use token spelled `from`. If it was bound, its binder was renamed
    with it.
  - So no list of binding forms is kept outside Named, which builds the term. Layout and
    comments are the CST's.
  - A declared type's own name is a recursive binder, so it is renamed together with the uses
    it binds. Its hash does not change.
  - `rename` reports how many terms changed at each level, and a rename changes none from typed
    on.
- **`status` on a directory lists its terms with their types.**
  - On a dependency, it also gives the version, whether a newer release is out (with the
    command that moves to it), and which of your terms use it.
  - A full status gives a line per dependency.
  - A type is named by its shortest path.
- **The host gains `mapNode`, `mapAttr` and `mapSub`**, written in the language. They are
  ordinary library code over the host's types, not a language change. A seeded registry gets
  them as a new release. The reference tells game packages to export their `app`.
- **The orchestrator warns about task texts that name a release number.**

---

### 2026-11-25 — Copies of one package need not agree — agreed (the user)

**Decision.** A package can reach another both directly and inside a dependency
(`deps/core` and `deps/engine/deps/core`), at different versions. Nothing makes them agree.
At the inner levels each copy is content-addressed, so what the versions share is one object.
A type unchanged between them is the same type, and a value crosses between them freely. Only
what actually differs is two things, and that shows where it meets (a mark), not as a version
mismatch.

**Consequence.** "Behind" counted in versions overstates the problem. The measure that
matters is how many of the copy's terms differ by hash from the latest.

---

### 2026-11-25 — Distance in terms; renames across a graft; checkpoints — agreed (the user: "let's do everything except a control group"); details made alone

- **Distance in terms.** A pin is behind when its terms differ at the typed level from the
  latest release, not when a bigger version number exists. `status` says "behind: v6 is out;
  1 of 32 entries differ (core/geom/Vec→core/geom/V2)", or "same terms: nothing to move". The
  propagation view's states are current, same terms, terms differ, and not a release. Counting
  is `Moves.changes` (src/moves.re):
  - a package's terms at the typed level, with its own grafts as one entry each;
  - a vanished path whose object reappears at exactly one new path is a move;
  - a rename that only rewrote annotations is no change.
- **Renames across a graft.** An open name that an earlier commit of this checkout had under a
  graft gets a hint: "renamed in the dependency's new version: now …", or "removed …". The hint
  compares the old graft (still in the store) with the new one, using the same move detection.
  No rename log is kept: the move is read from content.
- **The meta-analyzer writes checkpoints** every `meta_every` finished worker runs, while the
  phase runs. `max_parallel` caps concurrent workers.
- **More agents than colours.** Maintainers take the categorical slots. Contributors, and any
  agent past the sixth maintainer, fold into one neutral (#b8bec9), always labelled. All seven
  colours were validated together.

---

### 2026-11-25 — A live observatory without a server — agreed (the user: "yes" to building it); details made alone

**Decision.** `swarm.py CONFIG RUN_DIR --live` is a separate, read-only process. It rewrites
`run.js` (`window.RUN = …`) every 4 s and writes `live.html` beside it. The page loads `run.js`
through a script tag, which works from disk where `fetch` does not, and loads it again every
4 s. It redraws only when something changed, keeps the cursor (or keeps following the end),
the scroll position, and the open merge or transcript. It stops when the run finishes.
Dependency queries are cached per commit, and distances again only when the releases or the
pins change. A finished run's `observatory.html` still carries its run inline.

**Why.** Serving files from this session was refused earlier, and a script tag needs no
server. It watches a run started by another process, so it attached to phase 5 mid-run.

---

### 2026-11-25 — After phase 5: list merges, contained proposals, labelled sides, a clone per task — agreed (the user: "do both fixes first"); details made alone

- **A list both sides only added to merges.** `Listmerge` (src/listmerge.re) handles the case
  where base and both sides differ only in the items of one list literal (the outermost such
  list; the rest compared without trivia), and neither side removed a base item.
  - The result is one side's list with the other side's new items after it, each keeping its
    layout.
  - The first side is the one whose hash sorts first, so the merge converges: two parties
    merging each other get the same text, and the order of appended items follows hash order,
    not arrival.
  - Anything else stays a conflict.
  - Phase 5's 23 conflicted merges were almost all this case.
- **A contained proposal closes itself.** `p36 contains SRC HASH` (read only) tries the merge
  in memory and says whether it would change any entry. The orchestrator closes a proposal
  that is already in its package instead of making a merge task. It re-checks open merge tasks
  whenever the maintainer's head moves.
- **Conflict sides are labelled.** `merge` and `rebase` record, for each conflict they make,
  which text was yours and which theirs (`.arbor/conflict-sides`). The `.conflict` file shows
  yours, then theirs, then the base. `p36 resolve --ours|--theirs [PATH…]` keeps one side.
- **One clone per task** (`agent-on-pkg.TASK`), so a proposal holds that task's work only. The
  observatory draws a contributor's clones of one package as one row.
- **`release`** refuses unknown options, does not tag an already released head again, and sorts
  versions by number. `status` and `log` say which release the head is.

---

### 2026-11-25 — A play page; hashes the same on every platform — agreed (the user: "you can do whatever once it's done", after asking how to try a game); details made alone

- **The play page.** `scripts/play.sh PARTY OUT` writes three files. `party.js` is the party's
  objects that its head reaches (from `p36 export`, read only). `play.js` is a small
  js_of_ocaml player (webplay/, not the Bonsai workbench). `play.html` holds them.
  - The page rebuilds the store, checking each object against its hash, and lists the apps at
    the head (`p36 apps` lists them natively).
  - It runs the chosen app on the host's own functions: Host.load, step, view_value, node and
    subs, the same ones the scripted-run tests use.
  - Views become DOM, a canvas becomes SVG, and clicks, typing, keys and ticks become messages.
  - The session is the page's state, as p34 decided. No server is needed.
- **Hashes were not portable: a substrate bug.** `Hash.put_u64_be` writes each number as 8
  bytes by shifting 0..56 bits. Under js_of_ocaml an int has 32 bits, so those shifts wrapped,
  and every hash with a number or a length in it differed from the native one. The browser
  refused every object a checkout exported.
  - The workbench never noticed, because it only ever hashed in the browser, consistently with
    itself. So any exchange between a native party and a browser one was broken until now.
  - Fixed so that native hashes are unchanged: in a 32-bit build, the four high bytes are
    written as a 63-bit int has them.
- **Exporting only what the head reaches** (320 objects instead of 2122 for the launcher) took
  the page from about 30 s to under a second.

---

### 2026-11-25 — During phase 6: clones take the last closed change; list merges put ours first — made alone (mid-run, as bugs)

- **`clone` and `rebase` take the source's last closed change** (`state.base`), not its change
  in progress. Contributors had cloned orchard mid-merge, with an unresolved conflict and a
  failing test, and every proposal then carried a fix to those.
- **A list merge puts ours first, then theirs' new items** (Merge.sum passes the sides in
  order). The earlier choice, hash order, made the merge converge between two parties, but
  put merged cards mid-list. That shifted later cards' positions and broke a test on most
  merges. A maintainer merging proposals is the common case, and the merge commit already
  orders its parents ours first.

---

### 2026-11-25 — After phase 6: a merge below the term; what a merge broke; batched merges; per-card tests — agreed (the user: "do all those fixes then and then rerun"); details made alone

- **A merge below the term** (`Treemerge`, src/treemerge.re; it replaces Listmerge). It is a
  three-way merge over the CST:
  - where only one side changed a node, take it;
  - where both changed a node of the same kind and shape, merge it child by child;
  - a token's layout and its text merge apart;
  - in a sequence (a list, record, case, struct, sig or declaration), base items merge in
    place, then ours' new items, then theirs'. A moved or removed base item is a conflict, not
    a guess.

  The result must parse. Like a line merge it is textual; the merge's report says what no
  longer types.
- **This supersedes two earlier scenario findings.** "A reformat against a change resolves at
  the syntax tree" now resolves at text: `leftPad    6` keeps one side's spacing and the
  other's value. "A layout conflict resolves at the syntax tree" now needs the layouts to clash
  on one token; layout on different tokens combines. Both tests were updated to say so.
- **`merge` reports what it broke.** It compares each term's status and each test's outcome
  before and after, and lists terms that were complete (or are new) and are not now, and tests
  that passed and do not now. A merge that broke something exits 1. It still commits: the
  breakage is visible, not a gate.
- **Batched merges.** A package's open proposals go to its maintainer as one task
  (`M-pkg-N`), merged in one session with one release. A proposal that arrives before the
  batch is claimed joins it. When the batch is done, the board closes each proposal now in the
  package. One left out goes to the next batch, and is blocked after two.
- **The board refuses `done`, `comment` and `propose` on a task that does not exist** (it made
  a task directory, and the orchestrator crashed). The orchestrator ignores directories with no
  task.
- **Per-card tests in the workload** (`runs/phase7.json`). Each card task adds its own test term
  (`orchard/test/cards/NAMEWorks`) and edits no other test. No test may hard-code the number of
  cards or a card's position.

---

### 2026-11-25 — During phase 7: `board done` closes the change — made alone (mid-run, as a bug)

`board done` closes the current change. Clones take the last closed change, and the
orchestrator used to close it only after the worker exited, so clones made in between got the
state before the task. Rebuilding mid-run in place briefly removed the binary and crashed one
worker thread. Rebuilds during a run should build elsewhere and swap the binary in.

---

### 2026-11-25 — After phase 7: a field rewrite; open proposals in status; breakage by roots — agreed (the user: "let's address what's left"); details made alone

- **`p36 rewrite FIELD TEMPLATE [PATH…]`** (src/rewrite.re). On the CST, every record field
  `FIELD = e` (in a literal or an update) becomes `FIELD = TEMPLATE`, with `_` standing for `e`.
  `e` is parenthesised unless atomic, and keeps its layout. It is syntactic. The command then
  reports, through the checker as `merge` does, which terms the rewrite fixed and what it broke,
  so "typed" means checked, not matched on types. Phase 7's cost change (71 hand edits) is one
  command.
- **A full `status` lists open proposals to this checkout's package** that are not merged yet,
  with the terms each adds. The package is the checkout's own name, or `pkg` for a clone
  `agent-on-pkg[.TASK]`. A change "to every card" then sees the cards in flight. Phase 7's
  balance passes said "greenhouse does not exist yet" while greenhouse waited in a batch.
- **What a merge (or a rewrite) broke is named by its roots:**
  - terms whose own problem is a mark, a failure, an open name or a hole;
  - tests that fail.

  Terms that only rely on what is broken, and tests that only became indeterminate through it,
  are counted. Phase 7: a conflict's dependents filled about 60 lines.

---

### 2026-11-25 — Floats the same on every platform; bytes as numbers — agreed (the user: "add those built ins, also add floats … make sure they're the same in all platforms we run"); details made alone

- **`Float` is an IEEE double** (src/flt.re), with only the operations IEEE rounds exactly
  everywhere: `+. -. *. /.` (new primitives), `<.`, `#sqrt`, `#toFloat`, and `#truncate` /
  `#floor` / `#round` into Int's 32 bits. `#round` is half to even; a value outside Int is
  indeterminate rather than wrapped, since `int_of_float` wraps differently natively and under
  js_of_ocaml. Sine, exp and log are left out, because libm and JavaScript's Math disagree in
  the last bits.
- **Hashed by bit pattern** through Int64 (exact under js_of_ocaml), with one canonical NaN.
  `==` on floats is bit equality, so what hashes alike is equal. `0.0` and `-0.0` are
  different values.
- **Printed as the first of 15, 16 or 17 significant digits that reads back to the same bits.**
  It always shows as a float (`3.0`).
- **Parsed in decimal syntax only**, checked before `float_of_string`, whose hex and underscore
  syntaxes the platforms may not share.
- **A literal is the built-in that reads its text** (`1.5` is `#floatLit "1.5"`), so no level
  below the text needed a float node.
- **Checked:** `webcheck/` is the same program built natively and with js_of_ocaml (run under
  node). It prints every term's typed hash, value hash and value. It was identical on a sample
  of about 1,200 floats from 5e-324 to 1.8e308, including infinity, -0.0 and NaN.
- **`#code i t` and `#fromCode n`:** a byte and back, so parsers classify characters with
  arithmetic, not one-byte slices.
- **Found while testing:** the language has no `&&`, `||`, `>`, `<=` or `!=`, only `==` and `<`.
  Left as a question for the user.

---

### 2026-11-25 — `&& || > >= <= !=`; `let rec … and …` — agreed (the user: "yes"); details made alone

- **Sugar, desugared at the syntax tree.** `a && b` is `if a then b else false`; `a || b` is
  `if a then true else b`; `a > b` is `b < a`; `a >= b` is `if a < b then false else true`;
  `a <= b` and `a != b` likewise. Float versions are `>.`, `>=.` and `<=.`. Precedence: `||`
  below `&&` below the comparisons, `&&` and `||` to the right. `>` in an expression is the GT
  token the variant-type syntax also uses. There is no prefix `!`.
- **`let rec f1 = e1 and … and fn = en in body`**, with no recursive group below the syntax
  tree. It uses the textbook encoding:
  - for i from n down to 2, a hidden `%and_fi = \f1 … f(i-1). let rec fi = ei in fi`;
  - then `let rec f1 = e1`;
  - each binding, and the body, sees every later `fj` as `%and_fj` applied to the ones before
    it, rebound under the binding's lambdas, so it is built per call.

  Each function is monomorphic inside the group, as in ML. `and` is now a reserved word.
  Mutual recursion across terms is still a cycle; that is left for the typed-language work.

---

### 2026-11-25 — During phase 9: text escapes; seeded boards — made alone (mid-run, as bugs)

- **Text literals understand `\r \b \f \0 \xHH`.** Before, every escape but `\n` and `\t` became
  its bare letter, so `"\r"` was `"r"`. Four parties reported it, and `csv/print` and its tests
  agreed on the wrong value; only a round-trip test caught it. The new `p36` was built in a
  separate build directory and moved in with an atomic rename, so no command saw it missing.
- **A seeded run's board kept the earlier run's finished tasks**, whose ids (D1–D6, T1–T10)
  phase 9 reused. `add_task` skips an id already on the board, so two disruptions fired as
  phase 8's old tasks and the release train was never added. Mid-run, those entries were moved
  to `board-phase8-collisions/` and phase 9's added. Setup now moves colliding ids aside.
- **Clones skip conflicted changes** (also mid-run). `clone` and `rebase` take the newest closed
  change with no unresolved conflict, walking back from the last closed change. A merge closes
  its change at once, conflicts and all, so clones taken mid-merge inherited them, and `propose`
  then refused; contributors resolved the maintainer's conflict their own way.

