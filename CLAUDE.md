# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Repository state

`arbor` is a design exploration for a content-addressed, multi-language computational substrate. It works through Pierce's *Types and Programming Languages* (TAPL), draws on Unison, and is meant as a long-term substrate for Hazel's computational-commons vision.

Substrate design lives in `docs/design/` and outlasts any prototype. The prototypes are disposable, each in OCaml/Reason with dune, Menhir, digestif and alcotest/qcheck. p1–p9 build the core; p10–p11 explore minted identity and binding history; p12–p17 are the type-abstraction line; p21–p22 compare Unison's model with arbor's. p18–p20 add rich editors to that line; p23–p31 are the current substrate (levels, causal namespaces, grafts, wiring, a typed language); p32–p38 put tests, apps and swarms of agents on it. Every prototype is on `main`; where an entry names a branch, the branch is gone and a tag marks where it ended (`p16`, `p18-p20`, `p23` … `p38`). Each prototype's findings and limits are in `docs/prototypes/<name>/00-scope.md`.

- `p1-arithmetic` — register / lookup / evaluate for untyped arithmetic (TAPL Ch. 3).
- `p2-structural-sharing` — shallow DAG storage, and the Attachment aspect store with a derived eval-cache aspect.
- `p3-naming-layer` — a namespace of name ↔ hash bindings resolved at edit time; a separate `Surface_ast.t` keeps the internal `Ast.t` name-free; the "no silent breakage" invariant.
- `p4-lambda-calculus` — untyped λ-calculus (TAPL Ch. 5) with de Bruijn indices, so `\x. x` and `\y. y` share a hash. CBV reducer with a step budget.
- `p5-multi-language` — arithmetic and λ-calculus in one store (`Definition.t = Arith | Lc`), with a Church-encoding translator cached as a derived aspect. First test of `docs/design/05-translation.md`.
- `p6-stlc` — STLC over Bool beside untyped λ-calculus. Type-checking is enforced at ingest and cached as a `Type_of` aspect. Adds a total erasing translator and a partial checking translator whose target type is encoded in the procedure id.
- `p7-web-interface` — p6's substrate behind a Bonsai + js_of_ocaml three-pane UI, ingesting on every keystroke. Its opam switch is shared by later prototypes.
- `p8-holes` — forks p4 with an error-recovering Menhir parser. Unparseable subterms become a bare `Hole` leaf; all holes hash the same.
- `p9-typed-namespaces` — fuses p6, p8 and p7: one typed language with holes, hierarchical names with longest-suffix resolution, a `has-holes` aspect, and content-addressed types (`Definition.t = Term | Type`).
- `p10-minted-labels` — every definition mints a fresh mark by default, and labels become a minted sort referenced by hash from record types. Sources `docs/design/10-minted-identity.md` and `11-label-sort.md`.
- `p11-mint-threads` — a mint survives an explicit edit-of gesture as a thread identity. Adds append-only binding history and pin / follow / explicit-migrate update strategies over `callers_of`, `multi_rebind` and a cached dry-run aspect.
- `p12-abstract-types` — built from scratch. Abstract types alone: an `Opaque{mint, witness}` type node, `Seal` nodes, a checker parameterized by an open set, and an editing context that seals only the terms that need the representation. Sources `docs/design/12-type-abstraction.md`.
- `p13-system-f` — adds predicative System-F, so code can be generic over a carrier type.
- `p14-existentials` — adds closed existentials (`pack`/`unpack`) with avoidance; a factory's branches pack different witnesses at one type.
- `p15-open-existentials` — adds an `open` gesture that binds an existential's hidden type into the namespace as a witness-less `Abstract(mint)`, n-ary by nesting, plus lists.
- `p16-records` — adds the label sort and records canonical by sorted label hash. Only labels mint, at the record-type declaration. Record interfaces let `open` recover field names.
- `p17-translucent-modules` — replaces existentials with first-class translucent modules: `Sig`, `Struct`, ascription, n-ary `Open` and local open. Head of the type-abstraction line.
- `p18-rich-editors` — forks p17. A rich editor is a stored module ascribed to a five-component signature; the browser picks editors by expansion type, and committing an edit ingests `App(Ref(expand), Ref(model))`, whose structure is its provenance. Adds a `Widget` type and a fixed widget vocabulary. Sources `docs/design/13-rich-editors.md`.
- `p19-data-and-recursion` — forks p18. Adds variants (tags are labels), isorecursive `Mu`, `Fix`, `Str`, an evaluator fuel budget, record update and parameterized type synonyms (a fourth definition sort), so the widget vocabulary becomes an ordinary stored datatype (`Ui[m]`) and editors whose shape depends on the model (a table, a JSON tree) can be written.
- `p20-splices` — forks p19. A splice is a reference: one value form, `VRef(hash, value)`, stripped at every elimination and kept by `Reify`, so a model that embeds another definition keeps the link across an interaction.
- `p21-unison-model` — built from scratch and outside the arbor line. An executable model of `formalism/paper/mini-unison.tex`, used as a control group.
- `p22-open-terms` — p21's object language with arbor's proposed storage: open terms plus explicit links.
- `p23-canvas-contexts` — every pipeline level content-addressed, arrows as cached translations; free variables linked against per-canvas contexts (live / pinned / rename). Branch `p23-canvas-contexts`.
- `p24-swarm-records` — p23's substrate, headless, for concurrent agents. Every declaration is a record that supersedes earlier ones by hash, each actor writes only its own log, and a namespace is a view over logs. Free variables are requirements (path, namespace) that collide across namespaces instead of unifying. Canvases are an interface concept; its demo replays in the browser. Branch `p24-swarm-records`, off p23.
- `p25-e-summaries` — p23's substrate with Maziarz et al.'s e-summary (structure + VarMap of position trees) as the open-term representation, drawn as the paper's Fig. 1. Branch `p25-e-summaries`, off p23. (p24 is on its own branch.)
- `p26-causal-namespaces` — arbor's own namespace and causal: a namespace parameterized by what a child slot holds (tree or causal), a linear causal, and p23's pipeline lifted over both, so the AST or the values can be walked over time. Branch `p26-causal-namespaces`, off p25.
- `p27-cwm-workspace` — p26 with its workbench replaced by `<cwm-workspace>`, the custom element from the compositional-window-management library; only `web/` changed. The window manager owns layout, the Bonsai app renders inside the windows, and window payloads are addresses (`{tree, path}`, `{view}`).
- `p28-contexts` — p27 with p26's one global lens taken apart: each window has its own context (tree, commit binding, level, baseline), inherited from its containers unless pinned; bindings are working / head / a fixed commit / follow the scrubber; diffs are windows. p29's interface is built on it.
- `p29-grafted-deps` — dependencies as grafts: a hashed `Graft` entry kind, a registry of package causals, per-party stores with shallow fetch, convergent three-way merge with conflict terms lifted level by level, rebase by pick, and jj-style change ids embedded in commits (every edit is a commit). Branch `p29-grafted-deps`, off p26. (p27/p28 are on their own branches.)
- `p30-wired-scopes` — p29 with name resolution replaced: names look down only; open names pass up until a container wires them (`open ↦ target`, hashed in the container); the editor autowires. A subtree means the same wherever it is mounted, grafted or not. New `wired` level; `absolute` removed. Branch `p30-wired-scopes`, off p29.
- `p31-marked-types` — p30's substrate with a typed language: records, variants, lists, `let rec`, explicit System F and p17's first-class modules, checked totally in the style of the marked lambda calculus (errors are marks, never rejections); merge conflicts, wiring clashes and broken references are typed holes; new `typed` and `code` levels (closure-converted stack code per term, run by a VM). Abstract types are hash paths (`@h.t`), not mints. Branch `p31-marked-types`, off p30.
- `p32-tests` — tests as a first-class part of a tree: `expect a == b` / `expect e`, a `Test` type, and a `test` level holding each test's result (pass / fail / indeterminate / broken), memoised per typed hash; checks quoted from the text, coverage derived from refs, history and "broke at", rerun vs reused; a tests view and test status in the editor, explorer and scrubber; `p32 test`. First of p32–p36 (tests → recursive data → apps → agent checkouts → swarm). Branch `p32-tests`, off p31.
- `p33-recursive-data` — declared recursive ML-style variants (`type Tree a = Leaf | Node (Tree a) a (Tree a)`, an entry whose written name is a recursive binder, so identical declarations are one hash and one type); constructors `Tree.Node` (curried), patterns bare, desugared to p31's variants; `Ty.Data(head, args)` unfolds one level where structure matters; type names are free names. Also record update, 32-bit wrapping `Int` with `/` `%`, `#length`/`#slice`/`#showInt`/`#compareText`; property tests as library code. Branch `p33-recursive-data`, off p32.
- `p34-apps` — an app is a value (a record `{init, update, view : model -> Node msg, subs?}` over the host's `Node`, recognised by hash); running it is the host's (sessions are host state). Explicit-stack VM (continuations as data: deep recursion in the browser, tail calls in constant space); `Host` (load/step/view/subs, text rendering, scripted runs, `same_model` for keeping a model across an edit); `p34 run`; a play view (DOM + SVG canvas, clicks, keys, ticks, rewind); demo `host` package, a counter and a seed catcher with scripted-run tests. Branch `p34-apps`, off p33.
- `p35-agent-checkouts` — a party on disk (text-level objects by hash, verified; state; oplog; events.jsonl) and a directory of files as its view (`*.p35` terms, `~wires`, `*.sealed`, read over the head's draft); a `p35` command for agents (every command snapshots the files as an edit of the current change and autowires; init/clone/status/test/run/log/diff/describe/new/undo/fetch/merge/rebase/graft/open/rename); `scripts/agent.sh` runs a restricted `claude -p` worker; two smoke runs of the solo baseline found and fixed a checker gap. Branch `p35-agent-checkouts`, off p34.
- `p36-swarm` — a task board (a directory per task; claims by atomic mkdir), releases (`p36 release`, `graft SRC@NAME`), `p36 rm`; an orchestrator (`scripts/swarm.py`: assigns tasks by role and prerequisites, injects disruptions, retries an unfinished task, a read-only meta-analyzer after each phase); an observatory (`public/observatory.html`, also written into each run with the run inline). Two tiny runs (two Sonnet workers + an Opus meta-analyzer): the second did a cross-party rename and upgrade end to end. `runs/phase1.json` starts the plan's first phase. Branch `p36-swarm`, off p35.
- `p37-typed-modules` — p36 (files `.p37`, command `p37`) with a larger type language, after nine swarm runs in which no worker sealed a type: abstract type constructors in sigs (`type map v`, `Opaque(arity)`, `Ap`, `Fun`), functors (a lambda whose parameter is annotated with a sig; dependent arrow `Pi(S, R)`), comparators explicit; documented for agents. The `gnome-dig` side quest is a copy of it.
- `p38-harbor-bench` — p37 with an external, scored workload: InfiAgent-DABench (257 data-analysis questions over 52 CSV files) run by a swarm in two arms, arbor and git, behind one orchestrator (`scripts/bench.py`), with scoring, a codebase view, a side-by-side comparison and a Harbor adapter (`p38harbor/`). Adds `name.csv` as a `Text` term and float built-ins (`#exp`, `#log`, `#pow`, `#split`, `#lines`). **Latest prototype.**

## Layout

```
docs/
  design/          # substrate-level ideas, enduring across prototypes
  related-work/    # themed literature index (00-index.md is the entry point)
  systems/         # source-level reads of other implementations (00-index.md)
  prototypes/<name>/   # per-prototype scope, decisions, open questions
prototypes/<name>/     # per-prototype OCaml/Reason source
formalism/             # LaTeX (→ Agda) formalism; paper/mini-unison.tex
```

`docs/prototypes/` and `prototypes/` use the same directory names (`p1-arithmetic` … `p38-harbor-bench`). Each `docs/prototypes/<name>/` holds `decisions.md` (dated, append-only; reversals get new entries) and `open-questions.md`. p15–p17 kept only `00-scope.md`, with `## Findings` and `## Limits` sections; p21 and p22 have all three files.

Each prototype has a local opam switch at `prototypes/<name>/_opam/`. p4–p6 and p8 symlink it to p3's switch; p9 onward symlink to `prototypes/p7-web-interface/_opam/_opam`. From inside a prototype directory:

```sh
eval $(opam env --switch=. --set-switch)
dune build && dune runtest
scripts/build-web.sh      # web prototypes; then open public/index.html (no server)
```

## Reading order

1. `docs/design/00-overview.md` — vision, core model, glossary, doc map.
2. `docs/design/06-architecture.md` — the four layers.
3. `docs/design/decisions.md` and `docs/design/open-questions.md`.

Other design docs are topic-specific; read them on demand. `docs/design/07-hazel-substrate.md` collects Hazel-related reuse and research lines, including Grove (POPL 2025) for collaborative editing.

`docs/related-work/` has twelve theme files plus `00-index.md`, which holds the verification convention, a priority-read list, citation corrections and negative findings. Check it before making a novelty or positioning claim, and add to it rather than re-deriving citations.

`docs/systems/` holds source-level reads of other implementations, pinned to a commit, with evidence tags (`[source-verified]`, `[verified by absence]`, `[historical — removed in …]`, `[unread]`). Several of these systems have no publication, so the source is the citable artifact.

- `docs/systems/unison/` (read @ `db60ce2`, 2026-08-07): thirteen files on store and hashing, namespace and history, caching/update/merge, what Unison deleted, branching (`13-branching.md`), the scratch file, and a census of all maintained state (`12-state-inventory.md`). Read `07-arbor-mapping.md` before claiming how arbor differs from Unison; several older claims in `docs/design/` were wrong.
- `docs/systems/jj/` (read @ `253d3be`, 2026-08-19): Jujutsu's operation log and `View`, workspaces, change IDs, first-class conflicts, and the arbor mapping. jj keeps the namespace and working sets in one content-addressed object and lets a name be conflicted.

## Notion (personal ideation)

The repo is the shareable record. Rough design thinking, including Claude chat sessions, lives in Notion under Alexander PhD → **Arbor** (`40e066003ad3813ea958d7b877213d68`):

- **Arbor: where things stand** (`40e066003ad38188a13acf66bd0f74d7`): a condensed brief for loading into chats, stamped with the date and commit it was taken from.
- **Arbor Ideas** (data source `collection://07369a8e-183b-4745-89cb-0624d339a45e`): one row per idea, with Status (Raw / Exploring / Graduated / Dropped), Topic and Repo link.

Nothing syncs automatically. Two requests move material:

- *"Graduate idea X"*: read the row and write it into `docs/design/` or the relevant `open-questions.md` as a reflective finding, not a decision. Then set Status to Graduated and fill in Repo link.
- *"Refresh the Notion brief"*: regenerate the brief from `00-overview.md`, `06-architecture.md`, `decisions.md`, `open-questions.md`, `2026-09-17-design-doc.md` and the current prototype's `00-scope.md` / `open-questions.md`. Update the snapshot date and commit.

## Conventions

- **Aspect, not kind.** Categories of associated data (types, names, translations) are *aspects*. "Kind" is reserved for the type-theory concept.
- **Typed values at substrate APIs.** No byte arrays at public boundaries; serialization is internal. Adding a language extends the `Definition.t` sum.
- **Disposable prototypes.** Each answers specific questions and may be discarded. Learnings move into `docs/design/` with the prototype cited.
- **Don't pre-solve future concerns.** Record them in `open-questions.md`. The bootstrap phase accepts full state rebuilds; don't build migration machinery.

## Four-layer architecture

From `docs/design/06-architecture.md`. Dependencies point upward only.

1. **Store** — content-addressed definition storage; rejects cross-language references at registration.
2. **Attachment** — aspect store and namespaces; bidirectional queries.
3. **Language** — per-language AST, canonicalizer, type checker, evaluator, primitives, and translators between languages.
4. **Interface** — user-facing modalities.

## Earlier: swarm (p36-swarm)

p35 with what a swarm needs: a board, releases, an orchestrator, a meta-analyzer and an observatory. Last of p32–p36 (plan: Notion "Arbor: swarm stress-test plan"). Decisions made without the user are marked **made alone** in `docs/prototypes/p36-swarm/decisions.md`.

- Board (`bin/board.re`, `$ARBOR_BOARD`): a directory per task (`task`, `role`, `after`, `claim/by`, `proposal`, `done`, `comments`); `p36 board / show / claim / comment / propose / done`, `p36 friction`. Releases: `p36 release NAME`, `p36 graft PATH SRC@NAME`. Also `p36 rm`, a usage message, `status` on a sealed dependency lists what it offers, exit codes in events.
- Orchestrator (`scripts/swarm.py CONFIG RUN_DIR [--gather]`): registry with the host's types, a checkout per agent, one `claude -p` per task (restricted, launch-checked), disruptions injected when their trigger is done, an unfinished task reopened once with the last attempt's words, a read-only Opus meta-analyzer after each phase (Worked / Didn't / Evidence / Hypothesis / Suggested change), `run.json` and a self-contained `observatory.html` per run.
- Observatory (`public/observatory.html`): one cursor over the run's events; tiles, swarm lanes (task attempts open transcripts), board at the cursor, tests per party (status colours + glyphs), incrementality, merges/releases/grafts, every command, friction, notes.
- Runs (`docs/prototypes/p36-swarm/runs/`): `tiny` (the rename got stuck: no way to delete under isolation) and `tiny2` (after fixes, all four tasks incl. a cross-party rename and upgrade). `runs/phase1.json` (4 agents, 8 tasks) is ready, not started (Max allowance).
- 106 alcotest/qcheck cases (as p35).

See `docs/prototypes/p36-swarm/00-scope.md`.

## Earlier: agent checkouts (p35-agent-checkouts)

p34 with a party on disk and files as its view, for agents. Fourth of p32–p36 (plan: Notion "Arbor: swarm stress-test plan"). Decisions made without the user are marked **made alone** in `docs/prototypes/p35-agent-checkouts/decisions.md`.

- `Disk`: text-level objects as files named by hash (encoded line-based, verified on load, written atomically); `state` (base, head, change, message, opened); `oplog`; `events.jsonl` (+ `$ARBOR_EVENTS`).
- `Checkout`: a draft as files (`name.p35` terms byte for byte, directories, `name.sealed` for entries kept by hash, `~wires` per directory) and back, read over the head's draft so files carry only what an author writes. Round trip: the demo's app tree gives the same head.
- `bin/p35.re`: every command first snapshots the files (an edit amending the current change, then autowire), then init/clone/status/test/run/log/diff/describe/new/undo/fetch/merge/rebase/graft/open/rename/head; saves; rewrites files; logs an event (head before/after, changed paths, test counts, rerun/reused). `status`/`test` end with a `result:` line.
- `scripts/agent.sh`: a restricted headless worker (`--restricted`, tools confined to the checkout, Bash only for `p35`, `--strict-mcp-config`), the agent reference copied in as README.md (`docs/prototypes/p35-agent-checkouts/agent-reference.md`), a launch check on the first stream event.
- Smoke runs (Sonnet): a Maybe library (28 s) and a grafted host + tally app (32 s), both done. Their friction found a checker gap (polymorphic branches are now instantiated before joining), invisible exit codes (result line), a misleading status on a dependency; a bare `[]` nothing fixes stays partial (write `([] : [T])`).
- 106 alcotest/qcheck cases (p34's 101 + `test/checkouts.re`).

See `docs/prototypes/p35-agent-checkouts/00-scope.md`.

## Earlier: apps (p34-apps)

p33 with apps: an app is a value in the substrate; running it is the host's (user, 2026-11-25: "it's the app but not it running the app"). Third of p32–p36 (plan: Notion "Arbor: swarm stress-test plan"). Decisions made without the user are marked **made alone** in `docs/prototypes/p34-apps/decisions.md`.

- App: a closed term of type `{init: model, update: msg -> model -> model, view: model -> Node msg, subs: model -> [Sub msg]}` (subs optional), where `Node` is the host's declaration. `Host.decls` (Node, Attr, Shape, Sub) are ordinary declarations, published as the registry's `host` package; the host recognises an app by the hash of its view's `Node` (any identical declarations count).
- VM: an explicit machine (`KBlock` / `KCall` continuations as data); a million-deep non-tail recursion runs natively and under jsoo; tail calls replace the frame. `Pipeline.apply(st, f, x)` calls a function value from outside a term.
- `Host`: `load`, `step`, `view_value`, `subs`, `node` + `render_text`, `run` (scripted run), `same_model` (keep a session's model across an edit iff the model type is unchanged), `value_hash`. CLI: `bin/p34.exe run DIR APP [SCRIPT] [--views]`.
- Play view (`web/play.ml`): sessions are host state outside the UI model; elements → DOM, `Canvas` → SVG; clicks/inputs send message values, keys go to the focused stage, `Every` ticks on one timer; model + hash, messages, rewind, reset, pause; reload note.
- Demo: `host` package grafted at `deps/host`; `play/counter`, `play/seeds` (an original seed catcher: canvas, keys, ticks), each tested by a scripted run written in the language.
- Findings: apps are recognised by a type's hash; scripted runs need nothing from the substrate; hot reload is a type question; passing tests aren't completeness (it found two checker gaps: instantiate before projecting, lists join elementwise).
- 101 alcotest/qcheck cases (p33's 96 + `test/apps.re`).

See `docs/prototypes/p34-apps/00-scope.md`.

## Earlier: recursive data (p33-recursive-data)

p32 with declared recursive types and the smaller language pieces the planned game engine and UI framework need. Second of p32–p36 (plan: Notion "Arbor: swarm stress-test plan"). Decisions made without the user are marked **made alone** in `docs/prototypes/p33-recursive-data/decisions.md`.

- Declarations: `type Tree a = Leaf | Node (Tree a) a (Tree a)` is a whole entry. The written name is a recursive binder (like `let rec`); others reach the type by the entry's path. Linked `Decl(n, ctors)`: constructors sorted, parameters `Var(n-1)..Var(0)`, self `Ty.Data(HRec, …)`, so binder names and constructor order are not hashed. A declaration's type is `Ty.Kind(n)`; its value `‹a type›`.
- Types: `Ty.Data(HRef(h), args)` (a hash path); unfolds one level (`Check.expose`) to the variant of its constructors (payload records `{_0, _1, …}`) where structure matters; two `Data` agree only with one hash. Type names are free names (resolved down, wired, open when undeclared).
- Constructors: `Tree.Node l x r` (projection from the declaration's ref, curried, compiled to a tag builder); patterns `Node l x r ->` (bare or qualified) desugar to tag arms with field projections, so exhaustiveness and holes are p31's.
- Also: `{ e with l = x }`; `Int` wraps at 32 bits natively as under jsoo; `/` (when not joining name parts) and `%` (floor); `#length #slice #showInt #compareText` (not names; bytes).
- Findings: identical declarations converge; declared types are nominal-by-hash between themselves, structural against literals; adding a constructor in a merge is not a conflict but marks every `case` that misses it; two sides adding constructors conflict on the declaration and its uses go gradual; property tests are library code (demo kit: seeded generator, 40 + 25 cases; a pinned-output test passes natively and in the browser).
- 96 alcotest/qcheck cases (p32's 91 + `test/data.re`).

See `docs/prototypes/p33-recursive-data/00-scope.md`.

## Earlier: tests (p32-tests)

p31 with tests added (user, 2026-11-25: "tests as a first class concept with ui/system support for test reports should come early"). First of five prototypes towards a swarm of agents building a game engine, UI framework and games on arbor; the plan is the Notion page "Arbor: swarm stress-test plan". Decisions made without the user are marked **made alone** in `docs/prototypes/p32-tests/decisions.md`.

- Language: `expect a == b` (keeps both sides for the report) and `expect e` (a Bool), type `Test`. A test is any closed term of type `Test` or `[Test]`; `test/` is a convention. Checks are numbered on the syntax tree before desugaring and quoted from the CST.
- Levels: `… → code → value → test`. `L_test` maps each test to a `Store.Result(Testres.t)` and drops other terms; computed from `typed`, memoised per typed hash (`test/<fuel>`). Outcomes: pass / fail / indeterminate / broken (type errors, out of fuel, no checks); broken wins.
- `Testing`: results with quoted checks, `tested_by` (reverse reachability over wired refs), roll-ups, the gate, history and `broke_at`, `reuse` (typed hash vs the commit before: reused / rerun / new).
- Interface: a tests view (by directory, roll-ups, rerun/reused, history dots that move the cursor, a report with got | expected, broke at, uses); test status in the editor, explorer marks and roll-ups, ✓/✗ on scrubber pills. `bin/p32.exe test DIR [--json]`; `status` gates on complete + tests passing. Files are `*.p32`.
- Findings: reuse needs no bookkeeping; coverage is derived; results belong to the wired term (a package's tests run in its consumer as wired); a test named like its subject in `test/` refers to itself.
- 91 alcotest/qcheck cases (p31's 82 + `test/tests.re`).

See `docs/prototypes/p32-tests/00-scope.md`.

## Earlier: marked types (p31-marked-types)

p30 with the language replaced (user, 2026-11-24: "the new designs but a bunch of the language features from older prototypes", with full typechecking and limited compilation; System F and modules wanted now). Grafts, registry, wiring, merge, change ids and the workbench UI are p30's.

- Language: `Nat Bool Text`, lists (`::`, list `case`), records and `.l`, variants (`` `Tag e ``, `case`), `let rec f : T = …`, `?` holes, `/\a. e` and `e @T`, `struct { type t = T, x = e }`, `e :> sig { type t, x: T }` (width), `M.x`, `M.t`, `open e as M in b`. Types: arrows, lists, records, variants, `forall`, sigs, paths, `?`. De Bruijn types; records, variants and sigs sorted by label (p17's rank rule for sig opaques). The CST and syntax tree are generic (node kind + items).
- `Check` (new): bidirectional, total. A wrong subterm becomes `Mark(m, e)` with type `?`; `Linked.unmark` gives the input back. Consistency with `?`; directional `sub` gives record/variant/sig width. A ref's type is its target's `typed` level (memoised per hash) and, for a module, is strengthened so `@h.t` is its abstract type. Arms building different tags join into one variant; sealing a struct literal checks its members against the sig.
- Type-hole inference (Zhao et al. §4; user choice after using p31): unannotated parameters and `let rec`s, and type arguments inserted where a polymorphic value is applied, are metas during a first marking pass; constraints are unified afterwards, solutions filled in as `Ty.Inferred` annotations, and the term re-checked. Conflicting constraints mark the binder (`MUnfillable`, listing the candidates) and leave it `?`; that mark runs (`Linked.runnable`). Per term, so still memoised per hash. Generalization: let-polymorphism and at a term's top (`Linked.Gen`, erased); never for metas compared by `==` or projected/cased on. `==` is structural, marked at types not known to be function-free (type variables, abstract types).
- Editing (p31): `Refactor.rename` keeps uses working — by default by moving wires (callers' text unchanged), or (⇧↵ in the rename box) by rewriting the callers' text; `Refactor.wire_name` and a wiring panel under each term wire a name by hand. Status: marked, indeterminate value, *partial* (own holes or unknown types), *relies* (gaps only in what it uses, named), *complete* (it and everything it uses; `Health`). Merge commits keep their parents ours-first, so cross merges give the same tree in different commits (user choice; p29/p30 converged).
- Linking (p31): a merge `Conflict` entry becomes `Hole(HConflict(sides))`, a clash `HClash`, a ref to a failed term `HBroken` — at the use site, so the rest of the tree runs.
- Levels: `text → cst → syntax tree → named → resolved → linked → wired → typed → code → value`. `Code.compile` erases types, converts closures and emits structured stack code; a ref is `Global(code hash)`. `Vm` runs it; wrong values and reached holes are `Value.Indet(why)`. `Interp` is a reference interpreter for differential tests.
- Demo: the p30 world annotated, plus a `kit` package (polymorphic `list/map`, a sealed `Counter`, `option/withDefault`) used by the app; `lib/peek` is a deliberate type error, marked, while everything else runs.
- For agents (p31): `Report` (a term's status as data: status, type, value, located marks, gaps, what it relies on, open names with suggestions, names with wiring and aliases; JSON) and `bin/p31.exe status DIR [--json] [--fuel N]` / `p31 rename DIR FROM TO` over a directory of `*.p31` files. Numbers are `Int`; the VM has tail calls (10M-step fuel, in the cache key); upgrades advise on a new version's renames; "normalize names" rewrites aliases.
- 82 alcotest/qcheck cases (p30's 58 + `test/lang.re`): totality and mark erasure, VM ≡ interpreter on random terms, well-typed ⇒ no marks and a determinate value, annotations deleted ⇒ inferred and the same value.

See `docs/prototypes/p31-marked-types/00-scope.md`.

## Earlier: wired scopes (p30-wired-scopes)

p29 with name resolution replaced, so every subtree has one meaning wherever it is mounted (user, 2026-11-23). Everything else (grafts, registry, `pull --rebase` merge, change ids, UI) is p29's.

- Lookup is down only: a term at D sees D's terms and paths below D. Anything else is an *open name*, passing up until a container wires it.
- `Namespace.t` has `wires`: per child, `open name ↦ To(target) | Clash({base, sides})`, hashed. A target is read in the container (a path down, or the container's own open name: a rename). A container never searches. Grafts have no scope role.
- Levels: `text → cst → syntax tree → named → resolved (./path or open) → linked (each namespace on its own; open names left open) → wired (as the root sees it, filled through every container's wiring) → value`.
- `Change.autowire` is the editor's behaviour: wire each open name at the lowest directory holding a term by that name; grafted packages are not wired into. The UI autowires on every edit; demo and fixtures are built with it. Draft wiring lives under the reserved draft name `~wires` (`Working.Wires`), `Working.wire` sets it.
- Merge merges wiring three-way per name; a clash is kept as a `Clash` and the name fails naming the choices.
- Property: a subtree's resolved and linked forms are identical however it is mounted (plain, nested, grafted), with the app autowired around it.
- 58 alcotest/qcheck cases.

See `docs/prototypes/p30-wired-scopes/00-scope.md`.

## Earlier: grafted dependencies (p29-grafted-deps)

An app pulls libraries from a registry into its own tree, like a monorepo, while each library pins its own dependencies. Built on p26's nested shape; the interface is p28's web layer (`<cwm-workspace>`, per-window contexts) with one column per party (app, teammate, registry). Build: `npm run build:element` in compositional-window-management, then `scripts/build-web.sh`.

- `Namespace.entry = Term | Child | Graft`. `Graft(#causal)` is hashed distinctly; checkout leaves it pinned (one row; `Working.Sealed`), and a fetch can skip it. Editing inside an unfolded graft (◳ edit) commits back as a `Graft` whose parent is the pinned version (a patched dependency). Transitive dependencies are nested grafts (each library has its own `deps/base`).
- `Causal = Init | Commit(value, msg, [parents])`. `Merge` is three-way per directory and convergent (parents sorted):
  - a re-graft to a descendant is a fast-forward;
  - a term changed differently on both sides becomes `Conflict(L_text, {adds, removes})`, jj's alternating sum (`ours + theirs − base`, absent sides allowed, simplified by cancellation, so a rebased conflict doesn't grow). `Pipeline.lift` simplifies it at each level and resolves where the algebra resolves to a term, never to absence: a deletion against an edit stays a conflict at every level.
- `Merge.pick` plus `Rebase.rebase` carry local patches onto a new version: a patch that upstream already contains drops out (`Oplog.Drop`).
- jj model (`Change`): every edit is a commit, snapshotted against the change's base so it amends. `describe`, `new_change` (lazy), `undo`, `squash` are provided. The change id is hashed in the commit (`Commit(value, msg, change, parents)`; merges derive theirs from their parents'); the private `Oplog` keeps only the evolution (`New`/`Rewrite`/`Drop`).
- `Remote`: one store per party; `fetch ~limits` (history depth, enter grafts or not) copies only text-level objects, verified against their hashes. A missing object is a stub. A name whose path crosses a stub is `unavailable`, never filled from an outer scope (no dependency confusion). `Pipeline.run` does not memoise a translation that saw a missing object.
- `Change.rebase_onto` / `merge_into` move or merge the working tree; opened grafts stay open across changes; diffs show `⇢` for a changed graft; `Registry.label` gives `comments@v1 + 1 patch`.
- Scope: `text → cst → syntax tree → named → resolved → absolute → linked → value`. Resolved: names looked up from the term's directory upward to its package root (a graft, or the app), rewritten to package-rooted paths. Absolute: the same paths rooted at the app, by prefixing with the graft path. Linked from resolved, once per package. Packages are closed.
- `Registry`: one working tree like any other: `packages/<pkg>` (a graft holding the package's line, so each package is its own boundary; developing edits inside it) and `index/<pkg>/<version>` (graft tags); `unlist` removes `index/<pkg>`. Upstream is computed from content (`Registry.upstream_in(st, root)`), so any party that fetched the registry can tell. The UI's Registry column switches between a packages view and the ordinary tree views. `Query`: `paths_to`, `users`, `registry_reaching`. `Fixtures`: the Notion corpus's Base/Blog/Stats/Search/Comments/LibA/App world (tests). `Demo`: what the UI opens on, an app called inkwell with seven packages. Releases are tags on some commits (`Registry.develop`/`release`). The app has thirteen changes, a merged branch and a carried patch; the teammate got there as a user would (clone the app's own history, then install: dependency code at the head, no history) and has work of their own and a planted page-size conflict.
- In the UI any opened commit can be copied (⧉) and a dependency pinned to it exactly (⇣), released or not.
- `Change.set_version` adds a dependency or moves it to any version, newer or older, replaying the commits after its upstream point (`rebase --onto`). A dependency slot both sides changed merges like `git pull --rebase` (`Merge.merge ~upstream`, upstream = everything the registry ever published, so unlisting changes nothing): keep theirs and replay my patches, or keep the side that moved the version; both moved differently or one removed it → a version conflict held in the slot. No merge commits inside dependencies.
- 57 alcotest/qcheck cases (including a property: linking per package agrees with an independent linker over the app's absolute namespace) (p26's, ported to nested; substrate; every-edit; scenarios a–g mapped to corpus pages).

See `docs/prototypes/p29-grafted-deps/00-scope.md`.

## Earlier: causal namespaces (p26-causal-namespaces)

Arbor's own minimal namespace and causal, built on p23's term pipeline (copied; p23's canvas/workspace layer dropped). Prepares for mounting, which is out of scope.

- `Namespace('a, 'c) = Map Name (Term('a) | Child('c))`; the child sort (`ChildTree | ChildCausal`) is stored and hashed. `LinearCausal('x) = Init | Commit('x, msg, #parent)`, message hashed, no merge.
- Three working-tree shapes from those two types: `plain` (`#Tree`, no history), `rooted` (`#Causal(Tree)`, git: history at the root only), `nested` (`#Causal(Hist)` with causal children, Unison: every level has history). `nested` commits cons only along a changed path.
- Only text is authored. `Translate` lifts p23's arrows to namespaces (`ns_map`, pointwise) and causals (`causal_map`, commit by commit, preserving length and messages); `Translate.at(level, h)` for six levels: text / cst / syntax tree / named / linked / value (one lifted arrow per pipeline step).
- Scope is the term's own namespace and below: `inc` = sibling, `lib/inc` = into child `lib` (`/` lexes into one identifier). Unresolved names stay `Free`; whoever links to an open term fills it via p23's `instantiate`. Subtree translation is compositional.
- Findings: in `nested`, a comment-only edit converges lib's namespace but not its causal (a stutter commit), so the root doesn't converge; revert doesn't restore the root hash. In `rooted`, both do.
- Interface: Bonsai + jsoo, an editor workbench. Left: an explorer (tree switcher, commit strip, the draft as a file tree with `+`/`~` marks, status dots, rename, restorable removals). Right of it: a row of tabbed editor groups (split ◫, move ◂/▸, close; no drag or persistence) holding term tabs (a large buffer, its value/error/open-name status, its history card; ⌘↵ commits) and view tabs; clicking a name in a view opens its term beside it. A top bar holds the level picker and a commit cursor (scrubber, ←/→) shared by a timeline (newest first, working column, sticky names, directories unfolded inline with `⟲ @k +n`, changes only, levels as rows), tree, store (neighbourhood of the selection) and compare (two trees aligned by commit); the cursor's diff against its parent or any chosen commit (with renames) under timeline and tree. Every hash and truncated line is a reference that opens in place (causal → msg/value/parent, namespace → entry hashes, term → full form, refs, translations with their contexts); the inspector is optional.
- 26 alcotest cases.

See `docs/prototypes/p26-causal-namespaces/00-scope.md`.

## Earlier: e-summaries (p25-e-summaries)

Hashing Modulo Alpha-Equivalence (Maziarz et al., PLDI 2021) §4 as arbor's open-term form, on p23's pipeline and contexts.

- `text → cst → syntax tree → named → e-summary → linked → value`, with `structure` a projection of the e-summary. An e-summary is a `Structure.t` (every variable an anonymous `SVar`; each λ holds the `Postree.t` of its occurrences) plus a `Varmap.t(string)` from free name to position tree. Position trees are `Here | Kids([option])` and only branch at nodes with ≥2 children; λ is transparent, as in the paper.
- Paper's Step 1 (§4.6) only: no PTJoin, no XOR hashing. `Esummary.rebuild` inverts up to α (qcheck).
- Linking is `Varmap.map_keys`: keys become `Linked.Ref(h) | Free(x)`; the structure is untouched. Names merge only here, when bound to one target (`f x y` ≡ `f x x` with `x, y ↦ one` at linked, distinct at every earlier level). Evaluation goes through `Linked.to_term` (de Bruijn) and p23's evaluator.
- p23's contexts, open-dependency instantiation and incremental engine carry over with the same logic (`Workspace` still says canvas; a worktree is a canvas).
- `Worktree.joined`: mergeVM over a worktree's cells, so each free name has one position tree branching by cell; names classified local / external / renamed / unbound; `residual` drops local ones.
- Varmap is its own level (`vars` arrow beside `shape`). `Ladder`: rows = levels, columns = cells, bars = classes sharing one object; ⋈ merge / ✂ split marks between a level and its nearest shown ancestor, each with a one-line explanation (layout, sugar, binder names, varmap diff, context diff, …). Only linked can split. Columns ordered by class sort plus a single-move local search.
- Interface: Bonsai + jsoo, slim. The sharing ladder on top (hover a bar to light up its cards, click for a class view with explanations); worktree bands with editable contexts, a joined-VarMap table, cards with Structure | VarMap; the inspector draws the selected cell as Fig. 1 (pick a subexpression in panel a; strip of e-summaries out to the root; linked map).
- 41 alcotest/qcheck cases.

See `docs/prototypes/p25-e-summaries/00-scope.md`.

## Earlier: open terms (p22-open-terms)

`docs/design/2026-09-17-design-doc.md` argues that Unison's naming-related propagation failures come from resolving a free variable to a hash at edit time and discarding the name. p22 stores open terms and links separately so that binding is a recorded step. It reuses p21's language so the comparison is controlled.

- `Def.t = Simple(open, link) | Member(bundle, i)`. `Open_term.t` has free variables as `Slot(i)`, de Bruijn binders and no names; `Link.t` is `{arity, targets}` with `target = Def | Builtin | Self | Unbound`. `Open_term.hash` is total, so a term can be stored before its names are resolved.
- Open terms are maximally shared: `\n. scale n` and `\n. shrink n` are one open term, so an unchanged open hash means the author did not edit.
- Propagation rewrites link targets with no printer, parser or name lookup. A followed dependent keeps its open hash; only its link changes. Pin, follow and explicit are one primitive (rewrite a link) over three sets of sites.
- Recursive groups close in the link: a `Bundle` over links with `Self(i)`, needing no `Fix` in the object language. For symmetric groups the bundle hash is invariant under reordering; asymmetric groups still depend on presentation order.
- `Store.intent` maps `(link hash, slot)` to every name used there, so nothing is clobbered and no name is hashed. `Propagate.follow ~via` uses it to restrict a cascade's first hop.
- One append-only operation log yields three histories: authored edits, link moves, and name history.
- Interface: Bonsai + jsoo, three panes. The buffer previews per slot what a commit would store; the detail pane shows the three histories side by side.
- 18 alcotest/qcheck cases. Stack as p21 but with `digestif.ocaml` BLAKE2B.

See `docs/prototypes/p22-open-terms/00-scope.md`.

## Previous prototype (p21-unison-model)

An executable model of `formalism/paper/mini-unison.tex` over STLC with `Nat`, `Text` and arrows. It is not part of the arbor line and contradicts several arbor positions on purpose, so the differences can be measured.

- `Σ : Hash ⇀ Component`; references are `Derived(hash, pos)` (`03-content-addressing.md`'s Option A). Component hashing uses two orderings and aborts ingest when a group's identity would depend on member names. Position 0 is transparent, but `x = 1 + 1` and `y = x` still hash differently.
- SHA3-512 over Unison's token stream, not byte-compatible with `ucm`. Terms are a named ABT, because `update` renders them back to source.
- The namespace is a relation and may hold conflicts. The watch cache `(Hash × Pos) ⇀ Term` is never invalidated.
- Ingest is group-at-a-time and gated: nothing is stored until the whole buffer typechecks. Typechecking confers identity on every keystroke; `commit` stores and binds. `src/scratch.re` holds buffer state outside `Store`.
- `update` is render → parse → typecheck → re-ingest. On failure it unbinds every name the file bound and every dependent it rendered, and returns the source to the buffer.
- `merge` (`src/synhash.re`, `src/merge.re`) runs over three namespaces sharing one store. Its tests show three ways a rename defeats the classifier.
- 45 alcotest/qcheck cases. `formalism/scripts/check-labels.sh formalism/paper/mini-unison.tex prototypes/p21-unison-model/src` checks that all 49 paper statements are mirrored.

See `docs/prototypes/p21-unison-model/00-scope.md`.

## Earlier: the type-abstraction line (p17-translucent-modules)

p12 → p17 built type abstraction from scratch: abstract types, System-F, existentials, open existentials with lists, records, translucent modules. It does not carry p10/p11's mint-everything, threads or update strategies. The parser is fail-fast Menhir with no holes.

- `Definition.t = Term | Type | Label`, sort bytes `P`/`T`/`L`; de Bruijn throughout. Types include `Opaque{mint, witness}`, `Abstract(mint)`, `Forall`, `List`, `Record` (sorted by label hash) and `Sig`.
- `Sig` uses the rank rule: only opaque components bind, as `TVar(i)` by rank in label-hash order, so `Sig` is order-insensitive. `Tnode.opaque_ranks` is the single source of truth.
- Ascription `M :> S` mints nothing and allows width subtyping. Top-level `Open{pkg, mints}` mints one `Abstract` per opaque component and binds names from the sig's labels; manifest members bind to their equations. Local `open e as M in body` is scoped like `unpack` and mints nothing.
- p12's `Opaque`/`Seal`, opacity-parameterized checker, editing context with minimal sealing, and `Store.unsealers` remain alongside the module forms.
- Limits: opened types are frozen, and module-producing functors are blocked by avoidance.
- Build: `dune build && dune runtest && scripts/build-web.sh`, then open `public/index.html`. Use `digestif.ocaml`; the C BLAKE2B path fails under js_of_ocaml.

See `docs/prototypes/p17-translucent-modules/00-scope.md`.
