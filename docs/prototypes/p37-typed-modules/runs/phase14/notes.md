
## phase 14, checkpoint (2026-11-30 20:10)

### Worked
- The story → toolkit → story chain worked for S2. S2-live ended in a proposal. K-plan (ui, 290 s) produced a widget set and named S2 as the story needing new widgets. S2-build filed BUG-84 (ui/tree filter) and BUG-85 (ui/choice and theme). ana and ben fixed them in about 60 s each, ui merged them as v25 and v26, and S2-again returned the verdict "YES: Sam can do what they came to do… storyS2 runs it in 55 steps and passes with p37 qa --browser".
- Merges were quick and routine. Six M- tasks each took 9–11 turns at about $0.12, and none was rejected.
- Builders coordinated on the board. maya posted a plan on S1-build and S3-build for splitting `csvedit/app`, sam told S3 what changed in jsonedit's API, and priya filed BUG-86 against jsonedit, which was merged in M-jsonedit-33.
- When an attempt timed out, its clone survived. The second attempts (runs 18 and 19) rebased and carried on; priya's S3-build proposed in 34 turns.

### Didn't
- **p37 commands are very slow in the csvedit and jsonedit clones.** Each command takes about 60 s, even `rm` and `board show`. S1-build and S3-build both hit the 3660 s timeout after about 50 commands each, and both were reopened.
- **`p37 rm A B C` removed only A and reported no error.** maya then spent 16 more commands, about 16 minutes, removing the rest one at a time.
- **`click LABEL` matches loosely**, ignoring case and accepting substrings. Four parties reported it separately, and K-plan wrote it into its rules as a workaround.
- **`p37 use` passes `\n` through literally.** Three reports. Each forced a scratch `qa/` term that had to be removed afterwards.
- **Several board and release steps say nothing when they should:**
  - Proposing a task that ui owns to ui itself made no M- task.
  - The BUG-84 merge changed the type of `ui/tree` without flagging the break.
  - `board done M-ui-11` did not close BUG-85.
  - After the rebase, `p37 diff` showed empty although the earlier attempt's work was already in the change.
- **No easy way to edit another package.** sam could not make a clone of ui, so stand-ins now sit in jsonedit. `p37 status deps/ui/ui/tree` answers "no such term".

### Evidence
- **Run times** (orchestrator 71–76): S1-build and S3-build each logged `timeout` and then `end … seconds 3661.8 state open`.
- **API time vs wall time** from the stream results:
  - `019-priya-S3-build`: API 64,841 ms, wall 1,509,987 ms, so about 96% of the time went to tools.
  - `006-csvedit-M-csvedit-19`: API 11 s, wall 470 s.
  - By contrast, `007-ui-K-plan`: API 255 s, wall 289 s.
- **Command spacing**: events.jsonl lines 331–394 are maya's `rm` calls, spaced 62–70 s apart. In `008` lines 428–432, one `rm` with 16 paths ran 61 s and printed only "removed csvedit/gridBox".
- **Friction**:
  - sam: "board show S2-live took over 120s".
  - Loose click matching: maya (t…475), ui (t…971), sam (t…078), K-plan rules.
  - `\n` not decoded: maya (t…383), priya (t…158, t…190).
  - Silent steps: ui on K-plan propose (t…970), on the BUG-84 type change (t…031) and on BUG-85 not closing (t…124); priya on the empty diff (t…190).
  - sam on having no ui clone (t…057).
- **Cost**: S2-build took 212 turns and $4.98.
- **Account limit**: `rate_limit_event` shows the five-hour window at 0.8 used.

### Hypothesis
The time goes to p37 itself, not to the agents. Every command in an app that pulls in many dependencies seems to recheck or re-hash the whole dependency closure; csvedit now includes jsonedit. ui has few dependencies and stays fast. With a fixed 1-hour limit, a story build in csvedit gets only about 50 commands, so these timeouts come from the tooling, not from how the agents work. The silent multi-path `rm` and the loose `click` waste the few commands that budget allows.

### Suggested change
- **Substrate**: cache the checking of dependencies (by store hash) so read-only commands like `board show`, `status` and `rm` skip it. Log how long each command takes in events.jsonl.
- **Command line**:
  - `p37 rm` should accept many paths, or refuse extra ones.
  - `p37 use` should decode `\n` and `\"` the way qa steps do, and accept `deps/X/app`.
  - `click` should prefer an exact match and warn when several labels match.
  - `merge` and `release` should list terms whose type changed, with the dependents that use them.
  - `board done M-…` should close the proposals it merged.
  - `diff` should compare against the package the clone came from.
- **Harness**: base the timeout on the number of turns or on API time, not wall time, or extend it for clones of csvedit and jsonedit. Watch S1-build run 18 against M-csvedit-20, which is merging S3-build now: both rewrite `csvedit/app`.

## phase 14 (2026-11-30 22:46)

### Worked
- **All three stories got a "yes" verdict.** S2-again said yes at the checkpoint. After it, S1-again (maya) said "yes, Maya can do what she came to do, in the browser, without help" and S3-again (priya) said "yes … with no help". Both cite before/after screenshots, `p37 qa --browser` passes 30/30, and storyS1 and storyS3 each pass on the other's change.
- **Story owners coordinated well on the board.** priya and maya split `csvedit/app` by branch: priya took jsonOpen, maya took the table. They held their grafts back ("I left ui at v24 and jsonedit at v38 so your grafts … merge without a conflict"), and S1-again and S3-again merged without trouble.
- **The toolkit plan → tidy loop closed.** All three owners posted to K-tidy which widgets they use, and the lists agreed. K-tidy (276 s) removed 10 unused widgets, added `ui/hint`, and acted on each look note: row baseline, nested-column padding, hint spacing. It wrote a clear "what the toolkit offers" summary, released v27, and filed BUG-89 for launcher's ui/tabs change.
- **Release trains were quiet.** All six R14 tasks finished with "nothing broke". csvedit v29 runs 30 qa checks with 0 failing.
- **Bug tasks from contributors still merged quickly.** BUG-87 (csv) and BUG-88 (jsonedit) were each merged within about 3 minutes.

### Didn't
- **Commands in the csvedit and jsonedit clones were still slow, and two more runs went at or near the 1-hour limit.**
  - S1-build's second attempt finished in 3494 s, with only 106 s to spare.
  - S3-again's first attempt timed out at 3669 s.
  - R14-csvedit used 19 turns but took 1192 s.
- **BUG-89 is stranded.** ana proposed the launcher fix, but launcher has no owner agent, so no M- task was made and the phase ended with it open. launcher is still on ui v20 and csvedit v18.
- **An interrupted rebase gets no warning.** S3-again's second attempt found 24 `.conflict` files from the first attempt's rebase onto an old head. `p37 diff` said "nothing in this change" and `p37 log` showed no rebase in progress. A second rebase was needed after that.
- **Two proposals rewriting one app gave 26 conflicts.** Most were the same edit made on both sides (maya, S1-build).
- **`p37 graft` does not recheck dependents right away.** After grafting ui v26, `status` showed every term complete, but `csvedit/gridBox` was broken and the grid rendered no rows.
- **The ui owner cannot run the apps' checks against its head.** K-tidy released v27 without running csvedit or jsonedit qa against it, because their `deps/ui` was sealed at v26.
- **Friction reported at the checkpoint came up again in this half:**
  - `p37 rm A B C` silently removes only A: 3 more reports, and ui needed 21 calls.
  - `\n` in `p37 use` is passed through literally: priya ×2.
  - `status deps/ui/ui/X` answers "no such term": maya.

### Evidence
- **Run times** (orchestrator.jsonl):
  - line 95: S1-build n18, `seconds 3494.3`, 126 turns, $2.68.
  - lines 109–111: S3-again n23, `timeout` then `3669.2 state open`.
  - line 139: R14-csvedit, `1192.4`.
  - line 140: BUG-89, `proposed`. No merge-task follows before line 141, `meta-start`.
- **API time vs wall time** from the stream results:

  | Stream | API | Wall |
  |---|---|---|
  | 018 maya S1-build | 252 s | 3424 s |
  | 030 priya S3-again | 209 s | 2936 s |
  | 040 R14-csvedit | 30 s | 1118 s |
  | 037 ana BUG-89 | 41 s | 1403 s |
  | 033 ui K-tidy (fast, for contrast) | 227 s | about 276 s |
- **Friction**:
  - priya: "the checkout held 24 .conflict files … p37 diff said 'nothing in this change' and p37 log showed no rebase in progress" (t…162).
  - priya: "After p37 graft deps/ui …@v26, the very next p37 status said every term complete" (t…169).
  - ui: "their deps/ui is sealed at v26 … Expected something like p37 qa --dependents" (t…176).
  - maya: "rebasing one onto the other gave 26 conflicts … A git line merge would have resolved most of them" (t…098).
  - priya: "`deps/ui/ui/theme` … had to write `@csvedit/Msg`" (t…308). A generic value was not instantiated inside the list passed to `cat`.
  - csvedit, in the R14 result: "p37 qa --browser takes longer than the 120s foreground limit" and "my fail search would also match the '0 failing' summary line".
- **Board**: `board/K-tidy/done` says "I could not run their usage checks against v27". `board/R14-csvedit/done` says csvedit was "released csvedit v29". `board/BUG-89/proposal` exists with no M- task.

### Hypothesis
The checkpoint's diagnosis holds for the whole phase: in csvedit and jsonedit clones, 90–97% of wall time goes to p37 commands. In the second half that cost hit runs that had to merge, rebase and resume, and those also need the most commands. Resume state is invisible: diff shows empty and an unfinished rebase goes unreported. Combined with the slow commands, a timed-out attempt costs much of its successor's budget. The orchestrator makes M- tasks only for packages with an owner agent, so a bug filed against a `keep`-only package like launcher can never close.

### Suggested change
- **Substrate**:
  - Cache dependency checking by store hash, and log each command's duration in events.jsonl. This carries over from the checkpoint and is still the top item.
  - `graft` should recheck every term that uses the moved dependency at once.
  - Merges and rebases should auto-resolve conflicts where both sides made the same edit, then try a line merge before writing `.conflict` files.
- **Command line**:
  - `p37 status` and `p37 log` should report an unfinished rebase, onto which head, with `--abort` and `--redo` options.
  - `p37 qa --dependents` should run the dependents' checks with the current head grafted in.
  - `p37 qa` should end with a single PASS/FAIL line and print progress so it fits the 120 s foreground limit.
  - Instantiate generic values in list arguments.
  - The checkpoint items are still open: multi-path `rm`, `\n` in `use`, and `status deps/X/term`.
- **Harness**:
  - Give each `keep` package without an agent a fallback merger, such as the toolkit owner or a generic maintainer, or refuse `board bug` against it.
  - Set per-task time budgets on API time or turns rather than wall time.
  - On reopen, give the next attempt a short note on the previous attempt's state: rebase in progress, files touched.
