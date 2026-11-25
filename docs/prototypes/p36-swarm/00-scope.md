# p36 — swarm

**Question.** What happens when several agents build software in arbor together: what works,
what breaks, and where does the friction come from? And can a harness show it well enough to
learn from?

p36 is p35 with a task board, releases, an orchestrator, a meta-analyzer and an observatory.
Last of p32–p36 (Notion: "Arbor: swarm stress-test plan"). Two tiny runs were made; the plan's
phased runs are ready to start (see "Running a phase").

## What was built

- **The board** (`$ARBOR_BOARD`, a directory per task).
  - `task`, `role`, `after` (prerequisites), `claim/by`, `proposal`, `done`, `comments`.
  - A claim is an atomic `mkdir`, so a task is claimed once.
  - `p36 board`, `show`, `claim`, `comment`, `propose`, `done`; `p36 friction TEXT`.
- **Releases.** `p36 release NAME` tags the head; `p36 graft PATH SRC@NAME` pins it.
- **New command-line pieces**, all found by runs:
  - `p36 rm`;
  - a real usage message;
  - `status` on a sealed dependency lists what it offers, by path and with named types;
  - a one-letter open name gets a type-variable hint;
  - `rename` accepts a destination path;
  - every event carries the command's exit code;
  - a conflicted term is written as `name.conflict` with its sides, and writing `name.p36`
    resolves it (before phase 2);
  - after phase 2: `_ ->` arms; `-F FILE` for free text; `board done --no-change`; a merge
    with a message is always a merge commit; `merge`/`rebase` print what each side did and
    the terms one side's work never saw; `p36 dependents [PATH]`, also listed by `release`.
- **The orchestrator** (`scripts/swarm.py CONFIG RUN_DIR`):
  - **Setup:** a registry party holding the host's declarations, a checkout per agent, and the
    board.
  - **Scheduling:** each idle worker gets the next open task its roles allow whose
    prerequisites are done.
  - **Disruptions** are ordinary tasks, injected when their trigger task is done.
  - **Retries:** an attempt that ends with its task only claimed reopens it, once, telling the
    next attempt how the last one ended.
  - **Rate limits:** a rate limit pauses the agent.
  - **Launch check:** each worker's tools are checked when it starts.
  - **Meta-analyzer:** after each phase it runs read-only on the run directory and writes an
    entry under Worked / Didn't / Evidence / Hypothesis / Suggested change.
  - **Gather:** `run.json`, plus the run's own `observatory.html` with the run inline, so it
    opens from disk.
- **The observatory** (`public/observatory.html`): one cursor over the run's events.
  - Tiles: tasks done, worker runs, cost, friction, tests failing at the end.
  - Swarm lanes: each worker's commands over time; task attempts as bars that open the
    transcript.
  - The board as it was at the cursor; disruptions appear when injected.
  - Tests per party, as small multiples of outcomes in status colours with glyphs.
  - Incrementality: rerun / reused / new per edit.
  - Merges, releases and grafts; a table of every command; friction; the meta-analyzer's
    notes.
  - **Merges** (after phase 2): a line per package with its contributors' clones beside it.
    Clones, rebases, proposals, commits and releases appear on it. Each merge is an arrow into
    the package's line, with a badge: ✓ clean, ◐ clean but one side never saw terms the other
    added, ⚠ conflicts. Clicking one shows what it changed and what each side did since they
    parted.
  - **Propagation** (after phase 2): the package graph at the cursor. Each edge is labelled with
    the version it pins: ✓ current, ◐ behind, ⚠ not a release. A table lists every pin,
    including those reached through another dependency. Scrubbing shows a release turning its
    dependents behind, until they move.
  - Gather records each party's releases, and the grafts every commit it made holds. These
    come from `p36 deps --json`, which is read only: it neither snapshots nor logs.

## The runs

Two Sonnet workers (`core`, `ui`), an Opus meta-analyzer. The tasks:

- T1: core writes a `Maybe` library and releases v1.
- T2: ui grafts the host and core@v1, and builds a button and a label with a fallback.
- D1, a disruption injected when T2 is done: core renames `withDefault` to `orElse` and
  releases v2.
- T3: ui upgrades to core@v2.

| Run | Outcome | Worker time | Cost (API-equivalent) |
|---|---|---|---|
| `runs/tiny` | T1, T2 done; D1 stuck (no way to delete a file); T3 never started | ~80 s | $0.27 |
| `runs/tiny2` (after fixes) | T1, T2, D1, T3 all done; the upgrade found the rename from `status` alone | ~80 s | $0.25 |

Open `docs/prototypes/p36-swarm/runs/<run>/observatory.html` to see either.

### Phase 1 (`runs/phase1`, 2026-11-25)

Four agents: Opus for `core` and `ui`, Sonnet for `engine` and `lanterns`. Eight tasks: core's
library, Dict and Random; ui's Html helpers and two widgets with an app; a grid engine and a
game-loop adapter; a minimal lanterns.

**Outcome:** all eight tasks marked done in about 5 minutes of wall time, $2.17 over 11 worker
runs. Every party ends complete with every test passing (19 tests).

**What went wrong:**

- **E1 lost three sessions to my config.** Its text said "graft the host" with no path. I fixed
  the text on the live board and reopened the task by hand (recorded in `orchestrator.jsonl` as
  `manual`).
- **A worker that stopped before claiming was restarted without limit.** The orchestrator now
  counts those attempts too, and marks the task blocked at the limit.
- **Release names stopped meaning anything.**
  - engine ran `p36 release engine` twice, moving that release, and never made a v1 or v2.
  - core released `core`, then `v1` again, which moved v1 under consumers that had already
    grafted it.
- **G1 was marked done without the engine.** `engine@v2` never existed, so lanterns built its
  game on the host and core alone. A task's stated dependency was quietly dropped, and nothing
  on the board caught it.
- **A test file that did not parse vanished** from `p36 test`, which still said every test
  passed. This is p32's finding 7, met for real.

The meta-analyzer's diagnosis was "the main failures were about naming and identity, not the
language". Fixed the same hour:

- `release` takes a version (numbered when omitted), never moves one without `--force`, and
  says how to graft it;
- `graft` with no arguments lists the checkouts beside yours and their releases, and its errors
  list them too;
- `p36 test` reports test files that do not build;
- failed commands are logged with their error;
- the orchestrator warns about a task that says graft without a path.

**Not yet fixed**, all in its notes:

- negative literals (`-3`) do not parse as an argument;
- no type aliases;
- `describe` silently replaces an unclosed change's description;
- `board done` does not check that a task's stated dependencies are grafted.

### Phase 2 (`runs/phase2`, 2026-11-25)

Six agents: maintainers core and ui (Opus), engine and lanterns (Sonnet), and two Sonnet
contributors, ana and ben, who work in their own clones and propose. Eight tasks and three
disruptions: Dict changes its representation (D1), `ui/button` takes a record (D2), and a
contributor checks every use of button (D3).

**Outcome:**
- **Everything done.** All eleven tasks and five merge tasks were done in about 4 minutes of wall
  time, for $2.89 over 19 worker runs.
- **Merging:** five proposals were merged by their maintainers, with **no conflicts**. The
  button conflict that was expected did not happen: the orchestrator ran U4's merge before D2
  began, so the two changes were never concurrent.
- **Releases:** ui reached v7, core v4, engine v2 and lanterns v3. No release had a failing
  test.

**What went wrong:**
- **Free text as shell words.** Three runs (17% of the spend) ended with their task open. The
  cause was evidence passed to `board done` or `describe` unquoted, containing `;` or
  parentheses. The shell check read those as compound commands and refused them, so the merge
  tasks M-C4 and M-U3 were left open after their proposals were closed.
- **No way to close without a change.** D3's "comment that nothing changed" route had no
  command to close the task. The retry proposed an empty change, which produced a
  fast-forward merge and a release (ui v7) with nothing new in it.
- **Vec written twice.** E4 looked for core's `Vec` 3 seconds before core v3 released one, so
  engine wrote its own. The plan's C4 question ("do they share one or write two?") was
  answered by timing.
- **D1 reached nobody.** The engine is still on core v2, and nothing can say who depends on
  the dict.

All of these were fixed after the run, except Vec (a config choice: E4 did not wait for C4).
Asked afterwards, `p36 dependents` also found that ui and lanterns (through the engine) are on
core's phase 1 `v1`, a commit that is no longer in core's history.

### Phase 3 (`runs/phase3`, 2026-11-25)

Six agents: core and ui (Opus), engine and lanterns (Sonnet), and two new packages, prisms
(Sonnet) and launcher (Opus). The work:
- catch-up tasks onto real releases;
- prisms, an extension of lanterns;
- achievements, and a proposal that makes lanterns emit game events;
- the launcher, which must ship with no marks;
- two breaking changes, each followed downstream: core renames `Vec` to `V2`, and ui's `tabs`
  takes a record.

**Outcome:**
- **Everything done.** All 7 tasks, 4 disruptions and 1 merge task were done in about 5
  minutes, for $3.13 over 12 worker runs.
- **The launcher shipped with no marks**, and 52 tests pass.
- **Both breaking changes were absorbed.** In each, the changer ran `p36 dependents` and named
  who would have to change, and the dependent followed with a recorded reason, in under 40 s.

**What went wrong:**
- **`p36 rename` on a type alias** moved the file but left the declaration's own name and
  every type annotation. core fixed five files by hand.
- **The launcher cost a third of the run** ($1.03, 62 turns). prisms exported no app, view
  or events, and nothing can embed one app's view in another (no `Node` map). So the launcher
  rebuilt prisms' game itself.
- **No way to see a dependency's terms.** `status deps/ui` on a directory says only that it is
  a directory, so workers read files instead.
- **Stale version numbers.** Task texts named version numbers ("release v1") that were
  already taken.
- **Propagation went one step and stopped.** The engine followed core to v5. Nobody told
  lanterns, which stays on core v4 and engine v3, and the launcher inherits eight stale pins
  through lanterns and prisms. The observatory's propagation view shows this at a glance; no
  worker noticed it.

Fixed after the run: `rename` works through the CST and the parser's scoping, and covers type
positions and a declaration's own name. `status` shows each dependency's version and what is
newer, and lists a directory's terms. The host gained `mapNode`/`mapSub`. A warning flags
release numbers in task texts.

**What a rename costs, measured.** On a copy of phase 3's core, renaming the type `V2` to
`Point` rewrote 5 files: changed at text, syntax tree and named, and at no level after. No
test reran (6 reused). Renaming the function `add` also changed 1 term at linked: the test
that calls it is an open term (its directory is wired from above), and an open term keeps its
free names as its interface until wired. From typed on, nothing changed.

**Extending a type it does not own:** prisms avoided the problem. lanterns' tiles are `Int`
codes, so prisms added new codes and tracked colour in its own terms. It needed no change to
lanterns and copied no code. The question returns once a game uses a declared variant.

### Phase 4 (`runs/phase4`, 2026-11-25)

The same six agents, testing phase 3's fixes:
- lanterns made embeddable, and prisms given an app;
- the launcher embeds both with the host's new `mapNode`;
- the engine renames `Vec` to `Pos` (and `vec/` to `pos/`) with the new rename;
- core renames `append` to `concat`. Then a release train: each maintainer, bottom-up, brings
  its package current using only what `status` says is behind.

**Outcome:**
- **Everything done.** All 4 tasks and 6 disruptions were done in about 5 minutes, for $2.58
  over 10 worker runs.
- **The train converged.** Every package ended on the latest release of every dependency,
  every term complete, every test passing (the launcher: 59 tests, no marks).
- **Embedding worked.** The launcher's rebuilt games are gone. It keeps each game's own model
  and passes messages to the game's own `update`, and its tests check that the embedded view
  contains the game's own view.
- **Rename worked as designed.** For the engine's `Vec` → `Pos`: text 1, linked 0, typed 0,
  and the declared name followed. For core's `append` → `concat`: one test rewritten, nothing
  changed from typed on.

**What went wrong:**
- **A version-label bug in phase 3's fix.** When two releases tag one commit (lanterns v5 and
  v6), `status` named the first tag and said "behind" after a correct graft. The launcher
  regrafted three times (63 turns, $0.97). Fixed after the run: a commit is named by its newest
  tag.
- **A rename does not travel.** Four packages each met `append` as an open name and found
  `concat` by comparing term lists by hand. Nothing said "renamed in core v6".
- **Packages reach core through other packages' grafts** (`deps/engine/deps/core/…`), so a
  core change reaches them when the middle package moves, and the error names only the deep
  path. lanterns grafted core directly. The launcher declined to, calling it "a second copy".

### Phase 5 (`runs/phase5`, 2026-11-25)

Ten times the size, built for contention:
- **orchard**, an original deckbuilder, whose 30 cards came from four contributors in clones;
- **two rival balance passes**;
- **a card's cost becoming a record** while proposals were open;
- **ui widgets and engine key bindings** from a contributor;
- **the launcher** embedding orchard, and a release train.

10 agents, at most 6 running at once. A checkpoint every 25 worker runs.

**Outcome:**
- **Everything done.** All 135 board entries, in 43 minutes, $21.14 over 89 worker runs.
- **Orchard:** v30 has all 33 cards, with 53 tests.
- **The launcher:** v7 embeds orchard, lanterns and prisms, with 123 tests and no marks.
- **The release train converged** again.
- **Conflicts at last:** 23 of 37 merges and 17 of 31 rebases had them, almost all on
  the two lists every card edits (`orchard/cards/all`, `test/cardsWork`). Agents resolved
  them from the `.conflict` files; nothing was lost.
- **The rival balance passes** came out as 7 conflicts, all cost changes. The maintainer
  chose QA's costs, kept one of the designer's, and said so on the board.

**The checkpoints earned their keep.** The second found that `merge` took a contributor's
clone as it was at merge time. That clone was often mid-rebase, so three merges brought
unresolved conflicts into orchard while printing "0 conflicts", and the conflicts compounded
(11 of 13 rebases failed). `p36` was rebuilt mid-run (recorded as `manual` in
`orchestrator.jsonl`):
- `merge` takes the head on the board's proposal;
- unresolved conflicts carried in are counted;
- `propose` refuses a head with unresolved conflicts.

The third checkpoint confirmed the fix.

**What went wrong:**
- **One maintainer was the bottleneck.** orchard ran 32 merges in a row for about 36 of
  the 42 minutes, at $13.63 of the $21.14. Merges grew from 33 s to 110 s. Writing all 30
  cards cost about $3.70.
- **Most merges added nothing.** A contributor's one clone served many proposals, so cards
  arrived early inside other merges. Each later merge still resolved the same list
  conflicts ("the 6th merge in a row with the same two conflicts resolved the same way").
- **Conflict files are hard to read.** Sides are unlabelled and their order changes from
  file to file. A criss-cross merge stacks several "before" sections. There is no "take
  ours".
- **The cost-type change took 141 turns ($1.23).** It made every open proposal conflict
  mechanically. Two merged cleanly while still written against the old type.
- **`release` misbehaves:** `--help` made a release, an unchanged head got a new version,
  and `graft` sorts releases as text.

The meta-analyzer's diagnosis: the shared lists turn every pair of proposals into a
conflict even when one contains the other, and long-lived clones turn a proposal into
"everything this clone ever did".

### Phase 6 (`runs/phase6`, 2026-11-25): phase 5 again, with the fixes

The same config, from the same starting point (phase 4's end), with phase 5's fixes in.
Three more fixes were made mid-run (recorded as `manual`):
- **After the first checkpoint:** `clone` and `rebase` take the source's last closed change,
  not its change in progress.
- **After a look at why merges were slow:** a list merge puts ours first, then theirs' new
  items.

| | phase 5 | phase 6 |
|---|---|---|
| board entries done | 135 | 135 |
| worker runs / wall time | 89 / 43 min | 89 / 49 min |
| cost (orchard's maintainer) | $21.14 ($13.63) | $21.54 ($14.15) |
| merges with conflicts | 23 of 37 | 32 of 37 |
| rebases (failed) | 31 (17) | 3 (1) |
| mean merge task | 55 s | 57 s |

**The fixes made the run correct, not cheaper.** No unresolved conflict was carried in, no
merge was empty, rebases nearly vanished, and `cards/all` never conflicted. Cost and time did
not move, and conflicts went up. Every proposal is now its own task's work on an older base,
and every one edits orchard's two tests in ways the list merge does not cover:
- `cardsWork` adds checks and also edits a check that lists every card's name: two lists in
  one term.
- `appWorks` pins the hand size and plays cards by position.

So every merge needed a hand rewrite of the same two tests, by one serial maintainer.
Contributors sat idle for most of the run.

**Where merge time goes** (M-K12, traced: 49 s, 24 turns):
- about 10 turns of fixed protocol in a fresh session (task, README, claim, describe, release,
  two closes, friction);
- about 6 turns resolving the test conflict;
- about 6 turns repairing a card that the list merge had placed by hash order (fixed mid-run).

**What would cut it**, by the meta-analyzer's diagnosis and the traces:
- merging proposals in batches, or more than one merging agent;
- a merge below the term: combine edits to different parts of one term (the friction: "A git
  line merge would have combined these cleanly");
- tests shaped per card;
- after a merge, type-checking terms added on one side, so a merged card written against
  the old `cost: Int` is flagged.


### Phase 7 (`runs/phase7`, 2026-11-25): phase 6 again, with merges below the term

The same workload, from the same starting point. The changes:
- `Treemerge` merges below the term;
- `merge` reports what it broke;
- merges are batched per package;
- the workload asks for per-card tests.

One more fix was made mid-run (`board done` closes the change: clones taken between a task
being marked done and its change being closed got an empty package). That rebuild crashed one
worker thread before its worker started (the binary was briefly absent). The task stayed open
and was picked up again.

| | phase 5 | phase 6 | phase 7 |
|---|---|---|---|
| wall time | 43 min | 49 min | **15 min** |
| worker runs | 89 | 89 | 62 |
| cost (orchard's maintainer) | $21.14 ($13.63) | $21.54 ($14.15) | **$12.10 ($4.97)** |
| merge sessions (their cost) | 37 ($11.71) | 37 ($12.52) | **9 ($3.27)** |
| merges with conflicts | 23 of 37 | 32 of 37 | **1 of 37** |
| failed rebases | 17 of 31 | 1 of 3 | 0 of 6 |
| friction reports | 43 | 47 | 13 |

**The one conflict is the one designed in:** the designer's and QA's balance passes set the
same cards' costs differently. Every other merge combined. A batch of 10 card proposals
merged with no conflict and nothing broken, at about $0.085 a card (phase 6: about $0.31 a
merge, nearly every one conflicted). The launcher shipped with 135 tests and no marks.

**What was left:**
- **The cost-type change was the most expensive task** ($0.98, 125 turns): 71 hand edits to
  change one field's type across 33 cards and their tests. A typed rewrite ("every `cost = n`
  becomes `cost = {base = n, perSeason = 0}`") is the obvious tool.
- **The balance passes skipped in-flight cards** ("greenhouse does not exist yet"), and the
  maintainer patched greenhouse by hand. Nothing tells a change about proposals that are
  still open.
- **A merge's "broke" list names every term that depends on a conflict** (about 60 for the
  balance-pass merge), not the conflicts. It should name the roots and count the rest.
- **Merge reports grow with the batch**, and dependency status is still hard to read.

### Phase 8 (`runs/phase8`, 2026-11-25): phase 7 again, with `rewrite` and open proposals in status

| | phase 7 | phase 8 |
|---|---|---|
| wall time / worker runs | 15 min / 62 | 24 min / 59 |
| cost (orchard's maintainer) | $12.10 ($4.97) | $12.45 ($5.20) |
| merge sessions / conflicted merges | 9 / 1 | 7 / 2 |
| the cost-type change | 177 s, $0.98, 125 turns | 167 s, $0.78, 84 turns |

**`rewrite` was found and used.** No task mentioned it; the maintainer read the README.
- **The cost change:** one command rewrote 30 fields across 30 terms, and listed what it broke.
- **Late cards:** the maintainer then used it card by card on proposals that arrived with the
  old cost (merge, rewrite, test). It also left a comment telling contributors how.
- **What it missed:** places that *read* the field. 28 test checks of the form
  `expect c.cost == N` were edited by hand.

**The rival balance passes** were settled when their batch merged: QA's costs, applied to
cards neither pass had seen ("B2, merged later, wins", commented on both). The orchestrator
then closed them with the wrong note ("already in orchard"); the outcome was right. It ran
"is this a new proposal?" before settling the finished batch. Fixed.

**Not a clean run.**
- `p36` was rebuilt several times during it, adding floats for the next phase (recorded as
  `manual`). Workers after about 14:00 ran the newer binary.
- The live watcher crashed when the binary was briefly absent. The orchestrator now waits
  for it.

**The meta-analyzer's new points:**
- the maintainer is still the expensive part ($3.84 and 288 turns of merging and D9, against
  $4.50 for all 30 cards);
- output size is now a cost (`status` and `test` print 50–100 KB once dependencies are
  grafted);
- merge cannot see that two proposals contradict each other, only each one against the head.

### Phase 9 (`runs/phase9`, 2026-11-25): a standard library and its applications

**What was built:** 10 maintainers and 6 contributors, 140 tasks and 6 disruptions, made:
- **libraries:** collections (an AVL map that became a red-black tree, sets, a heap, a queue,
  list helpers), text, parser combinators, JSON (parser, printers, paths), CSV, and conversion
  between them;
- **ui:** table, tree-view, text-area, toolbar, status-bar and split widgets;
- **applications:** a JSON editor and a CSV editor, both in the launcher's menu.

**Outcome:**
- **Everything done.** Every board entry, in 27 minutes, $35.62 over 194 worker runs.
- **Healthy at the end.** Each of the 10 packages ends complete, with every test passing and
  no dependency behind its latest release. Counting dependencies' tests, there are 50 in
  collections and 915 in the launcher.
- **Merging:** 121 merges, 36 with conflicts and 38 that the merge reported as breaking
  something. The most-conflicted terms are the ones many proposals touched:
  - `json/parse`, one term holding the whole grammar (12 conflicts);
  - csvedit's `app` and `Msg`, where every feature adds a message constructor and a case arm
    (17 between them).
- **Cost split:** contributors $17.29, merge sessions $12.07, maintainers' own tasks $6.26.

**Fixed mid-run** (four `manual` entries):
- **The seeded board's colliding ids:** phase 8's finished D1–D9 and T1–T11 made two
  disruptions fire as old tasks and dropped the release train. Moved aside, and setup now does
  it.
- **Text escapes:** `"\r"` was `"r"`, and csv's printer and tests agreed on it. Swapped in
  atomically, built elsewhere.
- **Clones inheriting a merge's conflicts:** a merge closes its change at once, so clones now
  skip conflicted changes.
- **A blocked task:** JED09 was unblocked once the dependency its generated text had not
  declared was released.

**What the run says**, from the checkpoints and the final entry:
- **Merging below the term does not save one term that many edit.** A grammar in one term,
  or a message type plus its case, conflicts whenever two proposals extend it. Stale copies of
  `json/parse` in proposals made the JSON merges the most expensive.
- **Contributors pick tasks in id order, so leaf packages starve.** text and parse tasks waited
  about 12 minutes behind other packages' ready work. The orchestrator should spread
  contributors across packages.
- **Batches change after being claimed**, so the record of what a batch merged disagrees with
  its text. Nothing is lost, because re-batching catches it, but it was reported at every
  checkpoint.
- **Integration tasks start too early.** `after` lists only a package's foundation task, so
  integration tasks start before the functions they use exist.
- **Command cost grows with the dependency closure:** `status` and `test` evaluate every
  grafted test on every command. The launcher, with the largest closure, is the slowest.
- **Floats, `#code`, `&&`/`||` and `let rec … and …` were all used**, including by the JSON
  number parser and the grammar's recursion.

## Findings

1. **The substrate held for a rename across two parties.**
   - core renamed with `p36 rename`, which rewrote its own test.
   - ui grafted v2. Its `status` showed the dangling `deps/core/core/maybe/withDefault` as
     open, `p36 status deps/core` listed `orElse` at the same type, and ui fixed one name in
     13.8 s.
   - No work was lost and nothing was overwritten: each party only ever changed its own line.
2. **The first run's failure was the harness's, not the substrate's.** Isolation took away
   deletion: the file tools cannot delete, and the shell runs only `p36`. Then a stale usage
   message made `rename` look absent. One missing capability stopped the dependency chain,
   and the orchestrator had no retry. All three are fixed (`p36 rm`, usage, reopen and retry).
3. **The meta-analyzer is the most useful part of the harness.** Both entries diagnosed their
   run correctly and proposed concrete, mostly right changes: rm, usage, status on a
   dependency, exit codes in events, rename's destination, named types. Most were done the
   same hour. Its one error was reading "rename does not exist" literally from a worker's
   friction.
4. **Friction reports and transcripts find different things.** Workers report what blocked
   them (no delete, `==` on `Node`, reserved words). The meta-analyzer, reading transcripts,
   finds what they did not notice: failed commands logged as no-ops, three rename attempts
   before the right form, one shell denial per session.
5. **Most remaining friction is at the edges.** Argument conventions, error messages that do
   not show the expected form, documentation that does not match the scoping rules, and the
   isolation's shell policy cost turns. The substrate's behaviours (an open name after an
   upgrade, types from a dependency) showed up but were not yet stressed. The second
   meta-analyzer: "a run with more hops is needed".
6. **`==` is unusable on the host's `Node`.** `Attr` has a function field (`OnInput`), so any
   `Node msg` might contain a function, and `==` is marked. Tests of views have to match on
   them or render them. This is p31's equality restriction, met at its most inconvenient spot.

## Playing what the swarm built

```sh
scripts/play.sh ../../docs/prototypes/p36-swarm/runs/phase5/parties/launcher play/phase5-launcher
open play/phase5-launcher/play.html          # or ?app=deps/orchard/orchard/app
```

Every app at the party's head is listed (`p36 apps` lists them natively). The launcher's
menu holds lanterns, prisms and orchard, each running inside it through `mapNode`.

## Watching a run live

```sh
python3 scripts/swarm.py runs/phaseN.json ../../docs/prototypes/p36-swarm/runs/phaseN --live &
open ../../docs/prototypes/p36-swarm/runs/phaseN/live.html
```

## Running a phase

```sh
cd prototypes/p36-swarm && eval $(opam env --switch=. --set-switch) && dune build
python3 scripts/swarm.py runs/phase1.json ../../docs/prototypes/p36-swarm/runs/phase1
open ../../docs/prototypes/p36-swarm/runs/phase1/observatory.html
```

`runs/phase1.json` is a starter for the plan's first phase:

- **Agents:** core, ui, engine and lanterns (Opus for core and ui, Sonnet for the others).
- **Tasks:** eight, building core, ui, a grid engine with a game-loop adapter, and a minimal
  lanterns.
- **Cost:** it will use a real share of a Max allowance, which is why it was not started
  here.
- **Later phases** add the plan's overlapping stories and disruptions to the same config
  format.

## Limits

- The tiny runs are two agents and four tasks: they test the harness, not the swarm. None of
  the plan's overlapping work (two agents on one package, proposals merged by a maintainer,
  conflicts) has run yet; the commands exist (`propose`, `merge`).
- No permissions beyond roles: any party can graft any other's checkout, and nothing stops a
  worker from editing outside its task.
- The observatory is a standalone page, not yet a window in the workbench. Showing it in the
  workbench (an iframe view) is a small step; serving files for it from this session was
  refused by the session's safety classifier, so the page reads its run inline instead.
- Lost-work and copy-detection metrics are not computed yet.
- The meta-analyzer runs only after a phase, not every N events.

## Build

From `prototypes/p36-swarm`: `eval $(opam env --switch=. --set-switch) && dune build && dune
runtest` (110 alcotest/qcheck cases); the orchestrator needs `claude` on the path and
Python 3.
