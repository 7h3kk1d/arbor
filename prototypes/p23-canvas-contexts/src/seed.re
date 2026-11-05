/* The demo workspace. Three canvases.
 *
 *   lib   no context. `inc` is open in `step`, so lib is flagged not closed.
 *   main  binds double, twice, inc to lib's cells and `step` to lib/one.
 *         Its cells are chosen to converge at every level in turn.
 *   alt   binds inc to the same lib cell but `step` to 100, so `inc 10`
 *         is the same text, cst, syntax tree, named and erased object as main's, and a
 *         different linked term and value. */

open Workspace;

let cell = (id, label, text) => {id, label, text};

let lib = {
  id: "lib",
  name: "lib",
  context: [],
  cells: [
    cell("double", "double", "\\x. x + x"),
    cell("twice", "twice", "\\f x. f (f x)"),
    cell("inc", "inc", "\\n. n + step"),
    cell("one", "one", "1"),
  ],
};

let main = {
  id: "main",
  name: "main",
  context: [
    ("double", Cell("lib", "double")),
    ("twice", Cell("lib", "twice")),
    ("inc", Cell("lib", "inc")),
    ("step", Cell("lib", "one")),
  ],
  cells: [
    cell("a", "", "twice double 3"),
    cell("b", "", "-- same syntax tree as the first: layout and comments\ntwice   double\n    3"),
    cell("c", "", "(twice) (double) (3)"),
    cell("d", "", "let d x = x + x in twice d 3"),
    cell("e", "", "twice (\\y. y + y) 3"),
    cell("f", "", "twice inc 3"),
    cell("g", "", "inc 10"),
    cell("h", "", "[1, 2, 3]"),
    cell("i", "", "1 :: 2 :: (3 :: [])"),
  ],
};

let alt = {
  id: "alt",
  name: "alt",
  context: [
    ("inc", Cell("lib", "inc")),
    ("step", Cell("alt", "hundred")),
  ],
  cells: [
    cell("hundred", "hundred", "100"),
    cell("g", "", "inc 10"),
    cell("x", "", "inc 10 + extra"),
  ],
};

let workspace: Workspace.t = [lib, main, alt];
