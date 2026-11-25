
## phase 9, checkpoint (2026-11-25 14:34)

### Worked
- The pipeline runs smoothly. In about 165 s, 48 worker runs started. Each package owner finished its seed task (COL0, TXT0, PAR0, JSN0, CSV0, CNV0, all `done`). Every contributor run ended `proposed`, and 11 merge batches completed with nothing stuck or crashed.
- Merging works when two proposals clash. CNV02 and CNV04 both added `convert/fromJson`, and `p36 merge` reported it precisely (`conflicts: ["fromJson"]`, `broke: ["roundTrip (partial)" …]`, plus the `unseen_here`/`unseen_there` lists). The convert maintainer ran `resolve --theirs fromJson` and fixed `roundTrip` and its test, taking tests from 9 pass / 1 broken to 10 pass. Released.
- When a proposal joined a batch after its maintainer had already started, it was picked up again in the next batch rather than lost. COL07 went from M-collections-4 to M-collections-5, and CNV02 from M-convert-1 to M-convert-2. Nothing was merged twice.
- Only 15 of 465 commands failed. 12 of those are the normal `status` exit 1 while tests are still failing or indeterminate.

### Didn't
- **Phase 9's disruptions are being dropped without notice.** The board was seeded from phase 8 and still holds D1–D9, mostly marked done. Phase 9 reuses the ids D1–D6. When the `table-record` disruption fired as D5, `board/D5/task` still showed phase 8's "engine: core renamed Vec" and its old `done`. So the ui change (adding `selected` to table) will never run, and D1–D4 and D6 will be lost the same way.
- A batch's task text changes after its maintainer has claimed it. `board/M-collections-4/task` now lists COL06 and COL07, but the maintainer's `done` says "merged COL06". The board and the merge record disagree, and only the orchestrator's re-batching hides it.
- Several eligible task families haven't started: TXT01–20 (unblocked at about 30 s), PAR05–15, JSN01–17 and CSV01–12. All six contributors went to COL07–17 and CNV instead, so the collections maintainer is now working through a batch of 6 (M-collections-5).
- Task descriptions don't match the ui package's convention that every widget takes a tooltip first. UI4 and UI5 don't mention a tooltip, so the ui maintainer had to check each widget by hand. ui's merges cost about $0.45 each, against about $0.10 for a contributor run.
- `p36 rename` can't move a term into another directory, so the parse maintainer had to retype each file by hand: two refused renames and four `rm` calls.

### Evidence
- orchestrator.jsonl:87 `{"event":"disruption","id":"table-record","task":"D5"}`; `board/D5/task` reads "engine: core renamed Vec…", and `board/D5/claim/by` reads `engine`. In config.json, disruptions use ids D1–D6, and `board/D1…D9` already exist.
- orchestrator.jsonl:117 → 132 (COL07 listed in M-collections-4, then M-collections-5); `board/M-collections-4/done`: "merged COL06 (clean…) as v5".
- events.jsonl:368 (convert merge CNV02, exit 1, conflicts fromJson); :374 resolve --theirs; :394 tests 10/0/0/0.
- friction: cy-on-convert.CNV04 predicted it: "Open proposal CNV02 also adds fromJson-related terms, so the maintainer may see a name clash on merge."
- friction (ui): "Merging a proposal that misses a package convention (every widget takes a tooltip first) was silent… I had to read every widget to notice."
- friction (parse): "`p36 rename test/stringWorks parse/test/stringWorks`… refused with is not a name… four times." Matching commands: events.jsonl:151, :281 (rename, exit 1) and :313–320 (rm ×4).
- friction (convert): `status deps/csv/csv/Table` said "no such term" for a type alias, and they had to run `p36 open deps/csv` to read it.
- friction (text): a case with a `[]` arm and a `_` arm fails with "mixes tag arms with list arms".
- events.jsonl has 7 `friction` commands, but friction.jsonl has only 5 lines. The last two may be lagging or lost.

### Hypothesis
- The seed step keeps the old board alongside the chosen parties. Merge ids are numbered on from the existing ones (M-ui-4, M-collections-1…), but disruption ids are fixed in config. Writing a task into an existing done directory is treated as "already exists" and nothing is written.
- Adding to a batch just appends to a task the maintainer has already read. The task text is treated as editable even though the maintainer's view of it is frozen once they claim.
- The scheduler appears to fill free slots from whichever package spawned work most recently, rather than spreading across ready packages. This needs checking.

### Suggested change
- **Harness, now:** don't seed `board/` from the previous phase, or give each phase's ids a prefix (`p9-D5`). Fail loudly if a disruption or task id already exists or is already done. Re-post D5 by hand for this run.
- Harness: once a merge task is claimed, freeze its batch. Start a new `M-<pkg>-N+1` instead of appending, so the task text and `done` always agree.
- Harness: spread scheduling across packages (round-robin over ready ones) so text, parse, json and csv contributors start, and so jsonedit/csvedit (JED0/CED0) aren't held up behind them.
- Config: write package conventions into each task body (for ui, "tooltip first"). Or substrate: a `p36 convention` record that `merge` checks new terms against.
- CLI: let `rename` move a term to another path, like `git mv`; have `status` show alias bodies for deps without needing `open`; allow `_` as a catch-all in list cases.
- Harness: make sure every `friction` command reaches friction.jsonl (7 commands but 5 lines).

## phase 9, checkpoint (2026-11-25 14:36)

## phase 9, checkpoint 2 (since 14:34; orchestrator.jsonl:203–278)

### Worked
- The manual repair fixed the disruptions. Once phase 8's D1, D5 and T1–T10 were moved to `board-phase8-collisions/` and phase 9's versions were posted (orchestrator.jsonl:240), the ui maintainer ran D5 (`table-record`) and finished it in 36 s ($0.34). D4 (`csv-quotes`) fired and finished in 16 s.
- Work now reaches the other packages. CSV01–12 and JSN01–06 started, csvedit's seed task CED0 started, and M-csv-1/2/3 and M-json-1 finished.
- The board's retry worked. COL27 ended `open`, was reopened (attempts 1), and was proposed on the second run in 5 turns.
- 893 commands so far, 55 of them failed: 30 were `status` returning exit 1, which is expected while tests fail, and 12 were `merge` reporting conflicts. No worker crashed.

### Didn't
- **The `"\r"` escape silently becomes the letter `r`.** Four parties reported this separately, and in csv it got past the tests: `print` and its tests used the same wrong literal and agreed with each other. Only a round-trip test caught it. This is a substrate bug, not friction.
- **Batches still change after their maintainer has claimed them.** `M-csv-2` was claimed at 258.44 and CSV02 was added at 260.52. Now `board/M-csv-2/batch` lists CSV03 and CSV02, but `done` says "merged CSV03". CSV02 was re-batched into M-csv-3. The new `batch` file records the same mismatch.
- The collections maintainer is the bottleneck. M-collections-6 had 6 proposals and took 87 s, 55 turns and $0.70. M-collections-7 holds 10 proposals. The D1 red-black Map rewrite (posted at 289) has had no claim for 57 s or more, because it waits behind M-collections-7, and it will then rework Tree right after 10 merges have landed.
- Task text doesn't match the code it refers to. CSV03 names `csv/parse`, which doesn't exist (the contributor changed `csv/print` instead). JSN01 asks for the test at `json/test/…`, but the package keeps tests in `test/`. Maintainers had to decide whether these still met the task.
- Two different tests landed under the same name (`collections/test/unionWorks`, one for map and one for set). `merge` called it a content conflict, so the maintainer rewrote one of them by hand.
- Text (TXT01–20) and PAR05–15 contributors still haven't started. Only TXT0 and PAR01–04 have run.
- More friction notes are going missing: 21 `friction` commands but 17 lines in friction.jsonl, up from a gap of 2 to a gap of 4.

### Evidence
- friction from cy-on-csv.CSV11, ana-on-csv.CSV12, csv and cy-on-csv.CSV01: "The string literal \"\\r\" silently yields the letter r … print and its tests had \"\\r\\n\" and passed against themselves."
- orchestrator.jsonl:204–206 and :224 (CSV02 appended to M-csv-2 after its start, then moved to M-csv-3); `board/M-csv-2/batch` against `board/M-csv-2/done`.
- orchestrator.jsonl:235 (M-collections-6: 86.8 s, $0.697, 55 turns); :223 (M-collections-7 batch of 10); :229 (`map-redblack` D1 fired); :240 (manual re-post).
- friction from dee-on-csv.CSV03: "Task said to change csv/parse, but csv has no parse term"; from json: "JSN01 … json/test/NAMEWorks but the package keeps tests at test/".
- friction from collections: "Two proposals each added a test named collections/test/unionWorks … reports this as a content conflict on one term."
- Further friction: `status` output is too large (dee-on-collections.COL15, fay-on-collections.COL17 and ana-on-collections.COL27 report about 9 KB, truncated). Merge reports repeat absolute paths (collections). `as` is a reserved word but the error doesn't say so. Constructors and types need different paths (`heap/Tree` vs `heap/Tree.Node`). Lists have no `append`.

### Hypothesis
- The lexer passes unknown escapes through as the plain character instead of rejecting them, and tests written by the same author repeat the same mistake.
- The orchestrator adds to any merge task that isn't `done`, rather than to one nobody has claimed yet. The `batch` file is written from that same list, so it inherits the problem.
- Disruptions are queued behind the package maintainer's current batch, and nothing pauses new proposals for that package. So a large redesign arrives right after a pile of merges.
- Task templates are written against what the package was planned to look like, not against its actual checkout.
- The scheduler still works through families in the order they are declared rather than spreading across packages.

### Suggested change
- **Substrate, now:** make an unknown escape a lexer error, and support `\r` and `\t` properly.
- **Harness, now:** only add proposals to a merge task nobody has claimed. Once claimed, start `M-<pkg>-N+1`. Write `batch` at claim time and never change it.
- Harness: run a disruption before the maintainer's next merge batch, or hold new proposals for that package until it's done. Report how long each disruption waits to be claimed.
- Harness/config: before posting a task, check the term paths it names against the package checkout, and flag any that don't exist. Take the test directory from the package's layout.
- CLI: when two sides add the same term name and the definitions don't depend on each other, have `merge` report a name collision and offer `resolve --rename-theirs NEW`. Give `status` a short form showing a count per term, with full detail via `--tests`. Use short party names in merge reports.
- Harness: find the 4 missing friction lines; write them to friction.jsonl as soon as each `friction` command runs.

## phase 9, checkpoint (2026-11-25 14:41)

## phase 9, checkpoint 3 (since 14:36; orchestrator.jsonl:279–422, events.jsonl ~1040–1362)

### Worked
- **The `\r` escape bug was fixed during the run.** `p36` was swapped in place with `\r \b \f \0 \xHH` escapes (orchestrator.jsonl:344, commit b67c1820). No worker crashed when the binary changed.
- **The long-delayed packages ran.** Their seed tasks finished: CED0 (36 s), JED0 (41 s). Their maintainers then completed M-csvedit-1/2, M-jsonedit-1 and M-json-2/3/4.
- **Disruptions are firing properly now.** D1 `map-redblack` finished, though expensively (184 s, $1.00, 60 turns). D2 `parse-errors` finished (97 s, $0.61). D6 `json-objects` fired at :422. The T1 and T7 follow-up tasks ran in 10–23 s.
- **Retries recovered every task that got stuck.** JSN10, JSN12, JSN13 and JSN14 all ended `open`, were reopened, and ended `proposed` on the second run in 9–12 turns.
- **The friction gap shrank.** There are 43 `friction` commands and 41 lines in friction.jsonl, so the gap is 2 (it was 4).

### Didn't
- **Task clones are copied from the maintainer's live checkout, so unresolved conflicts during a merge reach contributors.** Every contributor clone of json taken during M-json-3 (JSN07–JSN14) arrived with `json/parse.conflict`. The csvedit clones taken during M-csvedit-1 (CED08/09/10) arrived with `Msg`/`app` conflicts. As a result:
  - `status` never exits 0 for these contributors.
  - `board propose` refuses while the conflict is there. That caused four `open` endings and reruns, about $0.75 wasted.
  - Contributors resolved the maintainer's term themselves. For example, eve-on-json.JSN11 ran `resolve --theirs json/parse` (events.jsonl:1130). So each proposal now carries its own version of `json/parse`, which sets up the next conflict.
- **One term holding a whole grammar can't be merged.** JSN03–06 each rewrote `json/parse`, and every merge after the first was a conflict on the whole term. The maintainer ran `resolve --ours` three times (events.jsonl:1045, 1066, 1106). M-json-3 took 145 s, $0.86 and 50 turns.
- **Adding variants to one type always conflicts.** In csvedit, every proposal adds a `Msg` constructor and an `app` case arm. Every merge after the first conflicted, and the maintainer hand-wrote `app.p36` three times. M-csvedit-2 took 118 s, $0.57 and 57 turns.
- **`resolve --ours/--theirs` can't select a side** in a conflict that came with the clone: "sides not recorded". The json maintainer also reports that side 1 and side 2 are in the opposite order from what the README says.
- **TXT01–20 and PAR05–15 still have not started, about 640 s in**, though their only prerequisites (TXT0 and PAR0) finished at about 30 s. JED tasks are declared later and have already run, so checkpoint 2's guess that tasks run in declaration order is wrong.
- **Batches still change after their maintainer has claimed them.** Examples: M-json-3 gained JSN05 at :307 after the maintainer had started, and M-csvedit-2 gained CED07 at :339.

### Evidence
- events.jsonl:1064, :1084, :1107, :1118, :1129: `clone parties/json`, interleaved with the json maintainer's in-progress merge and resolve at :1039–1106.
- Friction quotes:
  - ana-on-json.JSN13: "the conflict not to be shipped in a task clone."
  - cy-on-json.JSN12: "board propose refuses while a pre-existing conflict in json/parse (not touched by my change) is unresolved; the only way to propose is to edit the maintainers term."
  - ben-on-json.JSN14: "resolve --ours/--theirs could not pick a side (sides not recorded as ours/theirs)."
  - eve-on-json.JSN11: "status separated conflicts that came with the clone from ones I caused."
- orchestrator.jsonl:362–383: JSN10, JSN12, JSN13 and JSN14 were reopened and rerun.
- Friction from csvedit: "rewrote app.p36 by hand three times… Expected… a union of variant additions." Also: "`p36 resolve --ours` deletes app.p36 content when there is a conflict."
- Friction from json: "file tools are confined to my checkout… Expected: … `p36 show PATH TERM`." Also: "p36 status listed 3 new proposals only after the last merge."
- dee-on-csvedit.CED08 and eve-on-csvedit.CED10: adding one model field meant "editing 8+ annotations across 5 tests". A type alias or row polymorphism would avoid this.
- Friction repeated from earlier checkpoints:
  - `_` arms aren't allowed in list cases (ben-on-json.JSN09, ben-on-json.JSN14).
  - Task text says `json/test/` but the package keeps tests in `test/` (JSN10, JSN13).
  - Lists have no append (parse).
  - `status`/`test` output runs to 30 KB (collections).
- `board/TXT01/after` = `TXT0`, `board/PAR05/after` = `PAR0`, and there is no `start` line for either family.

### Hypothesis
- `clone` copies the maintainer's working tree, not their last `release`. A maintainer partway through a batch therefore hands half-resolved conflicts to every new contributor.
- Two task patterns guarantee whole-term conflicts:
  - several tasks that each extend one large term (`json/parse`);
  - several tasks that each add a variant to one type (`Msg`/`app`).
- The scheduler probably favours packages that other packages depend on, or packages with recent merge activity. The text and parse leaf families never win a slot.

### Suggested change
- **Harness/CLI, now:** make `clone` copy the package's latest release, not its working tree. Failing that, refuse to clone while the source has `.conflict` files, or have `release` refuse while any exist.
- CLI changes:
  - Let `board propose` succeed when every conflict came with the clone and none touches a changed term.
  - Have `status` label conflicts as "came with clone" or "yours".
  - Let `resolve` pick a side by number (`--side 1`).
  - Label the sides in the conflict file as yours and theirs.
  - Stop `resolve --ours` from emptying a file's other content.
- Substrate: when both sides only add variants to the same type, or add case arms to the same function, merge the additions together. Add `p36 show <checkout|proposal> TERM` so maintainers can read the incoming side before merging.
- Config: split `json/parse` into one term per value kind before posting its tasks, or run the tasks that extend it one at a time. Give csvedit a `Model` type alias, so adding a field doesn't mean editing the annotation in every test.
- Harness: log every scheduling decision with the list of ready tasks, then switch to round-robin across ready packages. TXT01–20 and PAR05–15 have been ready for about 600 s.

## phase 9, checkpoint (2026-11-25 14:45)

## phase 9, checkpoint 4 (since 14:41; orchestrator.jsonl:423–575, events.jsonl ~1363–1776)

### Worked
- **The clone fix was swapped in during the run without problems** (orchestrator.jsonl:485, commit 517342b5). Clones and rebases now take the newest closed change that has no unresolved conflicts. Since then, no contributor has started with an inherited `.conflict`. Every json, parse and text contributor ended `proposed` on its first run.
- **The parse and text families finally ran.** PAR05–15 started at :467 and TXT01–13 at :518. Their runs are cheap and fast: 15–45 s, about $0.08–0.19 each, 12–24 turns. M-parse-3/4/5 and M-text-1/2 merged cleanly in 20–50 s.
- **D6 `json-objects` finished** (58.7 s, $0.48). All six disruptions have now run.
- **Proposals already in the package were closed automatically.** JSN07/08/09/11 got `contained` events (:431–434), with `done` set to "already in json: merging it would change nothing". Nothing was merged twice.
- **No friction notes are being lost.** There are 49 `friction` commands and 49 lines in friction.jsonl. At checkpoint 3 the gap was 2.

### Didn't
- **JED09 is stuck at `blocked` because of a dependency the board doesn't model.** The task needs `json/stats`, which is written by JSN16. JED09's `after` lists only `JED0`. The task ran twice, cost about $0.25, and was marked blocked at :462. JSN16 was merged and released in M-json-5 at :539, but nothing has reopened JED09. JED06 hit the same problem with `json/pretty`. That contributor wrote a local copy of `pretty` instead, so jsonedit now has a duplicate of a json term.
- **json merges are still the most expensive.** M-json-4 took 157 s, $1.07 and 55 turns; M-json-5 took 96 s, $0.80 and 53 turns. The cause is stale copies of `json/parse` carried in proposals, not real edits. Each proposal holds the same old version, so the maintainer resolved the same conflict with `--ours` again and again.
- **Additive type changes still conflict on every merge after the first.** This happened again in jsonedit (M-jsonedit-3, 3 rounds of hand-combining) and csvedit (M-csvedit-3: 147 s, 72 turns). Tests that write out the model record type in full break whenever a field is added.
- **Batches still change after their maintainer has claimed them.** M-text-2 was claimed at :556 and TXT06 was added at :557. `board/M-text-2/batch` lists TXT03, TXT04 and TXT06, but `done` says it merged only TXT03 and TXT04. TXT06 was moved into M-text-3 at :574. This is the fourth checkpoint to report it.
- **Scheduling:** PAR and TXT started only after the json and jsonedit contributor work ran out. They had been ready since about 30 s and waited about 700 s. That suggests leaf packages get no slot while any other family has ready work.

### Evidence
- orchestrator.jsonl:454–464: JED09 was reopened, ended `open` twice, and was then marked `blocked`. :539 shows `merged JSN16`. `board/JED09/after` = `JED0`. `board/JED09/blocked`: "`json/stats` doesn't exist yet … The board has no way to mark a task as depending on another."
- Friction from cy-on-jsonedit.JED06: "json v4 (latest) has no pretty … so I wrote pretty locally in jsonedit."
- Friction from json (two notes):
  - "JSN08, JSN09 and JSN11 conflicted on json/parse only because the proposal carried an old literal-only parse … Expected the merge to notice that their side equals an older ancestor of ours."
  - "the same json/parse conflict three times … the way git rerere would."
- Friction from jsonedit: "Msg and app conflicts on every merge after the first (3 rounds)". From csvedit: "every test hard-codes the model record type inline … introduced a shared Model alias."
- Friction from json: "p36 test output was truncated so I could not see my new test results". The json maintainer also reports that the side 1 / side 2 labels change from one merge to the next.
- Failed commands are fewer since the swap: about 40 in events.jsonl:1490–1776, compared with a dense run at :1090–1230 during the inherited-conflict period.

### Hypothesis
- Task `after` fields list only the package's seed task. Dependencies between packages (a jsonedit task needing a json term) appear only in the task prose. Once a task is `blocked`, nothing watches for the release that would unblock it.
- When a proposal is rebased, any term the contributor didn't touch keeps their base's copy instead of following upstream. So stale copies of a term are counted as edits, and they conflict at merge time.
- The batching race from checkpoints 1–3 is still unfixed in the orchestrator.

### Suggested change
- **Harness, now:** reopen JED09. Add the task ids that produce terms in other packages to `after` (JED09 → JSN16, JED06 → the task that adds `pretty`). Have the orchestrator retry `blocked` tasks after each release of a package they name.
- **Substrate:** when computing a proposal's changes, treat a term equal to any ancestor of the target's version as unchanged. That removes the stale-copy conflicts behind most of the json merge cost. Also record each conflict's resolution and reuse it automatically, like git's rerere.
- **Harness:** only add proposals to merge tasks nobody has claimed. This is the fourth checkpoint recommending it.
- **Config:** for the remaining TXT and later tasks, check every named term exists in the released version of the dependency before posting. Give each `*edit` package a `Model` alias from its seed task.
- **CLI:** keep the conflict labels (yours/theirs) the same on every merge. Have `p36 test` print a summary per test, with failures last.

## phase 9 (2026-11-25 14:56)

### Worked
- **The whole phase closed.** All 276 board tasks have a `done` file (140 phase-9 tasks plus phase-8 leftovers), and no worker crashed across 194 runs. The harness sent its final `meta-start` at orchestrator.jsonl:665.
- **The tail of the run went cleanly.** M-text-3 through M-text-6 and M-parse-6 merged without conflicts, in 30–80 s and for $0.07–0.43 each. TXT01–20 were each proposed on their first run, at 12–16 turns and about $0.08 each.
- **The release train (T2–T10) finished without breakage.** Every downstream package moved onto the new dependency versions with all tests passing and no marks:
  - T4 json absorbed D2's new `parse` error record.
  - T8 jsonedit adapted to it with `errorText` returning `e.message`.
  - T6 convert moved csv v1→v7 and json v1→v8, with no breakage.
  - T10 launcher reached 915 tests passing.
- **The manual reopen of JED09 (:615) worked.** It was proposed in 28 turns and merged in M-jsonedit-5 within 75 s.
- **D3 `split-empty` was handled well.** The text maintainer kept the old behaviour as `splitKeep`, checked `dependents` first, and moved the package's own users over to it. All six disruptions finished.
- **No friction notes were lost.** There are 51 `friction` commands and 51 lines in friction.jsonl.

### Didn't
- **Every launcher command took about 18–20 s, including `board show`.** Each command re-ran tests on an unchanged tree. At the same `before` hash with `changed: []`, every launcher event reports `reuse {"rerun":2,"reused":132,"new":130}`, so half the suite was treated as new each time. As a result:
  - LCH1 took 706 s and 79 turns, the longest run of the phase.
  - T10 took 238 s for only 13 turns.
- **The problem isn't limited to the launcher.** Across the run, 782 `board`/`status` commands with no change still evaluated new tests, against 140 that reused everything.
- **LCH1 started while the editors were still being worked on.** Its `after` lists only the seed tasks, `JED0 CED0`. It ran from orchestrator.jsonl:391 to :660 and grafted jsonedit and csvedit four times as they kept releasing (events.jsonl:1370/1406, 1499/1539, 1768/1809, 1982/1985). It shipped with jsonedit v5 and csvedit v4, and T10 then had to graft v7 and v5.
- **Batches still change after their maintainer has claimed them.** M-text-4 was claimed at :601 and TXT14 was added at :588, before the claim, which is fine. But M-text-5 gained TXT20 at :629, after its claim at :626; TXT20 was moved into M-text-6 at :637. This is the fifth checkpoint to report the race.
- **JED09 needed a person to unblock it.** The orchestrator never retried the `blocked` task on its own.
- **jsonedit still has its own copy of `pretty`.** The JED06 contributor wrote it locally, and nothing in the release train went back to replace it with json's version.

### Evidence
- events.jsonl:2029–2043: the launcher's `new`, `board show`, `board claim`, `status` and `graft` all report the same `reuse` with `"new":130`. The timestamps are about 18–25 s apart (for example 2033 at 289.6 and 2034 at 307.9).
- orchestrator.jsonl:
  - :391 LCH1 start; :660 LCH1 end ("seconds": 706.6, "turns": 79, "cost": 0.71).
  - :664 T10 end ("seconds": 238.2, "turns": 13).
  - :626 M-text-5 start; :629 TXT20 added to M-text-5; :637 M-text-6 created for TXT20.
  - :615 manual: "reopened JED09 … a dependency the generated task did not declare".
- `board/LCH1/after` = `JED0 CED0`. `board/LCH1/done`: "jsonedit v5, csvedit v4 grafted". `board/T10/done`: "grafted csvedit v5, jsonedit v7, ui v19 … 915 tests pass".
- `board/D3/done`: "new text/splitKeep keeps the old behaviour. dependents: no checkout uses text/split".
- Friction from json (:51): "status listed my json/Maybe as tested by dozens of tests inside deps/parse/deps/collections … misleading". Also: "I expected status deps/parse to show an alias body". Friction from ana-on-jsonedit.JED09: "board has no task dependencies, so the claim sat idle across attempts … p36 show is not a command".

### Hypothesis
- The test-result cache seems to be keyed on something besides the term and dependency hashes. It may be the checkout path, or it may be tests inside grafted dependencies, which would explain why the launcher pays for about 130 dependency tests on every command. Each command recomputes test status before running, so command cost grows with the size of the dependency closure, not with how big the change is. The launcher has the largest closure and is the slowest.
- `after` is generated from seed tasks only. So a task that integrates other packages starts as soon as those packages exist, not once their task families have finished, and has to keep re-grafting as they move.
- The batching race is still unfixed. M-text-5 shows the claim and the batch append landing within about 4 s of each other.

### Suggested change
- **Substrate, now:** key test results on (test hash, closure hash of every term it reaches). Share the cache across checkouts and across grafted dependencies. A command that changes nothing should report `new: 0` and skip evaluation entirely. `board`, `show` and `describe` should not compute test status at all.
- **Harness:** for integration tasks (LCH1, the T-series), set `after` to every task in the families they consume (all JED*, CED*), not only the seed. Retry `blocked` tasks automatically after each release of a package their text names.
- **Harness:** make the batch final when it's claimed. Write `batch` at claim, and send anything later to `M-<pkg>-N+1`. This has been reported at every checkpoint of this phase.
- **CLI:** make `status` count only tests in the party's own package by default, with dependency tests behind `--deps`. Show alias bodies for dependency types. Add `p36 show PATH` as an alias for reading a single term.
- **Config:** in the release-train tasks, say "replace local copies of terms that a dependency now provides" (for example jsonedit's `pretty` → `json/pretty`).
