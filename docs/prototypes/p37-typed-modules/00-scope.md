# p37 — typed modules

**Question.** In nine swarm runs (p36) no worker ever sealed a type: core's `Dict` stayed a
transparent alias, users built unsorted ones, and phase 9's red-black-tree disruption broke
every package that had looked inside the tree. Modules and sealing existed (p31) but were
undocumented, and a sig could not say `type map v`. With abstract type constructors and
functors, and the docs to go with them, will a standard library be written behind sealed
interfaces, and does a representation change then stay inside its package?

p37 is p36 (the swarm harness, renamed: `.p37` files, the `p37` command) with a larger type
language. Scope agreed with the user (2026-11-25): parametric types and functors; comparators
stay explicit (no type classes, no equality types); abstract types keep p31's hash paths.

## What was built

### Abstract type constructors

- **A sig can declare a type with parameters**: `sig { type map v, empty: forall v. map v }`.
  - Surface: `type NAME PARAMS` in a sig (`SOpaque(params)`), `type NAME PARAMS = T` in a sig
    or struct (`SManifest` / `MType` with params).
  - Internal: an opaque component is `Opaque(arity)`. As before, opaque components bind by
    rank (`Var(i)`, in label-hash order), so inside the sig `map v` is `Ap(Var(i), [v])`.
  - A parametric manifest is a type function, `Fun(n, body)`, its parameters de Bruijn
    (`Var(0)` the last), so `type box a = [a]` and `type box b = [b]` hash the same.
  - `Ty.ap` builds an application and β-reduces it when the head is a `Fun` of that arity, so a
    manifest applied to arguments is the type it stands for.
  - Seen from outside, through a module named by hash `#h`, `map Int` is
    `Ap(Path(#h, map), [Int])`. Two such types agree when their heads are the same path and
    their arguments agree both ways (constructors are invariant).
  - Hashing: `Opaque(0)` keeps its old tag; `Opaque(n)`, `Ap`, `Fun` have tags of their own.
- **Sealing checks arity**: a witness must take as many parameters as the opaque type it
  stands for ("type box takes 1 parameter(s), not 0").
- **Paths with arguments in annotations**: `\m: core/IntMap.map Text. …` (`TPathCon`).

### Functors

- **A function whose parameter is annotated with a sig takes a module.** `\O: sig { type t,
  compare: t -> t -> Int }. struct { … } :> sig { … O.t … }`. The annotation may also name an
  alias of a sig (`type alias Ord = sig { … }`, then `\O: Ord.`), even one reached by wiring
  from a directory above.
  - Binder semantics: a lambda binds a module when its linked annotation is a sig or a bare
    named type (`Ty.module_binder`); the pipeline and the checker apply that one predicate to
    the same annotation. A named type that is not a sig gets an empty open and checks as
    before. The parameter binds two things, as `open … as O` does: a term variable
    (`O`, a `Bound(i)`) and an open (`HOpen(j)`), so `O.t` in the body is a path through the
    parameter. Its name is not hashed (de Bruijn), so `\O: S. e` and `\P: S. e[P/O]` are one
    term.
  - Its type is a dependent arrow `Pi(S, R)` when the result `R` mentions the parameter's
    types (as `HOpen(0)`, which `Pi` binds), and a plain `S -> R` otherwise. It prints as
    `(%param: S) -> R` with `%param.t` in `R`.
- **Application substitutes what the argument says.** Applying `F : Pi(S, R)` to `M` checks
  `M` against `S`. Each `HOpen(0).l` in `R` then becomes what `M`'s own strengthened sig says
  `l` is:
  - for a module named by a hash, the path `#M.l`;
  - for a module in scope through `open` or a functor parameter, its local path;
  - for a transparent component (`type t = Int`), the type itself.
  If `M` leaves `l` opaque with no name (a sealed struct written in place), the application is
  marked: the result would mention a type nobody outside can name.
- **Identity is the applying term's hash.** `IntMap = MakeMap IntOrd` is a term; its abstract
  types are paths through its hash. Two terms with the same text are one term, so they share
  their types: applicative, by content. A different argument gives another hash, and so
  another type (tested: `IntBox.box` ≠ `TextBox.box`, `IntBox.box` = `IntBox2.box`).
- **Subsumption** on `Pi` is contravariant in the parameter; the results are compared with the
  parameter in scope as an open. An arrow from a sig is the `Pi` that ignores its parameter.

- **Strengthening keeps a constructor's arity**: through `#h`, an opaque `type map v` becomes
  `type map a = #h.map a`, so `IntMap` matches a sig that declares `type map v`.
- **The shape a standard library takes**: a small sealed kernel (`MakeMap` over `Ord`: empty,
  insert, get, fold, …) and helpers written against the `Map` interface, each a function from a
  map module (`\M: Map. /\v. \m: M.map v. …`). `col/map/size col/IntMap m` is an `Int`; no
  helper sees the representation.

### Verified

- 117 alcotest/qcheck cases. New: `p37: abstract type constructors`, `p37: functors`,
  `p37: a map kernel and helpers over its interface`, `p37: a functor's sig named from a
  directory above`.
- End to end through the CLI, in a scratch checkout:
  - `core/MakeSet` and `core/MakeMap` are functors over `Ord` (`type map v` in the result);
  - `core/IntMap = MakeMap IntOrd`;
  - `app/count : core/IntMap.map Text -> Int` lives in another directory;
  - `(core/IntSet.empty : [Int])` is marked;
  - `==` at `core/IntMap.map Int` is refused (the module must export its own equality).

- **No regressions on phase 9's code**: every maintainer party of p36's phase 9 (twelve
  packages, 770 terms) has the same terms complete and the same tests passing under `p37` as
  under `p36`. The sweep caught one regression first: an ordinary lambda annotated with a
  named type lost an inferred type argument.
- **Seeding from a p36 run**: stores hold only text-level objects, so they carry over; the
  orchestrator renames checkouts' `.p36` files to `.p37`.

## Phase 10 (`runs/phase10`, 2026-11-25): phase 9's standard library, sealed

Phase 9's workload, seeded from p36's phase 8. collections is a sealed kernel (`MakeMap`, a
functor over `Ord`, the AVL tree in `map/Tree`) with helpers written against the `Map` sig;
everything else is as in phase 9. 16 agents, 139 tasks, 6 disruptions: 190 worker runs,
$34.18, 30 minutes (phase 9: 194 runs, $35.62, 27 minutes). All ten packages are complete
with every test passing (launcher 895, csvedit 542, …).

- **The sealed disruption cost half as much.** D1 (the map becomes a red-black tree) took
  83 s, $0.48 and 23 turns, against phase 9's 184 s, $1.00 and 60. Only `MakeMap` touched the
  tree, and one test's depth bound changed. In phase 9 the same change rewrote `map/height`,
  removed `map/node` and rewrote hand-built test trees. The transparent control, D2 (parse's
  errors become records), cost the same in both runs (97 s and 99 s). It still had to reach
  csv, json and the editors, and json's release train cost $0.87.
- **Workers used modules well where told.** COL0 wrote the sealed AVL functor in 74 s, with a
  sig-matching test nobody asked for. collections ends with 6 sealed modules (`MakeMap`,
  `MakeSet`, `MakeHeap`, `Queue`, …) and 22 functions over a module.
- **Nobody sealed anything unprompted, and no other package used collections' maps.** text
  and parse graft collections only for `Maybe`. So whether a sealed change stays inside its
  package was tested only against collections' own helpers. A workload whose apps keep their
  state in maps would test it across packages.
- **Bugs found mid-run, fixed and swapped in** (decisions.md):
  - a merge of two module edits crashed;
  - members of a struct or sig now merge by name;
  - `map_metas` skipped `Ap`;
  - the reference wrongly advised `let M = F X` instead of `open F X as M`.
- **The harness unblocked COL01 by hand, and its comment ("no rebase needed") was wrong.**
  COL01's `remove` was written against the AVL tree, which D1 had replaced. Merging by name
  accepted it as text. The maintainer saw the breakage and rewrote it as red-black deletion.
- **Found, not fixed:**
  - A merge dropped a directory that collided with a term (open-questions.md).
  - A member merged by name is not checked against changes to what it uses.
  - `status deps` shows an alias as "type" without its body, so workers `open` dependencies
    to read one record.
  - Additions of constructors and `case` arms still conflict.
  - After a breaking type change, every queued proposal merges cleanly and then breaks.

## Phase 11 (`runs/phase11`, 2026-11-25): the apps keep their state in sealed maps

Seeded from phase 10's packages, with the fixes made after it:
- a name may hold a term and a directory;
- a text merge that does not check is a conflict;
- constructors and case arms merge by name;
- `rewrite type`;
- the rebase-after-breaking-change orchestrator.

52 tasks put state in collections' sealed modules across text, json, csv, convert and both
editors (word counts, key indexes, group-by, joins, undo history, selections, filters). Three
disruptions: the map becomes a weight-balanced tree (sealed), the Queue keeps its size
(sealed), and `csv/Table` gains `name` (a transparent record alias, the control). The
release trains waited for all three, so each says what they forced. 78 worker runs,
$17.42, 36 minutes; every task done.

| what a train found | sealed map + queue (DM, DQ) | transparent `Table` field (DT) |
|---|---|---|
| json, csv, text, jsonedit | nothing to change | (do not build tables) |
| convert | nothing | 6 tests broke: `name` added to 5 test tables and `convert/fromJson` (190 s, 46 turns) |
| csvedit | nothing | `name = ""` in 7 terms and 3 tests (450 s, 57 turns, with the skew below) |
| launcher | nothing | (indirectly) its copy of csvedit's model rewritten |

- **Sealing held across packages.** Five packages that keep state in collections' maps,
  sets and queue moved from collections v11 to v13 through both representation changes
  without editing a term. Phase 10 could not show this: no package used the maps then.
- **Version skew shows up as a type error.** An abstract type is a path through its
  module's hash, so two releases of collections define two `TextMap.map` types. When json
  (on v13) handed jsonedit (on v11) a map, jsonedit's terms were marked until it moved to
  v13 too. csvedit met the same through csv bundled inside convert, and fixed it by grafting
  csv directly, after about 15 probes. Phase 9's "copies need not agree" holds until a
  sealed value crosses between them. The message names the types but not the graft paths.
- **Merges after the post-phase-10 fixes:**
  - jsonedit's `Model` conflicts were in the alias's one-line doc comment, which every
    proposal extended. The fields themselves merged.
  - csvedit's model is an unnamed 11-field record, so every proposal rewrote it whole
    (`rewrite type` on the whole record). Its merges were the costliest: $1.22 over 3
    merges, up to 50 turns.
  - The launcher's two renames of one function (to `step` and to `advance`, each
    wrapping it) were combined by hand into a chain.
- **What workers still fix by hand:**
  - a field added to a record type: `rewrite type` changes the annotations, but every
    record literal needs the new field (DT: about 20 files in csv, and more in each
    dependent);
  - whole-value `==` once a model holds a sealed map;
  - `status` output of 100–500 KB, mostly dependencies' tests;
  - a dependency app's model type can't be named, so the launcher copies it.

## Phase 12 (`runs/phase12`, 2026-11-26): usable apps — user stories, QA agents, bugs

Driving phase 11's editors in a browser showed the cause of "not super usable":
- every feature was in the models, and every scripted test passed;
- yet much could not be reached from the view: untitled boxes, a JSON tree whose selection
  filled nothing, no undo button, a header row shown twice, strings in doubled quotes;
- scripted runs send messages to `update`, so nobody had used the apps.

Before the run:
- `p37 use APP GESTURE…`: the view as text, with click by label, type by box, keys, ticks
  and expects;
- usage checks: `qa/` terms `{app, steps}`, run by `p37 qa`;
- `p37 board bug`;
- UI rules in the reference (titled boxes, verb buttons, visible state, no duplicate labels);
- a brief that says to use your app before proposing.

The run itself:
- **Requirements as user stories:** 7–11 per app, written as what a person does and sees
  ("click a header to sort by it; it shows ▲ or ▼; numbers sort as numbers").
- **QA agents (opus):** one per app, for the JSON editor, the CSV editor and the launcher
  with its games. Each turned the stories into usage checks and filed up to 8 bugs in
  round 1. Round 2 ran once the app's bugs were done, with up to 6 more.
- **Contributors** fixed the bugs, and each app's release train required `p37 qa` to pass.

Totals:
- 92 worker runs, $26.94, two hours. The orchestrator was stopped at the 2-hour limit on
  background commands, with 5 launcher bugs proposed but not merged and the launcher's
  train not run.
- 53 bugs, 48 of them fixed: 18 jsonedit, 16 launcher, 15 csvedit, 3 ui, 1 csv.
- 42 bugs came from the QA agents, 11 from contributors.
- Cost by kind: QA $5.08, bug fixes $14.13, merges $7.00, trains $0.73.

- **It worked.**
  - jsonedit v25: 18 usage checks pass. Its QA's round-2 verdict was "mostly yes": a
    person can paste, see the tree, find an error by line and column, edit, add, delete,
    undo and redo, search, bookmark, collapse and pretty-print.
  - csvedit v19: 17 usage checks pass. It has a sort mark, a filter by column, picking
    rows, add and remove column, export, group, and one header row.
  - The launcher's verdict was "partly": Lanterns and Prisms can be won from the screen
    alone, and the menu keeps your place. Orchard's coin cards were broken, and the
    settings were cosmetic.
  - Screenshots, before and after: `runs/phase12/screens/`.
- **QA agents find what tests did not.** Round 1 filed what a person hits first (missing
  controls, wrong labels). Round 2 found finer things: an invalid value dropped without a
  word, reformatting on every structural edit, an unmarked selection, and the old
  unclosed-quote parse bug, reaching the editor through a dependency.
- **`p37 use` showed titles as if they were visible.** In a browser a title is only a
  tooltip, so the boxes were blank. The player now shows a box's title as its placeholder
  too.
- **Open:**
  - a contributor filed a bug against `orchard`, which has no checkout here (retargeted by
    hand to `launcher`), so `board bug` should refuse a package that has no checkout;
  - duplicate and stale bugs: a QA's checks without bugs, after its cap, drew three
    duplicates, and bugs were filed against old dependency releases;
  - other bugs' failing checks distract every merger, so a check should be able to say
    "known failing, BUG-n";
  - `expect` is sensitive to indentation (three checks broke when ui's table indent
    changed);
  - the launcher embeds old editor releases until its train runs.

## After phase 12 (2026-11-30): real use of the play page

The user played phase 12's apps and could not leave a running game; text boxes lost the focus
after one key. Both were the player's (it rebuilt the page on every message, about 60 a second
while a game ticks). No QA agent could have seen them: `p37 use` sends messages straight to the
app. Now `p37 use --browser` and `p37 qa --browser` run the same gestures through the play page in
headless Chrome, and a person can file a bug from the page with a replay of what they did
(decisions, 2026-11-30). On phase 12's final jsonedit the browser fails 4 of the 18 usage checks
the command line passes, both causes real (a box the app clears on every key; undo by keystroke).

## Phase 14 (`runs/phase14`, 2026-11-30): agents own whole user stories

After phase 13 the user still found the editors confusing. Each screen passed every usage check
but was a wall of equally weighted controls that no one owned. Phase 14 gave three opus agents
one person's whole goal each: Maya tidies a contacts CSV (csvedit), Sam safely edits a JSON config
(jsonedit), and Priya turns a CSV of orders into JSON (both). Each story ran in three steps:
*live* (use the app in the browser as that person and write down where it fails them), *build*
(change whatever the story needs, removing things and crossing packages), and *again* (walk the
journey once more and give a verdict). A toolkit owner (`ui`, opus) read the three live reports,
planned the widgets (K-plan), reviewed every ui proposal, and removed what nothing used (K-tidy).
Then release trains ran. The cost was $26 for 41 runs over 5h20m.

- **The owners' notes read as usability reviews, not bug lists.** Sam's worst finding: after Add
  key, Apply value replaced the whole `timeouts` object, the exact breakage he feared, reached by
  the natural next move. On his second walk-through he found the same trap by another route
  (the value box for a container came first) and closed it there too. Maya counted 17 controls
  before any table existed.
- **All three verdicts are "yes, without help"**, with screenshots, and each names what is still
  awkward. All three name the same missing piece: the host has no clipboard, so the only way to
  copy the result out is select-all.
- **The toolkit shrank.** ui v27 removed 10 widgets that no app used: card, grid, modal,
  progress, selectList, statusBar, textInput, textArea, treeView and treeViewSel. It added
  field, tree, choice, hint and theme-only styling. No story-specific code is left in ui. In
  their again tasks, the story owners had each listed which widgets they used, and those lists
  decided what K-tidy removed.
- **What is still open** comes from the owners' "still awkward" lists. Undo labels use JSON
  pointers while the panel uses "a › b". Adding a key takes two steps. jsonedit carries dead
  state from older designs. The launcher must move to ui v27: BUG-89 has a fix proposed but not
  merged.

## Limits

- A functor applied in place, `(MakeBox M).unwrap`, cannot expose the result's abstract types:
  bind it to a name (a term, or `let B = MakeBox M in …`).
- No sharing constraints beyond what a sig's manifest types say (`type t = K.t` works; there
  is no `with type`).
- Higher-order functors (a functor taking a functor) are not tested. Nested `Pi`s print every
  parameter as `%param`.
- Recursive modules and mutually recursive terms across files are still cycles.
