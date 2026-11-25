
## phase 4 (2026-11-25 08:11)

### Worked
- All 10 tasks ended `done` (E6, L4, P2, L5, D8, T1–T5) for about $2.58 in total. There were no stuck claims or rework loops.
- Embedding now works end to end. L4 needed no code change ("No code change needed", released v6). P2 gave prisms an app built on lanterns' app. L5 removed the launcher's rebuilt games and shows each game's own `app.view` through `deps/host/mapNode` (25/25 scripted-run checks, 54 tests, no marks).
- `p36 rename` worked at both scales. E6 renamed Vec→Pos and the vec/ directory to pos/, reporting per-level counts with typed 0 and value 0. D8 renamed append→concat and only rewrote `test/listWorks`.
- `p36 dependents` predicted the breakage correctly. D8's done note lists ui play/app, lanterns draw/events/update, prisms through `deps/lanterns/deps/engine/deps/core`, and launcher through `deps/ui/deps/core`. That is exactly the set that broke in T2–T5. E6's dependents showed no users under vec, and nobody broke.
- The release train ran in dependency order without explicit `after` on T3 or T4: core v6 → engine v6 (T1) → ui v10 / lanterns v7 → prisms v3 → launcher v5. Each disruption was injected after the upstream release.

### Didn't
- **Stale version label.** When two releases share a head, `status` names the first tag. Lanterns v5 and v6 are the same hash (#fc935679), so after a correct graft of v6, status still said "lanterns v5, behind: v6 is out". This cost prisms some confusion in P2. L5 took the most time and money in the phase (132s, 63 turns, $0.97), with most of the overspend on this.
- **Renames don't carry downstream.** Four parties (ui, lanterns, prisms, launcher) each found `append is not bound (an open name nobody wired)` and mapped it to concat by hand. The release knew about the rename but no graft or status message mentioned it.
- **Transitive reach.** Lanterns, prisms and launcher reach core through nested graft paths. They break when an intermediate package moves, not when core moves, and the error names only the deep path.
- **Quoting.** An apostrophe in core's friction text broke the single-quoted shell argument.

### Evidence
- **L5's graft loop:** orchestrator.jsonl line 14 (L5: 132.4s, 63 turns, $0.966). events.jsonl lines 37, 44, 49 graft `deps/lanterns …@v6` three times. Between them: line 46 `help` exit 2, line 47 `log`, line 48 `rm deps/lanterns`. The L5 transcript says "The lanterns graft isn't sticking" and later "lanterns v5 and v6 are the same head".
- **Friction (launcher):** "Status should name every release a hash carries, or say it is already current, instead of telling me to run the graft I had just run."
- **Friction (prisms, P2):** "said grafted, but p36 status kept saying lanterns v5 and behind: v6 is out". P2 status exited 1 at events lines 24 and 26.
- **Failed fix attempts after grafts:** events lines 86–87 (ui), 97 and 100 (lanterns), 111–113 (prisms: status on `deps/lanterns/deps/engine/deps/core`), 126–130 (launcher: 5 non-zero exits in a row). T5 stream line 26 shows "append is not bound (an open name nobody wired)".
- **Friction (launcher, T5):** "No message said core v4->v6 removed or renamed append. I had to compare the list of terms by hand to find concat."
- **Friction (core, D8):** "Expected dependents to flag a use that goes through another package graft rather than a direct one. Also: an apostrophe in my text broke the single-quoted argument."
- **Friction (prisms, T4):** "Expected a hint like 'append was renamed concat' or a way to depend on core directly."
- **T3 workaround:** lanterns' done note says it "grafted core v6 … now use deps/core/core/list/concat". Lanterns changed its own code from the nested core to a direct graft. Launcher did not, and said that "grafting core directly would have been a second copy".

### Hypothesis
A version is a property of the release, not of the hash. When `status` looks up a label by head hash, any no-change release makes it lie, and agents believe status over the graft output. A rename is recorded as a code change, not as a fact other packages can see. So every downstream party has to work out the mapping again from an open name. With deep transitive paths this costs one manual fix per layer, while the substrate already knows the answer.

### Suggested change
1. **Substrate/status:** when a grafted hash carries several release tags, show all of them (`lanterns v5=v6`) and compute "behind" against the newest one. Never suggest a graft to the hash that is already grafted.
2. **Substrate/release:** record each `p36 rename` (old path → new path) in the release metadata. When `graft` or `status` find an open name that a recorded rename covers in any dependency, including transitive ones, say "append was renamed concat in core v6" and offer `p36 rewire OLD NEW` (or apply it with `--follow-renames`).
3. **CLI/dependents:** label each use as `direct` or `via deps/X` and name the package that has to move first.
4. **Harness:** have `board done` and `friction` read their text from stdin or `-F file` by default in worker prompts, so quotes in the text can't break the argument.
