
## phase 12, checkpoint (2026-11-26 12:13)

### Worked
- The bug loop works end to end. Three QA agents wrote usage checks and filed BUG-1…BUG-28. Workers fixed bugs in their own clones. Package owners merged the batches. Twelve bugs are merged: BUG-1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 15, 16. Each merge note names the bug's usage check passing, for example M-ui-7: "qa/treeSelectionShows pass", M-jsonedit-16: "qa/searchKeys passes".
- Bug reports are written as reproducible `p37 use` gestures with an expected result and a named usage check. Fixers could see the bug first, as the task text asks. Bug-fix tasks were short: 47–290s and $0.11–0.44 each, against $0.88–1.1 for each QA agent.
- Bugs were routed to the right package. BUG-5, BUG-15 and BUG-25 went to `ui`, BUG-16 went to `csv`, and the rest went to the apps.
- `rewrite type` over a large record worked: "worked well, 24 terms" (friction, cy-on-csvedit.BUG-14).

### Didn't
- **Bugs filed against stale code, and duplicates.**
  - BUG-17 (cy) duplicates BUG-1. cy's clone was taken at 2117, before BUG-1 merged at 2279. ben spent 80s finding "no change needed".
  - BUG-25 (qa-games: "ui tabs do not mark selected") was filed against ui v20. ui v22, with BUG-15's "tabs mark selection" fix, was already out. qa-games' own comment says "ui v20 … behind (v22 is out, and may already fix some of these)" but filed anyway.
- **Bugs filed for failing checks that have no bug.** QA1-jsonedit capped itself at 8 bugs but merged checks for all 11 stories. The checks for bookmarks and recentEdits were left with no bug. Three more bugs were then filed for those same failing checks: BUG-22 (ana), BUG-26 (jsonedit) and BUG-28 (jsonedit again).
- **Every fixer and merger is distracted by the other bugs' failing checks.** Every M-jsonedit-* and M-csvedit-* done note carries "N older qa checks fail, not caused by this merge". Friction #10 (dee): "4 unrelated failures hid whether mine was fixed."
- **Merging inside one long term is still slow.** M-csvedit-8 took 297s. Friction #11: "changes were in different lines of one long term, yet I had to rewrite the whole 150-line app and add the same 3 lines to 4 tests by hand." Friction #7: QA checks and bug checks with the same name produced add/add conflicts.
- **`p37 use` gesture parsing tripped up four parties.** Box titles with more than one word (#1, #2, #12), `key` followed by a space being trimmed (#13), and exact-match click on duplicate labels (#9).
- **`rewrite add-field` misses the `Model` alias and record constructions** (#5, #9).

### Evidence
- `board/BUG-17/done`: "no change needed: Already fixed in this clone: BUG-1…". `filed-by` is cy-on-jsonedit.BUG-3.
- `board/BUG-22`, `BUG-26` and `BUG-28` tasks all name qa/bookmarks and qa/recentEdits. BUG-26 and BUG-28 are both `filed-by: jsonedit`.
- `QA1-jsonedit/comments`: "Not filed (over the limit of 8): story 10 … (qa/bookmarks) … story 11 … (qa/recentEdits)".
- `QA1-launcher/comments`: "deps csvedit v10, jsonedit v15 and ui v20 are behind". BUG-25 and BUG-27 share one check, launcher/qa/settingVisible.
- Friction #6 (csvedit): "merge of a QA proposal adds failing usage checks; neither merge output nor p37 status flags them."
- Friction #8: status and test print views "~10KB" in full. Friction #14: no link from a filed bug back to the task that filed it.
- orchestrator: QA1-launcher ran 1228s. M-csvedit-9 (BUG-12/13/14) and M-launcher-3 are still open.

### Hypothesis
Usage checks get merged before the fix they describe exists. So `p37 qa` is red in every clone, and "failing check" no longer means "new bug". Agents can't tell which failures are known and tracked. They respond either by re-filing (BUG-22/26/28) or by ignoring all failures. Bugs are also filed against whatever dependency version a clone happens to have, with no check that the latest release still shows the bug (BUG-17, BUG-25).

### Suggested change
- **Link usage checks to their bugs.**
  - Let a usage check carry `bug: BUG-n`, or have `p37 board bug --check qa/X` record the link.
  - `p37 qa` should split results into "known (BUG-n open)" and "unexpected". It should also accept `--mine` or `--bug BUG-n`, so a fixer sees only their own check.
  - `p37 status` should report the unexpected count.
- **Make `p37 board bug` refuse duplicates.**
  - Refuse when an open bug already names the same usage check.
  - Warn when the target package or any dependency in the clone is behind the latest release ("ui v20 < v22; re-check with `p37 update` first").
  - Add `--for TASK` (friction #14).
- **Harness:** QA tasks should file a bug for every check they merge, or leave out the checks they don't file bugs for. Don't cap bugs at 8 while merging 11 failing checks.
- **`p37 use`:** let a quoted multi-word title work (`type "JSON text" …`), match the longest title, accept `key Space`, and refuse ambiguous click labels with the list of matches.
- **`rewrite add-field`:** update the alias the type was written through and every record literal of that type.
- **Merge:** merge inside a single term line by line, as comments already are. Merge an add/add of usage checks with the same name by joining their steps.
- **Status and test:** add `--failures` to `p37 status` and `p37 test`.

## phase 12, checkpoint (2026-11-26 12:42)

Since the last checkpoint I've looked at orchestrator lines 110–206, all 22 friction entries, the board notes for BUG-19 to 41, M-launcher-4/5 and M-csvedit-9/10, and the event logs of two clones.

## phase 12, checkpoint 2 (from t≈1795713191 to 1795714864)

### Worked
- **The second QA round went cleanly.** QA2-jsonedit gave a verdict ("mostly yes … What gets in the way: …") and filed six distinct bugs, BUG-30 to BUG-35. All six were fixed and merged in two batches, M-jsonedit-19 and M-jsonedit-20. Fix times were 100–205s.
- **Launcher's QA1 batch is all merged.** BUG-18, 19, 20, 21 and 24 went in through M-launcher-4 and M-launcher-5. M-launcher-5 resolved 5 conflicts and left a clear note.
- **jsonedit's bug list is empty except for duplicates.** BUG-26 and BUG-28 ended as "no change needed … p37 qa: 11 run, 0 failing".
- **Fixers checked before changing code.** BUG-25, BUG-26 and BUG-28 were each closed as "no change needed" in 21–97s and cost about $0.11 each.

### Didn't
- **Every command in a launcher clone takes about 33s.** That includes `board show` and `board claim`. The cause is that each command re-runs all 1369 tests, which come in through the games deps. A jsonedit clone runs 336 tests and takes about 11s per command.
  - So launcher tasks are slow even when the agent does little: BUG-20 took 761s of wall time but only 48s of API time. BUG-21 took 1139s, BUG-23 969s, BUG-19 692s and BUG-27 567s.
  - Merges are slow too: M-launcher-4 took 603s for 13 turns and $0.12.
- **Duplicate bugs are still being filed, now by fixers as well as QA.**
  - BUG-29 was filed by dee-on-launcher.BUG-23. It names lanternsPlayedToWin, prismsPlayedToWin and four other checks. Open bugs BUG-19 and BUG-20 already cover the first two.
  - BUG-25 turned out to be caused by launcher grafting an old ui release.
- **Fixers edit dependencies inside the app.** BUG-21 changed `deps/orchard` inside launcher. The orchard maintainer never sees the change, and M-launcher-5 released v16 "with deps/orchard still the BUG-21 checkout, not a release". BUG-20 also had to `open deps/prisms`.
- **csvedit merges are still long and expensive.** M-csvedit-9 took 649s and $0.86; M-csvedit-10 took 706s. Both resolved conflicts in `app` and in the same four view tests by hand.
- **Old problems keep coming up.** Every merge note lists failing checks that the merge didn't cause, and `p37 use` text quoting still confuses agents. Neither was addressed after checkpoint 1.

### Evidence
- `parties/fay-on-launcher.BUG-20/.arbor/events.jsonl`: commands run about every 33s, and each shows `"pass": 1369`. The stream result reports `duration_api_ms: 47968`, against 760.9s in orchestrator.
- `parties/dee-on-jsonedit.BUG-32/.arbor/events.jsonl`: commands run about every 11s, each with `"pass": 336`.
- `board/BUG-29/task`: "six usage checks fail … Failed before BUG-23 changes too." It is `filed-by: dee-on-launcher.BUG-23`.
- `board/M-launcher-4/done`: "6 other qa checks fail … BUG-19 and BUG-20 are open for it."
- `board/BUG-25/done`: "The launcher likely grafts an older ui release: it needs to graft a ui release containing BUG-15."
- Friction #15 (ana, BUG-21): "orchard is only a sealed dependency … orchard's maintainer never sees it."
- Friction #18 (launcher): "a proposal that grafts a dependency from its own checkout … leaves my release pointing at a non-release. Expected merge to warn before release."
- Friction #20 (dee, BUG-39): "p37 qa has no way to tell whether a failing check was failing before my change."
- Friction #21 (jsonedit): "p37 merge does not run qa, so two qa checks silently went stale."
- Friction #16: grepping a checkout returns 58KB from `.arbor/objects` and `events.jsonl`.
- Friction #17 and #22: `\"` escaping in box values, and a `\n` inside single quotes stays literal.

### Hypothesis
- **Speed:** the whole-package re-check on every command costs time in proportion to the size of the dependency closure, not the size of the change. Launcher pulls in all the games, so each read-only command pays about 30s, and wall time is dominated by p37, not by the agent.
- **Duplicates:** agents still can't tell "known failing" from "new". Without a link from check to bug, a fixer who sees red files a bug for it (BUG-29).
- **Dependency fixes:** there is no route to propose a change to a dependency's owner, so fixers patch `deps/` in place. The merger then releases on top of an unreleased dependency.

### Suggested change
- **Substrate speed:**
  - Read-only commands (`board *`, `use`, `diff`, `show`) should skip the full test re-check, or reuse the last result when the head hasn't changed.
  - Sealed deps at a release hash should never be re-tested. All 1369 test results should be reused.
- **Carry over the checkpoint 1 fixes, now more urgent:**
  - Link checks to bugs (`bug: BUG-n`).
  - Have `p37 qa` show known vs. new failures.
  - `p37 qa --since BASE` should show which failures existed before the change (friction #20).
  - `board bug` should refuse when an open bug already names the same check.
- **Dependencies:**
  - Add `p37 board bug --package orchard` and `p37 propose --to orchard` from a `deps/` edit, so the change goes to the owner.
  - `p37 merge` and release should refuse, or loudly warn, when any dep isn't a release (friction #18).
  - `p37 status` should flag deps that are behind the latest release (BUG-25).
- **Merge:** run `p37 qa` as part of `p37 merge` and show any check that changed from pass to fail (friction #21).
- **CLI:** `p37 use` should read `\n` the same way qa files do, and show box values without JSON escaping.
- **Harness:** tell agents to search with `p37 find` or to exclude `.arbor/` (friction #16).

## phase 12, checkpoint (2026-11-26 13:36)

## phase 12, checkpoint 3 (from t≈1795714928 to 1795718144)

### Worked
- **The csvedit and jsonedit bug queues are cleared.** BUG-36 to 44 merged as csvedit v16, v17 and v18 (M-csvedit-12, 13, 14), and each merge note ends with "p37 qa 17/17". BUG-51 merged as jsonedit v26 in 145s. The red-in-every-clone problem from checkpoints 1 and 2 has gone away for these two apps.
- **Fixers route bugs to the package that owns them.** eve (BUG-49, launcher) found that "JSON opens on an error" was jsonedit's fault and filed BUG-51 against jsonedit. It was fixed and merged within 4 minutes.
- **Release-train tasks are quick when nothing is behind.** RT-ui, RT-json and RT-csv ended as "no change needed" in 13–38s for about $0.08 each. RT-convert and RT-jsonedit grafted, re-ran qa and released.
- **QA2-launcher's verdict is useful.** "Verdict: partly…" maps each bug to a gap a person would hit, and it says plainly that "orchardSeveralSeasons fails on purpose until BUG-45 is fixed."

### Didn't
- **Another duplicate bug, filed by the merger this time.** M-launcher-9 filed BUG-52 for qa/orchardSeveralSeasons (springFair/marketDay coins). That is BUG-45 word for word. BUG-45 was already proposed and queued in M-launcher-10, and the QA comment the merger could see names BUG-45. ana, who wrote BUG-45, is now fixing it a second time as ana-on-launcher.BUG-52.
- **The orchard fixes keep stacking unreleased edits.** BUG-45 says "graft a release that fixes it", but orchard has no release to graft. ana did `p37 open deps/orchard` again, on top of BUG-21's unreleased checkout. Checkpoint 2 predicted this.
- **Fixers started before the check they had to fix was merged.** BUG-45 to 50 started at 6500–6704, but QA2-launcher's checks merged at 7197 (M-launcher-8). ana: "p37 qa passed before my change though the task said it failed (the failing check lives in the QA2 clone, not here)."
- **Launcher clones are now slower than at checkpoint 2.** With six launcher fixers running at once, eve's BUG-49 clone took 45–80s per command (23 commands, 1483s in total, each re-checking 1369–1374 tests). BUG-50 took 1045s and BUG-45 took 942s.
- **Dependencies move while a task is running.** BUG-49 grafted jsonedit, then jsonedit v26 came out mid-task, so eve grafted 4 times. Launcher still lags further each round: BUG-49 found csvedit at v10 (v16 out) and jsonedit at v15 (v24 out).
- **A hand-copied type broke when its dependency changed.** launcher keeps `CsvModel` as a hand-copied alias of csvedit's model, so grafting csvedit marked 4 terms.
- **Merging one big term is still expensive.** M-csvedit-13 took 922s, $0.91 and 67 turns. In it, "each merge conflicted on app and 4 view tests". launcher re-conflicted against its own earlier resolution (friction #23).
- **Usage checks are too loose in one place and too strict in another.**
  - `expect` is a substring match, so "expect 80" passes on any 80 on screen (friction #25).
  - ui v22 changed a table's indent, and RT-csvedit had to fix 3 sort checks because of it.

### Evidence
- `board/BUG-52/task`: "Fails before and after the BUG-46/47/48 merges … from the grafted deps/orchard". `filed-by: launcher`. Compare `board/BUG-45/task` and orchestrator line 279 (BUG-45 in the M-launcher-10 batch).
- `board/M-launcher-9/done`: "qa/orchardSeveralSeasons fails … filed BUG-52."
- Friction #26 (ana-on-launcher.BUG-45): "no orchard checkout or release is listed by p37 graft … I used p37 open deps/orchard … the orchard maintainer will have to port it."
- Friction #27 (eve-on-launcher.BUG-49): "CsvModel (a hand-copied alias of csvedit model) went marked in 4 terms … a newer jsonedit release appeared mid-task, so status said behind again right after grafting."
- `parties/eve-on-launcher.BUG-49/.arbor/events.jsonl`: 23 commands from t=…6659 to …8142, with `"pass": 1369→1374`, and graft appears 4 times.
- `board/M-csvedit-13/done`, and friction #23 and #24. #24 also says: "conflict file lives under launcher/launcher/play/, while the merge prints launcher/play/".
- `board/RT-csvedit/done`: "3 sort checks updated for ui v22 table indent of 6 spaces".
- RT-launcher is still waiting on its after-bugs list (BUG-45, 49, 50 and 52). M-launcher-10 hasn't started yet.

### Hypothesis
- **Two root causes, both already flagged.**
  - Nothing links a check to its bug, so anyone who sees red files a bug, merger included (BUG-52).
  - There is no route to fix a dependency's owner package (orchard), so every orchard fix is a `deps/` patch inside launcher. The chain of patches gets longer with each fix.
- **Launcher is the only app whose deps are other apps.** Each upstream release makes it stale again, and each command's cost grows with how many clones are running at once. So the launcher queue is now what determines when the phase ends.
- **QA and fixer tasks race.** Bug tasks are dispatched as soon as they are filed, before the QA proposal that holds the failing check has merged.

### Suggested change
- **Substrate (still the top priority):**
  - `board bug` should refuse when an open or proposed bug names the same usage check, and print that bug's id. That alone would have stopped BUG-52.
  - `p37 qa` should mark failures as known (BUG-n) or new.
- **Dependency route:**
  - Give orchard and the other games an owner and a board package, so a fixer can run `p37 board bug --package orchard`.
  - Have `graft` refuse a non-release source unless given `--unreleased`.
- **Harness:**
  - Bug tasks should wait until the QA proposal that filed them has merged (`after: M-<pkg>-n`), or start the fixer's clone from the QA proposal.
  - Cap launcher fixers running at once at about 2, or apply the checkpoint 2 fix (skip re-tests for sealed deps and read-only commands) before RT-launcher runs.
- **Graft:**
  - Add `p37 graft --latest-all` that pins one set of releases for the whole task, so a release made mid-task doesn't reopen the task.
  - Have status name the missing fields when a copied alias stops matching ("CsvModel lacks fields x, y of csvedit/Model").
- **Usage checks:**
  - Add `expect exactly` and `expect in <control>` (friction #25).
  - Compare screen text with whitespace normalized, so an indent change in ui doesn't break app checks.
- **Merge:** print conflict paths as they appear on disk (friction #24).
