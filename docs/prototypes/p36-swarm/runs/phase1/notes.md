
## phase 1 (2026-11-25 07:06)

### Worked
- All 8 tasks reached `done` in about 4.7 minutes of wall time for about $2.17 (orchestrator.jsonl lines 3–26). The `after` ordering held: C1 ran first, C2/C3/U1/E1 ran after it, then U2, E2 and G1.
- The opus parties (core, ui) finished each task in one session of 15–41 turns. Their `board done` notes were specific: release hash, test counts, and `status` exit codes (events 15, 43, 51, 91).
- When a task gave the full absolute path, grafting worked first time (ui event 20/27, lanterns 134/137, engine event 98 after the fix).
- Friction reports were plentiful and precise (14 entries). Several are ready to act on as written (#6, #9, #12).

### Didn't
- **E1 lost 3 sessions (n=3, 5, 8) to a missing host path in the config.** The task said "Graft core@v1 and the host" but gave no path, unlike U1's text. The run was only unblocked by a hand edit (orchestrator line 18 `manual`).
- **Releases are silently mutable and auto-named from whatever argument is given:**
  - engine ran `release engine` twice (events 108, 129). `releases/` holds only `engine`, so E1's #13e4d637 was overwritten by E2's #f7d12c50, and no `v1`/`v2` exists.
  - core ran `release core` then `release v1` (events 114–115), which moved v1 from #a1acc297 (C1) to #69c3008b (C3). ui and engine had grafted the old v1 and lanterns got the new one under the same name.
  - C3 never released a new version number.
- **G1 was marked done without its main dependency.** "Built without engine: engine has no release (v1/v2 graft failed)" (event 145). The engine → game integration this phase was meant to show never happened, and nothing on the board caught it.
- Failed `graft` attempts (`not a checkout`, `has no release`) do not appear in events.jsonl at all. They are only visible in streams 003/005/008/011, so events.jsonl understates the E1 and G1 trouble.
- `p36 test` hides test files that fail to parse and still reports "every test passes" (friction #6).

### Evidence
- **E1 path problem:** orchestrator `reopened E1 attempts 1` (n=3, $0.126), n=5 ($0.056), and n=8 ended `state: "claimed"` (abandoned while still claimed). Then the `manual` note: "the host's path was missing from the config". Board comments (events 45, 68, 80): "tried ../host, host, ../../host, ../../../host at @v1; none is a checkout". Friction #7: "Two sessions have now lost time guessing."
- **Releases:**
  - engine: event 106 `release engine v1` → exit 2 (usage), then event 108 `release engine` → exit 0. Friction #10 shows the misreading: "release takes only NAME and auto-numbers". Friction #13: "'p36 release engine' printed a hash, not a vN name".
  - core: friction #12, "It created a release named 'core' with no warning; I re-released as v1."
  - On disk: `parties/engine/.arbor/releases/engine`, `parties/core/.arbor/releases/{core,v1,v2}`.
- **G1:** stream 011 lines 16–24 show `graft deps/engine …/engine@v2` and then `@v1`, both failing with "has no release". Friction #14.
- **Description merge:** friction #11, "p36 describe silently replaced the previous description of core-1 … my random work got merged into the same change". C2's session never ran `p36 new`.
- **Shell harness:** friction #1, #13 and #14 report heredocs, pipes, `cd` and `$VAR` loops being denied. Streams 003/005 show `for h in …; do p36 graft deps/host ../$h@v1; done`.
- **Language:** friction #2 (no type alias), #4 (`status` hides constructors; reserved `as` not named in the error), #8 (no `==`/render for Node in tests), #9 (`-3` doesn't parse), #13 and #14 (a `Node a` left unresolved gives "not an app" without pointing at the missing annotation).

### Hypothesis
The main failures were about naming and identity, not the language.
- `release NAME` accepts any string and silently overwrites an existing name. Agents reasonably read NAME as the package name, so release names stopped meaning anything.
- Downstream tasks name versions (`engine@v2`) that nobody checks actually exist.
- A task can be marked `done` while its stated dependency is missing, so integration failures turn into quiet workarounds instead of blocked tasks.
- Sonnet parties guessed paths for longer and made more of the naming mistakes. Opus parties also hit the release mistake (core).

### Suggested change
- **Substrate:**
  - Make `release` take `VERSION`.
  - Reject names that already exist unless `--force` is given, and print `released <pkg> vN = #hash`.
  - Offer `release --next` to auto-number.
  - Warn on names that don't match `v\d+`.
  - Make `describe` warn when it replaces an existing description, or open a new change automatically after `release`.
- **CLI:**
  - Make `p36 graft` with no args (or `graft --list`) list sibling checkouts and their releases.
  - Make "not a checkout" and "has no release X" errors list the releases that do exist.
  - Make `p36 test` report test files that fail to parse as `broken`.
  - Make `status deps/X` show constructors.
- **Harness:**
  - Check at setup that every task body containing "graft" has an absolute path, generated from `{parties}` as U1's is. This would have caught E1.
  - Before releasing a task, check that the releases its body names (`engine@v2`) exist, and hold it as blocked if not.
  - Refuse `board done` when the claimed graft isn't present in `deps/`.
  - Log failed commands to events.jsonl too.
  - Allow compound shell commands (heredoc, `cd &&`, loops) inside the party checkout. Three parties reported losing turns to these being denied.
