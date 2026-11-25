
## phase 5, checkpoint (2026-11-25 09:21)

### Worked
- Small single-owner tasks went through quickly and cleanly. C6, E7, U11, U9, T6, T7 and T9 each took 12–31s, ended "done", and every test passed. The core v8 graft carried through to engine v9 and then lanterns v8 with no breakage.
- Contributors resolved contention on the orchard hotspots themselves. Every orchard card task edits `orchard/cards/all` and `orchard/test/cardsWork`. When rebase hit a conflict it exited 1 and wrote a three-way `.conflict` file. Proposers read it and combined both sides (describe: "resolve all/cardsWork conflicts keeping both sides cards"). So the maintainer's merges reported `"conflicts": []`.
- The `merge` and `rebase` records (`here`/`there`/`unseen_*`) are detailed enough to rebuild what each merge actually brought in.

### Didn't
- **A merge takes the whole clone head, not the proposal that was named.** This has happened three times in about 130s:
  - M-U10 also brought in U12.
  - M-K01 also brought in K05.
  - M-K02 brought in K02, plus K06 (sapling) and K10 (frostCloth).

  Each proposer reuses one clone (`ben-on-orchard` and so on) and keeps working after `board propose`, so proposals stack up. The remaining M-K* tasks are turning into no-op checks, and the maintainer has to clean up by hand with board comments ("Merging again should be a no-op").
- **`release` makes a new version even when nothing changed.** ui v14 is the same commit as v13. Separately, `p36 release --help` ignored the flag and cut core v8.
- **The orchard maintainer is a serial bottleneck.** 12 merge tasks (M-K01…M-K12) queued against one agent. M-K01 alone took 33.5s and 26 turns. The 4 contributors produce proposals faster than they can be merged, which is what makes the stacking worse.
- **Rebasing is a loop on every task.** Each contributor rebases at the start of each task, hits conflicts on `cards/all`, resolves them, and repeats on the next task.

### Evidence
- friction t=1795616408 (ui): "Merging proposal U10 … took the clone head, which also held the separate proposal U12 … Expected merge to take the proposal head named in the task, or warn."
- friction t=1795616453 (orchard): "Merging K01 (proposal head 41d6f5cd) … merged the clone current head instead, which also carried K05."
- events line 280: orchard `merge` of ben-on-orchard for "K02", with `there` showing `+cards/beeHive, +cards/sapling, +cards/frostCloth`.
- friction t=1795616431 (ui): "release then tagged v14 at the same commit as the earlier release."
- friction t=1795616364 (core): "Ran p36 release --help … It ignored --help and cut a release (v8)". Also: "p36 log lists changes without their release tags."
- events lines 219, 220, 234, 284: `rebase` exit 1, with `here`/`there` both showing `~orchard/cards/all ~orchard/test/cardsWork`. Stream 027-ben-K10 shows the `.conflict` sides: `[…, rainBarrel, ladder]` vs `[…, beeHive, sapling]`.
- orchestrator: merge-tasks M-K01 through M-K12 were all created by t=…458, while orchard has finished only M-K01.

### Hypothesis
`board propose` records a task id but nothing pins the head. Meanwhile `merge PATH` resolves to the source's current head. Proposals are therefore only as separate as the proposer's habits, and here the harness sends each party's next task to the same clone right after it proposes. The hotspot conflicts are a side effect of the design: every feature registers itself by editing one list term. They aren't a substrate bug, but they multiply the rebase cost per task.

### Suggested change
- **Substrate:**
  - `board propose` should record the head hash, for example in `board/<id>/proposal`.
  - `p36 merge` should accept `PATH@HASH`, or be given the task id (`p36 merge --proposal K02`), and merge exactly that head.
  - If the source head is not the proposed head, warn and list the extra changes.
- **Release:**
  - Refuse, or print "head already released as vN", when the head equals an existing release.
  - Reject unknown flags such as `--help`.
  - Show release tags in `p36 log`.
- **Harness:**
  - Have the merge-task worker reconcile already-merged proposals automatically: if a proposal head is an ancestor of the package head, mark M-Kxx done.
  - Alternatively, give each proposal a fresh clone.
  - Consider a second orchard maintainer, or batching merges, once the queue is longer than about 3.

## phase 5, checkpoint (2026-11-25 09:24)

### Worked
- The contributors kept shipping. ana, ben, cy and dee each ran K13–K30, taking 20–37s and about $0.10–0.17 per task, and every task ended "proposed". All four kept going through the bugs below by resolving conflicts by hand ("resolve all/cardsWork conflicts by union of both sides").
- The orchard maintainer did catch every bad merge before it went out. In each case `p36 status` exited 1 (events 353, 417, 460). It then resolved the conflicts, released v5, v6 and v7, and filed friction each time.
- launcher L6 finished: orchard v4 is grafted and embedded through mapNode/mapSub, and launcher v6 is released.

### Didn't
- **A merge can copy a contributor's unresolved conflicts into the package.** This is new since the last checkpoint and is the main problem. `p36 merge PATH` takes the clone's *current* head. By the time the maintainer merges, that clone has already started its next task and is sitting in a failed `rebase` with `.conflict` files on disk. The merge then:
  - brings those `.conflict` files into orchard,
  - prints "0 conflict(s)" and "here: nothing",
  - exits 0.
  
  This happened in all three merges since the last checkpoint: M-K03, M-K04 and M-K05.
- **Conflicts now feed back into themselves.** The conflicted content goes into the maintainer's base. Each contributor's next `rebase` then layers new sides on top. The latest reports describe 3-sided and 5-sided conflicts with repeated "before" sections. Of the 13 contributor rebases from event 284 on, 11 exited 1.
- **Contributors are being told they are getting a broken checkout.** Four friction reports say "clone arrived with unresolved conflicts". Every contributor now spends part of every task rebuilding the union of `cards/all` by hand.
- **The maintainer is still the bottleneck, and getting slower.** Only M-K01 through M-K05 are done. M-K06 to M-K30 are queued (about 25), although most are already merged in as side effects. Merges are taking longer (33 → 26 → 43 → 37s) and cost about $0.32 each, roughly 2× a contributor task.
- **launcher is falling behind orchard.** It grafted orchard v4, but orchard is already at v7. The launcher agent "only noticed via status after the fact".

### Evidence
- **M-K03:** merge from cy-on-orchard at event 326. cy's rebase failed at event 308, during K18, and cy did not propose K18 until event 345.
- **M-K04:** merge from dee-on-orchard at event 413. dee's rebase failed at 403, and dee proposed K26 at 431.
- **M-K05:** merge from ana-on-orchard at event 459. ana's rebase failed at 445, and ana proposed K28 at 468.
- friction from orchard at t=…522: "p36 merge printed "0 conflict(s)" and "here: nothing" … yet it left orchard/cards/all.conflict and orchard/test/cardsWork.conflict … I only found them because reading cards/all.p36 failed."
- friction from orchard at t=…561: "came in already conflicted … p36 status was the only place that showed it. Expected the merge to count conflicts it brings in, or propose to refuse a clone head that still has conflicts."
- friction from ben-on-orchard at t=…561: "5 sides each, with repeated before-sections … Expected a clean base or a tool to union list edits."
- friction from ana-on-orchard at t=…499 and t=…555. friction from dee-on-orchard at t=…524.
- M-K05 describe (event 480): "Ladder, already in since v3; head now also brings ciderPress, marketDay, orchardDog, sprinkl…"
- orchestrator: launcher L6 took 97.0s, 56 turns and $0.80. friction from launcher at t=…516 complains about `#show` and OnClick payloads.

### Hypothesis
The bug flagged in the last checkpoint, where a merge takes the clone head instead of the named proposal, has gotten worse. The merge no longer just picks up extra *finished* proposals. It now picks up *half-finished work, including an in-progress rebase*.

`merge` does not treat `.conflict` files in the source as conflicts, so its exit code and summary both say the merge is clean. Every agent downstream then inherits the mess, and with five writers on one list term the number of sides grows.

### Suggested change
- **Substrate:**
  - `merge` (and `graft`/`rebase`) should refuse any source whose head contains `.conflict` files, or at least count them as conflicts and exit 1.
  - `board propose` should refuse to run while `status` shows conflicts.
  - This is the more urgent version of last checkpoint's fix: `propose` should pin the head, and `merge --proposal Kxx` should merge exactly that head.
- **Substrate (structural):** collapse nested conflict sides, so a conflict file never repeats a "before" section. A list-union merge strategy for registry terms like `cards/all` would remove most of this phase's churn.
- **Harness, now:**
  - Before the next task is dispatched to a clone, snapshot the proposal head into its own directory, or give each task a fresh clone.
  - Auto-close M-Kxx tasks whose proposal is already an ancestor of the orchard head. That would drain about 20 no-op merges.
  - Tell dependents such as launcher when a newer release of a package they graft comes out.

## phase 5, checkpoint (2026-11-25 09:40)

### Worked
- **The mid-run p36 rebuild fixed both bugs from the last checkpoint** (orchestrator `manual` at t=…704). Merges now take the proposal head the board recorded: `board/B1/proposal` and `board/B2/proposal` each hold a path plus a hash. Merges also now report conflicts honestly. Every orchard merge from event 538 on that had conflicts exited 1 and listed them (538, 552, 563, 591, 627, 642, 652, 663, 675, 686, 697, 709, 721, 732). No friction after t=…704 reports conflicts carried in silently, and no `.conflict` files reached orchard.
- **The orchard maintainer kept the package healthy.** It merged M-K06 through M-K20 plus M-B1 and M-B2, and released v8 through v24. Every merge ended with `status` exit 0 and 25–30 tests passing.
- **The B1/B2 policy clash was surfaced rather than buried.** M-B2 had 7 conflicts, all rival cost changes. The maintainer chose QA's costs (B2), kept ciderPress 2 from B1, and left a board comment on B2: "If the designer should win instead, that is a one-file revert per card."
- **ui finished its small queue cleanly:** M-U7, M-U8 and T8 each took 15–19s.

### Didn't
- **Most merges did nothing, but each still cost a full merge.** M-K10 through M-K20 all report the card "already here identically" (M-K10: "nothing new, already an ancestor"). The test count stayed flat at 29–30 from M-K10 to M-K20. Even so, each of these merges:
  - conflicted on `cards/all` and `test/cardsWork`,
  - had them resolved by hand by "taking our superset",
  - took 38–71s and about $0.31,
  - and was followed by a release with no new content (v12, and probably v16–v24).

  In total that is about 11 merges, about $3.5 and about 10 minutes, for roughly zero new cards.
- **One serial agent did nearly all the work since the last checkpoint.** About 15 minutes (t=…645 → …1534) went to orchard merges back to back. Merges keep getting slower: 41s, then 45, then 55–57, then 62–71. Apart from B1/B2, ana, ben, cy and dee have been idle since t=…594.
- **Conflict files are still hard to read.** Sides are unlabelled, and their order changes from one file to the next. Friction reports at t=…1203, …1258, …1328 and …1032 say "side 1 was ours in one file and theirs in the other". Criss-cross merges still give 3–4 sides with 2–3 "before" sections (t=…647, …1392, …1523).
- **Proposals still carry work from other tasks.** The merge was pinned to the B1 head, but that head already included `rainstorm` from another of ana's tasks (M-B1 done; friction t=…911). Pinning the head doesn't scope a proposal while one clone serves many tasks.
- **A costly step is next.** D9 (cost becomes `{base, perSeason}`, a breaking change) started at t=…1534 with M-K21 through M-K30 still queued. Every one of those 10 stale proposals will now also conflict on Card or cost. Most of them are probably already in orchard anyway.

### Evidence
- orchestrator, M-K06 to M-K20 in seconds: 41.2, 45.0, 45.5, 42.2, 38.2, 50.7, 47.5, 57.1, 57.1, 55.2, 54.3, 70.6, 62.4, 63.8, 63.7. M-B2 took 72.3s and $0.46.
- **No-op merges, from the board:**
  - `M-K10/done`: "nothing new, already an ancestor … released v12"
  - `M-K20/done`: "Trellis card and trellisWorks test were already here identically … resolved to the superset side … v24"
- **Superset conflicts, from orchard friction:**
  - t=…873: "6th merge in a row with the same two conflicts resolved the same way (take our superset)"
  - t=…740: "one side was a superset of the other … the only real difference was Play 9 vs Play 99"
- **No `--ours` equivalent**, orchard friction t=…1148 (K14, `well` added on both sides at cost 3 vs 4): "Resolving 4 conflicts meant copying 40+ lines by hand. I expected a take-ours-for-this-term command."
- **Merge didn't name the rival task**, orchard friction t=…982 on B2: "the merge reported which terms each side touched but not that the overlapping change was a rival balance pass … I had to read p36 log and board show B1."
- **Contributor-side conflict**: ana-on-orchard's rebase at event 581 exited 1 at the start of B1. ana's friction at t=…863 calls this "arrived with unresolved .conflict files". It is ana's own rebase conflict, not one carried in.

### Hypothesis
The merge machinery is now correct but has no notion of containment. It treats "the other side's list is a prefix or subset of ours" as a real conflict. It also treats a proposal whose new terms are all byte-identical to head as work to do. Earlier merges took each clone's whole head, so most K-proposals' content had already arrived by side effect. The queue that's left is therefore almost all ceremony, and it all runs through one serial maintainer. D9 will turn that ceremony into real conflicts across 10 stale proposals.

### Suggested change
- **Harness, now (before D9 hits the queue):** before dispatching each M-task, check whether every term in the proposal already exists identically at orchard head. If so, close it automatically with "contained" and don't release. That should drain most of M-K21 to M-K30.
- **Substrate, merge:**
  - Auto-resolve a list term when one side's additions are a subset of the other side's, or when both sides' term bodies are identical.
  - Label conflict sides `here` / `theirs` consistently, and collapse criss-cross bases into one.
  - Add `p36 resolve TERM --here|--theirs`.
- **Substrate, release:** refuse when the head equals the last release (this was raised at the first checkpoint and is still open: v12 and v24 were released with no new content).
- **Substrate, board:** when a merge conflicts on a term that another open or done board task touched, name that task in the conflict summary.
- **Harness, policy:** when two tasks contradict each other (as B1 and B2 did), have the maintainer escalate to the board owner rather than silently choose "the later request".
- **Harness, throughput:** let idle contributors take M-tasks for their own proposals, or allow a second orchard maintainer, once the queue is longer than about 3.

## phase 5 (2026-11-25 10:02)

### Worked
- The phase finished. All 49 configured tasks, the 3 disruptions (B1, B2, D9) and every M- merge task reached done. No task failed or was retried. The run took about 42 minutes (orchestrator t=…330.8 to …841.9).
- The final orchard has all 33 cards (3 starter cards and K01–K30) in `orchard/cards/all`. Orchard v30 passes 53 tests, and launcher v7 passes 123 tests with orchard embedded (T11).
- Contributors were fast and cheap. ana, ben, cy and dee proposed all 30 K-cards within about 4.4 minutes (K01 started at …377, K28 ended at …594), at about $0.10–0.17 each.
- The p36 rebuilt mid-run (orchestrator `manual` event at …704.2) fixed three bugs: merge now takes the proposed head instead of the clone's current head, it counts unresolved conflicts carried in, and propose refuses a head that still has conflicts. No new friction about conflict files arriving in a fresh checkout was filed after M-K11.
- Agents handled the rival balance passes sensibly. M-B2 picked QA's costs because B2 was the later request, said so plainly in its result, left a comment on B2, and kept ciderPress=2 from B1. The final `sapling.p36` has base 4.

### Didn't
- **Merging was serial, and its cost grew with every merge.** The single orchard agent ran 32 merge tasks (M-K01..M-K30 plus M-B1 and M-B2) one after another from …426 to …2580, about 36 of the 42 minutes, for about $11. Writing all the cards cost about $3.7. Merge time rose from 33s (M-K01) to 110s (M-K24).
- **Most merges added nothing new.** Each contributor clone served many proposals and kept work from other tasks, so cards arrived early inside other merges. Orchard's test count stays at 30 from release line 619 to line 805, while M-K11..M-K26 still each resolved the same `cards/all` and `test/cardsWork` conflicts by hand. Six releases had `"change": null`: events lines 248, 302, 577, 619, 827 and 848.
- **Conflict files were hard to read.** They showed 3–5 sides with several "before" sections, the side order changed from file to file, and there was no way to take one side for every conflict.
- **D9 (cost becomes a record) took 141 turns and $1.23,** with about 60 Read/Edit calls. Every later proposal still used the old `cost: Int`, which caused 8–12 mechanical conflicts per merge (M-K21..M-K25). In some cases a term merged cleanly while still written against the old type (K26, K30).
- **Releases and the release ledger were unreliable.** `p36 release --help` cut a real release (core v8). Running release on an already-released head still tagged a new version (ui v14, orchard v12). Nothing shows which release tag points at head.

### Evidence
- orchestrator.jsonl:160, manual rebuild: "Three merges (M-K03..M-K05) had carried unresolved conflict terms into orchard."
- friction 6, 9, 10, 11 (ana-on-orchard, dee-on-orchard, ben-on-orchard): "Clone arrived with unresolved merge conflicts (cards/all, test/cardsWork)… 5 sides each, with repeated before-sections".
- friction 2, 4, 5, 13 (ui, orchard): merging one proposal took the clone head, which also carried U12, K05, and "five more cards that belong to other tasks".
- friction 20, orchard M-K11: "This is the 6th merge in a row with the same two conflicts resolved the same way (take our superset)."
- friction 18 and 40 (M-K10, M-K29): the proposal head was already an ancestor of orchard, "The board still opened a merge task".
- friction 23, 26, 27, 33, 37: "side 1 and side 2 swapped between the two .conflict files". Friction 25, 33, 36: "I expected a take-ours-for-this-term command, like git checkout --ours."
- friction 32, D9: "With git I would have used one sed across the tree… about 60 Read and Edit calls."
- friction 38 and 41 (M-K26, M-K30): "It did not flag that rootCellar and its test were written against the old Card type."
- friction 22 and the M-B2 result: B2 was "supposed to be rebased on orchard's latest" but forked before B1. The merge didn't name the board task behind the other side.
- friction 1 (core): `release --help` "cut a release (v8)". Friction 3 (ui v14) and friction 43 (orchard): "p36 graft lists release names (sorted as text: v1 v10 v11 ...)".
- friction 42 (orchard O3): there is no way to read a dependency term's source; it used `p36 test deps/ui/test/cardWorks` instead.
- friction 7 (launcher L6): `#show` of a mapNode-wrapped view prints the handlers. L6 took 56 turns and $0.80.

### Hypothesis
Each card is its own term, but every card also edits two shared lists (`cards/all` and `test/cardsWork`). Any two proposals therefore conflict there, even when one side already contains the other. Long-lived contributor clones, one per contributor-package pair, turn each proposal into "everything this clone ever did". Together these make the M- queue grow faster than one agent can drain it. Per-proposal heads stop wrong content from coming in, but not the repeated conflicts. That needs a merge that understands a list where one side's additions are a subset of the other's, plus a check at task creation for whether the proposal is already contained in head. Breaking type changes (D9) make it worse, because every open proposal now differs by a lift that the merge can't recognise.

### Suggested change
- **Substrate (merge):** resolve automatically when one side is a superset of the other, including list literals where both sides only appended. Label conflict sides as `here` and `theirs` in the same order in every file. Keep one merge base, so criss-cross merges don't show stacked "before" sections. Add `p36 resolve --ours|--theirs [TERM…]`.
- **Board:** when a proposal head is already an ancestor of the package head, close its M- task automatically with "already contained in vN". When creating an M- task, list the proposal's terms that already exist at head, noting which are identical and which differ.
- **Harness:** start each contributor task from a fresh clone (or a rebase onto the package's latest) instead of reusing the `<name>-on-<pkg>` clone. Put the board task id on each side of a merge summary. Allow merges to run in parallel, or batch them as one M- task that drains every open proposal for a package.
- **CLI:**
  - `p36 release` should refuse to run when head is already released, print the existing version, and reject unknown flags such as `--help`.
  - `p36 log` and `p36 status` should show `head = vN`.
  - `p36 graft` should sort releases numerically and show their commits.
  - Add `p36 show deps/X/term` to print a dependency term's source.
  - Add a pattern or type-directed rewrite across terms, to make migrations like D9 cheaper.
  - Add a `#show` mode that hides handler payloads.
