# p27 — Open questions

- **Should the model's edits and the layout share one undo?** The workspace supports
  `history: 'host'`: it reports each layout change, and p27 could keep a single stack. p27 has
  no edit undo yet (its history is commits), so this stays open.
- **Should compare sync the cursor between its sides?** The terms know their side (index in
  the ancestors), and the cursor is in the model, so it is possible. What should it sync to: a
  commit index, or a name?
- **Should the explorer be mirrorable** into several places (e.g. a narrow one in each column)?
  Its state (folds, add boxes) is global, so two copies would act as one.
