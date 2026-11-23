# p29 — Grafted dependencies, merge, rebase, change ids

**Status:** Built 2026-11-20. Substrate and tests only; no interface yet.
**Branch:** `p29-grafted-deps`, off `p26-causal-namespaces`.
**Source:** `prototypes/p29-grafted-deps/` (copied from p26's `src/` and `test/`).
**Motivation:** the Notion corpus's dependency-management scenarios:
- Pinned dependencies (#13): left-pad, propagating a fix (parseTimestamp), patching
  dependencies.
- The diamond (#12): three versions of Base, overriding one library's pin (escapeHtml).
- Partial checkouts (#7), track identity (#10) and partial upgrades (#16).

## Question

Can an app pull in libraries from a registry so that they sit in its own tree, in one history,
like a monorepo, while each library still pins its own dependencies and the app fetches only
what it uses? What do merge, a rebase equivalent and change ids have to be for that to work?

## What it is

p26's nested shape, in which every directory has its own causal, with these additions:

- **`Graft(#causal)`, a third, hashed entry kind.** A graft slot holds another party's causal
  and is translated, resolved and diffed exactly like `Child`. Checkout leaves it pinned (one row,
  not unfolded; the code is `Working.Sealed`), and a fetch can skip it. Editing inside an unfolded graft commits back as a `Graft` whose commit has
  the pinned version as its parent: a *patched* dependency.
- **Transitive dependencies are nested grafts**, as in npm. Each library's tree contains its own
  `deps/base`, and resolves its own pinned copy.
- **Names become absolute paths** (2026-11-20, replacing p26's "own namespace and below"). The
  pipeline is `text → cst → syntax tree → named → resolved → absolute → linked → value`.
  - *Resolved*: each free name is looked up from the term's directory upward to its package
    root, and rewritten to a path from that root (`/deps/base/slugify`). A package is the tree a
    graft holds, or the app itself. Lookup never leaves it, so packages are closed: a name found
    nowhere stays as written (open), and a path crossing an unfetched slot is unavailable.
  - *Absolute*: the same paths rooted at the app, by prefixing each package's paths with its
    graft path. Blog's `/deps/base/slugify` is `/deps/blog/deps/base/slugify`. One namespace for
    the whole monorepo, as a translation per graft site.
  - *Linked* is computed from resolved, once per package: prefixing doesn't change what a path
    binds to, so a package is linked once and shared wherever it is grafted.
  - Short names are what you type and read. The absolute level is what a name means.
  - The levels form a graph, not a line (`Translate.derived_from`): absolute and erased are
    branches, and nothing is built from absolute. The level picker shows the main line, then
    `┊ from resolved: ↳ absolute`.
- **A registry party** holds one ordinary tree: `packages/<pkg>`, a graft holding the
  package's line (its tip; developing it is a commit on that line), and
  `index/<pkg>/<version>`, tags that are graft slots onto commits on that line.
- **A store per party, and fetch by hash with limits.**
  - Limits are history depth and whether to enter grafts.
  - Only text-level objects travel, and each is verified against its hash.
  - What is missing is a known-hash stub.
- **Causals with several parents.** Merge is three-way, per directory, and convergent. The same
  core performs a cherry-pick, and rebase is that pick repeated.
- **Every edit is a commit**, as in jj. An edit snapshots straight away against the change's
  base, so it amends the change. History shows one commit per change.
- **Change ids are part of the commit** (`Commit(value, msg, change, parents)`). A rebased or
  squashed commit keeps its id, and a merge commit's id is derived from its parents' ids. The
  first version kept ids in a side table: see finding 12. The party's private operation log of
  `New`, `Rewrite` and `Drop` entries now records only how a change evolved, which also gives
  undo.
- **Working-tree operations the interface needs.**
  - `Change.rebase_onto` moves the tree's line, including the change in progress, onto another
    commit.
  - `Change.merge_into` closes the change and merges another head in; the merge is its own
    change and the next edit sits on it.
  - Opened grafts stay open across new changes, undo and rebase.
  - Diffs show a changed graft as `⇢ deps/comments/` (`Translate.Regrafted`) and do not descend
    into it.
  - `Registry.label` names a causal `comments@v2` or `comments@v1 + 1 patch`.
- **Conflict terms, in jj's form.** A merge never picks a side of a term.
  - A conflict is a stored object `adds − removes`: a three-way merge is `ours + theirs − base`,
    and a removed side is an absent term.
  - It simplifies by cancellation and is lifted level by level.

## Interface (2026-11-20)

p28's web layer (the `<cwm-workspace>` window manager and per-window contexts), adapted for p29.

- **The demo world** (`src/demo.re`). The UI opens on "inkwell", a blogging app, not the test
  fixture.
  - *Registry*: seven packages with commit-level histories, and releases tagged on some of those
    commits. base goes 1.0.0 → 1.1.0 (fixes) → 2.0.0.
  - *Grafts*: blog → markdown → base is three levels deep.
  - *App*: thirteen changes, including a merged search branch, a local patch to comments that
    1.2.0 makes redundant, and upgrades.
  - *Teammate*: cloned at the merge, with two changes and one in progress, one of which conflicts
    with the app on `config/postsPerPage`.
  - A test checks all of this.
  - With this history, a keystroke costs about 55–95 ms, against 16–41 ms on the fixture.
- **A guided tour** (`public/tour.js`, driver.js, as in the window-management demo) runs on the
  first visit. It has twelve stops: parties, levels, grafts, changes, the editor, the timeline,
  merge and rebase, conflicts, the teammate's clone, and the registry. Replay it with the **?** in
  the top bar or with ⌘K → “Take the tour”. Stops whose windows the layout lacks are skipped.
- **Parties are columns.** The starting layout is a scrolling strip with three columns: App,
  Teammate (each a dock: explorer on the left, terms and timeline as tabs) and Registry. A
  column's payload sets its tree, so everything inside it reads that party's store
  (`Model.st ()`, set when a window is localized). A term opened from a column opens in that
  column: the window manager's `open` gained a `within` option (a container to stay inside).
- **jj in the explorer.** It shows the change id, the snapshot count, a describe box (each
  keystroke a `describe`), **New change**, undo (↶) and abandon (✕). Every keystroke in an
  editor is a commit. With the generation-tagged memo (finding 11) a keystroke costs about
  12 ms, so there is no debounce.
- **Dependencies.**
  - A pinned graft row shows its version (`⇢ comments@v1 + 1 patch`) and a count of conflicts
    inside it.
  - ◳ edit unfolds it for changing (using it needs no step); *version…* moves it to any listed
    version, newer or older, replaying its local patches (`Change.set_version`). Any opened
    commit (a timeline cell, a registry version, a commit's parents, walked in place) can be
    *⧉ copied*; ⇣ on a dependency row pins it to that exact commit, released or not, with its
    patches replayed, and *add dependency…* offers it too (labels then read `comments#248ba5 + 1
    patch`); the
    note reports patches carried, dropped or in conflict.
  - The timeline names graft cells by version at any level.
  - The Registry column looks at the registry's tree and switches between two views (⇄): a
    packages view (packages, versions, what each pins, *unlist*) and the ordinary explorer, in
    which the tree can be read and edited like any other (removing `index/comments` unlists it).
    The registry tree is left out of the other trees' *merge from* and *rebase onto*.
  - The packages view lists packages, versions and what each pins, with *unlist*. A
    consumer adds a dependency from its own tree (the explorer's *add dependency…*, in any
    party): it grafts at `deps/<pkg>` and installs the version's code, without history, as
    `npm install <pkg>` does. The substrate's `graft` fetches nothing.
- **Between parties.** *Merge from…*, *rebase onto…* and *install* (fetch what this tree
  lacks from the other parties).
- **Conflicts.**
  - A structured view shows each side, the base (or "removed"), and a strip saying at which
    levels the conflict holds (✗), resolves (✓) or blocks (–). *Take this* resolves it.
  - Sides are labelled by where they came from (`Labels`), derived from the history and not
    stored: `comments@v3 (rebase destination)`, `app-2 “bigger comments” (rebased change)`,
    `base: what app-2 … was made on`; in a merge, each parent's change and the merge base.
  - *Edit as text* turns it into jj-style marker text. The raw buffer is kept while you type
    and parsed back into a stored conflict on every keystroke, so sides never reorder under
    the cursor. Deleting the markers resolves it.
  - Dependents fail with the reason passed through (`render fails: conflict: …`).
- **Squash.** ⊻ in the explorer folds the change in progress into the change below. ⊻ on a
  dependency folds its newest patch into the one below. A fold that leaves a commit changing
  nothing drops it (`Oplog.Drop`).

## Corpus scenario → test

| corpus page | test | result |
|---|---|---|
| Diamond: three versions | `(a) diamond` | App reaches Base v1 (via stats), v2 (via blog) and v3 (its own) at once: `viaStats` 3, `viaBlog` 30, `direct` 3 |
| Diamond: overriding one library's pin | `(b) override` | Re-grafting `deps/comments/deps/base` to v2 is a commit only App has. Comments is fixed (`cmt` 262) and search is untouched (71) |
| Pinned: transitive dependency withdrawn (left-pad) | `(c) unlisting` | Unlisting breaks only grafting by name; a fresh checkout still builds |
| Pinned: propagating a fix (parseTimestamp) | `(d) who reaches` | `paths_to` / `users` list every path still on the buggy version, before and after one library republishes |
| Pinned: patching dependencies; partial upgrades | `(e) upgrade` | The patch rebases onto comments v2 (263, same change id) and drops out against v3 |
| Track identity | `(e)`, `every edit` | Change ids survive snapshots, rebase and undo |
| Partial checkouts | `(g) shallow`, substrate fetch tests | A graft fetches nothing; opening one fetches one level |

## Findings

1. **Grafting is enough for "monorepo feel" over pinned dependencies.** `deps/` is an ordinary
   directory, so app terms say `deps/blog/postUrl`, and one change can touch app code and a
   dependency together. Three Base versions coexist and share structure:
   - blog's v2 `slugify` and the app's v3 `slugify` are one linked object;
   - liba's v1 `leftPad` and the app's v3 one differ as text (v3 adds a comment and changes
     layout) but are one linked term.

   Deduplication across versions comes free, and it happens at whichever level the copies
   agree.

2. **A patched dependency is just a commit on the dependency's own history.**
   - In the nested shape, editing inside an opened graft makes a commit whose parent is the
     pinned version, and the slot stays a `Graft`.
   - "Comments v1 with Base v2", which the corpus calls a combination nobody published, is that
     commit. `who_has` shows only the app holds it.
   - Upstreaming it means handing over that causal.

3. **Upgrading a patched dependency is a rebase, and change ids make the patch one thing
   across versions.**
   - Onto comments v2, the patch is replayed and keeps its change id.
   - Onto v3, which made the same re-graft upstream, it picks to nothing and is recorded as
     `Drop{into: v3}`; the slot is then exactly the registry's v3.
   - Two parties replaying the same patch get the same commit, because no change id is in the
     hash.

4. **A dependency merges like `git pull --rebase`, against what the registry published**
   (revised twice on 2026-11-23). Fast-forwarding alone let a teammate's upgrade (1.2 → 1.3)
   silently undo my downgrade (1.2 → 1.1), since 1.1 is an ancestor of 1.3. A first fix asked
   the registry's *current* tags which release each side sat on; unlisting then emptied that,
   and merges fell back to fast-forwarding (found by a side review). Now *upstream* is every
   commit the registry ever published for a package (its histories, which unlisting does not
   touch), and each side of a dependency slot sits on an upstream point with patches on top:
   - same point, or only theirs moved off the base's point → keep theirs, replay my patches;
   - only mine moved → keep mine, replay theirs;
   - both moved differently, a point is unknown, or one removed it → a version conflict (a
     conflict object whose sides are dependency commits, held in the slot; nothing below
     resolves until a side is taken).
   History alone would catch downgrade vs upgrade (one side behind the base, one ahead) but not
   upgrade vs patch: both are "ahead", and only upstream says which commits are a version and
   which are patches. Replaying "my commits since the common ancestor" would rewrite upstream's
   own commits when I am the one who upgraded. There is no merge commit inside a dependency any
   more: it is always a point upstream plus a line of patches.

15. **Moving a dependency backwards needs `rebase --onto`, and a pick must not fast-forward.**
    A patch's own history contains the version it was made on. Replaying "what the slot has
    since its common base with the target" works forward but, for a downgrade, the common base
    is the target itself, so upstream's own commits are replayed too. `Change.set_version`
    replays only the commits after the slot's upstream point (`Registry.upstream_point`). And a
    pick onto an older version used to fast-forward to the patch, because the older version is
    its ancestor, dragging the newer version back in; a pick now fast-forwards only onto the
    patch's own parent.

5. **Shallow stores create a dependency-confusion hazard, which p26's scoping rule would hide.**
   - A dependency's name that does not resolve stays `Free`, and p26 lets the enclosing scope
     fill it.
   - With stats fetched but not stats' own `deps/base`, the app would fill stats'
     `deps/base/wordCount` from *its own* v3. The value would be 4 instead of 3, with no error.
   - p29 makes a name whose path crosses a missing slot *unavailable*, so the term fails
     visibly. Open is one thing; not fetched is another, and they must stay apart.

6. **A memo has to depend on what the store holds, not only on the input hash.** A translation
   that looked for an absent object is not memoised. Otherwise the "unavailable" failure from
   before a fetch would stick after it. The store counts misses, and `Pipeline.run` skips the
   memo when the count moves.

7. **Unlisting can't break a dependent, and so it can't remove anything either.**
   - Every dependent pins a hash, and the hashes stay servable, so after base is unlisted a
     teammate's fresh checkout still builds from the registry's objects.
   - The corpus's "removal that must take effect" (a leaked secret, malware) therefore needs
     its own mechanism.
   - `registry_reaching` lists what a yank would have to reach: every listed package that still
     pins the version.

8. **A text conflict is kept, and the levels say how deep it goes.**
   - The merge commits a `Conflict(L_text, {adds, removes})`, jj's alternating sum, and never
     chooses a side.
   - Each arrow maps every term of the sum to the next level and simplifies there. The
     conflict resolves at the first level where the algebra does, and otherwise stays a
     `Conflict` at that level. Three examples:
     - two layout-only edits: a conflict at text and cst, and the base's syntax tree from then
       on;
     - one side reformatting and the other changing meaning: a conflict at cst that resolves at
       the syntax tree to the meaningful change, with its value;
     - two real edits: a conflict up to named, where linking fails. Only that term and its
       dependents fail;
     - a deletion against any edit, even a reformat: a conflict at every level. Whether a name
       exists is decided at text, so lifting may choose between versions that exist but never
       resolves to absence.
   - So whether a conflict matters is no longer a merge-time choice of level. It is an
     observable property of the conflict.

9. **Every edit as a commit removes the stutter within a change.**
   - Snapshots amend against the change's base, so each changed directory has one commit per
     change.
   - A comment-only edit within a change that also changed lib adds no second lib commit.
   - p26's stutter finding still holds across *separate* changes: a change that only adds a
     comment still conses lib's causal.

10. **jj's conflict algebra carries over unchanged, and does work arbor needs.**
    - A side that is itself a conflict contributes its own adds and removes.
    - Picking the conflicted commit `C + (B − A)` from C onto D gives `D + (B − A)`, with no
      trace of C; a test checks exactly jj's documented example.
    - Without this, every rebase of an unresolved conflict would nest it deeper.
    - Delete vs modify needs no marker: the removed side is an absent term.
    - The first p29 conflict, a base plus flat sides, lost the inner base when a conflict was
      merged again. That is the information simplification needs.

11. **A memo for a shallow store needs a generation, not a ban.** Never memoising a
    translation that saw a missing object (finding 6) made every render of a shallow app
    recompute its whole history, about 250 ms per keystroke. Results that saw an absence are
    now memoised with the store's generation. The generation moves only when one of the hashes
    that was looked up and missing arrives. That brought a keystroke to about 12 ms.

12. **A fact about an event can't be keyed by content when content converges.**
    - The first p29 kept change ids in a side table (commit hash → change), and conflict labels
      would have gone in another (conflict hash → "upstream" / "yours").
    - With convergent content, one hash is routinely produced by several events: two parties'
      identical rebases, a patch that drops into upstream, a merge recreating an earlier
      conflict. A table keyed by the hash then describes all of them, and it is unclear which
      the entry was written for.
    - Putting the change id in the commit makes membership a fact of the object, and it travels
      with fetches, so a teammate sees which change a rebased patch belongs to.
    - Almost nothing converges less: a rebased commit keeps its id, so the same replay still
      gives the same commit; a merge's id is derived from its parents', so merges still
      converge; drop-if-empty compares contents, not hashes. What is lost is deduplicating two
      *independent* changes with identical content and message, which are two events anyway.
    - This takes arbor's side (p10/p11's mint inside the hash) of the fork the jj read recorded
      (`docs/systems/jj/04-arbor-mapping.md` §"Where the mint lives"). jj itself keeps the change
      id in a side table but puts its conflict labels in the commit.
    - It also closed a gap: commits made by a rebase are recognised as the change's own by their
      id, so editing a rebased change inside an opened graft amends instead of stacking.

13. **Absolute paths split per graft site, and linking merges them again.** Blog grafted at two
    sites has one resolved form, two absolute forms (only for terms that refer to something; a
    closed term has no paths) and one linked form. Up to named, a directory translates on its
    own; from resolved up, a directory of your own code means what its position gives it (`util/foo`
    finds the root's `deps/`), while a grafted package is one object at every level but absolute.
    p26's fill-by-user is subsumed for your own code: what p26 left open for a user to fill
    (`lib/scale`'s `factor`) is now found upward.

14. **Linking commutes with absolutizing, checked by a property.** Linking per package never
    reads the absolute level, which is sound only if prefixing a package's paths can't change
    what they bind to. `Translate.link_absolute` is an independent second linker that knows
    nothing of packages or prefixes, only the app's one absolute namespace. A qcheck property
    (300 random worlds: two packages, one sometimes grafted twice; names that resolve downward,
    upward, into grafts and nowhere; cycles allowed) checks that it agrees with `at(linked)` on
    every term, with failures required to fail on both sides. Dropping the graft prefix in
    `absolutize` makes the property fail, so it is not vacuous.

## Limits

- Compare and diff windows read one party's store; comparing trees of two parties needs
  their objects fetched first (*install*, *merge from*).
- Resolving a conflict inside a rebased dependency is a commit on top of the rebased patch
  (`comments@v3 + 2 patches`) until it is squashed (⊻); squashing a patch that the resolution
  undid drops it, leaving exactly `comments@v3`.
- Rebase follows first parents only; a merge commit in the replayed line isn't supported.
- `merge_base` is the first common ancestor found breadth-first from one side, which isn't
  well defined for criss-cross histories.
- On a shallow store, ancestry can be `Unknown`. A would-be fast-forward then becomes a merge
  commit; nothing fetches deeper on demand.
- Delete/modify of a directory keeps the modified directory and only notes it (terms use an
  absent side). Renames show up as delete plus add.
- `paths_to` is text-level and `users` is linked-level. They disagree on reformatted copies, on
  purpose.
- Resolving a conflict means editing the term's text. That works, since it is an ordinary
  `set_text`, but there is no resolution gesture or test.
- The oplog is private and not fetched. A teammate sees rebased commits but not their change
  ids.
- A re-derived draft amends a directory against the base's slot when the directory's commit
  sits directly on it. For grafts it relies on the oplog alone, because a newer upstream version
  also sits on the older one. Patch commits made inside a rebase are not logged per path, so
  editing a rebased patch inside an opened graft stacks a commit rather than amending.
- Version labels come from the registry's index at text level only. Unlisted packages lose
  their labels.
- Resolution is lexical upward lookup only. Unison's suffix matching (`slugify` alone, with
  direct dependencies beating transitive ones) is not built.
- A directory's history at resolved and linked is read against the root commit that holds it:
  its own subtree from the historical commit, everything else from that root's snapshot.
- Renaming a directory changes the absolute paths of everything that uses it; the text that
  refers to it is not rewritten.
- The registry is one party. There are no mirrors, and versions aren't semantic.
