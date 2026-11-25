# p34 — Open questions

Running list. Resolved entries are struck through in place with a date.

## The line between substrate and host

- **Should sessions be stored?** A session is an app hash plus a list of messages; its models
  are values and hash. Storing sessions as objects would make "the run where it broke" a
  reference anyone can open, and turn a bug report into a replayable term. Is that substrate or
  host?
- **Effects.** An app that saves, fetches or reads the time needs commands. Which ones keep
  determinism (a seeded clock, a recorded response), and where would their results live?
- **A versioned host.** The host recognises one hash per type. A new `Node` (one more attribute)
  is a new hash, so every app written against the old one stops being recognised. Recognise a
  set of hashes, or translate old views (p5's translations, now between declared types)?
- **Migration across model types.** A session restarts when the model's type changes. A
  migration (old model → new) could be a term the editor asks for, cached like any translation.

## Interface

- **Where do messages come from?** The session records messages, not which element sent them.
  For agents reading a trace, a message's source (a path in the view) may matter.
- **A view for agents.** `p34 run --views` prints text; a PNG (`shot`) is planned for p35/p36.
  Is the text form enough for an agent to judge a UI?
- **Debugging a running app.** Since models are values, the play view could show any earlier
  model and its view (time travel), diff two models, or open the app's term at the expression
  that produced a field.
