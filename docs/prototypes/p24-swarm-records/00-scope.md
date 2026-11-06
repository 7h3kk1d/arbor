# Phase 24 — Declarations as superseding records, free names scoped by namespace

**Status:** Written after the first cut landed (2026-11-06). The findings below come from building it.
**Design context:** the design note *Arbor: declarations without collisions, free names without accidental unification* (2026-11-05). Also `../p23-canvas-contexts/open-questions.md` (same-named free variables, bindings as store objects, the trail in the store), `../../design/13-editing-context.md` (single-valued `N`, a family of namespaces, open question 8 on agents), and `../../design/2026-09-17-design-doc.md` §"Massively concurrent agentic work".
**Forked from p23's substrate.** The level modules are copied unchanged (`prim`, `cst`, `syntax`, `tree`, `stree`, `named`, `erased`, `linked`); `hash` changes only its version tag. `context`, `store` and `pipeline` change for path-keyed linking and record objects. `record` and `world` are new, and p23's `workspace`, `seed` and the whole web interface are gone. Headless: the tests and a scripted swarm are the interface.
**Prototype design lives here:** `docs/prototypes/p24-swarm-records/`.
**Implementation code lives at:** `prototypes/p24-swarm-records/`.

**Question.** p23 left two hazards for many concurrent agents.

- The state agents coordinate through (a cell's text, a canvas's bindings) is overwritten in place, so concurrent writers lose writes silently.
- Linking unifies every free variable with the same name at any depth, so two authors' unrelated `step`s become one.

Can both be removed without losing p23's convergence, its incrementality, or the dependency injection that falls out of open terms?

**Layers.** The substrate knows terms, definitions, namespaces, actors' logs
and namespace views. A canvas is an interface concept: it shows one or more
namespace views and writes the user's edits as records, and a cell is how it
draws a definition. p23 put canvases and cells in the substrate. p24 keeps
them out, and the demo's browser replay is the only interface.

## What was built

**Records.** Every declaration is an immutable store object:

```
record = { decl; supersedes : list(hash) }        hashed
meta   = { author; time; rationale }              attached, not hashed

decl = Home(definition, namespace) | Unhome(definition)        key: home(definition)
     | Point(definition, text)                          key: point(definition)
     | Publish(definition, linked, text)                key: publish(definition)
     | Bind(namespace, path, entry)                  key: binding(namespace, path)
     | Unbind(namespace, path)                       key: binding(namespace, path)
     | Wire(namespace, path, name)                   key: binding(namespace, path)

entry = Live(definition) | Published(definition) | Pinned(h) | Rename(y)
```

- A definition is `{owner, name}`, minted by its owner, and keeps that id through every edit.
- `append` is the only write. It rejects a record that supersedes a record for another key.
- Each actor appends only to its own log, so a log has one writer.

**Heads and views.**
- `heads(key)` is the records for that key, in a record set, that nothing in the set supersedes.
- A view is `{namespace, logs}`. Which records count depends on the key:
  - bindings: the view's logs;
  - home and point: the view's logs plus the definition's owner;
  - publish: the owner's log only.
- A `horizon` cuts each log at a length, to model a reader who hasn't seen another actor's latest records.
- `write` supersedes whatever the writer currently sees as the key's heads. So two actors who saw the same heads and decided differently produce two heads.

**Requirements.** Linking a definition computes requirements `(path, scope)`:

- A definition's own free `x` has path `x`, and its scope is the definition's namespace.
- If `x` resolves to a term, that term's free `y` becomes `x/y`. Its scope is the namespace the term was linked in. For a pin, the scope is the pin's own record.

Each requirement is settled one of four ways:

| how | when | looks up |
|---|---|---|
| exact | a binding exists for exactly this path | `binding(namespace, path)` |
| wired | the path's binding is a `Wire(_, _, n)` | `binding(namespace, [n])`, one hop |
| by name | otherwise | `binding(namespace, [last(path)])` |
| collided | by-name requirements with this name have more than one scope | nothing: left free as `x/y` |

The view writes every decision into one context keyed by path, and only then does `Pipeline.link` run. `link` is a pure function of `(named hash, that context)`, memoised under the context's hash.

A collision is not a failure. The term stays open under qualified names (`Free("inc/step")`). Those names become part of the definition's interface and propagate, still qualified, to anyone who refers to the definition.

**Divergence.**
- If a binding key has several heads, each head is resolved.
- If they all resolve to the same term or variable, the key isn't divergent.
- Otherwise the link is refused and stored as a `Failure`.
- `speculate` links the definition once per head, by forcing each head in turn. Any actor resolves the divergence by appending a record that supersedes every head.

**Tests.** 19 alcotest/qcheck cases:
- level convergence, unchanged from p23;
- records:
  - identical decisions converge;
  - a supersede must share its key;
  - logs have a single writer;
  - divergence, speculation and resolution;
  - heads that resolve alike;
  - horizons;
- following (drafts against publishes);
- scopes:
  - collision;
  - paths;
  - wire;
  - same-scope injection;
  - the referrer counting as a scope;
  - an unbound dependency name;
  - cycles;
- three properties:
  - a view depends on the record set, not on delivery order;
  - nothing is filled by name from a group with two scopes;
  - agreement converges.

**Harness.** `dune exec harness/swarm.exe -- [rounds] [seed]` runs five agents for 60 rounds:

- Producers A (`lib`), B (`sim`) and C (`geo`) each publish a function open in `step`. Each means something different by `step`: a number to add, a state transition, a factor.
- Consumers D and E share namespace `app`, which starts with one by-name `step` binding.
- Writes within a round are concurrent.

## Findings

**The design note's worked example holds as written.**
- `f = tick (inc 0)` collides on `step` and is left open in `inc/step` and `tick/step`.
- C and D bind one path each, concurrently, and f = 2.
- A's drafts don't move f, including an unparseable one. A's publish does: f = 22.
- With `inc ↦ Live(A:inc)` instead, f moves on the draft.

**Last-writer-wins loss becomes reported divergence, and much of it never conflicts.**

| seed | same-key writes by two actors | identical records | different records (LWW drops) | lost (checked) |
|---|---|---|---|---|
| 7 | 11 | 5 | 6 | 0 |
| 11 | 14 | 7 | 7 | 0 |
| 23 | 15 | 6 | 9 | 0 |

- About half the concurrent same-key writes were identical decisions. They became one record, because the author is not hashed.
- Of the differing ones, most were "follow B's tick" against "pin B's current tick". Those resolve to the same term, so the keys had two heads but no conflict. Across three seeds, only 8 divergent definition-rounds reached a refused link.
- "Lost" is checked: a write is lost if its record isn't in its author's log, or if it was superseded by a record that doesn't cite it.

**Judging divergence by resolution, not by record, is what makes it cheap.** Two heads with different entries that resolve to the same linked hash aren't a conflict for any link. This is the multi-level addressing from p23 doing coordination work: the level a reader consumes is the level at which agreement is judged.

**Scoping caught every cross-author coincidence, and kept same-author injection.**
- In the harness, all 13 collisions over three seeds would have been filled silently by p23's single by-name `step` binding.
- p23's injection case still works with one binding: lib's `twice` and `inc` are both open in `step`, and they share a scope.

**The referrer is a scope too, and a pin is its own scope.**
- A definition that is itself free in `step`, and uses a dependency free in `step` from another namespace, gets a collision. One `Wire` settles it.
- Binding `step ↦ Pinned(h)`, where `h` is free in `step`, is a collision, not a cycle. The pin's `step` belongs to the pin.
- Within one scope (`step ↦ Live(a)`, with `a = step + 1` on the same namespace), the cycle is detected and reported.

**Leaving a collision open needed no new term form.**
- A collided requirement is filled with `Var("inc/step")`. This is p23's rename, applied to the dependency at its path.
- The qualified name is then an ordinary free name of the definition. A referrer of the definition sees it as `g/inc/step` and can bind it at that path.
- Nested contexts, which p23 asked about, weren't needed: paths flatten them into one context.

**Publishing is mostly a no-op downstream.**
- 159 of 218 publishes, across three seeds, carried the same linked hash as the publisher's previous one. The producers' variants include α-variants and layout changes, which converge at linked.
- A follower's re-link after such a publish is a memo hit.

**The memo table is a work-sharing medium between agents.**
- Each round, both consumers evaluate the whole `app` view.
- Over 60 rounds the second consumer's pass had 0 store misses in every seed. The first had 41–48 in total.

**A view is a function of the record set.**
- The order-independence property replays every scenario's records into fresh worlds in three random interleavings: 150 scenarios, mixing points, binds and publishes, with three concurrent writes per round. It compares every definition's linked hash and divergence count across three views.
- No case has differed.

## Limits

- **Collision detection is conservative.** Collisions are computed over the requirements reachable when nothing is treated as collided (the maximal expansion). A name can be reported as colliding because of a requirement that is only reachable through another collided name. Iterating to a fixpoint might oscillate, so the conservative rule was kept.
- **A linked term's residual free names all count as its own scope.** A term linked in `lib` that left a name free because `lib` did not bind it attributes that name to `lib`, even if the name came from a ref into another namespace. A collision there was already qualified, so it only matters for unbound, uncollided names.
- **There is no record-driven dirty marking.** The design note proposed dirtying definitions by changed heads. Instead, each run recomputes the view's resolution and relies on the memo table: every arrow is a hit unless its input or context changed. The resolution pass itself (head lookups, requirement expansion) is not memoised.
- **No interactive interface.** p23's canvas UI was not carried over. Divergence, collisions and speculation are visible in tests, harness output, and the demo and its browser replay, which are read-only.
- **`Home` has no position.** Definitions in a namespace are ordered by id.
- **Scope = namespace.** One agent with two namespaces has two scopes, and there is no way to declare them one.
- **Linear scans.** Heads use list membership. This is fine at hundreds of records.
- **The harness's "resolved alike" count is approximate and counts key-rounds.** It uses the last publish seen, not a full resolution, and a key that stays two-headed is counted every round.

## Verification

```sh
cd prototypes/p24-swarm-records
eval $(opam env --switch=. --set-switch)
dune build && dune test            # 19 cases
dune exec harness/swarm.exe -- 60 7
dune exec demo/demo.exe -- --pause # narrated walkthrough; Enter between scenes
scripts/build-demo.sh              # writes public/trace.js; then open public/index.html
```

**The browser replay.** `public/index.html` replays the same demo step by step.
It is static, needs no server, and the URL records the current step.

- **Lanes:** one per agent, showing its log as cards, its definitions' current text
  and its published hashes.
- **Side panels:** the value of `f` as main sees it, a requirements table with
  scopes and collided rows, and main's binding heads, with divergent keys
  highlighted.
- **Cards:**
    - a replaced record is faded and struck through;
    - a record written by two agents is marked in both lanes;
    - hovering a card outlines the records it replaces.
- **Divergence:** at the divergence step, the speculation candidates (f = 22 or
  f = 44) appear side by side.

The trace is generated by `demo.exe --json`, so the page always shows what
the substrate actually computed. It is gitignored like other generated
bundles.

The demo plays the design note's worked example as eight scenes, printing
every record as it is written:

1. two libraries with two meanings of `step`;
2. a collision instead of silent unification;
3. a concurrent settle;
4. drafts that never reach followers;
5. identical concurrent decisions;
6. divergence, with speculation;
7. resolution;
8. every actor's log.

It also shows something the design note did not plan for: A's `inc` and B's
`tick` (`\x. step x`, `\s. step s`) publish the same linked hash. Content
addressing alone cannot tell the two apart; scope can.
