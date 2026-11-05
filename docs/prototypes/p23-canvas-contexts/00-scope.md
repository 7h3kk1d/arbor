# Phase 23 — Content addressing at every level, per-canvas linking contexts

**Status:** Written after the first cut landed (2026-11-05). The findings below come from building it.
**Design context:** Notion idea *Multi-level content addressing + per-canvas linking contexts* (Arbor Ideas, Exploring, 2026-11-05); `../../design/2026-09-17-design-doc.md` §"projections" (line 221: each layer of the toolchain as a content-addressed projection, ordered by how much it discards); `../../design/05-translation.md` (translations as cached, keyed arrows); p22's open-term / link split.
**Built from scratch.** No p22 code. Lessons carried over: the hash input discipline, positional free-variable slots, and failures as values.
**Prototype design lives here:** `docs/prototypes/p23-canvas-contexts/`.
**Implementation code lives at:** `prototypes/p23-canvas-contexts/`.

**Question.** Make every stage of one language's pipeline visible and
content-addressed, with each arrow between stages a cached, possibly failing,
recorded translation. Then make free-variable binding an explicit step
against a context that each canvas declares. What converges where? What must
a linked term record about the context it was linked in?

## What was built

One small untyped λ-calculus (Nat, `+ - * == <`, `::`/`[]`, `if`) with a lot
of sugar, run through seven levels. Every level is stored in one store under
its own tag.

```
text --parse--> cst --strip--> syntax tree --desugar--> named ast --link[ctx]--> linked --eval--> value
                                           \--erase---> erased ast
linked --instantiate[ctx]--> linked        (an open dependency, filled in)
```

| level | holds | converges |
|---|---|---|
| text | the characters | — |
| cst | every token, with whitespace and comments attached as leading trivia; prints back to the exact text | nothing: it is isomorphic to the text |
| syntax tree | the CST without trivia: parens and sugar kept | layout- and comment-only variants |
| named ast | core λ with binder and free names; no sugar | parens, `\x y.`/`\x.\y.`, `let`, infix/`(+)`, list literals/`::` |
| erased ast | de Bruijn binders, free variables as positional slots, no names | α-variants; *and* terms differing only in which free names they use (`twice double 3` ≡ `twice inc 3`) |
| linked | de Bruijn binders; `Ref(h)` for a filled free variable; `Free(x)` for one left free | α-variants; an inline λ α-equal to a referenced definition (`\y. y + y` is `double`) |
| value | a linked term in value form | distinct programs with one result |

Every arrow is memoised under `(procedure, input hash, key)` and recorded as
an edge on a cache hit as well as on a miss. A failure (bad parse, cyclic
context, stuck or open evaluation) is a stored `Failure(level, message)`
object reached by an ordinary edge, so "tried and failed" never looks like
"never tried".

**Contexts.** A canvas declares `name ↦ entry`, where an entry is one of:

- **live** `canvas/cell`: whatever that cell links to now;
- **pinned** `#h`: an exact linked term;
- **rename** `?y`: leave the variable free, under the name `y`.

Running a cell resolves the declaration into a `Context.t` and hashes it.
Cells re-run incrementally; see Findings.
Each link records three context hashes:

- **full**: everything the canvas offered. This is provenance.
- **direct**: the entries that filled the term's own free names.
- **transitive** (reduced): direct, plus whatever the open dependencies it
  linked to needed in turn, closed under that. This is the memo key.

**Open dependencies.** A context entry may point at an open linked term (lib's
`inc = \n. n + step`). Linking to it *instantiates* it under the same
context. Its free names are filled from the canvas if the canvas binds them,
and left free otherwise, so they propagate up into the dependent. The
instantiated copy is its own linked object with an `instantiate` edge from
the open one. Same-named free variables unify into one: a context fills
`step` at every depth.

**Two levels print as trees.** The CST and the syntax tree are displayed as
S-expressions headed by node kind, not as source. The CST shows every
token, with punctuation quoted, and its trivia as `(ws …)` and
`(comment "…")` siblings. Whitespace is drawn visibly: `·` for a space, `⏎`
for a newline, `⇥` for a tab. Trailing trivia hangs off a `root` node. The
detail pane shows the indented multi-line form; graph nodes and chips show
one line.

**Interface.** Bonsai + jsoo, two panes: the canvas, and an inspector.

The canvas is the store graph, one column per level, with the text column
replaced by the cells themselves:

- **Each cell is edited in place**, in a lane of its own, in a canvas column
  left of the text column. An edge goes from each editor to its current text
  object, and the chain runs right from there. Two cells with the same text
  point at one text node: `main/g` and `alt/g` share `inc 10`.
- **Edits shunt the old version aside, in place.** A new node takes its lane's
  slot when the node there is stale (no current chain uses it, typically the
  cell's previous version). The old node slides behind it as a stack of
  offset cards, at every level. A version that becomes current again (by
  restore, or by typing it back) returns to the front of its stack. Shunted
  cards have no edges drawn; hovering one shows it, and clicking one offers
  "restore into" its cell.
- **Earlier versions can be stacked or shown as rows**, a setting in the
  controls. *Stacked* is as above. *As rows* gives each slot's earlier
  versions full-size rows directly below the current one, with their edges.
  The rows are inserted across every column, so editors, canvas headers and
  other chains shift down together and stay aligned. This is display only:
  layout still places one slot per stack, so switching back restores the
  stacks. At most three earlier versions are shown per slot in either mode.
- **A live binding's arrow starts at the text of the cell it follows**, so
  `main · inc` and `alt · inc` visibly meet at `lib/inc`'s text. A pinned
  binding's arrow starts at its exact linked term.
- **The canvas uses the window.** Column widths come from the window width,
  reported by the once-a-second tick and on load. Every level column gets its
  minimum, the editor column takes what is left up to 560px, and any further
  room widens the cards, which then truncate less. A lane is as many rows as
  its cell's text needs, so a multi-line cell is shown whole: `main/b` spans
  two rows.
- **Each canvas is a band of lanes** under a header. The header shows whether
  the canvas's context is closed, and has buttons for its bindings and for
  `+ cell`.
- **Each editor's header** shows the cell's label (what other canvases bind
  it by), its current text hash, a ran/cached dot, a ⚠ if the cell fails or
  is open, and `↶n` for earlier versions.
- **Earlier versions form a trail.** Leaving a cell after an edit shunts the
  text it had into the cell's trail: one entry per editing session, though
  every keystroke's text is still in the store. Any entry can be restored,
  which is itself an edit, so the replaced text joins the trail too.

The inspector shows whatever is selected:

- a cell: its chain, its three context hashes and its trail;
- a canvas: its bindings, editable (bind, pin, remove);
- a binding: its declaration, target and users;
- a store object: its provenance in both directions, plus "restore into" for
  an old text.

Placement and display rules:

- A node is placed the first time it appears, level with its cell's lane.
  It moves only when lanes move (see Findings), never while you type.
- Layout is a scheme, chosen in the controls. *Aligned* puts a new node level
  with its upstream node, *packed* puts it in its cell's lane. *Layered*, the
  default, places like aligned and then reorders rows within each column to
  cut edge crossings. Each node is pulled towards the mean row of its
  neighbours (text towards its cells' lanes, a binding towards its users'
  lanes), over three barycentre sweeps: forward, backward, forward. A pull of
  under 0.75 of a row is ignored, and a stack moves as one.
- Moves are animated: nodes glide (CSS `left`/`top`) and edges morph with them
  (CSS `d: path(...)`), so a relayout reads as motion, not a jump.
- Scope is a setting: *everything seen this session* or *live chains only*.
- A node no chain touches turns dashed at once and fades after a configurable
  delay (CSS transition). Once faded it is forgotten: dropped from the canvas
  by a once-a-second clock tick, with stacks closing up. The store keeps it,
  and a cell's trail can still restore an old text. A delay of 0 keeps stale
  nodes indefinitely; *forget stale* drops them at once.
- `⇉n` on a node counts the distinct inputs that converged on it.
- The focused cell's chain is highlighted; on it, link and instantiate edges
  are labelled with the reduced context they ran under.
- **Bindings are nodes** in their own column, just left of linked, one per
  canvas binding (`main · step ↦ live lib/one`). An arrow comes in from the
  term the binding resolves to: solid for a live cell, dashed yellow for a pin.
  Arrows go out to every link that used it: solid when the cell's own text
  names it, dashed when only a dependency does, red when the cell needed it
  and it did not resolve. Clicking a binding, in the graph or in the canvas's
  context list, selects it: the detail pane shows the declaration, what it
  resolves to and which cells used it. Its edges are highlighted.
- **Layers** can be switched off one at a time. The lossless CST is off by
  default, since it converges nothing. A hidden level's column
  closes up and its chips leave the cell strips. Derivations that ran through
  it are drawn as one dotted edge from the nearest shown node before it to
  each shown node after it; the tooltip names the procedures it passed
  through (e.g. `via parse, strip, erase`). Convergence counts still count
  the real edges.

## Findings

**A lossless CST is a level that converges nothing, and that is what it is
for.** The first cut called the trivia-free tree a CST. That made the
printout look like the text and hid which step dropped the layout. The CST
is now lossless (`Cst.print ∘ parse = id`, tested and checked by qcheck) and
isomorphic to the text, and the first convergence is one step later, at the
syntax tree. The chain now shows two different kinds of step: a
re-encoding (text → CST) and a projection (CST → syntax tree).

**Each level after the CST has a convergence the others don't, and the demo
seed shows each one.** Of main's nine cells, five evaluate to 12, by five
different routes. Two of them converge at the syntax tree, the parenthesised one joins at the named AST, the
`let` version only on the value, and `twice (\y. y + y) 3` differs at linked
(inline λ vs `@double`) and joins on the value. `[1, 2, 3]` and
`1 :: 2 :: (3 :: [])` converge at the named AST. `inc 10` in main and in alt
is one object from text to erased and splits at linked. Nothing was asserted
to make this happen: it falls out of each level holding only what its arrow
needs.

**The name-erased level is p22's open term with no link attached, and it
over-shares on purpose.** `twice double 3` and `twice inc 3` are one erased
object. That object is the right answer to "is this the same shape?" and the
wrong answer to "is this the same program?". Making it a level of its own,
rather than half of a definition, makes that explicit. Nothing downstream
reads it: the linker reads the named AST, because linking needs the names.

**The direct reduced context is not a valid cache key; the transitive one
is.** This is the sharpest result of the build. `inc 10` in main
(`step ↦ 1`) and in alt (`step ↦ 100`) has the *same* direct context,
`{inc ↦ #42c4ce}`, the same open `inc` in both, and different linked terms.
A link reaches through every open dependency it touches, so the key must
close over them. The direct context is still worth recording: it says what
the author's text referred to, whereas the transitive one says what the
result depends on. A test asserts direct-equal / transitive-different /
linked-different on exactly this pair.

**Stability under unrelated additions holds and is observable.** Binding
`zzz ↦ lib/one` in main moves every main cell's full-context hash. No reduced
context moves, every link is a memo hit, and the one linked object gains a
second provenance edge. That was checked in the browser, and a test checks
it in the store.

**Dependency injection fell out, at the price of global name unification.**
`inc` is open in `step` and lib is flagged *not closed*. main and alt each
close it differently, and the instantiated copies are distinct objects with
`instantiate` edges back to the one open `inc`. `dec (inc (inc step))` with
`step ↦ 5` is 10: one `step` everywhere. The cost is the one the Notion page
anticipated. Inside one link, there is no way to give two dependencies
different `step`s. A rename entry (`step ↦ ?delta`) renames at every depth
too, so it does not help.

**Residual free names belong in the linked term, not in a side table.** An
open linked term carries `Free(x)`, so it can be filled later by name, and
its transitive free set is a cached aspect computed from it. That is the
note's "avoid side tables where a stage can carry the information". It also
means linked hashes, unlike erased ones, depend on free *names*. That is
correct, since the name is what a later context is keyed by.

**Live versus pinned is the distinction the Notion page asked for, and it
needs no new machinery.** "Exact version" is a pinned entry and "whatever this
currently means here" is a live one. "Injected parameter" is an entry left
unbound, or a rename. After pinning main's `step` and changing `lib/one` to
2, `main/g` stays 11, while anything still following `lib/one` live moves.
The pin gesture just replaces a live entry with its current hash.

**The full context must be resolved eagerly, but its failures must be reported
lazily.** The first version reported "step: cyclic" against `alt/hundred`,
which does not mention `step`. The full context is provenance, so it has to
say what was on offer, and resolving it touched a cyclic entry. Problems are
now reported only for names in the cell's transitive closure. Found in the
browser, not by the tests.

**Failures converge, because their identity is (level, message).** Every
`open: needs step` is one object, so the graph shows `⇉n` on failure nodes.
That is arguably right: one failure, many routes in. But two parse errors
with the same message at the same position in different texts are also one
object. See open questions.

**Drawing bindings in the graph makes "which links did this binding reach?"
a question you can see the answer to.** `main · step` has no edge to
`main/f`'s or `main/g`'s own text. Its arrows land on their linked terms,
dashed, because both cells use `step` only through `inc`. That is the
transitive reduced context, drawn. Pinning `step` and then editing `lib/one`
leaves the pin's arrow on the old `1`. The old term does not fade: `main/g`'s
linked term still refers to it, so it is live. "Pinned" visibly means "still
holding the old object", not "showing a ghost".

**Editing in place forced a revision of "a node never moves".** With the
editors in the graph, adding a cell moves the lanes below it. If store nodes
kept their first rows, every chain below the new cell would sit a row off
its editor. That is exactly the disjointedness editing in place was meant to
remove; it was visible in the first build. Now, when lanes move, each placed
node moves with the nearest lane above it, and collisions push down. The
rule is now "a node keeps its place relative to its lane", and typing still
never moves anything. Measured in the browser, `main/a`'s editor and its
syntax-tree node stay at the same height through adding and removing a cell
above them.

**Shunting in place needs a notion of "stale slot", and that is the whole
mechanism.** The first in-place version put a new version wherever the next
free row was, so an edited cell's new nodes piled up below other lanes. A
slot whose front node no current chain uses can be taken over, and the old
node kept behind it. That keeps a cell's versions together where the cell is,
without tracking which cell a node "belongs" to. A node shared with a live
chain is never shunted; the new node goes down a row instead.

**A cell is a place; its text objects pass through it.** A text object can
belong to several cells (`main/g` and `alt/g` are both `inc 10`), so the text
node itself cannot be what you edit. The editor is keyed by cell, which also
keeps focus and cursor across re-renders. The trail is how "the old one gets
shunted aside" shows up. Earlier text objects are not deleted or overwritten:
they are the cell's previous occupants.

**A layered layout halves the crossings, at the cost of nodes moving.** With
the same crossing count (pairs of edges spanning the same columns whose ends
swap order), the seed has 17 crossings under aligned placement and 9 under
layered. After one edit to `main/a` it is 30 against 12. A keystroke moves 2
existing nodes instead of 1, and both moves are animated. Bindings benefit
most: pulled towards the lanes of the cells that used them, they sit beside
those cells and their edges are short. The barycentre rule is also honest
about sharing in a way slots were not: `inc 10`'s text, shared by `main/g`
and `alt/g`, settles between the two bands. That leaves a visible gap in
`main/g`'s lane.

**Seven levels do not fit on one screen, so which levels are shown is a
view setting.** Hiding a level must not hide the chain through it, hence the
pass-through edges. The tree levels are the natural ones to hide once their
point has been seen.

**The levels make incremental re-running cheap to get right, because the
linked hash is a complete change signal.** A dependent cell reads exactly one
thing from a live cell: its linked hash. So "did this edit matter to anyone
else?" is a single hash comparison. `Workspace.update` diffs the workspace,
re-runs only the edited cells, and propagates to dependents only when a
re-run's linked hash moved. A comment edit to `lib/double` re-runs one cell
and stops: new text, new CST, same syntax tree, nothing else touched.
Changing `lib/one` re-runs exactly `lib/one`, `main/f` and `main/g`, the
cells that need `step` through `inc`. alt is untouched, because it binds
`step` elsewhere.

The first cut re-ran all 16 seed cells, recursively re-running live entries,
on every keystroke. It was correct only because of the memo, which turned
each re-run into hash lookups. The engine is now checked against that
behaviour by a qcheck property: random edit sequences, applied
incrementally, agree with a fresh build on every cell's linked term, value
and problems. Measured in headless Chrome on the seed, a keystroke's median
time to an updated DOM went from 26.5 ms to 18.3 ms. The substrate work fell
from 16 cells to 1, but at seed size most of a keystroke is rendering. The
gain grows with the workspace; the rendering cost does not shrink.

**Dependencies are the names a cell needs, not the entries its canvas
offers.** That is what makes the propagation narrow. The cost is that a
cell's *full* context, its provenance, is as of its last run: an unneeded
live entry that changes does not re-run anyone, so the full-context hash
shown for an untouched cell can be out of date. Changing a canvas's
declaration re-runs every cell in it, and those links are memo hits.

**Incremental re-running made a latent cycle bug visible.** A cell that
needs itself through another cell listed itself among its dependencies. Each
of its changes re-triggered it, and the two members of the cycle took turns
winning until the run cap stopped them. The fix is that a cell is never
triggered by its own change. The recursive driver never showed this, because
it never re-ran anything.

## Limits

- No IR or runtime-code level. The chain stops at a substitution evaluator's
  value.
- Objects are whole terms. The only Merkle edges are `Ref`s between linked
  terms; there is no subterm sharing (p2's lesson is not carried).
- No recursion through a context: a cell that needs itself is a cyclic-context
  failure. Inline fixpoint combinators work. p22's bundles were not carried.
- Text flows forward only. There is no bidirectional editing, one concrete
  syntax, and no holes or error recovery (p8's parser was not carried). The
  CST is lossless, so printing it back is already the identity; nothing yet
  edits a CST.
- Trivia attaches only as *leading* trivia, so a comment after a token on the
  same line belongs to the next token. That is a choice of attachment rule,
  not a loss.
- The named, erased, linked and value levels still print as source-like
  terms, not as trees.
- Binding nodes are keyed by (canvas, name), not hashed: a binding is an
  editing-layer declaration. The hashed counterpart is the context a link
  resolved it into. The gap between the bindings and linked columns is narrow
  and busy; arrowheads keep edge direction readable.
- The slow "evaluate the named AST" path the note floated was not built.
- Linking reads the named AST, not the erased one. So the erased level is
  visible but no downstream arrow uses it.
- The store is in memory; a reload starts over. Every intermediate keystroke
  is a text node, and usually a failure node, in session scope.
- Canvases are fixed bands stacked vertically, not freely positioned regions
  you can drag. No region overrides (the note's extension).
- The layered scheme reorders rows but never compacts them. Shared nodes
  settle between their users' lanes, which can leave gaps, and long-lived
  sessions still get tall.
- Earlier versions shown are the most recent per slot, which while typing
  means the last few keystrokes, not the trail's one-per-editing-session
  entries. Stacks show at most three; older shunted nodes are hidden but stay
  in the session until *forget stale*.
- Lane height follows line count, not line length: a long line is clipped at
  the editor's width. Text size does not scale with the window.
- The trail records on leaving a cell, not on a pause in typing, and lives in
  the interface's state rather than the store.
- Graph layout is rows assigned at first appearance, plus straight column
  gutters. There is no edge routing, so long-lived sessions get tall.
- Incrementality stops at the cell. Editing one token re-parses and re-hashes
  the whole cell at every level; there is no subterm reuse.
- Cycle-breaking among live cells depends on the order cells were run in:
  whichever member is reached first keeps its reference. A cap of 20 runs per
  cell per update guards against oscillation and is reported in the
  interface if it is ever hit.
- The engine and the store are global and mutable beside an immutable Bonsai
  model. That is fine for one tab; it is not a model of concurrent editors.

## Verification

28 alcotest/qcheck cases (`dune test`). Three of them are qcheck properties:

- α-renaming never moves the erased hash;
- re-parsing a printed named term gives the same term, while its CST prints
  back the exact text;
- incremental updates agree with a fresh build.

Five cases check which cells re-run. Driven in headless Chrome over CDP:

- boot and seed values;
- typing into a cell: the value updates, the old text node goes stale,
  new nodes are marked fresh;
- binding an unrelated entry: full hash moves, all links hit the memo;
- pin, then edit the pinned source: the pinned dependent holds;
- a rename entry: the cell is open in the new name and the canvas is flagged;
- a bad target: the message is shown;
- selecting a converged node: provenance lists both inputs;
- adding a canvas and evaluating in it;
- a parse error: stored failure chip with position;
- the CST and syntax-tree detail views on a commented, re-spaced cell;
- hiding the cst and syntax-tree layers: columns close, strips shorten,
  pass-through edges appear;
- the ran/cached markers on a comment edit (1 cell), an edit to `lib/one`
  (3 cells) and removing `lib/one` (its 2 dependents, now flagged unbound);
- keystroke timing against the previous commit;
- scope (live only hides the stale nodes; session brings them back),
  *forget stale*, packed placement (a new node reuses the row *forget stale*
  freed), and removing a context entry (the cells that needed it go open; the
  canvas is flagged);
- the fade delay, over real time: dashed but opaque at 1 s, faded by 7.5 s
  with a 5 s delay;
- binding nodes and edges: 6 bindings, 13 use edges (4 via a dependency),
  selecting from the context list, pin then edit the source;
- editing in place:
  - focus is kept on the same element across keystrokes;
  - leaving a cell adds one trail entry, and restore puts it back (the
    replaced text joins the trail);
  - binding from a canvas header's inspector, and adding a cell, which takes
    focus;
  - editor and syntax-tree heights match through adding and removing cells.

Fading into forgetting was checked over real time with a 3 s delay: a
shunted card is opaque at 2.5 s, mid-fade at 4.3 s and gone by 6.8 s, and
its text stays restorable from the trail. It first jumped straight to faded:
new nodes were inserted mid-list (sorted by hash), and vdom's keyed reorder
re-inserted existing elements, which restarts their styles and cancels the
transition. Nodes are now ordered by when they were placed, so new ones are
appended.

Editors lost focus mid-typing under the layered layout. They shared a child
list with the store nodes, so inserting or forgetting a node sometimes made
vdom's keyed reorder detach and re-insert an editor, and a detached textarea
loses focus to the app's root. The graph is now four layers (headers, edges,
nodes, canvas), each its own element. Checked by typing a 23-character suffix
into three cells, a character at a time with pauses long enough for faded
nodes to be forgotten: no focus lost, and no editor moved.

The fade delay was broken until this was driven: it was set as a CSS custom
property, which vdom's style attribute silently drops, so stale nodes faded
after 0 s whatever the control said. It is now set inline as
`transition-delay` on each stale element. Nothing else in the interface is
known to be undriven.

```sh
cd prototypes/p23-canvas-contexts
eval $(opam env --switch=. --set-switch)
dune build && dune test
scripts/build-web.sh     # then open public/index.html
```
