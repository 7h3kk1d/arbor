
## phase 2 (2026-11-25 07:29)

### Worked
- All 8 seeded tasks and 3 disruptions (D1 dict, D2 button, D3 button-upgrade) ended done in about 230s, for about $2.89 across 19 sessions. Every merge had 0 conflicts, and no release shipped with failing tests.
- The split between proposer clones and owner merges worked: ana-on-core, ben-on-ui, ana-on-ui and ben-on-lanterns each proposed, and core, ui and lanterns each merged and released.
- The ui merger caught a gap that the tests could not. U4 ("every widget takes a tooltip") merged cleanly, but ui/slider had arrived at the same time through U3, so ui added the tooltip to it by hand before releasing v4.
- D2 was a breaking change to ui/button, and it landed in one session with all 8 tests passing.
- lanterns found its own broken terms after `rm setAt` and `rm view` (status exit 1) and fixed them before releasing.

### Didn't
- **Three of 19 sessions ended "open" and had to be reopened (about $0.50, roughly 17% of spend).** In two of them the merger closed the proposal (C4, U3) but not its own merge task (M-C4, M-U3). That happened because `board done` with evidence in parentheses was denied by the shell permission check, and the agent, correctly, did not retry.
- **D3's "comment that nothing needed changing" route doesn't close the task.** ana commented, as the task allowed, and the session ended "open". The rerun then proposed an empty change, which created M-D3, a fast-forward merge, and ui v7, a release with nothing new in it.
- **Vec now exists twice.** E4 checked core's releases at t=465, when core had only v1 and v2, and wrote its own `Vec`, releasing engine v2 at 476. Core v3 with `core/geom` Vec came out 3 seconds later at 479. E4's `after` was only E3, not C4.
- **D1 changed the dict's representation, but no dependent picked it up.** Engine is still on core@v2, and nothing checked whether anyone relied on insertion order.
- **Evidence text gets split into words.** `board done` and `describe` evidence is often stored word by word (events 62, 104, 118, 121, 134), which loses the quoting.

### Evidence
- orchestrator: `reopened M-C4` (line 19), `reopened M-U3` (line 25), `reopened D3` (line 46).
- 006-core-M-C4 result: "`p36 board done M-C4 …` was denied before it ran. My evidence text contained parentheses … there was no one to approve the prompt."
- friction (ui): "A previous session lost its last turns to this and left M-U3 unfinished." Further parens denials appear for `describe` (friction line 7) and `board done` (line 6).
- 017-ana-D3: "I commented on D3 … I didn't run `p36 board propose D3`, since there is no change to merge, and I didn't mark D3 done."
- events 159–178: ana-on-ui ran `rebase` twice, then `propose D3`; ui's `merge` fast-forwarded to its own head 27e07c31, and ui released v7. friction (ui): "describe said 'no change yet' … the reason is only on the board."
- event 55, E4 done: "Core v1/v2 has no Vec, so engine defines Vec alias"; event 59 is core `released v3` with geom Vec.
- friction (core, D1): "nothing enforces the new 'sorted' invariant … expected … a reverse-dependency query".
- friction (ui, U4): "a merge listed the terms that only the other side added".

### Hypothesis
Most of the waste came from how a task gets closed, not from the substrate. Free-text evidence passed as a shell argument fails the permission check whenever it contains parentheses. On top of that, the agent closes the proposal it merged but forgets the task that tracks the merge. The harness also counts only done or proposed as complete, so the comment route the task itself offered looks like failure. Separately, dependency edges on the board only reflect order (`after`), not which releases a task needs. Without `requires`, parallel tasks race and duplicate shared types, and an upstream change like D1 reaches nobody.

### Suggested change
- **CLI:** let `board done` and `describe` take evidence from `-m '<text>'`, `-F <file>` or stdin, and store it as one string. State this in the README.
- **CLI:** when someone runs `board done` on a proposed task X and M-X is claimed by the same party, close M-X too, or at least warn that it is still open.
- **Harness:** treat `board comment` on a task whose text allows "or comment" as done. Better, add `p36 board done <id> --no-change`, so nothing gets proposed and no empty merge or release follows.
- **Harness:** add E4 `requires C4`, or more generally, make tasks that touch a shared type wait for the task that introduces it.
- **Substrate:** give `p36 merge` a list of terms that only the other side added, to support intent checks like U4's. Add a reverse-dependency query (who grafts core and uses core/dict) and a notice to grafters after a release, so disruptions like D1 reach their dependents.
- **Substrate:** let a fast-forward merge carry a description.
