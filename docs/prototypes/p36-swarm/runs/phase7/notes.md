
## phase 7, checkpoint (2026-11-25 12:23)

### Worked
- Merging 8 changes at once worked. M-orchard-1 took K01, K03, K04, K02, K05, K06, K07 and K08 in one task. All eight add a card and append to the end of `orchard/cards/all`, yet the result was "0 conflicts … cards/all has all 11, 23/23 tests pass, released as v3". Merging below the term works on the hardest case in this workload: many parties appending to the same list.
- New proposals kept joining the open batch until the orchard agent claimed it (merge-task events go from `batch: [K01]` to `[K01 … K08]`). K09 started a new batch, M-orchard-2.
- Workers in their own clones (dee-on-engine.E8, dee-on-ui.U10, dee-on-ui.U12) went proposed → contained → merge done with no problems. M-engine-1 took 11.5s and M-ui-1/M-ui-2 took 17s each.
- The board refuses unknown tasks: `board show M-K01` and `board show M-K03` exit 2 with "no task M-K01".

### Didn't
- The first three orchard workers (K01, K02, K03) got empty clones, at head `8b99faeb`. O1 marked itself done on the board before its change was closed. Because clones take the last closed change, the board released the `after O1` tasks into an empty package.
- Each of the three lost time. ana and cy worked out on their own that they could run `p36 rebase` on the orchard path. ben's `rebase ../orchard` came 0.5s before orchard's change closed, so it was still empty. ben then posted a "Blocked" comment and the task was reopened (K02 attempt 1, $0.077 and 19s wasted).
- `p36 status` on an empty package reports done with exit 0 and gives no hint that there is nothing there.
- `tested-by` is noisy. Every per-card test finds its card through `cards/all`, so every test is listed as testing every card.

### Evidence
- events 90 and 96: orchard `release` → v1 at t=258.2 with change `orchard-1` still open, then `board done O1` at t=260.8.
- events 100, 101 and 109: the K01, K02 and K03 clones at t=262.7–264.7 all have `before` and `after` = `8b99faeb…` (empty).
- event 127: orchard `new` at t=272.481, the same moment as orchestrator `end O1` (272.482). This means the harness closes the change after the worker exits.
- event 126: ben `rebase ../orchard` at t=272.010 left the clone at `8b99faeb`. event 141: cy's rebase at t=276 reached `3ec225f8`. event 151: K04, cloned at t=281, got `3ec225f8` from the start.
- friction (cy-on-orchard.K03): "clones take the last closed change and orchard had none closed; I had to run p36 rebase ../orchard". friction (ben): "p36 status gives "done, exit 0" and gives no hint that the package is empty."
- board/K02/comments: "Blocked: orchard has no terms … release v1 is empty too."
- event 333: `done M-orchard-1` with 23 passing tests, reuse `rerun 12, reused 10, new 1`.

### Hypothesis
`board done` and the closing of a change are separate steps, and the scheduler only looks at the first. Dependent tasks are released when `done` is written, but the change stays open until the worker process exits and the harness runs `new`. This was safe before because workers often committed in place. Since a8f0f2d, clones read only closed changes, so the window between `done` and `new` (about 12s here) hands out a stale base. The release also appears to point at the last closed state, which is why ben saw v1 as empty. If so, releasing from an open change is the same bug.

### Suggested change
- Substrate: make `board done` (and `release`) close the current change first, or refuse to run while the change is open. Done should mean closed.
- Harness: release an `after X` task only after X's worker has ended and its `new` has been recorded, not when `board/X/done` appears.
- CLI: `clone` should warn when the source has an open change that is newer than the last closed one. `status` should say "package is empty" instead of reporting done with exit 0 when there are no terms.
- `tested-by`: only list a test for a term it reaches directly, not through an aggregate like `cards/all`. Alternatively, rank direct references above indirect ones.

## phase 7, checkpoint (2026-11-25 12:25)

### Worked
- The mid-run fix held. `board done` now closes the change, so clones get the right base. `M-orchard-2` was marked done at t=463.76 with `change: null`. B1 and B2 were cloned 7s later and both got `2288cf37…`, which is v4 with 33 tests. Their `rebase ../orchard` calls changed nothing (`here: [] there: []`). Nobody got an empty clone after the rebuild: K25–K30, U7 and U8 all started correctly.
- `M-orchard-2` merged K09–K18 (10 cards) with 0 conflicts and 0 broken, at 33/33 tests, and released v4. Merging below the term still holds even when a proposal's base is two batches behind. K18's `here` list still included `sunnyDay` from batch 1, and the merge was clean.
- ui ran smoothly: U7 → `M-ui-3` (19s), U8 → `M-ui-4` (19.7s), then T8 done in 15s.
- The K10 disruption fired on time. B1 and B2 started 7s after K10 was merged, and both were proposed in about 29s.

### Didn't
- Merging costs nearly as much as writing the change. `M-orchard-2` cost $0.85, 64 turns and 91s for 10 one-card proposals, about $0.085 each. Writing a card costs $0.09–0.14 (K-task `end` events). `M-orchard-1` cost $0.58 for 8. orchard says it opens every card and test by hand because the merge report buries what changed.
- Merge reports grow with the batch. For K18 the report listed 21 `here` and 20 `unseen_there` entries to show 3 `there` entries, and it repeats the absolute path. There is still no way to merge a whole batch in one step.
- The balance passes silently drop work that is still in flight. B1 and B2 both said "greenhouse does not exist yet". Greenhouse is in K24, proposed at t=414 and sitting in `M-orchard-3`. Once both batches merge, greenhouse keeps its cost of 5 and nothing on the board says so.
- B1 (sapling 2, well 2) and B2 (sapling 4, well 4) now share the batch `M-orchard-4`. This is the first real conflict in the phase. It isn't resolved yet, so watch it.
- L6 (launcher) took 97.5s, $0.76 and 54 turns. It got a test failure (events 365 and 367, `scriptedRun` exit 1). It also couldn't read the orchard dependency without `p36 open deps/orchard`.

### Evidence
- orchestrator: `end M-orchard-2 … seconds 91.0, cost 0.845, turns 64`. `end M-orchard-1 … cost 0.576, turns 50`. `manual … p36 rebuilt mid-run: board done closes the current change`.
- events 472 (`done M-orchard-2`, change null), 478–479 (clones at `2288cf37`), 491–492 (rebases that changed nothing).
- event 464: the merge report for K18, with `here` at 21 entries, `unseen_there` at 20 and `there` at 3.
- events 514–515: "balance pass: sapling 2, well 2, ciderPress 2 (greenhouse does not exist yet)" and "QA balance pass: sapling 4, well 4, beeHive 3 (greenhouse does not exist yet)". orchestrator 176–177: `M-orchard-4 batch [B1, B2]`.
- friction (orchard): "never saw list of ~25 terms that grows with every merge, so the one useful line … was buried … it took 10 merge calls plus reads."
- friction (cy-on-orchard.K22): "one card add produced ~20KB of output" from `status`.
- friction (launcher): "p36 status deps/orchard/orchard/Model said no such term … I had to p36 open deps/orchard."

### Hypothesis
Merge cost now comes from the reviewer reading, not from conflicts. The report describes the whole divergence. Because it doesn't separate what the proposal itself did from what is already on our side, the merging agent re-checks each proposal by hand. Proposals against the same package can also only see closed state. So any change that has to cover every instance of a term (a balance pass, and next D9's cost-type change) will miss instances that are still in a batch, and nothing will flag the gap.

### Suggested change
- CLI, `merge`: lead with a one-line summary of what the proposal changed (`there`) and use the short party name. Collapse `here`/`unseen_there` into a count when they are only additions that don't overlap. Add `p36 merge --batch M-x` to merge the batch's proposals in order and stop at the first conflict or broken test.
- Substrate/board: when a proposal mentions a term name that exists only in another open proposal in the same package, show that on propose ("greenhouse exists in open proposal K24"). Alternatively, let `clone --with-open` include the package's open proposals.
- Harness: for disruptions marked "all cards", either fire after the in-flight batch has merged, or write the open-proposal list into the task body. Do this before D9 (fires when K20 is done), which will hit the same gap across 12 open proposals.
- CLI, `status`: add a `--brief` option (pass/fail counts and changed terms only). Make `status` on a type alias in a sealed dependency print its definition.

## phase 7 (2026-11-25 12:34)

### Worked
- The whole workload landed. All 30 K cards plus B1, B2, D9 and O3 are in orchard v8. T10 confirms "all 33 cards in orchard/cards present in orchard/cards/all". T11 took the launcher from lanterns v7→v8, orchard v2→v8 and ui v10→v17 in one step: "135/135 tests pass, no marks."
- Merging below the term worked across four batches. M-orchard-3 merged 12 proposals (K19–K30) with "all clean, 0 conflicts". Every cards/all append merged on its own.
- The first real conflict was handled with the tools as documented. B2 conflicted with B1 on sapling and well. orchard ran `resolve --theirs`, which reported 45/45 tests passing, then commented on both tasks with the policy it chose (B2 wins: 4/4/6, plus ciderPress 2 from B1).
- The mid-run fix (`board done` closes the change) held to the end. After the rebuild no clone was stale or empty, and every `board done` is followed by a `new` with `change: null`.
- D9 avoided the in-flight gap by chance. orchard runs one task at a time, so D9 started only after M-orchard-3 and M-orchard-4 had merged (orchestrator 195→198→202→203). It saw all 33 cards.

### Didn't
- D9 was the most expensive task of the phase: 177s, $0.98, 125 turns. orchard made 71 Edit/Write calls by hand to change one field type across 33 cards and 33 tests. Between `status` and the next `test` there are 136s with no p36 command at all.
- Greenhouse was patched by hand twice. B1 and B2 were both written without greenhouse, so orchard had to add "B1 follow-up: greenhouse cost 4" and then set greenhouse to 6 for B2 "per the task". The gap flagged at the last checkpoint happened. A person filled it, not the tools.
- The conflict between B1 and B2 is about policy (designer vs QA), but the merge showed it as two plain text sides. Nothing pointed to the board tasks or said that the two sides were changing the same costs in opposite directions.
- Merging stayed expensive to the end. M-orchard-3 cost $0.74 and 95s for 12 one-card proposals. M-orchard-4 cost $0.45 and 81s for 2. orchard's friction about the merge report repeated for the third time.
- Dependencies are still hard to read. O3 needed `status deps/ui` twice, a re-graft and then `open deps/ui`. Opening the dependency added its 20 tests to orchard's status ("65 vs 45 … 70KB status").

### Evidence
- orchestrator: `end D9 seconds 177.1 cost 0.98 turns 125`; `end M-orchard-3 95.3s 0.737`; `end M-orchard-4 81.2s 0.450`; `end O3 106.2s 0.540`; `end T11 55.1s 0.273`.
- events 584→585: orchard `board` at t=669.9, then `test` at t=806.1, with no p36 calls in between. streams/060-orchard-D9.jsonl has 71 Edit/Write tool calls.
- events 567–575: merge B1, then `describe "B1 follow-up: greenhouse cost 4 (added in orchard after B1 branched)"`, then merge B2, then `resolve --theirs` (changed sapling, well and their tests), then a snapshot changing greenhouse, then release v6.
- friction (orchard): "D9 changed one record field type across 33 card terms and 33 test terms… p36 rename only renames paths, so I made 66 separate file edits by hand." "Two proposals set contradictory costs… plain text conflicts, so the maintainer picks a policy alone. Neither branch saw greenhouse." "Merging 12 card proposals one by one… 'never saw' list of about 30 terms."
- events 596–599 (O3): `status deps/ui`, then `graft deps/ui …ui@v17`, then `status deps/ui` again, then `open deps/ui`.

### Hypothesis
Once the stale-clone bug was fixed, the substrate's correctness held. Phase 7 shows the cost has moved into work the CLI gives the agent no way to express:
- **Structural rewrites:** there is no way to rewrite a pattern across many terms, so D9 took 66 file edits.
- **Batch review:** the merge report shows the whole divergence instead of the proposal's own change, so the maintainer re-reads every proposal.
- **Coverage questions:** nothing answers "which instances of X did this proposal not see?", so greenhouse was patched by hand.

The agents are now mostly paying for reading and mechanical editing, not for resolving conflicts.

### Suggested change
- **CLI:** add a structural rewrite, for example `p36 rewrite PATTERN REPLACEMENT [SCOPE]` or a field-type migration over all terms of a type. Have it run the tests once at the end. D9 should take one command, not 125 turns.
- **CLI, `merge`:** default to a proposal-only diff (`there` plus "touches list X") with short party names. Add `merge --batch M-x`, which stops at the first conflict or broken test. This was suggested at the last checkpoint and is still the main cost of merging.
- **Substrate:** when a merge brings in a term that the proposal's base didn't have, and that term's siblings were all edited by the proposal (like greenhouse among the cards B1/B2 changed), report it: "proposal edited 3/4 of orchard/cards/*; greenhouse is new since its base".
- **Conflict files:** put each side's proposal or task id and `describe` text in the `.conflict` header, so a policy conflict reads as one.
- **CLI, `status`:** add `deps/X/term` that shows the definition and leading comment of sealed dependency terms. Leave opened deps' tests out of the package's status unless `--with-deps` is given.
- **Harness:** keep "all cards" disruptions behind the in-flight merge batches (they worked here only because orchard runs serially). Make that ordering explicit rather than relying on it.
