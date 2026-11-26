# p37 — Open questions

Running list. Resolved entries are struck through in place with a date.

- **Will workers seal?** The docs now show sealing, parametric sigs and functors. Does a
  standard-library run use them unprompted, or only where the task says so? Does the
  red-black-tree disruption then stay inside its package?
- **Applicative by text.** `MakeMap IntOrd` in two packages is one term, so one type. That is
  usually what a user wants (a map from one package passes to the other). It is wrong when the
  functor's result holds a different invariant per use. Generative application would need a
  mint (p10/p11). Should a functor say which it is?
- ~~**Spelling and identity.** Which hash names a functor's result: that of the linked term
  (name-free), or one that sees how its argument was spelled?~~ Resolved 2026-11-25: the linked
  term's. `MakeMap IntOrd` in `core/`, `core/MakeMap core/IntOrd` in `app/` and a respaced copy
  are one type. Printing then picks one of the names (`app/IntMap2.map Int` for a value built
  with `core/IntMap`), which may confuse a reader.
- **Equality on abstract types.** `==` is refused at `map Int`: a module must export `equal`.
  Should a sig be able to say a type compares (an `eqtype`), so a sealed type of plain data
  keeps `==`?
- **Variance.** Abstract constructors are invariant. With no subtyping between data types this
  costs little now. Records with width subtyping would make it matter.
- ~~**Named sigs as types elsewhere.** An alias of a sig works as a functor parameter. Can it
  also stand in a struct's `:>` (`M :> Ord`)?~~ Resolved 2026-11-25: yes, and it seals `t`, so
  `MakeSet TextOrd` then takes only `TextOrd.t`, never a `Text`. An argument module keeps its
  type visible (`:> sig { type t = Text, … }`, or no seal). The workers' reference says so.
- ~~**A term and a directory under one name (phase 10, data loss).** Merging JSN02, which added
  `json/parse/number` (a directory `parse`), into a side where `json/parse` was a term reported
  a clean merge and dropped the directory. Rule 4 in `merge.re` keeps the term's sum with the
  directory side absent; that sum simplifies to the term, so there is no conflict, only a note.
  It should at least be a conflict. Options: a conflict object whose sides are the term and
  "a directory here", or git's approach of keeping the directory and moving the term aside
  under another name. Whichever is chosen must keep the merge symmetric and convergent.
  Deferred to after the run.~~ Resolved 2026-11-25 (with the user): a name may hold both, as in
  Unison. See decisions.md.
- ~~**A constructor pattern with too few fields is not marked.** `case t of { A n -> … }` against
  `A Int Int` binds the first field and ignores the rest (found writing the stale-member test).
  Too many fields is marked. Desugaring drops the count, so it would have to travel to the
  checker in the case arm, which changes the named-level hash of every case term. That is
  allowed: only text is stored.~~ Done 2026-11-26, without changing the stored form
  (decisions.md).
- ~~**Adding a field to a record type everywhere (phase 11).** `rewrite type` fixes annotations;
  record literals of the type still lack the field. `rewrite add-field TYPE FIELD DEFAULT`
  would add `FIELD = DEFAULT` to every literal whose type is TYPE (or its alias). It needs
  types, not text: which literals are of TYPE is for the checker to say.~~ Done 2026-11-25,
  matching by labels and checking after (decisions.md). Matching by inferred type is still
  open.
- **Version skew between grafts (phase 11).** Two releases of a sealed module are two types,
  so a map from `deps/convert/deps/csv`'s collections is not one from `deps/collections`.
  Should a mismatch name both graft paths and versions? Should a graft offer to unify a
  bundled copy with the direct dependency? (2026-11-25: the mismatch now says the two are
  copies of one module and to graft one release; unifying is still open.)
- ~~**Status output size (phases 10–11).** `status` prints every dependency's tests (up to
  500 KB). Should it lead with the result and the dependencies that are behind, with detail
  on request?~~ Done 2026-11-25 (`--deps`).
- ~~**Comments merge as tokens' layout.** Two proposals extending one doc comment conflict,
  as two edits to one line would in git. Merge comment lines, or leave it?~~ Done 2026-11-26.
- **Usage checks and bugs (phase 12).** Should `expect` ignore runs of whitespace (three
  checks broke on a table's new indentation)? Should a check be able to say it is known to
  fail ("BUG-12"), so mergers see only new failures? Should `board bug` refuse a package
  with no checkout, and warn when the package's release is behind?
- **What a person sees.** `p37 use` reads the view as a tree, with titles, but a person sees
  pixels: a title is a tooltip (the player now shows it as a placeholder too). Layout,
  emphasis and grouping are invisible to `use`, so QA cannot judge them. Screenshots for QA
  agents?
