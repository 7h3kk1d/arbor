
## tiny run (2026-11-25 01:30)

### Worked
- T1 (core) and T2 (ui) both finished cleanly and quickly: claim → write → `p36 status` → describe → release v1 → `board done`, each with concrete evidence. T1 took 27s/15 turns/$0.07 and T2 took 41s/26 turns/$0.15.
- The cross-party dependency worked. ui grafted `registry@v1` and `core@v1`, used core's `withDefault`, and its tests passed 2/2 (7 checks).
- The `after` gating and the rename disruption fired in the right order. D1 was injected when T2 finished, and T3 stayed blocked on D1.
- Friction reports were specific and could be acted on: three reports, one per task, each saying what was expected.

### Didn't
- D1 (the rename) was never finished. core added `core/maybe/orElse` and moved the tests over, but couldn't remove `core/maybe/withDefault`. Because of that it didn't release v2 or mark D1 done.
- T3 (ui upgrade to core v2) never started. This disruption was the point of the run, and it was never tested.
- The orchestrator saw D1 end in the `claimed` state and declared `stuck` straight away. It did not retry, reassign or release the claim. The run used about 78s of its 40-minute budget.
- `p36 status` reported "done" (exit 0) while the old and new names both existed. "Done" didn't check that the rename had actually happened.

### Evidence
- `orchestrator.jsonl`: `{"event":"end","agent":"core","task":"D1","seconds":20.5,"state":"claimed"}` and then `{"event":"stuck","pending":["D1","T3"]}`.
- `events.jsonl` line 39: `"cmd":"rename","args":[]` left the state unchanged, because the command doesn't exist. Line 40: status `changed: ["core/maybe/orElse","test/maybeWorks"]`.
- `streams/003-core-D1.jsonl`, line 14: `cd core/maybe && cp … && rm withDefault.p36 && … sed -i …` was denied with "Multiple directory changes in one command require approval … anything else that requires approval will be denied the same way for the rest of this session". A plain `rm core/maybe/withDefault.p36` was denied later as well.
- D1 transcript, line 30: status lists `core/maybe/withDefault complete` and `core/maybe/orElse complete`, then ends with `result: done … (exit 0)`.
- Friction from core: "p36 has no rename command (unknown command), and the shell denied rm … Expected p36 rename OLD NEW (or a way to delete a term)." The transcript adds: "The error message points at `bin/p35.re`, which is stale."
- Friction from ui: "dep term paths (deps/core/core/maybe/withDefault) were undiscoverable without p36 open; p36 status on a sealed dep lists nothing", "'as' is a reserved word, not in README" and "== on any Node is a type error".
- Friction from core (T1): "status said only 'open: a', which doesn't hint that a type abstraction is needed."

### Hypothesis
The task text promised a `p36 rename` that the command line doesn't have. The harness's permission rules allow file tools to create and edit files but not to delete them, so in this setup a term can't be removed at all. A single rejected compound command then poisoned the whole session ("denied the same way for the rest of this session"). The orchestrator treats an agent ending in `claimed` as final, so one missing feature stopped the entire dependency chain. Separately, status checks only that each term is complete and its tests pass, not what was intended, so an agent can't tell a half-finished rename from a finished one.

### Suggested change
- **Command line:** add `p36 rename OLD NEW`, which moves the file and rewrites references in the checkout and its tests. Also add `p36 rm TERM`. Update the stale `bin/p35.re` pointer in the unknown-command message.
- **Command line:** make `p36 status DEP` list a sealed dependency's terms with their full paths (e.g. `deps/core/core/maybe/withDefault`). When an annotation has a free type variable, have status hint "did you mean `/\a.`".
- **Harness:** pre-approve `rm` inside the agent's own party directory, or route deletion only through `p36 rm`. Stop one denial from locking out every later approval.
- **Orchestrator:** when a task ends in `claimed`, release the claim and start a fresh session with the transcript's blocker (`needs_action`) included, before declaring `stuck`. Record the blocker in `orchestrator.jsonl`.
- **Task text / README:** say that task paths like `core/…` are relative to the checkout. Document reserved words (`as`) and that `==` doesn't work on `Node`.
