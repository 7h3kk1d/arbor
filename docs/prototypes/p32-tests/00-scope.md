# p32 — tests

**Question.** What is a test in a content-addressed substrate, and what does "it passed" mean?
Can tests be first-class — a language form, a level, a status, a view — so that everything
after p32 (recursive data, apps, agents, a swarm) has a red/green signal from the start?

p32 is p31 with tests added. It is the first of five prototypes planned for a swarm of agents
building a game engine, a UI framework and games on arbor (p32 tests → p33 recursive data → p34
apps → p35 agent checkouts → p36 swarm; the plan lives in Notion, "Arbor: swarm stress-test
plan"). The user asked for tests "as a first class concept with ui/system support for test
reports" early.

## The language: `expect`

```
expect lib/clamp 0 10 42 == 10          -- a check that compares, and reports both sides
expect 1 < 2                            -- a check on a Bool
[expect f 1 == 2, expect f 2 == 4]      -- a list of checks is one test
let ok = \x. expect clamp 0 10 x == x in [ok 3, ok 12]   -- checks made by a helper
```

- `expect e` has type `Test` when `e : Bool`. `expect a == b` is the same form (its body is
  an ordinary `==`, so p31's equality rules apply: marked at function types, type variables
  and abstract types), but the compiler keeps both sides, so a failure reports *actual* and
  *expected*.
- `Test` is a base type (written `Test` in annotations). A **test** is any closed term of
  type `Test` or `[Test]`, wherever it lives; `test/` is only a convention.
- A check's value is `Value.Check{code, site, ok, actual, expected, why}`: `code` is the code
  object of the term the `expect` is written in, `site` its number there, `ok` is
  `None` when it could not be decided (a side is indeterminate).
- Checks are numbered in source order on the syntax tree (whose preorder is the CST's), before
  desugaring, so a check's number finds its `expect` in the text even where desugaring
  reorders (a list case's arms).

## Results are a level

`text → … → typed → code → value → test`

- The **test level** (`Store.L_test`) maps each test to a result object
  (`Store.Result(Testres.t)`); other terms are dropped, directories stay, so the test tree has
  the shape of the code tree. It is computed from `typed` (it needs the marks as well as the
  value) and memoised per typed hash like every arrow.
- **Outcomes:** *pass* (every check held, at least one), *fail* (some check did not hold),
  *indeterminate* (none failed but some could not be decided, or the test's value itself is
  indeterminate), *broken* (the test has type errors, ran out of fuel, or made no checks).
  Broken wins over fail; a broken test keeps its checks so a report can show them.
- Because it is a level, a tree's test results come with everything levels already have:
  history (`causal_map` maps them commit by commit), diffs between commits, the timeline's
  rows, the history card's rows.

## Built on the level (`Testing`)

- **Quoting:** each check is printed from the CST of the term it is written in (its code hash
  names the term), so a report reads `expect lib/clamp 0 10 (0 - 3) == 1`, as written, and
  says `in helpers/same` when the check was made by a helper elsewhere.
- **Tested by:** for every term, the tests that reach it through refs — derived, nothing is
  declared. A test does not cover itself.
- **Roll-ups** per directory; the **release gate** is every test passing.
- **History:** a test's outcome at every commit, and *where it broke* (the oldest commit of the
  run of non-passing results that ends now).
- **Reuse:** a test's result was *reused* for a commit when its typed hash is the commit
  before's (so its result object is the same one, never computed again), *rerun* when it
  differs, *new* when the test did not exist.

## Interface

- **Command line (for agents):** `p32 test DIR [--json] [--fuel N] [PATH …]` prints each test,
  each check with ✓ / ✗ / ?, a failure's actual and expected, and a count; exit 0 when every
  test passes. `p32 status` adds a test's result and its "tested by" to each term, a count at
  the end, and exits 0 only when every term is complete *and* every test passes. Files are
  `*.p32`.
- **Workbench:** a **tests** view (a tab in each party's column): every test at the scope's
  cursor, grouped by directory with roll-ups, each with its outcome, checks held, rerun /
  reused / new against the commit before, and a dot per commit of its history (click to move
  the cursor). Picking a test shows its **report**: each check quoted, a failure's *got* beside
  *expected*, "broke at" (click to go there), and what it uses (click to open). A term's editor
  shows its own result and failing checks if it is a test, and the tests that use it; the
  explorer marks tests and rolls them up on directories; the scrubber marks each commit ✓ or
  ✗n. The tour's first step and a tests step are new.
- **Demo:** the app has tests with a history. `test/homePage` passes, breaks when the home page
  starts linking slugs ("home: link each post by slug"), is caught up ("tests: the home page
  includes the slug"), and breaks again with `test/slug` when base 2.0.0 changes `slugify`
  ("base 2.0.0: excerpts on the home page"). `test/views` is indeterminate (it reaches
  `lib/peek`'s mark), `test/site` is broken (a type error of its own), and kit ships
  `listTests`, which runs inside the app as the app wires it.

## Findings

1. **Reuse needs no bookkeeping.** "Did this test run again?" is "did its typed hash change?",
   and the answer is exact: an unrelated edit reuses every result, an edit to anything a test
   reaches reruns exactly the tests that reach it. In the demo's latest commit: 0 rerun, 3
   reused, 4 new. No test runner has to track dependencies; the hash already did.
2. **Coverage is derived, not declared.** Which tests use a term is reverse reachability over
   wired refs. Nothing ties a test to its subject by name or by directory.
3. **Results belong to the wired term.** One library test, the same linked object in two
   trees, passes in one and fails in the other because the trees wire its open name
   differently (`test/tests.re`, "results belong to the wired term"). A package's own tests run
   inside its consumer, as the consumer wires it. This is the p30 finding (only wired depends
   on position) seen from the test side: a test result is a statement about a *mounting*, not
   about a package.
4. **History of results comes for free, and "where it broke" with it.** The test level maps
   causals commit by commit like every level, so a test's history is a walk of its column, and
   the demo's two regressions are found at the commits that caused them: a refactor in the
   app, and a dependency upgrade.
5. **A test named like its subject refers to itself.** `test/mid` saying `mid` means
   `test/mid`: names look down from the term's own directory (p30), and the test's own name is
   there. It shows as a link cycle. Every test runner convention that mirrors source names in a
   `test/` directory hits this. (Found writing the coverage test.)
6. **Abstract values cannot be compared in a test.** `expect lib/peek == 4`, with `lib/peek :
   Counter.t`, is a type error in the test (p31 marks `==` at abstract types), so the test is
   broken, not indeterminate; a test has to go through the module (`Counter.get`). ML's
   equality types, met from the test side.
7. **Discovery by type has one blind spot.** A test that fails to parse or link has no type,
   so it drops out of the test tree; the gate still catches it, because it also requires every
   term to be complete.

## Limits

- No property tests (generators, seeded randomness): planned for p33, with recursive data and
  a Random library.
- A test cannot be run against another commit's code (filling its open names in that tree):
  the stretch goal, not done.
- Checks are quoted, not located: nothing underlines a failing check in the editor.
- Tests are lists of checks; no named groups or nesting (needs recursive data).
- The tests view recomputes each test's history on every redraw (memoised by the store, but
  walked each time); fine for the demo's fifteen commits.
- Stores are in memory; nothing persists between runs of the command line.
- Browser: driven in headless Chrome over CDP — the tests view lists and rolls up, picking a
  test shows its report (got / expected side by side, broke at, uses), a history dot moves the
  cursor (the report then shows that commit's result and the gate opens), the editor shows a
  test's result, the explorer and scrubber marks render. Not driven: "open ↗", clicking "uses"
  links, the tour's tests step.

## Build

From `prototypes/p32-tests`: `eval $(opam env --switch=. --set-switch) && dune build && dune
runtest` (91 alcotest/qcheck cases: p31's 82, two updated for the demo's new commit and use of
`option/withDefault`, plus 9 in `test/tests.re`); `scripts/build-web.sh`, then serve `public/`.
