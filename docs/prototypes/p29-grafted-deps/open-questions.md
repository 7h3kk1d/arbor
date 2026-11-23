# p29 — Open questions

Running list. Resolved entries are struck through in place with a date.

## Dependencies

- **Patch order breaks convergence for dependencies.** Patch vs patch replays mine on top of
  theirs (`pull --rebase`), so the two merge orders differ in the dependency's commits, not its
  content. Is a fixed order (by hash) better than "whose tree it is"? Do the two orders meeting
  later always converge, or only when every patch picks cleanly?
- **Both upgraded, to different newer versions** (1.3 vs 1.4) is a version conflict.
  `pull --rebase` would take the newer. Is a version a decision (conflict) or a fact (newest)?
- **Fetching updates without upgrading.** ~~Upgrading only onto `latest`~~ (2026-11-23: any
  listed version, either way, via *version…*). Still open: a "fetch updates" that shows what
  each newer version changed before choosing, and replaying patches onto a teammate's patched
  fork of the same package (not a registry release, so it has no release to replay from).
- **A patch dropped on the way up stays dropped on the way down.** 1.1.0 + pin patch → 1.2.0
  (dropped, upstream has it) → 1.0.0 gives plain 1.0.0: the patch is no longer one of yours.
  It is in history under its change id. Should moving back offer to restore it?
- **Removed on one side, changed on the other, for a plain directory** is still kept with a
  note; only dependency slots make it a conflict. A directory slot cannot hold a conflict
  object yet.
- **Removal that must take effect.** Unlisting can't break dependents, and so can't stop a
  leaked secret or malware from being used (finding 7). Is the answer an advisory (a signed
  "do not use #h" that tools surface), a yank that refuses to *serve* #h, or a forced
  re-graft? `registry_reaching` shows what such a mechanism would have to reach.
- **Propagating a fix through many paths** (parseTimestamp). `paths_to` and `users` find every
  path still on the old version, but each fix is still a separate re-graft per path. Should
  there be a bulk gesture, "override every graft reaching #h with #h'", that writes one patch
  commit per affected dependency (each untested, as the corpus says)?
- **Deduplication of dependencies.** Like npm's dedupe: should an app be able to unify blog's
  base v2 and its own base v3 into one graft? It changes what blog runs against, so it is an
  override (b) applied on purpose.
- **Peer dependencies and the singleton case** ("Diamond: duplicated singleton state").
  Nested grafts give every library its own copy. An open name filled by the consumer gives one
  copy but no pin. Which, and when?
- **Should the oplog be shared?** A teammate who fetches a rebased patch now sees its change
  (the id is in the commit) but not which earlier commit it replaced. jj's operation log is a hashed, mergeable object. Would
  arbor's be per party, per working tree, or part of the namespace object (jj's View)?

## Facts about events, keyed by content

- **A side table keyed by a hash describes every event that produced that hash.** Labels for a
  conflict's sides ("upstream comments@v3", "your patch") are facts about one merge. Keyed by
  the conflict's hash, they would also describe any later merge that produced the same conflict,
  which content addressing makes routine. jj avoids this by storing labels *in the commit*
  (`conflict_labels`, a `jj:conflict-labels` header since 2025-10), an object that already
  identifies an event (it carries the change id). p29's commits are convergent, so that home is
  closed.
  - *Done 2026-11-20: labels are derived (`Labels`, decisions.md).* Original leaning: derive labels instead of storing them. A conflict term found at the same path in
    one of the commit's parents is that parent's side, and the oplog names a replayed commit's
    change. Derived from the history being viewed, a label cannot go stale or describe someone
    else's event.
- ~~**Change ids have the same flaw.**~~ *Resolved 2026-11-20: change ids are in the commit
  (decisions.md, finding 12).* With ids in commits, derived labels can name a side by the
  change and message of the commit it came from.
- **Evolution is still a side table.** Which commit replaced which (`Rewrite`) is keyed by
  commit hash in the private oplog. Because commits now carry change ids, a hash identifies one
  version of one change, so the ambiguity above does not arise. The log is still not shared:
  should a party's evolution travel, as jj's operation log does between its own workspaces?

## Names

- **Suffix matching.** Unison resolves `slugify` alone if exactly one name ends with it, with
  direct dependencies beating transitive ones (`lib.x` over `lib.y.lib.x`). Worth adding above
  lexical lookup, now that the absolute level shows what each name became?
- **Renames.** A rename changes every absolute path below it. Should a rename rewrite the
  referring text (each short name re-derived from its absolute path), or show the breakage?
  Unison renames for free because it stores only hashes; this design deliberately keeps the
  names.
- **Package parameters.** Packages are closed: their free names are breakage. The
  plugin-registry singleton case wants a package to declare names its consumer fills at the
  graft (peer dependencies, p23's open dependencies). Declared where, and filled how?

## Merge

- **Convergent vs ordered merges.** Chosen: convergent (decisions.md), which loses "which side
  was mine". Also tracked in Notion.
- **Comparing beyond named.** A conflict that disappears only at linked (two sides that link to
  the same thing under different names) is still a conflict at named, where linking stops.
  Should linking proceed when every side links to the same object?
- **Resolving a conflict.** Today it is an ordinary text edit, recorded as a version of the
  change, which is jj's answer too. In an editor, should a conflict be shown as marker text that
  is parsed back into a conflict on snapshot, as jj does in the working copy?
- **Conflicts between names vs between definitions.** jj keeps these apart (file conflicts vs
  bookmark conflicts). p29 has only term conflicts; two sides binding one name to different
  grafts merge as directories, not as a name conflict.
- **Merge base on criss-cross and shallow histories** (Limits). Is "fetch deeper on Unknown" the
  right default, or should merging on a shallow store refuse?

## Every edit is a commit

- **Granularity.** In the interface, is every keystroke a snapshot, or are snapshots debounced?
  Either way, every snapshot is a stored commit. Should old snapshots be collectable (jj keeps
  them only in the op log)?
- **Separate changes still stutter** (finding 9). A comment-only change conses lib's causal.
  Is a change that is empty at named worth flagging when it is closed?
