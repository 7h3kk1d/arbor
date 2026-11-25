# p32 — Open questions

Running list. Resolved entries are struck through in place with a date.

## What a test is

- **Should `Test` be a library type?** With p33's recursive variants, `Test` could be declared
  (`Pass | Fail(msg) | Group(name, [Test])`) and `expect` could be sugar for building one. Then
  only `expect`'s actual/expected capture needs the compiler. Would the test level still know
  what a test is (by its type's hash)?
- **Naming tests beside their subjects.** A test at `test/mid` that says `mid` refers to itself
  (finding 5). Options: a test file mirrors its subject's name with a suffix (convention); the
  editor warns when a term's only free use of its own name is itself; or names could exclude the
  term's own entry. The last changes p30's rule; is a self-reference ever wanted outside
  `let rec`?
- **Tests that fail to build.** Discovery by type loses them (finding 7). Should terms under a
  `test/` directory, or terms that *contain* `expect`, count as tests even when they do not
  type?

## Results

- **Results belong to the wired term — what does a package's "passing" mean?** kit's
  `listTests` passes in kit and could fail in an app that wires kit's open names differently.
  Is a release's result the result in its own tree (as published), in every consumer, or both?
  For the swarm, a maintainer's gate and a consumer's gate are different questions.
- **Running a test against another commit.** Fill a test's open names in another commit's tree
  (p23's `instantiate`) to ask "would today's test have passed then?". The bisect question,
  which history alone does not answer when the test itself is new.
- **Fuel.** Results are keyed by the fuel limit; a test that runs out is broken. Should a test
  declare its budget, and should "out of fuel" be its own outcome?
- **Flakiness is impossible; is slowness visible?** Results are deterministic and cached, so the
  only costs are first runs. Record the steps a test took, to find slow tests?

## Interface

- **Locating a failing check.** Reports quote the check; the editor does not underline it. Needs
  spans from the CST (the same gap as p31's marks).
- **The test level in the level picker.** It is the first level not defined for every term. Views
  that list terms at a level show only tests there; is that clear, or should non-tests show as
  "not a test"?
