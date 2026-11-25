# p35 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Entries are **agreed** or **made alone**, as in
p32–p34.

---

### 2026-11-25 — Agents work in files, one term each — agreed

**Decision.** An agent's interface is a directory of `*.p35` files plus the `p35` command, not an
MCP-only API.

**Why.** p31 chose files (agents know how to edit them); the plan adopted it (2026-11-25), with
`--restricted` confining the file tools to the checkout.

---

### 2026-11-25 — Files are a view; the party is the truth — made alone

**Decision.** `.arbor/` holds the party (text-level objects by hash, state, oplog). The files
are read *over the head's draft*: what each directory is built on, and whether it is an opened
graft, come from the head, not from the files.

**Why.** p31's command line derived everything from the files on every run, so wiring and
history could not be expressed. Keeping `from` out of the files means an author only ever writes
what an author means (terms, wiring); the round trip (files out, files in, same head) holds for
the demo's whole app tree (`test/checkouts.re`).

---

### 2026-11-25 — Wiring is a `~wires` file per directory; kept entries are `.sealed` files — made alone

**Decision.** `child name -> target` lines (a clash as `-> ?clash base sides…`); an entry kept
by hash (an unopened dependency, a conflict term, something not held) as `name.sealed` holding
`graft|child|term <hash>`.

**Why.** Answers p31's open question "files hold no wiring". `~` cannot start a name, so no term
can collide with it. Sealed files let an agent see that a dependency is there, and remove or
re-pin it by hand.

---

### 2026-11-25 — Every command takes the files in — made alone

**Decision.** Each `p35` invocation first reads the files; if they differ from the head's draft,
that is an edit, snapshotted as a commit amending the current change, and open names are
autowired (as the editor does while typing).

**Why.** jj snapshots its working copy whenever a command runs; an agent never has to "add" or
"commit". **Consequence:** "every edit is a commit" becomes "every *look* is a commit" for a
file-based agent: edits between two commands are one snapshot.

---

### 2026-11-25 — Only text-level objects are stored; the rest is derived on each run — made alone

**Decision.** `Disk` writes text, text namespaces, text causals and conflicts, each verified
against its hash when read (a file edited by hand is refused and reported). Typed, code and value
levels, test results, are recomputed in each process.

**Why.** It is what parties already exchange (p29). Persisting derived levels would make repeated
commands faster; not needed at this size.

---

### 2026-11-25 — Parties are directories; fetch reads another party's objects — made alone

**Decision.** `p35 fetch|merge|rebase|graft SRC` read another checkout's `.arbor/` read-only;
objects are written whole and renamed into place so a concurrent reader never sees half a file.
No hub daemon.

**Why.** Enough for local agents on one machine (the plan's first setting). A hub (permissions:
only a package's maintainer moves its line) is a p36 harness concern.

---

### 2026-11-25 — An event per command, and a shared log — made alone

**Decision.** Each command appends a JSON object to `.arbor/events.jsonl` (and to
`$ARBOR_EVENTS` if set): party, command, arguments, head before and after, whether the files were
an edit, the paths that changed, test counts, and tests rerun / reused / new against the commit
before.

**Why.** The plan's R10: p36's metrics, meta-analyzer and observatory read it.

---

### 2026-11-25 — Spans on marks are not done — made alone

**Decision.** Marks still name the subterm they are on (p31's `Report.locate`), not a line and
column.

**Why.** Desugaring is not one-to-one with the syntax tree, and the named tree carries no
positions; doing it right means threading positions through desugaring and linking (or a side
table). Deferred again, to be decided on the solo baseline's evidence: did the agent struggle to
find its marks?

---

### 2026-11-25 — The worker's isolation: the plan's easy measures — agreed (the plan), details made alone

**Decision.** `scripts/agent.sh` runs `claude -p --restricted --tools Read,Edit,Write,Glob,Grep,Bash
--allowedTools … "Bash(p35 *)" --permission-prompts none --strict-mcp-config`, in the checkout,
with `README.md` (the agent reference) copied in, and checks the first stream event's tools.

**Why.** The plan's Isolation section. The launch check confirmed `--strict-mcp-config` keeps
claude.ai connectors (Notion) out: the worker's init listed six tools and no MCP servers.
