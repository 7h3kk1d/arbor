
## phase 3 (2026-11-25 07:52)

### Worked
- All 12 phase-3 tasks ended `done` in about 300 s of wall time for about $3.13 in total. The four disruptions (D4 rename-vec, D5 follow-vec, D6 tabs, D7 follow-tabs) were each absorbed in under 40 s.
- Following a breaking change upstream worked from start to finish. engine (D5) grafted core v5, `status` exited 1 at one break, it fixed it and released. launcher (D7) grafted ui v9, `status` exited 1 on `launcher/play/app` and `launcher/play/settingsPanel`, it fixed both call sites, released, and recorded the reason with `describe`.
- A cross-party proposal went through cleanly. `launcher-on-lanterns` cloned, proposed A2, and the orchestrator spawned M-A2 for lanterns, which merged with "0 conflicts" and released v5 in 14 s.
- Workers used `dependents` before making changes: engine `dependents Vec`, core `dependents core/geom`, ui `dependents ui/tabs`.
- Catch-up tasks were cheap: U6, G3 and E5 cost $0.07–0.19 each.

### Didn't
- `p36 rename` did not rewrite type-position references or the declared alias name. core fixed five files by hand.
- Board task texts named release numbers that were already taken. L1 said "Release v1" and shipped v2; D7 said "release v2" and shipped v3. Nothing warned the worker.
- The packages did not fit together well. prisms v1 exports no app, view or events, and host/ui has no Node map. L1 had to rebuild the prisms game and redraw the board from lanterns shapes. It was the outlier at 145 s, 62 turns and $1.03, a third of the phase's cost.
- Workers had no command that shows what a dependency offers. `status deps/ui` on a directory "only says that it is a directory". The `--restricted` file tools blocked direct reads twice: prisms on `parties/lanterns` and D7 on `parties/ui/ui/tabs.p36`. Workers fell back to `open` or to asking for each term by path. L1 made 23 Read calls, mostly into opened deps, before its first Write.
- A record type could only be widened by hand. Adding one field to the lanterns model meant editing it in five places (A2).

### Evidence
- D4 transcript (streams/004 line 13): "renamed core/geom/Vec to V2 / core/geom/add: could not rewrite Vec (a binder of that name?)", repeated for contains, scale and sub. Friction from core: "Expected rename to rewrite type-position references and the declared name."
- board/L1/task ends "Release v1." Friction from launcher: "launcher already had a v1 … so the launcher app shipped as v2." Friction on D7: "The board task text had a stale version number with nothing to warn me."
- Friction from launcher: "prisms v1 offers no app, view or events, only levelP/solved/trace … no Node map in host/ui, so a game view (Node Input) cannot be embedded." orchestrator.jsonl line 28: L1 seconds 145.1, turns 62, cost 1.03.
- Friction from launcher: "p36 status deps/ui on a directory only says that it is a directory." events lines 136–137: `status deps/ui`, then `status deps/ui/ui/tabs`.
- Friction from ui (U6): "p36 graft lists core releases as \"core v1 v2 v3 v4\" but other checkouts as \"v1 v2\"" and "a short \"used by: none\" line in p36 status deps/core would have told me."
- Friction from launcher-on-lanterns: "hand-editing the same inline record type in update, step, draw and both tests … unclear whether to run p36 new before p36 board propose."
- D5 `board done`: engine kept the name `Vec` as an alias of `core/geom/V2`, so the rename never reached engine's own users.

### Hypothesis
Workers handled the mechanics of following a change (graft, see breaks, fix, release) well. The slow and expensive work came from three gaps:
- **What a dependency offers.** Workers could not see a dependency's public surface, so they read files.
- **What the next release will be.** The board text carried release numbers written ahead of time, and they went stale as parties released.
- **Contracts between packages.** No task asked prisms to export a playable unit or ui to embed a view, so the integrating party (L1) paid for it.

`rename` treats a type alias name like a value binder, which is why it bails on annotations.

### Suggested change
- **Substrate:** make `rename` rewrite the declaration head and type-annotation occurrences of type aliases. Add `p36 refs <type>` (or `dependents` over type positions) so a record type can be widened in every place it is written.
- **Command line:** `p36 status <dir>` should list the terms under it with their signatures. On a `deps/X` path it should add a "used by: N terms" line. `graft` should print release names in one consistent form (`v4`, not `core v4`).
- **Command line:** `p36 release` should accept `--expect vN` and refuse on a mismatch. It could also print "next release would be vN" in `board show`.
- **Harness:** stop putting literal release numbers in task texts. Say "release the next version", or have the board fill in the number when the task is claimed.
- **Harness:** before seeding an integration task like L1, add tasks that ask each game package to export `app`/`view`/`events`, and ui to provide an embeddable game view. Say in the task prompt whether `p36 new` is needed before `board propose`.
