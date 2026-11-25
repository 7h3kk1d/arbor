# p35 — agent checkouts

**Question.** Can a directory of files be a faithful view of a party, so that an agent can
build software in arbor with ordinary file tools and one command? What does an agent struggle
with first?

p35 is p34 with a party on disk, files as its view, a command line for agents, and a launcher
for an isolated `claude -p` worker. Fourth of p32–p36 (Notion: "Arbor: swarm stress-test plan").
It ends with the solo baseline, run here as two small smoke runs.

## A checkout

```
<checkout>/                 what an agent edits
  lib/double.p35            a term: its text, byte for byte
  deps/host.sealed          a dependency kept by hash ("graft <hash>")
  ~wires                    how this directory wires its children's open names
  README.md                 the agent reference (ignored by p35)
  .arbor/objects/<hash>     the party: text-level objects, verified on load
  .arbor/state, oplog       base, head, change, opened grafts; how changes evolved
  .arbor/events.jsonl       one JSON object per command
```

- **The party is the truth; files are a view.** Files are read *over the head's draft*: what a
  directory is built on, and whether it is an opened dependency, come from the head. So files
  carry only what an author writes: terms, wiring, and which dependencies are there.
- **Every command takes the files in.** If they differ from the head's draft, that is an edit,
  a commit amending the current change, and open names are autowired. An agent never adds or
  commits; it looks (`p35 status`), and the look records what it did.
- **Only text-level objects are stored**, as between parties (p29); every other level is
  derived again in each process. A file edited by hand does not match its hash and is refused.
- **Parties are directories.** `fetch`, `merge`, `rebase` and `graft` read another checkout's
  `.arbor/` read-only; objects are written whole and renamed into place.

**Commands:** `init`, `clone`, `status` (exit 0 and a `result:` line when every term is
complete and every test passes), `test`, `run`, `log` (changes with their test counts),
`diff`, `describe`, `new`, `undo`, `fetch`, `merge`, `rebase`, `graft`, `open`, `rename`,
`head`. `-C DIR`; `$ARBOR_EVENTS` adds a shared event log.

## The worker

`scripts/agent.sh CHECKOUT TASK [MODEL] [MINUTES]` runs one headless worker:

```
claude -p TASK --restricted --tools Read,Edit,Write,Glob,Grep,Bash \
  --allowedTools Read Edit Write Glob Grep "Bash(p35 *)" --permission-prompts none \
  --strict-mcp-config --append-system-prompt BRIEF --output-format stream-json --verbose
```

- The file tools are confined to the checkout, and the shell may run only `p35`.
- `README.md` is the agent reference (`agent-reference.md` here). It covers files, names, the
  language, apps and the commands.
- The brief asks for a FRICTION section at the end.
- After the run, the script checks the stream's first event: its tools must be exactly the
  allowed ones.

## The smoke runs (solo baseline, small)

| Task | Model | Time | Cost (API-equivalent) | Result |
|---|---|---|---|---|
| `core/Maybe` with map, withDefault, andThen; `core/list/findFirst`; tests with edge cases | Sonnet | 28 s, 19 turns | $0.09 | done: 4 tests, 10 checks |
| graft the host from a registry checkout; a tally app (+1, +5, clear, best); script and scripted-run test | Sonnet | 32 s, 14 turns | $0.08 | done: 1 test, 2 checks; `p35 run` trace correct |

Both workers read the README first and followed it: they named tests `…Works` as it advised,
and used `p35 describe`. Their friction reports found:

1. **A checker gap**, fixed. `case m of { Nothing -> Maybe.Nothing | Just x -> … }` was
   marked "branches disagree": a bare polymorphic constructor in one branch was not
   instantiated before the branches were joined. Branches of `if`, `case` and list `case` are
   now instantiated (`Check.branch`); a test covers it.
2. **Exit codes are invisible under isolation**, fixed. `p35 status; echo $?` is a chained
   command, so it is refused. `status` and `test` now end with a `result:` line.
3. **A bare `[]` that nothing fixes leaves a term partial**, not fixed. In the tally's
   `subs = \m. []`, inference solves the element type in its first pass, but the second pass
   re-checks the elaborated term, and nothing carries that solution on a bare `[]`. The
   reference now says to write `([] : [T])`, which the worker had found for itself. A real fix
   needs an erasable annotation on `[]`.
4. **A misleading status**, fixed. `p35 status deps/host` said "failed: not built"; it now says
   what the path is (a sealed dependency, a directory).
5. **Chained shell commands are refused** (by design). Both workers first tried
   `mkdir … && echo … > file`, were refused, and switched to the Write tool. The reference now
   says the shell is for `p35` only.

## Findings

1. **The round trip holds.** The demo's whole app tree (opened and sealed dependencies, wiring
   in many directories, a patched dependency) written as files and read back is the same
   draft, and builds to the same head (`test/checkouts.re`). Wiring and grafts are
   expressible in files: p31's open question "files hold no wiring" is answered by `~wires`.
2. **Every look is a commit.** A file-based agent's edits become a commit when it next runs
   `p35`, so the history's grain is the agent's rhythm of checking. Both workers' changes
   were one change each, amended by every `status`.
3. **The isolation's one uncertainty is settled.** The launch check saw exactly six tools and
   no MCP servers: `--strict-mcp-config` keeps claude.ai connectors (Notion) out.
4. **Agents read the reference and obey it.** Every rule it stated was followed (test names,
   `describe`, qualified constructors from outside `core/`). What friction remained was about
   what it did not say (`([] : [T])`, the shell) and a real checker gap. The language and
   commands were enough for a stranger to finish both tasks in under a minute each.
5. **Friction reports find real bugs.** Of five items, two were checker or tool bugs fixed the
   same hour (1, 4), one a tool gap closed (2), one a documented limit (3), and one intended
   (5).
6. **Spans were not missed.** Neither worker had trouble finding a mark from p31's "at
   <subterm>" (both met marks and fixed them in one edit). Spans stay deferred.

## Limits

- No hub: parties are directories on one machine; no permissions (only the maintainer moves a
  package's line). p36.
- Derived levels are recomputed in every process; fine at this size.
- One writer per checkout is assumed, not enforced.
- The bare `[]` limit above.
- The full solo baseline the plan describes (core, ui basics and a minimal lanterns by one
  agent) is not run: only the two small smoke runs. It belongs with p36's first run, where the
  observatory can show it.

## Build

From `prototypes/p35-agent-checkouts`: `eval $(opam env --switch=. --set-switch) && dune build
&& dune runtest` (106 alcotest/qcheck cases: p34's 101 plus 5 in `test/checkouts.re`). CLI:
`_build/default/bin/p35.exe`. Worker: `scripts/agent.sh CHECKOUT TASK_FILE [MODEL] [MINUTES]`.
