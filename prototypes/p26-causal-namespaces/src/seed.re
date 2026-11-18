/* The demo: one scripted history, committed into a rooted and a nested
 * working tree, plus a plain tree holding its last state. Every term object
 * is shared between the three; only the namespaces and causals differ.
 *
 *   1  lib/{double, twice, inc, step = 1}; main = lib/twice lib/double 3
 *   2  layout and a comment in lib/double     text changes; named does not
 *   3  lib/step = 2                           lib/inc's value changes; main's does not
 *   4  main = lib/twice lib/inc 3                main now depends on lib/step
 *   5  lib/scale (open in factor); factor, main2 at the root
 *                                              lib/scale is open in lib; main2 fills it: 30
 *   6  a root-only edit                       in nested, lib's causal does not move */

open Working;

let lib1 = [
  ("double", Text("\\x. x + x")),
  ("twice", Text("\\f x. f (f x)")),
  ("inc", Text("\\n. n + step")),
  ("step", Text("1")),
];

let set = (d, n, i) =>
  List.mem_assoc(n, d)
    ? List.map(((k, j)) => k == n ? (k, i) : (k, j), d) : d @ [(n, i)];

let s1 = [("main", Text("lib/twice lib/double 3")), ("lib", Dir(lib1))];

let lib2 =
  set(lib1, "double", Text("-- doubles its argument\n\\x.   x + x"));
let s2 = set(s1, "lib", Dir(lib2));

let lib3 = set(lib2, "step", Text("2"));
let s3 = set(s2, "lib", Dir(lib3));

let s4 = set(s3, "main", Text("lib/twice lib/inc 3"));

let lib5 = set(lib3, "scale", Text("\\n. n * factor"));
let s5 =
  set(s4, "lib", Dir(lib5))
  |> (d => set(d, "factor", Text("10")))
  |> (d => set(d, "main2", Text("lib/scale 3")));

let s6 = set(s5, "main", Text("lib/twice lib/inc (lib/double 3)"));

let script = [
  (s1, "lib and main"),
  (s2, "reformat double"),
  (s3, "step = 2"),
  (s4, "main uses inc"),
  (s5, "open scale, filled at the root"),
  (s6, "root-only edit"),
];

let play = (st, wt: Working.t): Working.t =>
  List.fold_left(
    (wt, (d, msg)) => Working.commit(st, {...wt, draft: d}, msg),
    wt,
    script,
  );

let workspace = (st: Store.t): list(Working.t) => {
  let rooted = play(st, Working.create(st, ~id="git", ~name="git-like", Rooted));
  let nested =
    play(st, Working.create(st, ~id="unison", ~name="unison-like", Nested));
  let plain =
    Working.commit(
      st,
      {...Working.create(st, ~id="plain", ~name="snapshot", Plain), draft: s6},
      "",
    );
  [nested, rooted, plain];
};
