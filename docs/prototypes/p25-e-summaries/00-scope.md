# Phase 25 — E-summaries as the open-term representation

**Status:** Written after the first cut landed (2026-11-11). The findings below come from building it.
**Design context:**
- Maziarz, Ellis, Lawrence, Fitzgibbon, Peyton Jones, *Hashing Modulo Alpha-Equivalence* (PLDI 2021, arXiv 2105.02856), §4 and Fig. 1; cited in `../../related-work/01-content-addressing.md`.
- p23's levels, contexts and open dependencies (`../p23-canvas-contexts/00-scope.md`).
- p22's open-term / link split.

**Forked from p23's substrate.** Copied unchanged: the parser, CST, syntax tree, named AST, contexts and primitives. `hash` changes only its version tag. Changed: `store`, `pipeline` and `workspace` are adapted, and p23's linked term becomes `term`, now only an execution form. New: `postree`, `structure`, `varmap`, `esummary`, `linked` and `worktree`. p23's store-graph interface is gone; the interface is new.
**Prototype design lives here:** `docs/prototypes/p25-e-summaries/`.
**Implementation code lives at:** `prototypes/p25-e-summaries/`.

**Question.** p22 and p23 represent an open term with de Bruijn binders and
positional free-variable slots, and a link fills the slots. Maziarz et al.'s
e-summary splits a term differently:

- A **structure** in which every variable is anonymous and each binder holds
  the *position tree* of its occurrences.
- A **VarMap** from each free name to its position tree.

What happens when that split is the open-term representation, linking works
on it, and a worktree (a p23 canvas) joins its cells' VarMaps? Can the paper's
Fig. 1 be drawn live from it?

## What was built

```
text --parse--> cst --strip--> syntax tree --desugar--> named
     --summarise--> e-summary --link[ctx]--> linked --eval--> value
                              \--shape--> structure
linked --instantiate[ctx]--> linked        (an open dependency, filled in)
```

| level | holds | converges |
|---|---|---|
| named ast | core λ, every binder and free name | sugar, parens, layout |
| e-summary | structure + {free name ↦ position tree} | α-variants (bound names gone); free names kept |
| structure | the shape; every variable an anonymous `□`; λ holds its position tree | free names *and* which free occurrences are the same variable |
| linked | the same structure + {`@h` or `?x` ↦ position tree} | names bound to one target merge |
| value | a term in value form | distinct programs with one result |

**Position trees** are `Here | Kids([option(t)])`. A tree gets a node only
at a node with two or more children, so λ is transparent. This follows the
paper, whose `PosTree` has no Lam constructor. The paper's
`PTLeftOnly`/`PTRightOnly`/`PTBoth` become `Kids([Some p, None])` and so on,
which generalises to `if`. Printed with `•` for Here and `·` for nothing:
`[· •]` is PTRightOnly PTHere.

**E-summaries** are computed bottom-up, as in §4.6:

- A variable is `(□, {x ↦ •})`.
- A λ removes its name from its body's map and keeps the removed tree.
- An application merges its children's maps into one branch per child.

`rebuild` inverts this up to α, with fresh `%n` binders. `annotate` keeps
the e-summary of every subterm, which is what the stepper draws.

**Linking** rewrites the VarMap's keys. Each free name becomes `Ref(h)` (a
linked e-summary's hash) or a residual `Free(x)`, possibly renamed, and keys
that collide are unioned. The structure is untouched. Instantiating an open
dependency is the same rewrite on its residual keys. p23's direct and
transitive contexts, live, pinned and rename entries, and incremental engine
are carried over with the same logic. Evaluation converts a linked e-summary to a de Bruijn term
(`Linked.to_term`) and runs p23's evaluator.

**Worktrees.** `Worktree.joined` applies mergeVM once more, at an n-ary node
whose children are the worktree's cells. Each free name gets one position
tree that branches first by cell, then follows that cell's own tree. Each
name is classified by the worktree's context:

- **local:** live to one of its own cells;
- **external:** another worktree's cell, or pinned;
- **renamed**;
- **unbound**.

`residual` drops the local names, leaving what the worktree needs from
outside.

**Interface.** Bonsai + jsoo, two panes, drawn in the paper's figure style:
blue λ boxes, orange application nodes, green variable circles.

- **Worktree bands.** Each band has its context, editable as in p23 (bind,
  pin, remove, with the `wt/cell · #hash · ?y` target syntax), and a
  **joined-VarMap table**:
  - one row per free name, with its classification colour and its joined
    position tree printed;
  - one column per cell, holding a mini skeleton of where the name occurs in
    that cell;
  - a toggle that switches to the residual view.
- **Cards.** One per cell. Each has an editor, a value, and level chips
  (named, e-summary, structure, linked), each marked `×n` when other cells
  share the object. Below them is the cell's whole-term Structure | VarMap.
- **Inspector: the selected cell as Fig. 1.**
  - **(a)** The named tree. Clicking a node picks a subexpression.
  - **(b, c, …)** One Structure | VarMap pair per subexpression, from the
    picked one out to the whole term. The default pick is the deepest leaf,
    so the strip is Fig. 1's build-up.
    - *Structure panel:* the whole tree, greyed outside the subexpression.
      Inside it, variables are anonymous dots, and each λ's position tree is
      a dashed blue skeleton down to its occurrences, with arrowheads.
    - *VarMap panel:* one skeleton per free name, rooted at a circle carrying
      the name, with the branches that reach it solid.
  - **Linked map.** The same Structure beside the linked map, with keys
    `@h` / `?x`.
  - The levels as text, including `rebuild`.

## Findings

**The structure merges more than p23's erased level did, and the e-summary
merges exactly what α-equivalence merges.**

| | p23 erased | p25 structure |
|---|---|---|
| `f x y` | `?0 ?1 ?2` | `□ □ □` |
| `f x x` | `?0 ?1 ?1` | `□ □ □` |

The two structures are equal: the structure forgets not just free names but
which free occurrences are the same variable. The e-summary puts that back,
and its hash moves under a free-variable rename and never under a binder
rename (two qcheck properties).

In the seed, `twice double 3`, `twice inc 3` and the two layout variants of
the first are one structure (×4 on the chip) and three or four linked
objects. That is the old erased convergence, plus sharing-pattern blindness.

**Names merge only at linked, and the representation makes that a single,
visible step.** Every name is in the named AST. Every free name is a key of
the e-summary. Linking is the first step that drops names, and it drops a
name only when the context sends it to a target. Two names sent to one
target leave one entry whose position tree is the union of theirs:
`f x y` / `f x x` with `x, y ↦ one` are two named ASTs, two e-summaries, one
structure and one linked object, which links to `one` at `[[· •] •]`.
Unbound, they stay apart (`?x`, `?y`). This was a decision (see
`decisions.md`). p22's link kept one entry per slot and never merged.

**Linking is a rewrite of map keys, and nothing else.** The linker never
walks the term: `link_summary` is `Varmap.map_keys(target)`, and `fill` (for
instantiating an open dependency) is the same over `Free` and `Ref` keys.
The structure that comes out is the structure that went in. This is p22's
"propagation rewrites link targets, not terms", now holding by construction,
since there is nowhere in a structure for a target to go.

**Evaluation is not native to the representation.** Filling a structure
needs binder levels, and the e-summary deliberately has none. `to_term`
recovers them by carrying each λ's position tree down as a `Binder(level)`
key beside the link keys, the same split-by-child walk as `rebuild`. The
e-summary is an identity form. Whether an evaluator could run on it directly
is an open question.

**Shadowing needs no preprocessing.** The paper assumes every binder name is
unique. Summarising bottom-up makes that unnecessary: the innermost λ
removes its name first. `\x. \x. x` and `\y. \x. x` are one e-summary,
`λ∅. λ•. □`.

**Fig. 1 comes out of the data, not the drawing.** The test
`fig. 1 position trees` checks every subexpression of `λx. (λb. x b) x`:

| subexpression | e-summary |
|---|---|
| `x b` | `{b ↦ [· •], x ↦ [• ·]}` |
| `λb. x b` | `λ[· •]. □ □ {x ↦ [• ·]}` |
| `(λb. x b) x` | `{x ↦ [[• ·] •]}` |
| whole term | `λ[[• ·] •]. (λ[· •]. □ □) □ {}` |

The inspector draws exactly those trees. With λ transparent, a skeleton
follows the tree's own edges, so the λ's position tree in the paper's panel
(e) is a path from the λ through the application nodes to the dots.

**The worktree join is mergeVM one level up, and an edit moves one branch.**
fig1's `x` joins to `[· [[· •] ·] [[· •] •] [[· [· [· •]]] ·]]`. That is one
branch per cell (paper, xy, xx, open), and `paper` is `·` because it is
closed. The test edits `xx` and checks that the other three branches are
unchanged. The same was driven in the browser by typing into `xx`. This is
the paper's compositionality claim, observed at the worktree level.

**Classification makes the context visible on the map.** Each joined row is
coloured by how the worktree binds the name. Rebinding `y` as `?why` turned
its row "renamed ?why" and made `f x y` open in `why`. Pinning `x` turned its
row "pinned @ce96eb". The residual view of fig1 drops `k`, which fig1 binds
to its own cell `paper`, and leaves `f, g, x, y`: the worktree's external
interface.

**p23's engine findings survive the representation change.** The linker
reads only the e-summary's keys. Every p23 linking and incremental test still
passes with its fig1 additions:

- the direct context is not a valid memo key, the transitive one is;
- adding an unrelated entry leaves links as memo hits;
- a comment edit stops at the edited cell;
- changing `lib/one` re-runs exactly its needers;
- incremental runs agree with a fresh build (qcheck).

## Limits

- Step 1 only (§4.6), so it is O(n²). No PTJoin (§4.8), no XOR map hashing
  (§5.2), and the paper's complexity was not measured. Hashing streams the
  whole e-summary.
- Global same-name unification is unchanged from p23. Position trees make a
  split expressible, but none is built.
- Position trees are relative; nothing remembers an occurrence across edits.
- Evaluation goes through a de Bruijn term.
- No recursion through a context (a cyclic-context failure, as in p23). The
  worktree-as-letrec reading is only a view (`residual`).
- The joined map holds each cell's own free names only, not names needed
  through open dependencies.
- The joined map is computed, not stored or hashed.
- Interface:
  - No store graph, version trail or layers.
  - Large terms draw wide; the figures scale with their content, not the
    pane.
  - Each SVG redeclares the same arrow marker id; it is harmless because
    every copy is identical.
  - The store is in memory, so a reload starts over.

## Verification

35 alcotest/qcheck cases (`dune test`). Five are qcheck properties:

- α-renaming never moves the e-summary hash;
- `rebuild (summarise e)` is α-equal to `e`;
- renaming a free variable moves the e-summary and never the structure;
- reparsing a printed term round-trips;
- incremental updates agree with a fresh build.

New unit cases:

- names merge only at linked;
- Fig. 1's position trees at every subexpression;
- shadowing;
- the structure forgets free names;
- the joined VarMap for fig1, with classification and residual;
- an edit moves one branch.

Driven in headless Chrome over CDP:

- **Boot.** Four worktrees and 21 cards. fig1/paper is selected, and its
  strip shows b–f, from `x` out to the whole term.
- **Picking.** Picking the root gives one panel. Picking `λ b` gives three
  (`λb. x b`, `(λb. x b) x`, the whole term).
- **Editing.** Typing three edits into `fig1/xx` kept focus on the same
  textarea. Afterwards only `xx`'s branch of the joined `x` tree had changed,
  and the value was updated.
- **Context changes.**
  - Binding `y ↦ ?why`: the row was reclassified, and `f x y` was open in `why`.
  - The residual toggle dropped `k`.
  - Pinning `x`: the row was reclassified.
  - The linked map of `xy` showed `@…, @…, ?why`.
- **Convergence chips.** Read off the seed: structure ×4 for the `twice _ 3`
  family; linked ×2 for `f x y` / `f x x`.

```sh
cd prototypes/p25-e-summaries
eval $(opam env --switch=. --set-switch)
dune build && dune test
scripts/build-web.sh     # then open public/index.html
```
