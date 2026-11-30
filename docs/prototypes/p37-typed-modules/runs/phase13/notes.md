
## phase 13, checkpoint (2026-11-30 16:32)

### Worked
- **The person's reports arrived as usable tasks.** BUG-54 (Apply value unclear, Add key does nothing), BUG-60 (header padding, filter is distracting) and BUG-65 each came with a gesture replay and a ready-made `qa/reported…` check. BUG-54 was merged in M-jsonedit-23. BUG-65 was a feature request, not a bug; the person had it turned into REQ-1, the maintainer is working on it, and cy's run was stopped after 42.8s.
- **The browser-only checks found real faults.** qa-json's B1-jsonedit took 688s and $1.03, and filed 5 jsonedit bugs (BUG-55 to 58) and 1 ui bug (BUG-59). All six are merged. BUG-55, the key box cleared on every key, and BUG-56, undo stepping back one keystroke, are exactly the cases this phase was built to catch.
- **Merges kept up.** jsonedit ran M-22 to M-26, each in 2 to 9 minutes. ui merged BUG-59 in 20s.

### Didn't
- **Duplicate bugs.** 6 of the 19 bugs filed this phase repeat a bug whose fix was still waiting as a proposal:
  - BUG-62 repeats BUG-55.
  - BUG-61 repeats BUG-56.
  - BUG-63 repeats BUG-57.
  - BUG-64 and BUG-67 both repeat BUG-58.
  - BUG-70 repeats BUG-59, which was already merged into ui v23 that csvedit hadn't grafted yet.
  
  Contributors run `p37 qa --browser` in their own clones, see failures that a waiting fix already covers, and file them as new bugs. Each duplicate then cost a contributor run, and later a merge.
- **qa-games found nothing in 30 minutes.** B1-launcher timed out at 1898s having filed no bugs: about 20 runs of `p37 use --browser --live`, and no `board bug`. The retry (n=31) has so far only run `p37 qa --browser`. B2-launcher and the release task R13-launcher are waiting on it.
- **The long runs are close to the limit.** B1-csvedit took 1746s and 70 turns. dee's BUG-60 took 1587s and 82 turns, then said "I haven't looked at the page screenshots… The new check only tests the text of the padding". A visual complaint was fixed with a check that only compares text, and the screenshot was never looked at.
- **A bug named a check the fixer didn't have.** BUG-71 names `qa/headerAboveGrid`, which exists only in the B1-csvedit proposal, so ana had to write a substitute without seeing the original.

### Evidence
- Orchestrator log:
  - Line 73: `timeout qa-games B1-launcher`. Line 80: the run ended with `state open`, cost null.
  - Line 51: cy's BUG-65 ended with cost null.
  - Line 100: dee's BUG-60 ran 1587s, 82 turns.
- Board done notes:
  - BUG-62: "cannot reproduce at this head… that is BUG-56 (proposed)… covered by open proposals BUG-57/58".
  - BUG-63: "Already fixed in this clone head".
  - BUG-70: "already fixed in ui v23… csvedit needs to graft ui v23".
- Friction from the maintainer, jsonedit: "Merging two proposals that duplicated a fix already on head: each re-added the same helper (collapsedAfterDelete) and conflicted on app."
- Friction from ana-on-csvedit.BUG-71: "it only exists in proposal B1-csvedit, not in my clone".
- Friction from qa-csv: `p37 use … type 1 a,b\n1,2` types a literal backslash-n. Friction from qa-json: `click "a"` silently pressed [Apply value] instead.
- Friction from ben and cy: `p37 test` and `p37 status` print too much output; they asked for `--quiet` / `--failing`.

### Hypothesis
Contributors work from a clone taken at the moment they claim a task. Neither the board nor `qa --browser` tells them that a failing check is already covered by a fix waiting as a proposal, or by a newer dependency release, so "fails in my clone" turns into "new bug".

qa-games has a wider brief: seven needs, three games, and live play. Exploring alone fills its 30 minutes before it files anything, and it has no step that says "file now".

### Suggested change
1. **Mark checks already covered.** When `p37 qa --browser` sees a failing check, it should say "covered by open proposal BUG-NN" or "fixed in deps/X vN" if that check's name appears in an open proposal or a newer release. Also make `p37 board bug` warn when the named check appears in an open bug or proposal.
2. **Send the named check with the bug.** When a bug names a check that lives only in a proposal, copy that check into the clone of whoever claims the bug.
3. **Split B1-launcher by game.** Run Lanterns, Prisms, Orchard and menu/editors as separate tasks, or raise its time limit to 45 minutes and tell it to file each bug as soon as it finds it.
4. **Make `p37 use` turn `\n` in typed text into a newline**, as qa checks do, and **reject a `click` that matches more than one button**: an unclear prefix should be an error, not a guess.
5. **For people's reports about layout, require a screenshot** (`show` in `--browser`) in the done or propose note.
