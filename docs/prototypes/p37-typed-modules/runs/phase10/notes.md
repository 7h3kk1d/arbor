
## phase 10, checkpoint (2026-11-25 15:41)

### Worked
- Small, independent proposals merge cleanly in batches: M-ui-4 (UI4, UI5, UI1, UI3), M-text-1 (TXT01–03), M-parse-1/2/3, M-csv-1, M-convert-1 and M-collections-1 (COL03) all finished `done`, mostly in 15–20 s each.
- Contributors on sonnet finished in 15–45 s and 12–26 turns.
- When two proposals added the same term, the merge reported it properly: CNV02's merge gave `exit 1`, `"conflicts": ["convert/fromJson"]`, and listed the `here`/`there`/`unseen_*` sides.
- The `table-record` disruption (D5) was handled by ui in 36 s.
- Helpers written against a sealed sig (COL03 member, COL04 size, COL05 fromList) merged and passed their tests.

### Didn't
- **`p37 merge` crashes when both sides edit the same struct/sig.** Merging COL01 (remove) after COL02 (min/max) dies with `Invalid_argument(List.nth)`, exit 2, every time (also after COL04 and COL05). Nothing is merged and no `.conflict` file is written.
- **That crash blocks the whole package.** M-collections-2 is on its second attempt (stream 049: "COL01 still crashes the merge tool"). M-collections-3 (COL06, 07, 09, 08, 10) is queued and has not started. COL11 and COL12 (`after: COL01`) cannot start. collections has not released since COL0.
- **Nothing wakes ben to rebase.** The maintainer asked for it on board/COL01/comments, but ben's task already ended `proposed` and is now on COL13.
- **The crashed merge is missing from events.jsonl.** There are 0 events for merging `ben-on-collections.COL01`. It only shows in the transcript and in friction.
- **Type inference fails on let-bound calls to sig-generic helpers.** `let ki = map/toList IntMap mi` gives "expected map 0, found map Text", while the inline call works. In `let u = map/union IntMap a b` the value type stays unresolved, and `M.fold` needed explicit `@v @(M.map v)`.
- **Two tasks overlapped, which produced the convert conflict.** CNV04 (roundTrip) had no inverse to test against, so it wrote its own `convert/fromJson`, which then collided with CNV02's.
- **Dependents learn about new versions late.** json and convert grafted v1, then found the dependency was at v2 only when `status` said they were behind.

### Evidence
- **friction.jsonl:**
  - 5 (collections): "p37 merge of COL01 … crashed: Fatal error: exception Invalid_argument(List.nth), exit 2 … Expected a merge or a conflict file."
  - 9: "no p37 command … prints another checkout's term source … The merge still crashes after merging COL04 as well, so it is deterministic."
  - 6 (dee-on-collections.COL06) and 7 (eve-on-collections.COL10): let-bound inference failures.
  - 8 (dee-on-convert.CNV04): "convert had no inverse of toJson … needed a new convert/fromJson."
  - 3 (json), 4 (convert): grafted v1 and only later found v2; "Expected status deps to show type alias bodies."
  - 2 (collections): a comment line is printed as part of a check's text.
  - 1 (ui): `#show` prints `<fn>`, so testing handlers needs a hand-written walk over Attr.
- **board/:** M-collections-2/comments ("Leaving the task open until the merge tool is fixed or COL01 is rebased"); COL01/comments (the rebase request).
- **events.jsonl:** line 472 is the CNV02 merge with conflict `convert/fromJson`. Merges of COL02 (line 309), COL04 (356) and COL05 (477) are `exit 0`.
- **orchestrator.jsonl:** line 103 starts M-collections-2. Lines 119–136 queue M-collections-3 with 5 proposals, and it has no `start` yet. Stream 049 is M-collections-2's second attempt.

### Hypothesis
- **Crash:** the merge's per-member diff of a `struct`/`sig` term indexes by position. When both sides add members (COL02: min/max, COL01: remove), the member lists have different lengths and `List.nth` runs past the shorter one. This is the first phase where two proposals edit one module term, so earlier phases never hit it. The crash happens after the side summary prints and before the event is logged, which is why events.jsonl has no record.
- **Inference:** let-generalisation, or zonking the let's type, does not apply the strengthening of `M.map` against the module argument. Inline calls avoid it because the expected type is pushed in from the use.
- **Harness:** a merge task runs serially per package and retries the same failing step, so one tool crash stalls every later proposal for that package.

### Suggested change
- **Substrate:**
  - Merge `struct`/`sig` members by name rather than by position. Additions on both sides should union, and a same-name edit should become a `.conflict`.
  - Wrap merge in an exception handler that still writes the event (with `exit` and the error) and leaves the checkout unchanged.
  - Add a regression test: two branches each add a different member to MakeMap and Map.
- **Typechecker:** generalise or zonk let-bound results of applying a sig-generic function to a module, and add the COL06 and COL10 snippets as checks.
- **Command line:**
  - `p37 show PATH TERM`: read a term from another checkout.
  - `status deps`: print type-alias bodies.
  - `p37 eval EXPR`.
  - Leave comments out of check text.
- **Harness:**
  - When a merge exits ≥2, have the orchestrator move that proposal into its own task. That task asks the original author to rebase, and its merge only runs after the rebase. The other batches for the package keep moving.
  - Don't retry the same batch verbatim.
  - Tell agents whose grafted dependency gets a new release.
  - Have CNV04 depend on CNV02 (`after`) so it doesn't write its own fromJson.

## phase 10, checkpoint (2026-11-25 15:44)

### Worked
- **The pipeline kept moving around the COL01 crash.** The orchestrator reopened M-collections-2 (attempt 2). The collections maintainer merged COL02, COL04 and COL05 as v3 and released, without waiting on COL01. M-collections-3 then merged 15 proposals as v4 (37 tests, every term complete) in 85 s, and M-collections-4 merged COL26.
- **csv and convert drained.** M-csv-2 through M-csv-5 merged CSV03–CSV12. M-convert-2 and M-convert-3 merged CNV04, CNV02 and CNV03; the earlier `convert/fromJson` conflict was resolved by hand.
- **csv conflicts were resolved by hand.** csv merged CSV02's `csv/parse` conflict manually, keeping the quote-aware scanner and adding CRLF handling.
- **Contributors filed specific friction**, not vague complaints. 12 new entries since the last checkpoint.

### Didn't
- **COL01 is still not merged, and its dependents can't start.** The `List.nth` crash repeated in M-collections-3. The board now marks COL01 `blocked: left out of 2 merge batches`. Three comments ask ben to rebase, but nothing schedules ben to do it. COL11 and COL12 (`after: COL01`) have never started.
- **Batches are duplicated and keep growing.** Retried M-collections-2 kept adding new proposals (COL18…COL22) and ended up with 11. M-collections-3 then re-listed the ones attempt 2 hadn't merged and grew to 16.
- **Board state is wrong in two places:**
  - CSV07 was put in both M-csv-3 and M-csv-4. It is marked `blocked: left out of 2 merge batches` and also `done: merged into csv in M-csv-4`.
  - CSV02's `done` says "already in csv: merging it would change nothing (closed by the orchestrator)", although M-csv-3 actually merged it by hand.
- **The json task split caused a path collision that is happening now.** JSN01 made `json/parse` a term. JSN02 and JSN03 put their code under `json/parse/number` and `json/parse/string`, so `json/parse` is now both a term and a directory. JSN04 and JSN05 each wrote a self-contained `json/parse`. M-json-2 is currently stuck: `status` exits 1 with 1 broken term, and `rename json/parse/number json/read/number` exits 1.
- **Inference is still weak at the module boundary:**
  - mapValues (COL08) came in partial (`%param.map ?`) and needed a whole-fold annotation.
  - COL13 couldn't name a let-bound module's type inside a struct (`M.map`).
- **csv/Numbers (a type) and csv/numbers (a function) collide on macOS's case-insensitive filesystem.** The second write silently overwrote the first. CSV09 was merged anyway; I haven't checked whether csv lost the type.
- **`describe` after a merge** says "no change yet". The maintainer's post-merge fix to mapValues was then folded into the next merge with "(no description)".

### Evidence
- **orchestrator.jsonl:**
  - 151 `reopened M-collections-2`.
  - 175 shows the 11-item batch; 199 shows the 16-item M-collections-3 batch.
  - 234 `blocked CSV07`, but 250 `merged CSV07`.
  - 268 `blocked COL01`.
  - Lines 262–278 merge everything in M-collections-3 except COL01.
- **board:**
  - COL01/comments:3: "Left out again (M-collections-3) … still crashes … same proposal (526337c8), base v1".
  - M-collections-2/done: "(5 tries)".
  - COL11 and COL12 have no claim.
- **friction.jsonl:**
  - 13: "mapValues came in partial with result type %param.map ?"
  - 15: "crashes … for the third merge attempt in a row … I cannot read their checkout files".
  - 10 (ben-on-collections.COL13): "unknown type M.map (open M first)".
  - 11 and 17: describe after merge.
  - 14: CSV02's whole-term conflict.
  - 16 (ben-on-csv.CSV09): the case collision.
  - 18–21 (dee, cy, ben, eve on JSN02–05): "json/parse did not exist in my clone … may collide".
- **events.jsonl:**
  - 873: json `status`, `changed: ["json/parse","json/parse/"]`, broken 1, exit 1.
  - 897: `rename json/parse/number json/read/number`, exit 1.

### Hypothesis
- **The harness has no path from blocked back to the author.** `blocked` is only a label. The author's task ended `proposed`, so they never come back to it, and the merge tool can't produce a conflict to hand them.
- **Batching doesn't remove proposals already listed elsewhere.** A reopened task keeps accepting new proposals, so the same proposal (CSV07) lands in two batches. One merger then leaves it out and the board marks it blocked, even though the other batch merged it.
- **The json task bodies all say "in json/parse"** without saying whether that is a term or a namespace. Because contributors can't see each other's open proposals, each guessed differently. Separately, the store allows a name to be both a term and a directory prefix, and `rename` fails on that state.

### Suggested change
- **Harness:**
  - On `blocked` (or any merge exit ≥ 2), automatically post a `REBASE-<id>` task to the original author: `p37 rebase` + re-propose. Only re-queue the proposal once its base matches the package's current head. When the blocker resolves, release COL11 and COL12.
  - A proposal can be in at most one open batch.
  - Don't append new proposals to a reopened batch.
  - Clear `blocked` when a later batch merges the proposal.
  - Write CSV02-style closes from the merger's real outcome.
  - Make task bodies that share a term say so explicitly. For json: "`json/parse` is one term; add a case to it", or else list the paths (`json/parse/number`).
  - Serialise JSN02–05 with `after`.
- **Substrate:**
  - Refuse to create `X/` when `X` is a term, and vice versa.
  - Refuse names that differ only by case.
  - Make `rename` work out of a term-vs-directory clash.
  - Fix the per-position struct/sig merge (from the previous checkpoint). This is now the only blocker in collections.
- **Command line:**
  - `p37 show PARTY TERM`, so a maintainer can port a stuck proposal by hand.
  - `p37 board show ID --diff` for open proposals.
  - `describe` should apply to the last commit when there are no pending edits.
  - When a merge reports a term as broken, include the type error.
- **Typechecker:** infer a fold's result from an annotated accumulator (the COL08 case), and allow `M.t` of a let-bound module inside a `struct`.

## phase 10, checkpoint (2026-11-25 15:47)

### Worked
- **COL01 stopped holding up collections.** M-collections-4, M-collections-5 (COL14, COL15) and M-collections-6 (COL17) ran without waiting on it.
- **The red-black disruption (D1) was handled cleanly.** It took 83 s. collections v7 changed MakeMap to a red-black tree behind the same sealed Map sig. All 44 tests pass, and the only test change was a depth bound. `p37 dependents` confirmed that nothing outside collections uses map/Tree. Sealing worked as intended.
- **csvedit merges went through.** M-csvedit-1 and M-csvedit-2 combined the Msg/app/typedTable conflicts from parallel UI proposals (36 tests pass).
- **json recovered from the `json/parse` term-vs-directory collision by hand.** M-json-2 moved the dropped code to `json/lex/number` and `json/lex/string`. M-json-3 combined JSN04 and JSN05 into a single grammar that returns Result.
- **Contributors are still quick and cheap:** 22–58 s and about $0.09–0.24 per task.

### Didn't
- **A merge drops a term without reporting a conflict.** Merging JSN02 and JSN03 reported 0 conflicts but dropped `json/parse/number` and `json/parse/string`, because `json/parse` is a term and a path can't also be a directory. Recovering cost M-json-2 122 s, 50 turns and $0.76.
- **The board closes ported proposals with a false reason.** JSN02 and JSN03 were closed as "already in json: merging it would change nothing", but they were ported by hand under new names. This is the same false close CSV02 got at the last checkpoint.
- **COL01 is still stuck, along with COL11 and COL12** (`after: COL01`). Nothing has changed: three comments, no rebase task, and ben has moved on to json and parse work.
- **Batches still grow without limit.** M-json-4 has 11 proposals (JSN06…JSN17) and M-csvedit-3 has 7. JSN12 had to use `[Text]` for paths because JSN10, which it builds on, was still unmerged in the same queue.
- **Task order doesn't match what tasks need.** JSN08's round-trip property only covered null/true/false, because `json/parse` couldn't read anything else yet.
- **The test path in task templates is wrong.** Tasks say `PKG/test/NAMEWorks`, but packages keep tests in `test/`. This came up 5 times.
- **Conflict files remove the maintainer's own side.** csvedit could not edit `app.p37` until it ran `p37 resolve --ours`.
- **Case-pattern syntax costs a turn per agent.** There are no nested patterns and no `_ :: _`, and the error "mixes tag arms with list arms" is misleading. A parameter named `open` (a reserved word) gives a vague parse error. This came up 6 times.

### Evidence
- **orchestrator.jsonl:**
  - 352–353 `contained JSN02/JSN03`.
  - 359 M-json-2 took 122.6 s, $0.76. 413 M-json-3 took 98.2 s.
  - 399 M-json-4 batch has 11 items.
  - 368 and 411 cover the D1 disruption.
- **board:**
  - M-json-2/done: "Both merges reported 0 conflicts but silently dropped the new term".
  - JSN02/done and JSN03/done: "already in json: merging it would change nothing".
  - COL11 and COL12 have no claim.
- **parties/json/.arbor/events.jsonl:**
  - 36: `merge` gave `exit 1` with `conflicts: []`.
  - 44–45: `rename` gave `exit 1` both times.
  - 46: `rm` deleted the term along with the directory.
- **friction.jsonl:**
  - 24 (json): "reported a clean merge (0 conflicts) but silently dropped json/parse/number … p37 rm json/parse … deleted json/parse.p37 too".
  - 25 (csvedit): "the .conflict files had removed my side".
  - 27 (cy-on-json.JSN08): the round-trip property covered only null/true/false.
  - 30 (ben-on-json.JSN12): "JSN10 json/Step path type is unmerged".
  - Test path wrong: 8, 12, 27, 28, 34. 34 (parse): "as the reviewer I had to check whether the path difference was a defect".
  - Case syntax: 12, 28, 29, 30, 31, 33.
  - 32 (json): a whole-term conflict where the two sides return different shapes.

### Hypothesis
- **The dropped term.** The merge applies tree changes per path. When one side adds `X/y` and the other has a term at `X`, the merge resolves that silently, either by last-write-wins or by skipping. It never runs the term/directory clash check, so it reports no conflict. The `contained` check then compares the remaining tree, finds nothing new, and closes the proposal.
- **Stalled dependents.** Contributors start from the last release, not from what is queued. So whenever tasks build on each other (JSN10 → JSN12, a parser before its round trip), the later task works against a stub.
- **The test path** is fixed text in the task template. It never looks at where the package actually keeps its tests.

### Suggested change
- **Substrate:**
  - Make a term-vs-directory clash during a merge a `.conflict` (or refuse the merge), never a silent drop.
  - Have `rm X` refuse to delete term `X` when the target is the directory `X/`.
  - Make `rename` work out of the clash.
  - Leave both sides readable in `.conflict` files, rather than removing "ours".
- **Harness:**
  - Close a proposal as `contained` only when the merge event shows its added terms present by name. Otherwise use the maintainer's `done` text.
  - Cap batches at about 4 proposals. Put dependent tasks (JSN10 → JSN12, a parser → JSN08) in order with `after`.
  - Create the REBASE-COL01 task for ben now, and release COL11 and COL12 once it lands.
  - Fill in the test path in task text from the package's actual `test/` layout.
- **Typechecker / command line:**
  - Support nested patterns and `_ :: _`.
  - Give a specific error for a wildcard next to list arms.
  - Name the reserved word in parse errors (for example `open`).

## phase 10, checkpoint (2026-11-25 15:52)

## phase 10, checkpoint (2026-11-25 15:51)

### Worked
- **Big merges went through even though every proposal had gone stale.** M-parse-5 merged all 11 proposals (PAR05–PAR15) as v7. Each one had been written against Text errors before D2 changed `parse/Error` into a record, so the maintainer adapted every one by hand (65 tests pass, 167 s, $1.04). M-csvedit-3 merged 7 proposals (CED03–CED10) as v4 with 77 tests passing, but it took 282 s, 137 turns and $1.17. M-json-4 merged all 11 proposals (JSN06–JSN17).
- **Disruptions D2 (parse error record) and D6 (json duplicate keys) were handled cleanly.** Both maintainers ran `p37 dependents` first. D2's done note lists who has to change, including the in-flight proposals.
- **Small batches stay cheap.** text (M-text-2 to M-text-5) and jsonedit (M-jsonedit-1 to M-jsonedit-5) each took 15–57 s and $0.05–0.21.

### Didn't
- **COL01 is still stuck, along with COL11 and COL12.** The fix in commit 6c1e3b73 ("members merge by name") landed during the phase, but nothing re-queued COL01. It still has only the 3 old comments, a `blocked` label and no rebase task. COL11 and COL12 still have no claim.
- **The blocked/merged contradiction happened again**, the same bug as CSV07. JSN04 is marked `blocked: left out of 2 merge batches` and also `done: merged into jsonedit in M-jsonedit-3`.
- **False "contained" closes happened again.** CED03, 05, 06, 07, 08, 09 and 10, plus JED02 and JED03, were closed as "already in … merging it would change nothing". The maintainers had in fact merged them by hand.
- **Proposals are written against old dependencies and stale package heads**, and nothing warns anyone:
  - jsonedit contributors are pinned to json v4, whose parser rejects whitespace, while json has already reached v6. JED06 and JED10 worked around it instead of grafting.
  - JSN06 and JSN07 were written against the toy `json/parse` and had to be rewritten by hand.
- **Merges conflict on additive edits to types and cases.** Two proposals each adding a Msg constructor and an update arm conflict on the whole type and `app`. Changing the model record breaks every test that spells out the record type, and each one has to be fixed by hand (about 15 files in csvedit, 6 in JED10).
- **API drift went unflagged.** JSN10 uses `[Step]` paths and JSN11/12 use `[Text]`. Both merged cleanly.
- **`let H = MakeHeap O` fails** with "unknown type (open H first)". The fix, `open … as`, isn't documented in README.

### Evidence
- **orchestrator.jsonl:**
  - 504 `blocked JED04`, 513 `merged JED04`.
  - 490–499 `contained` CED03–CED10, JED02 and JED03.
  - 503 M-csvedit-3: 281.9 s, 137 turns. 569 M-parse-5: 167.1 s, 88 turns. 496 M-json-4: 164.4 s.
  - No COL01 event since line 268.
- **board:**
  - M-csvedit-3/done: "All 7 resolved by hand"; CED05/done and JED02/done: "already in …".
  - D2/done ("open proposals PAR05-PAR15 were written against Text errors").
  - COL01/comments has 3 lines, unchanged.
- **friction.jsonl:**
  - 35 (collections): `open … as`.
  - 36 and 45: json v4 whitespace.
  - 38: "JSN10 … and JSN11/JSN12 … disagree on the path type".
  - 39 and 43: "each new field required editing ~15 files".
  - 40: "Expected adjacent additions to a type and a case to merge".
  - 44: "11 proposals that all predated a type change … hand-fixed each one … ~10 round-trips".
  - 37 and 42: `dependents` can't tell which uses a change actually breaks; there's no way to run dependents' tests on an unreleased head.

### Hypothesis
- **Nothing in the harness wakes a blocked proposal.** Fixing the substrate doesn't trigger a retry, because `blocked` is never re-evaluated.
- **Both the double-batch bug and the false close are still live** because the last two checkpoints' harness changes haven't been applied yet. The orchestrator infers "contained" from the final tree rather than from the maintainer's outcome, so a hand merge looks like a no-op.
- **Merge cost grows with batch size times staleness.** A breaking release (D2, D6, or a model-record change) turns every queued proposal into manual rework. That is where the 100+ turn merges come from.

### Suggested change
- **Harness (now):**
  - Re-queue COL01 against the fixed merge, or post REBASE-COL01 to ben, and release COL11 and COL12.
  - Re-evaluate everything `blocked` whenever the substrate commit changes.
  - Apply the earlier fixes:
    - A proposal can be in only one batch.
    - Clear `blocked` once the proposal is merged.
    - Take `contained` from the maintainer's done text.
- **Harness:**
  - After a breaking release (D2 or D6) in package P, ask the authors of open P proposals to rebase before merging, or tell the merge task up front.
  - When a dependency releases, notify everyone pinned more than one version behind (json v4 → v6).
- **Substrate:**
  - Merge additions of different constructors to one type, and different arms to one case, without conflict.
  - Add a type-annotation rewrite (`p37 rewrite type OLD NEW DIR`).
  - Add `p37 test --against DEP@head` for dependents.
- **Docs/typechecker:**
  - Document `open F X as H` in README.
  - Make `let H = F X` work for module values.
  - Have task templates define a shared `Model` alias so tests don't spell out the record type.

## phase 10 (2026-11-25 16:07)

## phase 10, final (2026-11-25 16:06)

### Worked
- **COL01 got moving once the harness stepped in.** After the members-by-name fix (6c1e3b73), the harness posted a comment and re-queued COL01 as its own one-item batch, M-collections-7. It merged as v9 (46/46 tests). COL11 and COL12 were released right away and merged in M-collections-8 and M-collections-9 within about 80 s. This is the one-proposal path back from `blocked` that earlier checkpoints asked for.
- **D3 (split drops empties) was handled well by its owner.** text ran `dependents` first, added `splitKeep`, and its done note names json/paths and convert/unflatten. M-text-6 caught the semantic break in TXT12 (`lines` relied on split) and switched it to `splitKeep`.
- **Release trains T1–T10 drained the whole graph.** Every package grafted its latest dependencies and released: launcher went to v9 with 895 tests, csvedit to v5 with 542, json to v7 with 173. Packages with nothing to do closed cleanly (T1: "no change needed"). The trains are where D2's `parse/Error` record change finally reached csv, json, jsonedit and csvedit.
- **Single-proposal and small batches stayed cheap.** M-ui-6 took 19 s, M-collections-8/9 took 26–29 s, and the T-tasks for text, ui, parse and convert took 12–33 s.

### Didn't
- **Merging COL01 reported a clean merge, but the code was wrong.** Merging by name accepted ben's `remove`, which was written against the AVL `Node l k x h r` that D1 had already replaced with a red-black tree. The maintainer had to rewrite it as red-black deletion by hand.
- **The harness told the maintainer not to rebase, and that was wrong.** The comment on COL01 said "merge it as it is, no rebase needed", but the base was 8 versions old and crossed a representation change.
- **The false "contained" close happened again.** JED10 was closed as "already in jsonedit: merging it would change nothing" (orch 618) while M-jsonedit-6 was still running. It actually merged with 8 conflicts resolved by hand (orch 622).
- **D3 broke a caller without any warning.** json/paths broke when json moved to text v9. There was no type change and no release note. Only a test caught it.
- **Contributors couldn't read sealed dependency types.** `parse/Error` became opaque or a record, and `status deps` shows only "type". json, jsonedit and csvedit each had to `p37 open` the dependency to read one alias. That unfolds the dependency into the checkout, and there is no way to seal it again. csv guessed a constructor.
- **`test` and `status` output is far too large.** It includes every dependency's tests (34 KB to 100 KB+), and agents had to page through it to find their own failures.
- **LCH1 was the slowest task of the phase** (655 s, 72 turns). It re-grafted 3 times because jsonedit and csvedit released while it was running.
- **Batches still grew without a cap.** M-text-6 had 10 proposals. It was cheap only because text's proposals were independent.

### Evidence
- **orchestrator.jsonl:**
  - Re-queue and release chain: 620 `merge-task M-collections-7 [COL01]`, 634 `merged COL01`, then 635–636 start COL11 and COL12.
  - False close: 618 `contained JED10`, which comes before 622 `end M-jsonedit-6 done`.
  - Slowest tasks: 659 LCH1 took 655.5 s and 72 turns; 662 T4 (json) took 201.5 s and $0.87.
  - 610 shows M-text-6 with 10 items.
- **board:**
  - COL01/comments:4 "[harness] … merge it as it is, no rebase needed". `blocked.cleared-after-merge-fix`.
  - M-collections-7/done: "The proposal targeted the old AVL tree, so remove is rewritten as red-black deletion."
  - JED10/done vs M-jsonedit-6/done ("8 conflicts").
  - D3/done lists the users of split. T4/done: "text/split now drops empty pieces, so json/paths escapes with text/replace".
- **friction.jsonl:**
  - 49 (collections): "Merging COL01 reported 0 conflicts, yet its remove was written against the old AVL map/Tree … expected the merge to flag a member whose base type changed underneath it as a semantic conflict".
  - 53 (json): "text v8/v9 changed text/split … with no type change, so json/paths broke silently".
  - Can't read sealed dependency types: 50 (csv), 52 (json), 54 (jsonedit), 55 (csvedit).
  - Output too large: 48, 51, 54.
  - 51 (launcher): re-grafted three times.
  - 47 (jsonedit): 8 conflicts that only differed by an inline record type vs the `Model` alias.

### Hypothesis
- **Merging by name works at the wrong level of detail.** It compares each member's text against the base. It never checks whether the definitions a member uses (here `map/Tree`) changed on the other side, so a stale member counts as a clean addition.
- **The re-queue skipped the rebase on purpose,** because the crash was a tool bug. But that ignored the fact that the proposal's base had since gone through a breaking disruption.
- **"Contained" is still worked out from the tree at a moment the orchestrator picks,** not from the end of the merge task. Here it fired while the merge was still in progress.
- **Sealing hides type definitions as well as implementations.** So every breaking change to a dependency's type forces `open`, which works against sealing.

### Suggested change
- **Substrate:**
  - During a merge, mark a member as a semantic conflict, or at least as `stale`, when a type or term it references changed between the proposal's base and ours. COL01's `remove` against `Tree` is the regression test.
  - Treat "theirs changed an inline type to something equal to our alias" as no conflict (friction 47).
- **Harness:**
  - When re-queueing a blocked proposal, rebase it first if a disruption has touched its package since the proposal's base. Never post "no rebase needed" automatically.
  - Only emit `contained` after the batch's merge task has ended, and take the reason from its done text.
  - Cap batches at about 4.
  - While a task that grafts a dependency is running, hold that dependency's releases, or tell the task which version to pin (LCH1).
- **Command line:**
  - Have `status deps/X` (and nested `deps/a/deps/b`) print type-alias bodies and constructors for sealed dependencies. Read-only, with no `open`.
  - Add `p37 close` to undo an `open`.
  - Give `test` and `status` a `--own`/`--failures` flag.
  - Add a `release --note` that `status` shows next to "behind", so behaviour-only changes like D3 reach callers.
