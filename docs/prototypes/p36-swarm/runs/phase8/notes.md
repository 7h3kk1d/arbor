
## phase 8, checkpoint (2026-11-25 13:53)

### Worked
- **Runs fast with almost no errors.** In about 135s, 21 tasks finished with no retries. Only 1 of about 400 commands exited non-zero (events.jsonl:203, `orchard status` during O2, which is normal work in progress). C6/T6/E7/T7/T9/U9/U11 were all done in 9–32s.
- **Appends to the shared list merge cleanly.** M-orchard-1 (still running) merged K01, K02 and K03 into `orchard/cards/all` with `0 conflict(s)` each. The result is `[seed, waterCan, sell, rainBarrel, beeHive]`, so same-position appends of different items merge by themselves.
- **Merge output tells the maintainer what each side missed.** It lists both sides and says "work never saw … (added here meanwhile)", so the maintainer knows what to check.
- **Status lists open proposals.** `p36 status` shows each open proposal and the terms it adds ("K02 adds orchard/cards/beeHive, …"). This sets up D9 (the cost-type change) to cover open proposals.
- **Tests avoid hard-coded counts.** O1/O2 met the "no hard-coded count/position" rule: `appWorks` takes `n` from `cards/all` and picks cards by name with `test/cardNamed`.
- **Batching works.** Batch merge tasks gathered K01–K12 into one M-orchard-1 run, and proposals arriving later started M-orchard-2.

### Didn't
- **Contributors spent effort warning about a conflict that never happened.** 8 of 10 friction entries (K04, K06, K08, K09, K10, K11, K12, K13) predict a conflict on `cards/all`. Each contributor spent turns checking for it. cy even read in the README that adding different items merges by itself and still expected conflicts.
- **Merged proposals stay on the open list.** After M-orchard-1 merged K01, status still shows "K01 (adds no new term)" under "open proposals … not merged yet". ui reported the same thing for U10/U12 (friction #1). It has now happened in two packages.
- **Text search is missing.** orchard wrote a recursive `#slice` substring search inside `appWorks` because there is no `#contains` and no way to query a Node (friction #7).
- **The maintainer double-checks every merge by hand.** For each clean merge it runs `board show Kxx` and reads the card file, which is about 4 tool calls per proposal. With 12 in the batch and 30 cards coming, M-orchard-1 will be slow and costly.

### Evidence
- **orchestrator.jsonl:** O1 took 62.9s/29 turns, O2 63.6s/29 turns. Contributor K tasks take 20–29s at about $0.10 each. merge-task M-orchard-1 batch grew to `["K01",…,"K12"]` at t=…729.83. The meta checkpoint started at …737.99, with M-orchard-1 at n=30 and K15/K16/K17 running.
- **streams/030-orchard-M-orchard-1.jsonl:** line 13 `merged …K01: 0 conflict(s)`, line 34 the same for K02, line 44 the same for K03. line 16: status `K01 (adds no new term)` is still under open proposals. line 38: `all.p36` = `([seed, waterCan, sell, rainBarrel, beeHive] : [Card])`.
- **friction.jsonl:** cy-on-orchard.K11: "README says adding items to a list merges on its own only when both sides add different items… I still expect conflicts." ui: "expected merged proposals to drop off that list, or be marked merged".
- **Not yet tested:** D9 (cost becomes a record, triggered by K20) and B1/B2 (conflicting balance passes, triggered by K10) have not fired. These are the real stress test for the "open proposals" and rewrite features.

### Hypothesis
- **Wasted friction.** Contributors reason from git ("one line, many editors, so a conflict"). They cannot see that merge in p36 works on list items and not on lines, and nothing tells them before they propose. That produces a lot of useless friction.
- **Stale open list.** The proposal list asks "is this proposal's head an ancestor of mine?" when it should ask "is it merged?". After a merge, the proposal's commit is reachable but the board task is not done yet, so the proposal shows as an empty "adds no new term" entry. That clutters the list a maintainer will rely on during D9.

### Suggested change
- **Status (substrate):** treat a proposal as merged once its proposed head is contained in HEAD. Drop it from the open list or label it "merged, board not closed". Never print "(adds no new term)" for a proposal that has already been merged.
- **Propose output (command line):** have `p36 board propose` (or `status` in a clone) do a dry-run merge against the upstream head plus the other open proposals and print "merges cleanly with K01–K12" or the expected conflicts. Contributors then stop guessing and stop filing friction about it.
- **Merge output (command line):** when `p36 merge` succeeds cleanly and tests pass, print the proposal's task title and the diff of changed terms inline. That removes the `board show` + Read calls the maintainer makes for each proposal.
- **Builtins (substrate):** add `#contains : Text -> Text -> Bool`, or a Node query helper in host, so tests don't hand-roll substring search.
- **Harness:** keep watching M-orchard-1/2 through B1/B2 and D9. If D9 lands while K13+ are open, check that the maintainer uses the open-proposal list to fix each `cost` record when merging.

## phase 8, checkpoint (2026-11-25 13:56)

## phase 8, checkpoint 2 (since t≈797, the last meta-end)

### Worked
- **The batch merge finished and every merge was clean.** M-orchard-1 merged K01–K12 with 0 conflicts and released orchard v3 (80.3s, 52 turns, $0.71). M-orchard-2, still running, shows `0 conflict(s)` on every merge so far (stream 045, lines 15–161). Appending to `cards/all` at the same time is no longer a risk.
- **Contributors handled the "only cards that exist yet" rule correctly.** B1 changed sapling and ciderPress and named well and greenhouse as "only open proposals K14, K24". B2 changed sapling and beeHive and named the same two as missing. All 26 tests pass in both.
- **L6 landed.** Orchard is embedded in the launcher (v6). It was the slowest task so far: 106s, 53 turns, $0.84.
- **ui's maintainer loop is cheap.** M-ui-2 took 17.8s and M-ui-3 is quick.

### Didn't
- **B1 and B2 conflict, and nobody can see it.** B1 sets sapling 3→2 and B2 sets sapling 3→4. Both now sit in the same batch, M-orchard-3 (`["K26","B1","K27","B2",…]`). When B2 ran `p36 status`, it showed the conflicting proposal only as `B1 (adds no new term)` (stream 044, line 39). The open-proposals list describes a proposal only by the new terms it adds, so a proposal that edits existing terms looks empty, the same as a proposal that is already merged.
- **Balance changes can't reach cards that are still in open proposals.** well and greenhouse exist only in K14 and K24, so B1 and B2 changed neither. Nothing records "well should cost 2 (or 4)" for the maintainer who merges K14 and K24 later.
- **The stale open-proposals list is still there,** now in two packages and three times: orchard after K01–K12, and ui after U8 (friction lines 18 and 27).
- **Status and merge output get longer as cards are added.** Every card test is listed as the tester of every card (K22, K23, K26). Each merge lists about 30 unrelated paths "never saw" (orchard friction).
- **Contributors keep warning about `cards/all` conflicts that don't happen.** The prediction is now in 21 of 27 friction entries.
- **The launcher had to unseal its dependency just to read it.** It found no read-only view of a sealed dependency, a `let` alias of a constructor path was refused, and `p36 test` truncated its output, which hid the failing check. That cost 4 non-zero exits (events.jsonl lines 341, 346, 349, 359).
- **D9 has still not fired.** Its trigger is K20 being done, and K20 is still in the M-orchard-2 batch. The cost-type change will therefore land while K21–K30 and B1/B2 are open: the hardest case, which hasn't been seen yet.

### Evidence
- **orchestrator.jsonl:**
  - line 131: M-orchard-1 done in 80.3s at $0.71.
  - line 137: L6 took 106.0s and 53 turns.
  - lines 127–128: B1 and B2 disruptions at t=809.6.
  - lines 139 and 141: B1 and B2 both batched into M-orchard-3.
  - line 135: M-orchard-2 started at t=813.7 and is still running.
- **streams/043-cy-B1.jsonl:50:** "well and greenhouse don't exist in orchard yet. They only appear in the open proposals K14 (`well`) and K24 (`greenhouse`). Whoever merges…"
- **streams/044-dee-B2.jsonl:49:** "sapling's cost raised from 3 to 4 and beeHive's from 2 to 3".
- **friction (dee-on-orchard.B2):** "status shows them but my clone cannot change them, so the pass will miss them once they merge. Expected a way to carry a rule onto pending proposals."
- **friction (launcher):** "p36 status deps/orchard/orchard/app said no such term while sealed … p36 test output gets truncated, so the failing check is hidden."

### Hypothesis
The open-proposals list in status answers "what new names will appear?", but the questions that matter now are "what will change?" and "does it collide with another proposal?". Because the list counts only added terms:
- an edit-only proposal (B1/B2) and an already-merged proposal (K01–K12, U8) look the same: "adds no new term";
- the real sapling conflict between two contributors is invisible until the maintainer hits it in M-orchard-3.

D9 has the same problem at larger scale: about 12 open proposals each add a card with `cost: Int`, and the list will say nothing about which of them need the record change.

### Suggested change
- **Status (substrate):** for each open proposal, list the terms it changes as well as the terms it adds (`B1 changes orchard/cards/sapling, …/ciderPress`). Flag any term that two or more open proposals change (`sapling: B1, B2`). Label proposals whose head is already in HEAD as "merged, board open" instead of "(adds no new term)".
- **Board (command line):** let a proposal carry a note for pending work, e.g. `p36 board propose B1 --pending 'K14: well cost 2; K24: greenhouse cost 4'`. Merge would show the note when the maintainer merges K14 or K24.
- **Status and merge output (command line):** collapse the "tested by" list when every test covers a term ("tested by all 30 card tests"). In merge output, collapse "never saw" to a count unless an entry touches a term the proposal changed.
- **Read-only view (substrate):** let `p36 status deps/X/term` show the source of a sealed term read-only. Have `p36 test` print the first failing check in full instead of truncating it.
- **Harness:** watch M-orchard-3 for how the maintainer settles sapling 2 vs 4, and whether it notices from status or only when the merge conflicts. Watch D9 for whether open K/B proposals get the `cost` record when merged.

## phase 8 (2026-11-25 14:13)

### Worked
- **D9 (cost becomes a record) landed in one pass, and `p36 rewrite` did most of it.** One command, `p36 rewrite cost '{base = _, perSeason = 0}' orchard`, rewrote 30 fields across 30 terms. That included well and greenhouse, which had been merged from K14 and K24 by then. It also listed every term the rewrite broke. D9 then left a comment on M-orchard-3 explaining how to fix the cards still in open proposals: "p36 rewrite cost … on the new card files, then fix the test checks by hand". The maintainer of M-orchard-3 followed it.
- **The maintainer fixed each card as it merged.** For each of K26–K30, M-orchard-3 ran a merge, then `rewrite cost … orchard/cards/<card>`, then a test of that card. That is 3 commands per card (events.jsonl:547–564).
- **The B1/B2 contradiction was settled and recorded.** M-orchard-3 noticed it ("B1 and B2 contradict each other: sapling 2 vs 4, well 2 vs 4, greenhouse 4 vs 6") and picked a rule: B2, merged later, wins. It applied well and greenhouse costs that neither balance clone had, and commented the outcome on both B1 and B2.
- **Updating downstream was free.** T11 grafted orchard v2→v7, ui v10→v16 and lanterns v8 with "No breakage". The launcher plays cards by name, so the change to the cost type never reached it. T10 had nothing to do and closed with `--no-change`.
- **The whole game was built.** All 30 cards, 2 balance passes, D9, O3 (orchard now uses ui's card and progress widgets) and 3 releases (v5–v7) went in with every test passing. All 30 K proposals merged with 0 list conflicts on `cards/all`.

### Didn't
- **`rewrite` doesn't reach places that read the field.** It changes `cost = e` but not the 28 test checks of the form `expect c.cost == N`, so D9 opened and edited 28 files by hand. That took 167s, 84 turns, $0.78.
- **A merge can be clean and still broken.** Each of K26–K30 merged with 0 conflicts and then broke because its card still had `cost: Int`. Each merge exited non-zero (events.jsonl:553, 559, 561, 563), and nothing said this was the same breakage each time.
- **Merge can't see that two proposals contradict each other.** B1 and B2 each conflicted only with the maintainer's head, which already had the new cost shape. Merge never said that the two proposals disagree with each other. The maintainer worked it out by reading both, and the rule it used ("later wins") is arbitrary.
- **Maintaining is the expensive part.** The M-orchard-1/2/3 runs plus D9 cost about $3.84 and 288 turns. The 30 K tasks cost about $4.5 together. M-orchard-3 alone took 290s.
- **Output size is now a cost.** `p36 status` and `p36 test` printed 50–65KB in orchard and 100KB+ in the launcher once dependencies were grafted. Agents fell back to grepping saved files. T11 needed 178s for 16 turns and T10 113s for 11.
- **The harness itself was unstable.** p36 was rebuilt several times during the run, and the watcher crashed while the binary was briefly missing (orchestrator.jsonl:198). Workers before and after about 14:00 therefore ran different p36 binaries. Only the later ones had the status fix that leaves merged proposals out of the open list.

### Evidence
- **orchestrator.jsonl:**
  - line 187: D9 took 167.4s, 84 turns, $0.78.
  - line 185: M-orchard-2 took 161.6s, 79 turns, $1.29.
  - line 196: M-orchard-3 took 290.3s, 73 turns, $1.08.
  - line 199: O3 took 227.2s for 30 turns.
  - line 203: T11 took 177.8s for 16 turns.
  - line 198: manual note on the p36 rebuild.
- **streams/055-orchard-D9.jsonl:**
  - line 40: "rewrote 30 field(s) in 30 term(s) … broken by the rewrite: … and 31 term(s) and 29 test(s)".
  - line 70: "the 28 card tests (`expect c.cost == N`), which the field rewrite doesn't reach".
- **streams/056-orchard-M-orchard-3.jsonl:**
  - line 44: B1 conflicts on `cards/sapling`, `test/cards/ciderPressWorks`, `test/cards/saplingWorks`.
  - line 131: the maintainer spots the contradiction.
  - line 236: describe "B2 (QA, merged later) wins: sapling 4, well 4, greenhouse 6".
  - lines 22, 105, 186, 201, 215: `rewrite` run on one card at a time.
- **friction.jsonl:**
  - orchard at t=…127: "With git I would have used one sed."
  - orchard at t=…409: "nothing flagged that they contradict each other … status and test print 50-65KB on a 40-test package".
  - launcher at t=…887: "100KB+ once deps are grafted … no pipes allowed".
  - orchard at t=…952: a merge silently closed an undescribed fix as its own change.

### Hypothesis
Merge compares a proposal only with the maintainer's current head. Status describes proposals only by the new terms they add. So nothing in p36 compares proposals with each other, or with a change the maintainer has made since. Two kinds of work then fall to the maintainer:
- spotting that two proposals disagree (B1 vs B2);
- re-applying a shape change by hand to every late proposal (K26–K30).

`rewrite` is a good tool, but it is scoped to "build sites" of the field. Tests are mostly "use sites" of the field, so the most mechanical part of D9 stayed manual. Huge default output makes every turn slow and costly once a package has dependencies.

### Suggested change
- **Substrate (rewrite):** let a rewrite be recorded and replayed. When `p36 merge` brings in a term made before a recorded rewrite on the same field, re-apply the rewrite and report "rewrote cost in rootCellar (from D9)". Also add a use-site mode, e.g. `p36 rewrite cost --uses 'c.cost.base'`, or report "N reads of .cost now mistyped", so the comparisons in tests get rewritten too.
- **Substrate (merge and status):** when merging proposal P, also compare it with proposals merged earlier in the same batch. Print "B2 sets orchard/cards/sapling to 4; B1 (merged here) set it to 2". In status, flag terms that more than one open proposal changes.
- **Command line:**
  - Make `p36 status` and `p36 test` print a summary by default: counts, non-complete terms, failing checks in full.
  - Fold grafted dependencies into one line each.
  - Put the full listing behind `--all`.
  - Make `p36 merge` refuse to start while there is an undescribed open change, or name it first.
- **Harness:** freeze the p36 binary for the length of a phase by copying it into the run directory, so workers in one phase run the same build. Rebuild only between phases. Record the binary hash in orchestrator.jsonl at each start.
