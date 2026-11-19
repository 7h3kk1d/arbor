# Phase 26 — Namespaces and causals, and the pipeline lifted over them

**Status:** First cut, 2026-11-18. The findings below come from building it.
**Design context:** `../../systems/unison/13-branching.md` (Unison's per-level history, git
comparison, `fork #h path` grafting); p23's content-addressed pipeline and open-term
instantiation.
**Built on p23.** p23's term pipeline is copied near-verbatim (`hash`, `prim`, `syntax`, `cst`,
`stree`, `named`, `erased`, `linked`, `context`, `pipeline`). Its workspace/canvas layer is gone.
**Implementation code lives at:** `prototypes/p26-causal-namespaces/`.

**Question.** What are arbor's own minimal *namespace* and *causal*? Can a namespace be thought
about with no history at all, and history added as a separate wrapper? If only source text is
authored and every other level is a cached translation, what does it look like to walk a
codebase's AST, or its values, over time? This prepares for *mounting* (a subtree whose content
comes from somewhere else), which is out of scope here.

## What was built

### The two types

```
Namespace('a, 'c) = Map Name Entry('a, 'c)
Entry('a, 'c)     = Term('a) | Child('c)
LinearCausal('x)  = Init | Commit('x, msg, #LinearCausal('x))      -- msg is hashed
```

A namespace is parameterized by what a child slot holds. The store records that as the
namespace's **child sort** (`ChildTree | ChildCausal`), and the sort is hashed. So a namespace
is homogeneous, and the same entries under two sorts are two objects. A causal is linear: one
parent, no merges. Its hash covers the value, the message and the parent, with no author or
time.

The two types give three **shapes**, which are the three kinds of working tree:

| shape | root | child slot | analogue |
|---|---|---|---|
| `plain` | `#Tree` | `#Tree` | a directory snapshot; no history |
| `rooted` | `#Causal(Tree)` | `#Tree` | git: history at the root only |
| `nested` | `#Causal(Hist)` | `#Causal(Hist)` | Unison: every level has its own history |

with `Tree = Namespace(text, #Tree)` and `Hist = Namespace(text, #Causal(Hist))`.

Committing a `nested` tree builds bottom-up. Each directory is committed against its own
previous causal and reused as is when its namespace has not changed, so only the levels on a
changed path get a new commit. Nothing changed means no commit at all, in every shape.

### Only text is authored

Every namespace and causal at a level other than text is the image of a text one. The image is
cached and recorded as an edge, exactly like p23's term arrows.

```
ns@text --ns:parse--> ns@cst --ns:strip--> ns@syntax tree --ns:desugar--> ns@named --ns:link--> ns@linked --ns:eval--> ns@value
causal@text --causal:parse--> causal@cst --causal:strip--> …
```

Six levels, one lifted arrow per pipeline step. Before 2026-11-18 the first three steps were
one arrow (`ns:named`), and the cst and syntax tree existed only per term. Now each has its own
namespaces and histories. A failure is carried up unchanged, so a parse error sits in the cst
namespace and in every level above it.

- `ns_map` is pointwise over terms (parse, strip, desugar, eval). A failing term becomes a `Failure` entry, and the namespace
  still builds.
- `causal_map` maps commit by commit: `Init ↦ Init`, `Commit(v, msg, p) ↦ Commit(f v, msg, f p)`.
  A translated history therefore has the same length and messages as its source.
- A child slot is translated according to what it points at: a tree as a tree, a causal as a
  causal. One function serves all three shapes.

### Scope: own namespace and below

`inc` is a sibling and `lib/inc` is entry `inc` of child `lib` (for a causal child, of its
head). Qualified names lex as one identifier when `/` sits directly between identifier parts.
Nothing is looked up in an enclosing namespace, so every subtree links on its own.

A name that does not resolve stays a `Linked.Free(x)` leaf, so the term is open. Whoever links to
an open term fills its free names from their own scope, through p23's `Pipeline.instantiate`.
For example, `lib/scale = \n. n * factor` is open in `lib`, and its value there is `open:
needs factor`. The root has `factor = 10` and `main2 = lib/scale 3`, so `main2` evaluates to
`30`, and lib's objects are untouched. Lookup goes down only; filling comes from the user of the
term.

Siblings link recursively. Each term is linked against exactly the entries it needs, including
the names its open dependencies need. A cycle among siblings fails only the terms on it.

### Interface

Bonsai + jsoo. Reworked on 2026-11-18 after working through edits in the browser (see
"Usability pass" below). Reshaped on 2026-11-19 into an editor workbench: an explorer on the
left, a row of tabbed editor groups, and an optional inspector.

- **Explorer** (left). A working-tree switcher (with *+ new tree*: name and shape), the
  commit strip, and the draft as a file tree.
  - Directories fold. Each term row has a `+`/`~` mark against the head and a status dot:
    green for a value, amber for open, red for an error. The dot's tooltip carries the status.
  - Click a term to open it in an editor tab; double-click to rename. Hover shows × (remove)
    and, on a directory, ⏱ to show it in the timeline. Removed entries stay as struck-through
    ghosts with *restore* until the next commit.
  - Each directory's add row takes `name` or `name = expr` and opens the new term. The commit
    strip shows a change summary and warns how many entries fail. Committing them is still
    allowed: breakage is visible, not gated.
- **Workbench.** A top bar holds the level picker (drawn as the pipeline: text › cst ›
  syntax tree › named › linked › value) and the **commit cursor**. Below it is a row of
  **editor groups**, each a tab strip and the active tab's body.
  - Window management is deliberately small: ◫ splits the active tab into a new group on the
    right; ◂/▸ on a tab move it to the neighbouring group (off either end makes a new group);
    ✕ closes a tab, and a group closes with its last tab; + opens a view in that group. There
    is no drag-and-drop, no vertical split and no persistence. One row keeps "beside" well
    defined.
  - **Term tabs** (tree id + path). A large buffer bound to the draft entry, and ⌘↵ commits.
    Under it is the status line: its value; or a parse or link error; or, for an open term,
    each free name explained. `lib/ has no sqare` is a probable typo, since scope is downward
    only. `factor is free; whoever uses this fills it` is a real open name, and `did you mean
    lib/x?` covers an unqualified name that exists below. Then comes the name's history card
    (levels × commits). A tab whose entry was removed offers *restore*; a rename carries its
    tab along. Tabs from several working trees coexist, and activating one switches the
    explorer to its tree.
  - **View tabs** (timeline, tree, store, compare), each open at most once.
  - Views are not totalizing. Clicking a name in a view opens its term **beside** the view:
    in a group already showing a term, or the nearest neighbour. So the timeline stays on
    screen. The last active term stays focused, highlighted in every view.
  - The cursor is a scrubber of commits, newest first, each with its change counts at the
    current level. ←/→ step it. One cursor drives every view: the timeline highlights its
    column, the tree view draws it, the store view centres on it, and the panel under the
    timeline and tree shows its diff.
  - **Timeline.** Newest first, with the working state as the first column. The working state
    is built as a real commit in the tree's own shape (a scratch commit that is never a head),
    so it lines up with the committed columns. The name column and header are sticky. Click a
    header to move the cursor, a cell to focus its name and inspect the object, or a directory
    to descend. Directories unfold inline (▾/▸): a directory row is followed by its entries,
    indented and read at the current level, so a whole tree's history fits in one table. In a
    nested tree, a directory row shows what the root commit holds for it, `⟲ @k` (the
    directory's own commit k), and how many of the directory's own commits advancing the root to
    here moves it by (`+n`), found by walking back from the new head to the previous one. It
    reads `=` when the directory stayed put, and `↺` when the old head isn't an ancestor (a reset). In the
    seed every advance is +0 or +1, because `lib` only gets a commit when the root does. Larger
    steps need a directory that advances on its own, which is what mounting would add. When a
    directory advanced but its contents at the current level did not, the row adds `· empty`
    (commit 2 at named: `⟲ @2 +1 · empty`).
    *Show changes* turns each cell into a token diff against the commit to its right (the older
    one): removed tokens struck in red, added ones highlighted in green, `+` for an entry added
    there, `−` and a struck ghost in the column where one was removed, `=` for unchanged cells.
    Rows that never change are hidden. *All
    levels as rows* shows text, named, linked and value for every name at once.
  - **Diff** (under timeline and tree). The cursor's commit against its parent, at the current
    level, or against any other commit chosen in *compared with* (or by ⇧-clicking a commit pill
    or column header, which is then marked). So commit 6 against commit 2 shows everything from 3
    to 6 at once (`Translate.diff_between`). A changed term is shown as one token-diff block, an added
    or removed term whole in green or red. A removal and an addition of the same object show as one rename line (`↦ lib/inc →
    lib/succ`, "callers still say the old one").
  - **Tree.** The cursor's commit as nested boxes. The focused name is highlighted.
  - **Store.** By default, two hops around the selected object, or around the focused name's
    objects at the cursor, by structure (holds and held by) and translation. Empty columns are
    dropped. *Everything* restores the full reachable graph.
  - **Compare.** Two working trees side by side, commits aligned by position. Per tree it
    shows the root namespace and each top-level directory slot, with ● where the hash moved since
    that tree's previous commit and = where it did not, plus whether the two hold the same terms.
    At named, commit 2 is = = in git-like and ● ● in unison-like, with the same terms.
- **References open in place.** Every hash on screen is a collapsed reference, and every
  truncated line is a collapsed summary of one. ▸ opens it where it stands, showing the object
  itself with its own references collapsed again:
  - a causal opens to message, value and parent;
  - a namespace opens to its child sort and its entries' hashes, so a text namespace shows its
    text-buffer hashes and each opens to its text;
  - a term opens to its full multi-line form, its refs, its free names, and the translations it
    went through, each labelled with the context it ran under. The named `lib/inc` shows two
    `link` arrows, "under step ↦ 1" and "under step ↦ 2", because one named term was linked in
    two contexts over the history.

  What is open is kept per location, so opening a namespace in one cell does not open it
  everywhere. *Collapse all* closes everything.

  A term's summary is shown in full by default: text with its line breaks, the cst and syntax
  tree indented, anything else as printed, up to 8 lines and wrapped to the cell. *Compact* in
  the header goes back to one truncated line per cell.
- **Focused name** (top of the centre). A history card for the focused name: a grid of levels
  × commits (working first) with = where unchanged. Every cell is an expandable reference, and
  clicking a cell moves the cursor.
- **Inspector** (optional, closed by default). Opened from the header or from *inspect* on an
  open reference. It shows provenance: held by (scratch commits excluded) and translations in
  and out. Nothing else requires it.

### Seed

One scripted history of six commits, played into a `nested` and a `rooted` tree, plus a `plain`
snapshot of the last state. The term objects are shared across all three.

1. `lib/{double, twice, inc = \n. n + step, step = 1}`, with `main = lib/twice lib/double 3`.
2. Layout and a comment in `lib/double`.
3. `lib/step = 2`.
4. `main = lib/twice lib/inc 3`.
5. `lib/scale` (open in `factor`), with `factor = 10` and `main2 = lib/scale 3` at the root.
6. A root-only edit.

## Findings

1. **A namespace stands without causality; history is a wrapper, and where you put it changes what converges.**
   Parameterizing on the child slot gives git and Unison from the same two types. It also shows
   the cost of Unison's choice. Take commit 2, a comment-only edit to `lib/double`. In
   `rooted`, the whole root namespace converges at named: commits 1 and 2 have the same named
   tree hash. In `nested`, lib's *namespace* converges, but lib's *causal* does not. Its named
   history gains a commit whose value equals its parent's value (a stutter). The root holds lib's
   causal, so the root's named namespace does not converge either. The timeline at named shows it:
   `main` is dimmed `=`, but `lib/` is not. With per-level history, "is this the same code?" is a
   question about head namespaces, not about the hash in the child slot. Test: `comment-only
   commit converges`.

2. **Revert has the same split.** Checking out commit 1 and committing restores commit 1's tree
   hash in `rooted`. In `nested`, the content is the same but lib's history is one commit longer,
   so the root namespace is a new object. Test: `checkout old + commit reverts`.

3. **A translated history has the same length and messages as its source; a projected one does not.**
   `causal_map` is a homomorphism on the chain. But a *path's* history in `rooted` is a
   projection that keeps only the commits where the path changed, and that set depends on the level.
   Commit 2 changes `lib` at text and not at named. So "the history of `lib` at named" is
   shorter than "the history of `lib` at text, translated", and the timeline had to pick one. It
   computes columns at text and re-reads them, so columns line up across levels. In `nested` the
   two agree, because lib's own chain at named still has the stutter commit (finding 1).

4. **Downward-only scope makes translation compositional.** Translating `lib` alone gives
   exactly the hash in the translated root's child slot, at every level and in both shapes.
   Test: `compositional`. The price is that the root cannot use lib's names unqualified. The first
   seed wrote `main = twice lib/double 3`, which left `twice` free and `main` open. There is no
   import or open, so a dependency's names reach you only through qualification.

5. **Open terms are the mounting hook, and they come for free.** A name that does not resolve
   in a subtree stays free in that subtree's linked namespace. The subtree's objects are the same
   wherever it sits. A user fills the name by linking to it, which produces an instantiated copy
   with its own hash, recorded as an `instantiate` edge. So "the same library in two places with
   two fillings" is already two linked objects over one open object. That is the shape mounting
   will need.

6. **Terms are shared across shapes; only namespaces and causals differ.** The three seeded
   trees reference identical term hashes at every level. The store view shows the three
   structures converging on one set of term nodes.

7. **Committing in `nested` conses along the changed path only.** A root-only edit leaves lib's
   causal hash unchanged, and an edit in lib conses lib and root. This is Unison's
   `consBranchSnapshot` behaviour, reproduced with nothing but the two types and a bottom-up
   build.

8. **A diff is a walk over two namespaces, and it is level-relative.** `Translate.diff` compares
   entries by hash and enters a directory only when its hash differs. Read at different
   levels, one commit gives different diffs. Commit 2 is `~ lib/double` at text and empty at
   named and value. Commit 3 is `~ lib/step` at named and `~ lib/inc, ~ lib/step` at value,
   because the value diff shows dependents whose results changed without any edit to them. In
   `nested`, commit 2 at named is `⟲ lib/`, which is finding 1 as a diff line. Test: `diff
   by level`.

9. **Renaming breaks callers, visibly.** Renaming `lib/inc` to `lib/succ` is a removal and an
   addition of one object. `main` still says `lib/inc` and turns open at once, with "⚠ lib/ has
   no inc". Names resolve at link time and nothing rewrites callers. That is correct for this
   model and is the naming-layer problem `../../design/2026-09-17-design-doc.md` is about. The
   diff can recognise the rename (same hash on both sides), but the substrate has no notion of
   one.

10. **A name's history is by name.** The history card for `lib/succ` after a rename starts
    empty, because `lib/inc`'s past is not its past. Mint-style identity (p10/p11) is what
    would carry it across.

11. **A layout edit stops at the syntax tree.** With cst and syntax tree as levels, commit 2 (a
    comment and reflowed whitespace in `lib/double`) changes at text and cst and is `=` from
    syntax tree up. So `lib/`'s `· empty` marker first appears at syntax tree, one level before
    named. Test: `layout edit stops at the syntax tree`.

### Usability pass (2026-11-18)

Driving the first interface in Chrome on a real task (add `lib/square`, use it from `main`,
commit, make a typo) turned up the following. Each is fixed above.

- At ordinary widths the newest commits and the working column were off-screen right.
  Scrolling hid the name column and the view tabs.
- An edit gave no feedback near the editor; values and parse errors appeared only in a
  truncated timeline cell.
- Enter did nothing in the add or message boxes. `+ term` inserted a placeholder `0`, and the
  new editor was not focused.
- A misspelled qualified name read the same as a genuinely open one.
- The working column's directories were plain trees in every shape, so they never lined up with
  committed columns.
- The inspector showed hashes where names were wanted.
- A second pass (same day) found that one-line truncation and bare hashes forced every question
  through the inspector. References now open in place, and the inspector is optional.

## Limits

- Linear causals only: no merge, no branches inside a working tree, no LCA.
- No mounting, grafting or `fork`. A `Child` always holds what was committed under it. A design for
  grafting is in `01-graft.md`.
- No recursion (a self-reference is a cycle), and no import/open.
- The working tree's dirty check compares drafts structurally, not hashes.
- The working column is a scratch commit (message `(working)`) in the store. It is never a
  head, and the views that scan the store skip it.
- `rooted` path histories are projected at text only (finding 3).
- The store graph is a simple barycentre layout of level × sort columns. It is wide, and edges
  can cross.
- `held by` in the inspector is a linear scan of the store.
- Highlighting is a token diff (LCS over identifier, number, punctuation and whitespace
  tokens of each level's printed form), not a tree diff. On every level but text, whitespace is
  ignored, since it comes from the printer. When several minimal diffs exist it can pick an
  unnatural one (commit 6's `main` at syntax tree marks the outer `(app` rather than `3 →
  (paren …)`). A diff over the trees themselves would fix that.

## Verification

- `dune build && dune runtest`: 26 alcotest cases in `test/test_p26.re`, grouped as structure,
  translation, scope and working.
- `scripts/build-web.sh`, then `public/index.html` driven in headless Chrome over CDP
  (2026-11-18). Paths driven:
  - seed timeline at value: `main` reads 12, =12, =12, 7, =7, 10;
  - editing `main` keeps focus and makes the working column show `8`;
  - Commit adds a column; the new commit doesn't cons `lib` (`=`);
  - descending into `lib`: nested shows lib's own 4 commits; rooted shows the 4 root commits
    where lib changed, with its explanation line;
  - the level picker shows `double` as `=` at named and as changed at text for commit 2;
  - creating a `nested` tree, adding a directory, a term in it and a root term, and
    committing;
  - an invalid name gives a note;
  - the store view: node and edge counts, hover lighting and fading, tree and history
    toggles;
  - the tree view on the new tree;
  - diff: commit 2 at text, named and value in both shapes; commit 3 at value, then at named
    after a level switch with the panel still open; the working column's diff after an edit
    (`factor 10 → 3`, `main2 30 → 9`).
  Checkout was exercised in tests, not in the browser.
