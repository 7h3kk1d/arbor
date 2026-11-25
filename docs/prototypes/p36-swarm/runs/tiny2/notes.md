
## tiny run (2026-11-25 01:34)

### Worked
- All four tasks were done in order (T1 → T2 → D1 → T3) in about 70s of wall time out of the 40-minute budget. Total cost was about $0.25 over 47 turns. No task stalled or got reclaimed, and every `board done` came after a `release`.
- The rename disruption went through cleanly. `p36 rename core/maybe/withDefault orElse` also updated core's own test (event 32 changed `core/maybe/orElse`, `core/maybe/withDefault` and `test/maybeWorks`).
- The downstream upgrade could be worked out from `p36 status` alone. After the `graft deps/core …@v2`, status showed `◌ open: deps/core/core/maybe/withDefault`. `p36 status deps/core` then listed `orElse` with the same type, so ui changed one name and was done in 13.8s.
- Friction reports were specific and actionable: three of them, one per non-trivial task.

### Didn't
- **Rename's destination syntax:** two failed tries before the bare-leaf form worked. The error didn't point to the right form.
- **Failures look like no-ops in events.jsonl:** failed commands (both bad renames, `release ui v1`) are logged with `before == after` and no error or exit field. You can't tell them apart from no-ops.
- **No rename hint downstream:** status reported the dangling `withDefault` but didn't mention that core's oplog renamed it to `orElse`. ui had to guess from the type.
- **Scoping and docs gaps:** bare `Maybe` isn't visible inside `core/maybe/`, but the README examples use it. `Node.Canvas` isn't documented, so ui's first test had a non-exhaustive case (event 20, `broken: 1`). A generic term with an unused type variable showed as `partial` until its result type was ascribed.
- **Raw hashes in types:** v2's types print as `(@d70098 a)` instead of `deps/core/core/Maybe a`.
- **Shell denials:** the harness denied one shell command per session in three of the four sessions (multi-op heredoc, brace+quote heredoc, `sed -i`). Each time the worker fell back to the file tools.

### Evidence
- events.jsonl 29: `rename core/maybe/withDefault core/maybe/orElse` (no change). 31: `rename maybe/withDefault maybe/orElse` (no change). 32: `rename core/maybe/withDefault orElse` (worked). Stream 003 line 9: `is not a name (letters, digits, _ and ', not a keyword)`.
- Friction, core: "Expected the full destination path, as with git mv; the error message doesn't hint at this. Also README lists rm/rename twice."
- Friction, core: "Inside core/maybe/, the type Maybe (at core/Maybe) was not visible by bare name (names look down only), and the README's examples use bare Maybe/Nothing/Just."
- Friction, ui: "Docs didn't say Node has a Canvas constructor … a generic term with an unused type variable (labelOr's msg) was 'partial' until I ascribed the result type."
- events.jsonl 24: `release ["ui","v1"]` was logged like a normal command, but stream 002 line 39 shows it only printed usage. The T2 body's "Your package is ui" made the worker hedge with `p36 release v1 …; p36 release ui v1`.
- Stream 004 line 11: `deps/core/core/maybe/orElse : forall a. a -> (@d70098 a) -> a`.
- Stream 004 line 14: `sed in '…/parties/ui/labelOr.p36' needs approval`. Stream 002 line 15: `Contains brace with quote character`. Stream 001 line 9: `This Bash command contains multiple operations`.
- orchestrator.jsonl: T1 29.0s, T2 24.9s, D1 12.2s, T3 13.8s, all `state: done`.

### Hypothesis
The substrate is sound for a one-hop rename-and-upgrade. The remaining cost is all at the edges: command-line argument conventions (rename's TO), error messages that don't show the expected form, docs that don't match the scoping rules, and a log that hides failures. The harness's permission policy adds a fixed one-turn penalty per session that has nothing to do with arbor. At this scale, the substrate's interesting behaviours (rename showing up in ui's status, hash-named types) only showed up once. A run with more hops is needed to stress them.

### Suggested change
- **Command line:** make `p36 rename FROM TO` accept a full path for TO when its parent matches FROM's. Otherwise, reject it with: "TO is a leaf name; did you mean `orElse`?" Remove the duplicate rm/rename lines from the README.
- **Substrate:** when a grafted dependency's oplog contains `rename X→Y` and the local code references X, have `status` print `◌ open: …/withDefault (renamed to …/orElse in core v2)`. Render types from sealed deps by name, not `@hash`.
- **Docs:** state the "names look down only" rule in the README, and rewrite the examples with full paths (`core/Maybe.Nothing`). List all of `Node`'s constructors, including `Canvas`.
- **events.jsonl:** add `exit` and `error` fields to each entry, so failed commands are visible to the meta-analyzer.
- **Harness:** allow-list file-writing shell commands (heredoc, `sed -i`) inside each worker's own party directory. Alternatively, tell workers up front to use the Write/Edit tools. Remove "Your package is ui" from T2's body, or give `release` a NAME-free signature in the usage text.
- **Next run:** add a second consumer, plus a disruption that changes a type signature rather than a name.
