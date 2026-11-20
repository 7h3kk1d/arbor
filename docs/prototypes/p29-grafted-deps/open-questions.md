# p29 — Open questions

Running list. Resolved entries are struck through in place with a date.

## Dependencies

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
- **Should the oplog be shared?** A teammate who fetches a rebased patch sees the commit but
  not that it replaced the old one. jj's operation log is a hashed, mergeable object. Would
  arbor's be per party, per working tree, or part of the namespace object (jj's View)?

## Facts about events, keyed by content

- **A side table keyed by a hash describes every event that produced that hash.** Labels for a
  conflict's sides ("upstream comments@v3", "your patch") are facts about one merge. Keyed by
  the conflict's hash, they would also describe any later merge that produced the same conflict,
  which content addressing makes routine. jj avoids this by storing labels *in the commit*
  (`conflict_labels`, a `jj:conflict-labels` header since 2025-10), an object that already
  identifies an event (it carries the change id). p29's commits are convergent, so that home is
  closed.
  - Leaning: derive labels instead of storing them. A conflict term found at the same path in
    one of the commit's parents is that parent's side, and the oplog names a replayed commit's
    change. Derived from the history being viewed, a label cannot go stale or describe someone
    else's event.
- **Change ids have the same flaw.** The oplog maps commit hash → change. With convergence one
  hash can belong to several changes: a patch that drops into upstream points at a hash that is
  also just "comments v3". `change_of` returns the latest entry, which is harmless so far but
  ambiguous in principle. Is the answer to key change membership by (operation, commit) and read
  it relative to a history, as for labels?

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
