
## phase 6, checkpoint (2026-11-25 10:27)

### Worked
- Fast, cheap tasks. C6, E7, T6, T7, T9 and U9/U11 each finished in 10–35 s and cost $0.06–0.25. E8 went through propose → M-E8 → merge in about 25 s.
- The "a clone per task" fix holds. Each K task gets its own clone (`ana-on-orchard.K01`, `cy-on-orchard.K03`, …), and 16 K proposals have come in at about 20 s and $0.09 each with no reported trouble.
- The merge report from the last commit works as intended. On M-K01 it printed "0 conflict(s)" and listed what each side never saw (`+orchard/app … +orchard/test/appWorks`). With that, the orchard agent found the test that the clean merge had broken: "the hard-coded 3 was written before the merge. I'll tie the check to the card list instead." It then released v3.
- After the merge, `board done K01` suggested the next step: "note: M-K01 is still open; close it too".

### Didn't
- **The merge queue is piling up.** M-K02 to M-K16 are open, which is 15 merges, and orchard is the only agent that can do them. Orchard spent 64 s on O2 and only started M-K01 at t=…374. Four contributors are adding a proposal about every 5 s overall. B1/B2 only start once K10 is done, D9 once K20 is done, and O3 waits on K10. So the planned disruptions will arrive late and hit a long queue of proposals that don't have the D9 cost-record change.
- **U7, U8 and U12 have not started.** Only dee has the role `contributor-ui`, and dee has taken K04, K08, K12 and K16 instead. T8 depends on U7, U8 and U12, and T10 and T11 depend on T8, so the whole release train is stuck behind them.
- **A false conflict on M-U10.** dee's U10 clone was taken at t=277, while ui was still in the middle of U11 (done at 293). The clone showed `ui/grid  partial … ◌ uses incomplete ui/grid`, so it contained ui's unfinished grid. The merge then reported grid as added on both sides, and ui had to run `p36 resolve --ours ui/grid` by hand.
- **Language and CLI gaps** reported in friction.jsonl:
  - `_ :: more` does not parse.
  - There is no built-in list length.
  - `p36 run` accepts a `[Test]` as a message script.
  - status says "the latest is core" where it should give a version.

### Evidence
- orchestrator.jsonl:
  - O2 `end … seconds: 64.5` at …374.5; `start orchard M-K01` at …374.9.
  - `merge-task` lines for M-K02 to M-K12 between …320 and …368.
- board/: U7, U8 and U12 have only task/role/package, with no `claim/`. dee's runs are streams 005, 006, 016, 021, 025 and 031, all E/U10/K tasks.
- streams/006-dee-U10.jsonl, line 11: `ui/grid  partial`.
- streams/017-ui-M-U10.jsonl, line 27: `p36 resolve --ours ui/grid`.
- Friction from ui: "both sides had added grid independently, since the merge base predated it, and the two texts differed only by a type annotation on a let rec."
- streams/030-orchard-M-K01.jsonl:
  - line 13: the clean-merge report.
  - line 27: the fix to the hard-coded card count in appWorks.
- Friction from orchard:
  - "A cons pattern with _ as its head … fails to parse (expected ->, found ::)"
  - "p36 run orchard/app orchard/test/appWorks (a [Test], not a message list) ran without complaint"
- Friction from core: "release: the head is not released (the latest is core). Expected … v6"

### Hypothesis
1. **Merge queue:** one maintainer per package can't keep up with four contributors on 30 near-identical card tasks. The queue will keep growing until the K tasks run out. Every merge also touches `cards/all` and tests that count cards (appWorks), so each merge needs a test fix by hand, and the queue gets slower still.
2. **U7/U8/U12:** the scheduler gives dee tasks in order or by how many are ready, without looking at role fit. A task only dee can take loses out to tasks anyone can take.
3. **False conflict:** "a clone per task" copies the maintainer's live working tree instead of its latest release or committed head. Unfinished work from the maintainer then shows up as an addition on both sides when the proposal is merged.

### Suggested change
- **Harness, scheduling:** when picking a task for an agent, prefer tasks that only that agent's roles can take; with that rule dee would have taken U7/U8/U12 before any K task. Also cap open proposals per package, for example at 3: don't start new K tasks while the M-K queue for that package is over the cap. Or let the orchard maintainer merge several proposals in one task, e.g. `p36 merge` taking several PATHs.
- **Substrate, clones:** make the clone for a task start from the package's latest release, or at least its last committed head, not the working tree. If it does come from a working tree, the clone should say so.
- **Merge:** when both sides add a term whose bodies are equal apart from type annotations, merge them automatically, as already happens for identical text. At minimum, say "same up to annotations" in the conflict file.
- **Tests:** add `core/list/length`, or a built-in `#length` that works on lists, and point to it from the README. Tests then won't hard-code card counts, and `appWorks` can check against `length cards/all`.
- **CLI:**
  - `p36 run APP SCRIPT` should refuse a script whose type is not `[Msg]`.
  - The parser should accept `_` as the head of a cons pattern.
  - `p36 status` should print "the latest is v6" instead of the package name.

## phase 6, checkpoint (2026-11-25 10:29)

### Worked
- **Contributors are fast.** All 30 K tasks (K01–K30) were proposed by t≈…516. Each took 17–36 s and cost $0.09–0.16. Together with U12 and U7, that leaves no contributor work blocked.
- **dee did the ui tasks once the K tasks ran out.** U12 started at …484 and was proposed, merged by ui (M-U12, 16 s), and closed. U7 was proposed at …520 and M-U7 is open. U8 started at …523. So T8 can unblock soon.
- **L6 finished.** The launcher embedded orchard: 96 s, $0.76, 55 turns, the most expensive task so far.
- **The orchard maintainer's merges are careful.** Each merge closes with a clear summary, e.g. M-K02: "One conflict in test/cardsWork: kept both sides … test/appWorks broke because the merged hand has 5 cards and rainBarrel moved to index 4: fixed that … 7 tests pass".

### Didn't
- **Clones copy orchard's merge in progress.** Contributor clones taken while orchard was mid-merge arrived with an unresolved `cardsWork.conflict` and a failing `appWorks`. Each contributor then fixed these in their own clone. As a result, every proposal now also edits `test/cardsWork` and `test/appWorks`, so each later merge conflicts on the same two tests. The last checkpoint's hypothesis 3 (clone from the working tree) is confirmed, and it does more damage than predicted.
- **The merge queue is worse than at the last checkpoint.** Orchard has merged K01–K04 and is on M-K05. 26 merges are open, at about 32 s and $0.25 each, done one at a time. That is at least 14 more minutes and about $6.5.
- **The disruptions have not fired yet.** B1, B2 and D9 are still not on the board, because K10 and K20 only count as done once merged. M-K10 is about 5 merges away and M-K20 about 15. All 30 proposals use `cost: Int`, so D9 ("proposals … still open will need the same change") will land on about 10–20 unmerged proposals: the worst case.
- **Fixed-order tests break on every merge.** `appWorks` pins the hand size and picks cards by position, and `cardsWork` checks one names string. Every card merge breaks one or both, and the merge report doesn't say so.

### Evidence
- **Clones arriving broken (friction):**
  - ben-on-orchard.K21: "Checkout started with an unresolved cardsWork.conflict and a failing appWorks".
  - dee-on-orchard.K27: "Cloned orchard arrived with an unresolved cardsWork.conflict … Expected a clean clone."
  - ana-on-orchard.K28 and ana-on-orchard.K30 report the same (a stale hand size, 6 vs 7).
- **Timing of the K21 clone (orchestrator):** K21 started at …412.4, inside M-K02 (…405.2–…436.3). streams/036 line 15 shows the conflict that was pending at that moment: `p36 resolve --ours orchard/test/cardsWork`.
- **Merge costs (orchestrator):** M-K02 31.1 s/$0.25, M-K03 34.4 s/$0.26, M-K04 33.6 s/$0.26. `merge-task` M-K21 through M-K30 were created between …434 and …508.
- **Disruptions not fired (board):** board/K10 and board/K20 have `proposal` but no `done`. No board/B1, board/B2 or board/D9.
- **Merges breaking tests (friction from orchard):**
  - On K03: "the merge report names unseen terms but not tests whose results change".
  - On K04: "Expected: the auto list merge to take both sides appended items and leave only the one changed item as the conflict."
- **launcher on reading dependencies (friction):** "status deps/orchard/orchard/play/script said no such term even though status deps/orchard listed it".

### Hypothesis
1. A clone made while the maintainer is between `p36 merge` and `p36 release` copies the merge conflicts and the broken tests with it. Each contributor's local fix then becomes a third competing version of the same test, so conflicts grow with the number of open proposals.
2. Disruptions keyed to "K done" wait on the merge queue rather than on contributor progress. So the test of the breaking change is decided by queue depth, not by the design.
3. The merge queue is one serial maintainer doing about 32 s of mostly the same hand work per card: append to `cards/all`, fix the names string, fix the hand size.

### Suggested change
- **Substrate:** clone from the package's latest release, not its working tree. Or refuse to clone while a `.conflict` is pending, with a message like "orchard is mid-merge; cloning v4".
- **Substrate, merge:** in a list-valued term, merge items appended on both sides and isolate only the item that changed on both. After a merge, rerun tests and print those that newly fail ("merge clean; 1 test now fails: orchard/test/appWorks").
- **Harness:**
  - Fire `when_done` disruptions on *proposal*, not on merge, or allow `when_proposed`.
  - Cap open proposals per package (about 3), so contributors wait instead of piling on.
  - Let the maintainer take several proposals in one task (`p36 merge P1 P2 …`).
- **Task text:** for O1, ask for tests that don't hard-code the card count or positions, e.g. find cards by name and compare against `cards/all`. This needs the list-length helper suggested at the last checkpoint.
- **CLI:** `p36 status deps/X/<term>` should show a term that `status deps/X` lists.

## phase 6, checkpoint (2026-11-25 10:47)

## phase 6, checkpoint (2026-11-25 ~10:47)

### Worked
- **Both mid-run p36 fixes landed and did what they were meant to.**
  - Clone and rebase now copy the last closed change, not one in progress (orchestrator line 158). Nobody has reported a broken clone since then.
  - List merges now put our items first and their new items after (line 190). Before that, K08, K09, K10, K12 and K14 each reported a card dropped mid-list that "silently shifted every Msg.Play index". From M-K17 on, no friction mentions cards landing mid-list.
- **The ui train finished.** M-U7 and M-U8 took about 20 s each, and T8 finished at …579 (15 s, $0.16).
- **Disruptions B1 and B2 fired and were absorbed.** They fired at …773, right after M-K10. ana and ben proposed within 34–48 s, and orchard merged both (M-B1 38 s, M-B2 55 s with 4 conflicts).
- **D9 fired at …1585, and orchard took it next** (…1603), before working through the rest of the queue.

### Didn't
- **Merges are getting slower and more expensive.** Each merge took longer and cost more than the one before:

  | Merge | Time | Cost |
  |---|---|---|
  | M-K05 | 35.5 s | $0.27 |
  | M-K10 | 49.5 s | $0.40 |
  | M-K19 | 72.4 s | $0.38 |

  From M-K13 on, every merge has had exactly 2 conflicts (`test/appWorks` and `test/cardsWork`). orchard rewrites both by hand each time, re-deriving the hand size, the out-of-range Play index and the names string. Since the last checkpoint, orchard has spent about 915 s and about $6 on merges alone.
- **The clone fix came too late to help.** All of K21–K30 were proposed by …516, before the fix at …606, so they still carry the stale edits to both tests. Every remaining merge will conflict the same way. D9 will also make each of them need a cost-record rewrite as well.
- **Agents are idle while one agent works.** Only orchard has worked since …827:
  - ana, ben, cy and dee have been idle for about 13 minutes.
  - ui has been idle since …579.
  - O3 has been unblocked since M-K10 (…784) and only orchard can take it. It is starved by the M-K queue, which has priority.
  - T10 waits on O3, D9 and K21–K30. T11 waits on T10.

  So the release train now depends on 10 more serial merges plus D9.
- **Tests pass when they shouldn't.**
  - In appWorks, "Play N does nothing" checks quietly changed meaning as the list grew. Play 18 became mulch and Play 21 became harvestMoon, and those checks still passed "only by luck".
  - In ui's merged test, `#show` prints every function as `<fn>`, so an OnInput message check passes with any function.
- **Conflicts are per term, not per line.** B1 and B2 edited different lines of the same check list and still conflicted on the whole term, so orchard had to rewrite each file from the three sides.

### Evidence
- **orchestrator.jsonl:**
  - Line 158 is the clone fix (…606). Line 190 is the list-order fix (…1283).
  - Lines 165–166 are B1/B2 firing (…773). Line 198 is D9 firing (…1585). Line 200 is `start orchard D9`.
  - Lines 150–199 are the M-K timings quoted in the table.
- **Conflict counts:** streams/067 through streams/075 print `1 conflict(s)` for M-K12 and `2 conflict(s)` for every merge from M-K13 to M-K20. streams/066 (M-B2) prints `4 conflict(s)`.
- **board/:** O3 has `after: O2 U10 K10`, all of which are done, but O3 has no `claim/`. T10 has `after: T8 O3 K01…K30 B1 B2 D9`.
- **Friction from orchard:**
  - K16: "every card proposal conflicts with every other … Play 18 … would still have passed".
  - B1: "A git line merge would have combined these cleanly."
  - K19 batch: "Play 21 went from out of range to harvestMoon, and the check still passed only by luck."
- **Friction from ui:** "#show … prints every function as <fn>, so a check that OnInput carries the right message passes with any function."
- **Friction from ben-on-orchard.B2:** "an Edit failed because the file had changed on disk after rebase."

### Hypothesis
1. What drives the cost now is the test design, not the substrate. appWorks and cardsWork store values that depend on the length and order of `cards/all` (a hand size, Play indices, a names string). With those in the tests, every card proposal conflicts with every other one, whatever the list merge does. Merge time grows because the tests grow by about one check per card.
2. The scheduler gives orchard's own tasks (O3, then D9) lower priority than M-* tasks. With one maintainer, that serialises the whole critical path (O3 → T10 → T11) behind the queue. Meanwhile 5 agents sit idle.
3. D9 landing before K21–K30 are merged means every remaining merge also has to rewrite each new card's cost as a record. Expect M-K21 onward to cost more than M-K20.

### Suggested change
- **Harness, scheduling:**
  - When an agent's own non-merge task is ready and is on the critical path of other tasks, rank it at least as high as a merge (here, O3 before M-K11).
  - Let another agent with the orchard role (or a second maintainer) take M-* tasks, so merges are not limited to one agent.
  - Let the maintainer merge several proposals in one batch (`p36 merge P1 P2 …`).
- **Harness, stale proposals:** after a substrate fix like line 158, offer `p36 rebase` to open proposals made before it, or re-run them, instead of merging their stale edits to the tests.
- **Task text (O1/K*):** have the tests find cards by name and check the hand size against the length of `cards/all`. Tell contributors to add a separate test per card rather than edit the shared appWorks and cardsWork.
- **Substrate:**
  - Within a conflicted list term, fall back to a line-level three-way merge before declaring the whole term in conflict.
  - After a merge, rerun the tests and list the ones that newly fail or pass.
  - Give `#show` some way to test a function-valued Attr, for example by applying it to a sample value.

## phase 6 (2026-11-25 11:13)

## phase 6, end (2026-11-25 ~11:12)

### Worked
- **Every task finished, and the release train reached the end.** T11 released the launcher as v7 with lanterns v8, ui v17 and orchard v36. In its words: "every term is complete with no marks, and all 123 tests pass", including a 35/35 scripted run. O3 added a ui dependency to orchard (cards drawn with `deps/ui/ui/card`), and orchard ended with 53 tests passing. T10 had nothing to do because O3 had already updated orchard's dependencies.
- **D9 (the breaking change) landed in a single task:** orchard v25, `cost : {base, perSeason}`, a new `costOf`, and 22 tests passing.
- **The orchard maintainer fixed stale proposals correctly.** All ten post-D9 merges (M-K21–K30) still used `cost = N`. Orchard spotted each one, rewrote it as a record and closed it, and every merge ended with `p36 status` exiting 0. No bad card reached a release.
- **The two mid-run p36 fixes held until the end.** The clone fix is at orchestrator:158 and the list-order fix at :190. After them, nobody reported a broken clone or a card inserted mid-list.

### Didn't
- **The breaking change hit 10 unmerged proposals, and the merge didn't flag them.** Every M-K21–K30 printed `2 conflict(s)`, both in the tests. Each stale card was listed as a "clean add" even though it no longer type-checked against the changed `Card`. Orchard found each one by reading the files.
- **Merges kept getting slower and more expensive to the end.** M-K21–K30 took 69–122 s and $0.38–0.53 each, 989 s in total. All 32 merges (M-K*, M-B*) cost about $11.8, roughly 3× what the 30 K proposals cost to write (about $3.5).
- **One agent did most of the phase alone.** Orchard was the only agent working from about …827 to …3018, about 36 of the phase's 48 minutes. ana, ben, cy, dee and ui sat idle. O3 was ready from …784 but only started at …2852.
- **D9 was mechanical work with no tool for it:** 108 turns, 158 s, $0.93. Orchard: "one field in 23 card files plus 17 test files … about 40 single-file edits". There was also no way to warn the open proposals ("the board takes one comment per task"). No K task has a `comments` file.
- **Reading sealed dependencies and test output was hard.** `p36 status deps/ui/ui/progress` returned "no such term" even though `status deps/ui` lists it (orchard on O3; launcher earlier). `p36 test` printed 109 KB with no summary.

### Evidence
- **orchestrator.jsonl:**
  - :198 D9 fires (…1585); :203 D9 ends (157.8 s, 108 turns, $0.93).
  - :205–223 M-K21–K30 timings.
  - :224–225 O3 (165.7 s); :228 T10 (50 s); :229 T11 (104 s).
- **Conflict counts:** streams/077–086 each print `2 conflict(s)`.
- **Friction from orchard on K22–K30**, the same complaint 9 times:
  - "the merge reported clean for orchard/cards/birdNetting, but it used the old cost shape … does not flag that a type the new term uses (orchard/Card) changed on our side"
  - K29: "resolving 57 lines by hand"
- **Friction from orchard on D9:** "With git, one sed over the tree would have done it."
- **Friction from orchard on O3:** "status deps/ui lists deps/ui/ui/progress, but p36 status deps/ui/ui/progress said no such term".
- **Friction from launcher on T11:** "p36 test printed 109KB … I had to save the output and grep it."
- **Final results:**
  - streams/087 "orchard … v36. All 53 tests pass"
  - streams/089 "released as **v7** … all 123 tests pass"
- **board/:** no `board/K*/comments` exist.

### Hypothesis
1. **Merge doesn't type-check what it adds.** It treats a term added on one side as safe even when a type it uses changed on the other side. For type drift, it is no better than a textual merge, and maintainer review is the only safeguard.
2. **Cost comes from the workload design.** Orchard's tests hard-code the card count and positions, there is one maintainer, and the trigger is "done means merged". Together these make every proposal conflict with every other one, push the breaking change behind the queue, and leave five agents idle. Phase 5's lesson was "orchard at ten times the size". Phase 6 repeated it, now with clean clones, and the cost of merging became the bottleneck.
3. **Large edits have no structural tool.** Without a typed rewrite for a schema change, the agent is limited to one file edit per turn.

### Suggested change
- **Substrate, merge:**
  - After assembling the merge, type-check terms added on one side against the merged types. Report them next to the conflicts, e.g. "+orchard/cards/seedSwap: no longer fits orchard/Card (cost: Int vs {base, perSeason})".
  - Rerun the tests and list those that change from pass to fail.
- **Substrate, CLI:**
  - Add a typed field rewrite, e.g. `p36 retype orchard/Card.cost 'n -> {base = n, perSeason = 0}'`, that updates every use.
  - `p36 status deps/X/<path>` should resolve any path that `status deps/X` lists.
  - Add `p36 test --summary` (or `--failing`) and make the summary the default.
- **Harness:**
  - Fire D9-style disruptions on proposal, or `when_proposed`, not on merge.
  - Let a maintainer merge proposals in batches (`p36 merge P1 P2 …`), or allow a second agent with the orchard role to take M-* tasks.
  - Rank a maintainer's critical-path tasks (O3) above queued merges.
  - Allow comments on many tasks at once, or let a breaking-change task notify every open proposal on the package.
- **Workload (O1/K* text):** require per-card test files and checks derived from `cards/all`, with no hand-size or Play-index literals. That removes the 2-conflicts-per-merge floor seen in M-K13–K30.
