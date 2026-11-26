
## phase 11, checkpoint (2026-11-25 20:02)

### Worked
- The csv pipeline ran without trouble. CS01–CS07 were proposed and merged in three batches (M-csv-6/7/8) with no conflicts. The merges took 32–40s and cost about $0.09 each.
- The sealed-collection workload is being used as intended. CS04 put a `TextMap` inside `csv/join`, CE03 added `filters: TextMap.map Text` and CE05 added `hist: {cur, texts: …}` to the models.
- jsonedit has a named `Model` type, so its type changes mostly avoid the bulk-rewrite trouble below. JE03 merged.
- `p37 dependents csv` gave the DT (table-name) worker a usable list of who would have to change.

### Didn't
- **The csvedit model is an unnamed 10–11-field record.** Every csvedit worker (fay CE02, cy CE03, ana CE05, ana CE06) ran `rewrite type '<entire record>' '<entire record + 1 field>'`. Each time it touched the same 17–18 terms and exited 1, because record literals (`app.init`, the setup in the tests) were left marked and had to be fixed by hand. Every proposal therefore rewrites every csvedit term. The maintainer is now resolving whole-record conflicts in `app.p37` and in tests annotated with an older record, one proposal at a time. M-csvedit-5 has been running for more than 100s, and M-csvedit-6 is queued behind it.
- **Adding a field to an alias.** In DT, `rewrite type` on the old record found nothing because it is written as `csv/Table`. `rewrite header '_, name = ""'` then failed on most terms ("no record field `header = …` found"). Running it again on a term it had already rewritten also exits 1. The worker concluded "The rewrite can't add a field" and edited about 20 source and test files by hand.
- **`==` on sealed types.** Whole-model and whole-table `==` tests broke as soon as a sealed map was added to the type. This happened in CE03, JE02 and JE03.
- **Output volume.** `status` lists every transitive dependency test, and `test` printed 496–497KB.
- **Batch drift.** CS01 was added to M-csv-6 after that merge had already started and slipped to M-csv-7. JE02 was in M-jsonedit-7 but failed to merge and was re-batched into M-jsonedit-8.

### Evidence
- events.jsonl had 27 commands with a non-zero exit at the time of reading:
  - Failed `rewrite type` on the csvedit record: lines 154, 189, 193, 379.
  - csv `rewrite header`/`rows` in DT: lines 249, 256, 261, 267, 280, 320.
  - Failed `merge` calls in csvedit (298, 371) and jsonedit (345).
  - Line 297: dee ran `p37 claim CV02`, which exited 2. The correct command is `board claim`.
- streams/017-cy-CE03 line 51: "rewrote 26 type(s) in 17 term(s) … Exit code 1". Line 56: `csvedit/app marked : {init: {…no filters…}`.
- streams/015-fay-CE02 summary: "rewrite type fixed every type annotation but left the record literals in `app` marked … along with the setup in the 12 tests that build a model"; "`p37 test` prints … about 500KB".
- streams/030 (M-csvedit-5): "Each test has an annotated model type that lacks one field."
- streams/027-csv-DT: "no type `{header: [Text], rows: [[Text]]}` written under csv"; "The rewrite can't add a field, so I'll edit each test file by hand." In the same run, `csv/addColumn : csv/Table -> … -> {header, rows}`: functions that build a table return an unnamed record type, not `csv/Table`.
- streams/017-cy-CE03 line 92: "⚠ (==) compares values without functions in them, not …TextMap.map Text".
- friction.jsonl:
  - dee JE02: "a sealed collection type is not comparable … A hint at that point would help."
  - ben JE03: "status prints a sealed IntMap value in full … contradicts never look inside a map."
  - ana CE05: "wished the rewrite warned about open proposals using the old type."
  - json and ana CS01: status output is "hundreds of lines".

### Hypothesis
Merge cost in this phase comes from types that are not named, not from the sealed maps themselves. The help text tells workers to give the type a name ("Give a record type a name … then adding a field…"). But the csvedit seed never had a `Model` alias, and no worker introduced one: each worker's task is one field, and naming the type would mean touching every term anyway. Even with an alias, the substrate has no operation that adds a field to every record literal of a type. So DT, the textbook case, still ended up as hand edits across about 20 files. Sealed types that `==` can't compare push tests into hand-written field-by-field comparisons. That will repeat every time a sealed map is added to a model.

### Suggested change
- **Substrate:** add `p37 rewrite add-field TYPE FIELD DEFAULT`, which inserts `field = DEFAULT` into every record literal whose inferred type is TYPE or its alias. Have `rewrite type` do the same for literals it would otherwise leave marked.
- **Substrate:** infer a constructed record's type as the alias when it matches the alias exactly, so `addColumn` returns `csv/Table`. Make a rewrite that has nothing left to change exit 0 with "already rewritten".
- **Command line:** when `==` hits a sealed type, suggest the collection's `equal`/`toList`. Show sealed values as an opaque value with its size, not as tree nodes. Have `status` collapse dependency tests to a count unless `--deps` is given.
- **Harness:** before the next csvedit task, seed a csvedit `Model` alias with all annotations pointing at it, or add a one-off task to create one. Freeze a merge batch once its maintainer has started. Make `p37 claim` an alias for `board claim`.

## phase 11, checkpoint (2026-11-25 20:11)

### Worked
- **csv, json, text, convert merges stay cheap.** M-json-5…8, M-text-7…9 and M-convert-4/5 each took 28–87s and $0.08–0.43, with no conflicts. For example, M-text-9: "TX03 and TX04, both clean with no conflicts".
- **The disruptions landed without trouble.** DM (weight-balanced Map, collections v12) and DQ (Queue keeps its size, v13) both finished with every test passing. The DQ worker used `p37 dependents collections/Queue` and correctly found only 2 real users: "only jsonedit and cy-on-jsonedit.JE05 … reach it only through the sig, so nothing of theirs should break".
- **Release gating holds.** csvedit's friction says "p37 release ran without checking status was done". But event 702 shows the release only went through at 651 passing and 0 failing (`"released": "v9"`), after status had failed at 677 and 688. The gate works; the worker just didn't trust it.

### Didn't
- **csvedit merges got worse, as the last checkpoint predicted.**
  - M-csvedit-5 took 216s and $0.55; M-csvedit-6 took 341s, $0.60 and 50 turns. csv merges take about 35s and $0.09.
  - Every csvedit merge conflicted in `csvedit/app` (events 511, 564, 605). Each one needed another `rewrite type` over the whole record (event 652, exit 1 again) and hand-stamping of the tests.
  - No csvedit `Model` alias has been added yet.
- **A named alias doesn't stop conflicts.** jsonedit has a `Model` alias, yet merges of JE04, JE05 and JE01 all conflicted (486, 542, 706). Two proposals each added a field to the alias and an entry to `init`/`view`, and the merge works on whole terms, so the maintainer hand-combined `Model`, `app` and `commit` every time. It is cheaper than csvedit ($0.10–0.15) but not free.
- **A launcher conflict is coming.** dee (LA01, event 683) renamed `launcher/play/update` → `launcher/play/step` and wrapped it. eve (LA02, event 643) renamed the same term → `launcher/play/advance` and wrapped it. These will collide in M-launcher-2 or M-launcher-3, after LA03's M-launcher-1.
- **Workers run no-op commands as workarounds.**
  - ana ran `rename json/uniqueScalars json/uniqueScalars` (501) to re-aim a test wire. It printed "1 wire now aimed …" yet exited 1.
  - ben ran `rewrite type 'x' 'x' test/shapeWorks` (532), apparently to force a re-check after a hand edit: "no type `x` written".
- **`dependents` and `release` output is huge.** collections: "printed about 40KB: every nested transitive graft … gets its own line saying uses nothing"; for Queue it was "about 180 lines … only 2 real users".
- **Versions drift.** collections went v11 → v12 → v13 within about 70s. LA02 grafted v12 (694) just before v13 was released (719), while TX05 grafted v13. ana (CE06): "my clone had csv v8 with no groupBy; I had to find and graft v12 myself".

### Evidence
- orchestrator lines 134 (M-csvedit-5 216.0s, $0.549) and 206 (M-csvedit-6 341.3s, $0.600, 50 turns), compared with lines 166 and 188 (M-text-7/8, about 30s, $0.09).
- Board done for M-csvedit-6: "Each merge conflicted only in csvedit/app … Restamped old model types in distinctNote and the new tests (p37 rewrite type)".
- friction (jsonedit): "Merge conflicts on Model/app/commit were all additive … had to hand-merge whole terms". Also: "both sides appended a field/line to the same record literal and view list".
- Failing `merge` events: 486 (JE04), 511 (CE01), 542 (JE05), 564 (CE04), 605 (CE06), 706 (JE01).
- events 643 (`rename launcher/play/update launcher/play/advance`, eve-on-launcher.LA02) and 683 (`… launcher/play/step`, dee-on-launcher.LA01).
- streams/044-ana-JS05 line 53 and streams/046-ben-JS06 line 68 show the two no-op commands.
- Of the 41 non-zero exits since the last checkpoint, about 31 are `status`/`test` reporting "not yet" on work in progress. Real failures and conflicts are hard to pick out of exit codes.
- friction (cy JE05): `Queue.empty` needs `@Text` in a record, otherwise "cannot infer recursive definition". friction (ana JE01): with a mutual `let rec`, the return type of the later function is left uninferred. JE01 took 205s, $0.49 and 53 turns.

### Hypothesis
Whole-term merging is now the main cost, more than missing names. An alias helps (jsonedit is about 4× cheaper than csvedit), but every feature task adds a field to the same alias, an entry to the same `init` literal, and a branch to the same `update`/`view`. Two proposals touching one term always conflict, however small and additive the edits are. The launcher tasks show a second form of the same thing: with no hook for "wrap update", each worker invents a rename-and-wrap, and the names differ. The no-op commands suggest workers have no explicit way to say "re-check this term and re-wire its tests".

### Suggested change
- **Substrate:** add a three-way merge inside record types, record literals and list literals, so that two sides adding different fields or elements merge without a conflict. Make `merge` say "conflict: both renamed X (→ step / → advance)" and offer to keep one name.
- **Command line:**
  - Add `p37 check [PATH]`, which re-reads, re-checks and re-wires tests. Make an idempotent `rename`/`rewrite` exit 0.
  - Have `dependents` list only the users by default, grouped by package, with `--all` for the transitive "uses nothing" lines.
  - Give `status` an exit code that separates "not yet" from an error, for example 1 versus 3.
- **Harness:**
  - Now: warn the launcher maintainer before M-launcher-2/3 that LA01 and LA02 both rewrote `launcher/play/update`, or send LA02 back to rebase onto LA01's `step`.
  - Before R9: give csvedit a one-off task to introduce a `Model` alias.
  - Pin the collections version contributors should graft once a disruption releases, or have `board claim` print each dependency's current latest.

## phase 11 (2026-11-25 20:31)

### Worked
- **All 52 tasks finished.** The release trains R1–R10 all released. Because the trains waited for the disruptions (R10's `after` = `R8 R9 GC7 LA01 LA02 LA03 DM DQ DT`), no train had a new version land partway through.
- **Trains with nothing to change stayed cheap.** R2 took 19s, R3 36s, R5 53s, R4 75s and R8 126s, at about $0.07–0.36 each. Each one grafted collections v13 (plus parse v9 and text v13 where relevant), found nothing to change, and released. Sealed sigs absorbed both collections disruptions (DM, DQ) downstream: every train reports "collections v11->v13: nothing to change".
- **The launcher conflict the last checkpoint predicted was resolved correctly.** M-launcher-2 merged LA01 and LA02 into a chain, "step (plays count) -> advance (scores) -> app.update (achievements)", with 951 tests passing.

### Didn't
- **DT's added field was paid for again in every package downstream.** csv `Table` gained `name`, and every downstream package that builds `Table` literals fixed them by hand:
  - R6 (convert) took 190s and 46 turns: "6 tests broke … Added name to table literals in 5 tests and set name = "" in convert/fromJson".
  - R9 (csvedit) added `name = ""` to 7 terms and 3 tests.
- **A transitive copy shadowed the direct dependency.** csvedit reached csv only through convert. After it grafted collections v13 and convert v9, the bundled `deps/convert/deps/csv` carried a different collections copy, so `columnOf` and `distinctNote` were marked with "expected collections TextMap.map, found deps/csv/deps/collections TextMap.map". The worker ran about 15 `status` probes into nested deps (events 885–906), plus a graft to collections v12 and back to v13, before grafting csv directly. R9 took 450s, 57 turns and $0.45.
- **The launcher hand-copies csvedit's model type.** In R10, `CsvModel` had to be rewritten to match csvedit's model, which went from v5 to v10 and gained `filters`, `gcol`, `hist` and `picked`. R10 took 553s of wall time for 24 turns. Friction: "There is no way to name the type of a dependency app init."
- **M-launcher-2 was slow.** It took 405s and 31 turns. The second merge hit a delete-vs-edit conflict on `launcher/play/update` and was fixed by hand (`rm launcher/play/update`, event 881).
- **Output volume is still the most common complaint.** Launcher: "p37 status … prints 160KB … dependency-behind lines are at the very end. I had to save it to a file and grep". json: "I scrolled to the bottom of the output each time". csvedit: ">100KB, hard to scan".

### Evidence
- orchestrator.jsonl:
  - R6: 190.0s, 46 turns.
  - R9: 449.6s, 57 turns, $0.452.
  - R10: 553.2s.
  - M-launcher-2: 405.4s, $0.211.
  - R2/R3/R5: 19–53s.
- events.jsonl:
  - 874: launcher `merge` of LA02, non-zero exit.
  - 881: `rm launcher/play/update`.
  - 888–902: csvedit runs `status deps/convert/deps/csv`, `status deps/convert/deps/csv/csv/columnIndex` and `dependents ../collections`.
  - 897/899: graft collections v12, then v13.
  - 903: `graft deps/csv …csv@v14`.
- board/R9/done: "its bundled csv carried a different collections copy than mine, so deps/csv/... map/set types mismatched".
- board/R10/done: "rewrote launcher/play/CsvModel to match (one file)".
- friction lines 14–17: json, launcher ×2 and csvedit, all of them status-size complaints, plus the transitive csv issue.

### Hypothesis
The trains cost nothing where dependencies are reached through sealed sigs (collections), and a lot where downstream packages build structural records themselves (csv `Table` literals, the csvedit model copied into launcher). Every structural field added upstream is fixed by hand in each dependent, because no add-field rewrite exists and a dependency's types can't be referenced by name. Nested grafts keep their own dependency copies, so the same package can appear at two versions with types that don't match. The message names the mismatched types but not the graft path behind them, so the worker debugs by hand.

### Suggested change
- **Substrate:**
  - When a graft brings in a package that is already present at an equal or compatible version, unify it with the direct dependency, or offer `p37 graft --dedupe`.
  - On a type mismatch between two copies, name both graft paths and versions, for example "deps/convert/deps/csv uses collections v11; deps/collections is v13".
- **Substrate:** let a package refer to a dependency's type alias by name (for example `deps/csvedit/csvedit/Model`), so launcher's `CsvModel` follows csvedit instead of being a copy. Also ship the `rewrite add-field TYPE FIELD DEFAULT` proposed at the earlier checkpoints, so one command can fix the downstream literals during a train.
- **Command line:**
  - `p37 status` with no path should print only the result line and a "deps behind: x vN→vM" summary first, with `--terms` and `--deps` for the detail.
  - `release` should print the version and test counts only.
- **Harness:**
  - When a disruption changes a record type, add a note to the trains of its direct dependents ("csv Table gained `name`: add `name = ""` to literals").
  - Order the trains so that a package's direct dependency is released before any package that bundles it (csv before convert before csvedit), and tell workers to graft every dependency they use directly rather than through another package.
