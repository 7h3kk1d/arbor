/* p31: the typed language — marked checking, System F, modules, the
 * compiler and VM. */

open P37_substrate;

let split = p => String.split_on_char('/', p);

let tree = (items: Working.draft) => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  (st, Working.commit(st, {...w, draft: items}, "").head);
};

let at = (st, root, level, path) =>
  switch (Translate.term_at(st, Translate.at(st, level, root), split(path))) {
  | Some(h) => h
  | None => Alcotest.failf("no term %s", path)
  };

/* (type, marks) of a term */
let typed = (st, root, path) =>
  switch (Store.get(st, at(st, root, Store.L_typed, path))) {
  | Some(Store.Typed(m, ty)) => (Ty.show(ty), List.map(Linked.show_mark, Linked.marks(m)))
  | Some(o) => ("<" ++ Store.show_obj(o) ++ ">", [])
  | None => ("<missing>", [])
  };

let value = (st, root, path) =>
  switch (Store.get(st, at(st, root, Store.L_value, path))) {
  | Some(Store.Value(v)) => Value.show(v)
  | Some(o) => "<" ++ Store.show_obj(o) ++ ">"
  | None => "<missing>"
  };

let one = src => tree([("main", Working.Text(src))]);

let ty_of = src => {
  let (st, r) = one(src);
  typed(st, r, "main");
};
let run = src => {
  let (st, r) = one(src);
  value(st, r, "main");
};

let check_str = (msg, a, b) => Alcotest.(check(string))(msg, a, b);
let check_strs = (msg, a, b) => Alcotest.(check(list(string)))(msg, a, b);
let check_int = (msg, a, b) => Alcotest.(check(int))(msg, a, b);
let check_bool = (msg, a, b) => Alcotest.(check(bool))(msg, a, b);

let well_typed = (msg, src, ty, v) => {
  let (t, marks) = ty_of(src);
  check_strs(msg ++ ": no marks", [], marks);
  check_str(msg ++ ": type", ty, t);
  check_str(msg ++ ": value", v, run(src));
};

let marked = (msg, src, prefix) => {
  let (_, marks) = ty_of(src);
  check_bool(
    msg ++ ": marked " ++ prefix ++ " in [" ++ String.concat("; ", marks) ++ "]",
    true,
    List.exists(m => String.starts_with(~prefix, m), marks),
  );
};

let test_core = () => {
  well_typed("nat", "1 + 2 * 3", "Int", "7");
  well_typed("annotated lambda", "(\\n: Int. n + 1) 41", "Int", "42");
  well_typed("an unannotated parameter is inferred", "\\n. n + 1", "Int -> Int", "<fn>");
  well_typed("if", "if 1 < 2 then \"yes\" else \"no\"", "Text", "\"yes\"");
  well_typed("text", "\"ab\" ++ \"cd\"", "Text", "\"abcd\"");
  well_typed("let", "let x = 5 in let f (y: Int) = x * y in f 3", "Int", "15");
  well_typed("list", "[1, 2, 3]", "[Int]", "[1, 2, 3]");
  well_typed("record", "{b = true, a = 1}", "{a: Int, b: Bool}", "{a = 1, b = true}");
  well_typed("projection", "{a = 1, b = 2}.b", "Int", "2");
  well_typed(
    "let rec over a list",
    "let rec sum : [Int] -> Int = \\xs. case xs of { [] -> 0 | x :: rest -> x + sum rest } in sum [1, 2, 3, 4]",
    "Int",
    "10",
  );
  well_typed(
    "variants and case",
    "let f : <Some: Int | None: {}> -> Int = \\o. case o of { `Some n -> n | `None u -> 0 } in f (`Some 7) + f (`None {})",
    "Int",
    "7",
  );
  well_typed("holes are typed ?", "(? : Int) + 1", "Int", "?(?)");
};

let test_marks = () => {
  marked("adding a bool", "1 + true", "expected Int, found Bool");
  marked("applying a nat", "3 4", "applied a Int");
  marked("if branches differ", "if true then 1 else \"x\"", "branches disagree");
  marked("no such field", "{a = 1}.b", "no field or component b");
  marked("missing case arm", "(\\o: <A: Int | B: Int>. case o of { `A n -> n }) (`A 1)", "case misses `B");
  /* p33: a type name nothing declares is an open name (it may be wired to a
     declared type from above), not a mark */
  check_strs("an unknown type name is open", ["Foo"], {
    let (st, r) = one("\\x: Foo. x");
    Store.free_closure(st, at(st, r, Store.L_wired, "main"));
  });
  /* marks are local: the rest still runs */
  let src = "let bad = \\u: {}. 1 + true in {ok = 2 + 3, bad = bad}.ok";
  let (_, marks) = ty_of(src);
  check_bool("a mark", true, marks != []);
  check_str("the unmarked part still runs", "5", run(src));
  check_str("the marked part is indeterminate when reached", "?(expected Int, found Bool)",
    run("1 + true"));
};

let test_system_f = () => {
  well_typed("identity", "(/\\a. \\x: a. x) @Int 3", "Int", "3");
  well_typed("forall type", "/\\a. \\x: a. x", "forall a. a -> a", "<fn>");
  marked("wrong instantiation", "(/\\a. \\x: a. x) @Bool 3", "expected Bool, found Int");
  marked("type-applying a nat", "3 @Int", "type-applied a Int");
  well_typed(
    "polymorphic map",
    "let rec map : forall a. forall b. (a -> b) -> [a] -> [b] = /\\a. /\\b. \\f xs. case xs of { [] -> [] | x :: rest -> f x :: map @a @b f rest } in map @Int @Bool (\\n. n < 2) [1, 2, 3]",
    "[Bool]",
    "[true, false, false]",
  );
  /* α-equivalent foralls hash alike */
  let (st, r) = tree([("a", Working.Text("/\\a. \\x: a. x")), ("b", Working.Text("/\\b. \\y: b. y"))]);
  check_str("α-equivalent terms share a linked hash", at(st, r, Store.L_linked, "a"), at(st, r, Store.L_linked, "b"));
};

let counter = "struct { type t = Int, empty = 0, incr = \\c: t. c + 1, get = \\c: t. c } :> sig { type t, empty: t, incr: t -> t, get: t -> Int }";

let test_modules = () => {
  well_typed(
    "a struct's sig is manifest",
    "struct { type t = Int, x = 1 }",
    "sig { type t = Int, x: Int }",
    "{x = 1}",
  );
  let (t, marks) = ty_of(counter);
  check_strs("sealed: no marks", [], marks);
  check_str("sealed sig", "sig { empty: t, get: t -> Int, incr: t -> t, type t }", t);
  /* through a ref, the abstract type is the path @h.t */
  let (st, r) =
    tree([
      ("Counter", Working.Text(counter)),
      ("use", Working.Text("Counter.get (Counter.incr (Counter.incr Counter.empty))")),
      ("leak", Working.Text("Counter.incr 3")),
      ("ann", Working.Text("\\c: Counter.t. Counter.get c")),
    ]);
  check_strs("use: no marks", [], snd(typed(st, r, "use")));
  check_str("use: Int", "Int", fst(typed(st, r, "use")));
  check_str("use runs", "2", value(st, r, "use"));
  check_bool("leak: the representation is hidden", true,
    List.exists(m => String.starts_with(~prefix="expected @", m), snd(typed(st, r, "leak"))));
  check_strs("annotated with Counter.t: no marks", [], snd(typed(st, r, "ann")));
  /* sig component order does not change a type's hash */
  let (st2, r2) =
    tree([
      ("x", Working.Text("\\m: sig { type t, a: t, b: t -> Int }. 1")),
      ("y", Working.Text("\\m: sig { b: t -> Int, type t, a: t }. 1")),
    ]);
  check_str("sig order", at(st2, r2, Store.L_linked, "x"), at(st2, r2, Store.L_linked, "y"));
  /* local open: types may not escape */
  well_typed("open, used inside", "open " ++ counter ++ " as C in C.get (C.incr C.empty)", "Int", "1");
  marked("open, escaping", "open " ++ counter ++ " as C in C.empty", "abstract type t would escape");
  /* sealing errors */
  marked("missing component", "struct { x = 1 } :> sig { x: Int, y: Int }", "does not match the sig: no component y");
  marked("wrong manifest", "struct { type t = Int } :> sig { type t = Bool }", "does not match the sig: type t = Int, not Bool");
  /* width: a sealed module drops a component statically but runs */
  well_typed("width subtyping", "(struct { x = 1, y = 2 } :> sig { x: Int }).x", "Int", "1");
};

/* from using p31 (2026-11-24): arms building different tags, a sealed struct
   checked against its sig, and the message for an unnamed module's type */
let test_usability = () => {
  well_typed(
    "arms with different tags join into one variant",
    "\\s: [Int]. case s of { [] -> `None {} | x :: rest -> `Some x }",
    "[Int] -> <None: {} | Some: Int>",
    "<fn>",
  );
  marked("shared tags must still agree", "if true then `A 1 else `A \"one\"", "branches disagree");
  well_typed(
    "a sealed struct's members are checked against the sig",
    "open struct { type t = [Int], e = [], top = \\s: t. case s of { [] -> `None {} | x :: r -> `Some x } }"
    ++ " :> sig { type t, e: t, top: t -> <Some: Int | None: {}> } as S in "
    ++ "case S.top S.e of { `Some x -> x | `None u -> 7 }",
    "Int",
    "7",
  );
  marked(
    "projecting an abstract component of an unnamed module",
    "(struct { type t = Int, z = 0 } :> sig { type t, z: t }).z",
    "z's type uses abstract type t of a module with no name",
  );
};

/* type-hole inference (Zhao et al. POPL 2024 §4): constraints on the
   unknowns the checker leaves are solved after marking, and filled in */
let test_inference = () => {
  well_typed("a let-bound function", "let double = \\n. n * 2 in double 4", "Int", "8");
  well_typed("let rec without an annotation", "let rec f = \\n. if n == 0 then 1 else n * f (n - 1) in f 5", "Int", "120");
  well_typed("through a list case", "let rec sum = \\xs. case xs of { [] -> 0 | x :: r -> x + sum r } in sum [1, 2, 3]", "Int", "6");
  well_typed("type arguments are inferred", "let id = /\\a. \\x: a. x in id 3", "Int", "3");
  well_typed(
    "a polymorphic function's arguments, lambdas included",
    "let map = /\\a b. \\(f: a -> b) (xs: [a]). let rec go : [a] -> [b] = \\ys. case ys of { [] -> [] | y :: r -> f y :: go r } in go xs in map (\\n. n < 2) [1, 2, 3]",
    "[Bool]",
    "[true, false, false]",
  );
  well_typed("explicit type application still works", "(/\\a. \\x: a. x) @Int 3", "Int", "3");
  /* generalization (let-polymorphism, and at a term's top) */
  well_typed("unconstrained is generalized", "\\x. 5", "forall a. a -> Int", "<fn>");
  well_typed("compose", "\\f g x. f (g x)", "forall a. forall b. forall c. (a -> b) -> (c -> a) -> c -> b", "<fn>");
  well_typed("let-polymorphism", "let id = \\x. x in {n = id 3, b = id true}", "{b: Bool, n: Int}", "{b = true, n = 3}");
  well_typed(
    "a generalized let rec, used at two types",
    "let rec len = \\xs. case xs of { [] -> 0 | x :: r -> 1 + len r } in len [true] + len [1, 2]",
    "Int",
    "3",
  );
  well_typed("inside a written forall", "/\\a. \\y: a. let k = \\x. y in {p = k 1, q = k true}", "forall a. a -> {p: a, q: a}", "<fn>");
  /* used in a way no constraint describes: stays ?, never a type variable */
  well_typed("projected from: not generalized", "\\r. r.a + 1", "? -> Int", "<fn>");
  well_typed("cased on: not generalized", "\\o. case o of { `Some x -> x | `None u -> 0 }", "? -> Int", "<fn>");
  well_typed("a variable in scope is not generalized", "\\y. let k = \\x. y + x in k 1", "Int -> Int", "<fn>");
  /* conflicting uses: the parameter is marked, no use is blamed, and it
     stays gradual (the function still runs) */
  marked("conflicting uses mark the parameter", "\\x. if x then x + 1 else 0", "cannot infer this parameter's type: it is used as Bool and as Int");
  let (_, marks) = ty_of("\\x. if x then x + 1 else 0");
  check_int("only that mark", 1, List.length(marks));
  check_str("and it runs where it can", "3", run("(\\x. x + 1) 2 + (\\y. if y then y + 1 else 0) false * 0 + 0"));
  marked("a conflicting type argument", "let pair = /\\a. \\(x: a) (y: a). x in pair 1 true", "cannot infer a type argument");
  /* erasing gives the input back */
  let (st, r) = one("let double = \\n. n * 2 in double 4");
  let lh = at(st, r, Store.L_wired, "main");
  switch (Store.get(st, lh), Store.get(st, at(st, r, Store.L_typed, "main"))) {
  | (Some(Store.Linked(l)), Some(Store.Typed(m, _))) =>
    check_bool("filled annotations erase", true, Linked.unmark(m) == l);
    check_bool("and were filled", true, m != l);
  | _ => Alcotest.fail("no typed level")
  };
};

/* (==) is structural at any type without functions (p31, after using it) */
let test_equality = () => {
  well_typed("text", "\\s. if s == \"a\" then 1 else 2", "Text -> Int", "<fn>");
  well_typed("text, applied", "(\\s. if s == \"a\" then 1 else 2) \"a\"", "Int", "1");
  well_typed("records and lists", "{a = [1, 2], b = true} == {b = true, a = [1, 2]}", "Bool", "true");
  well_typed("variants", "`Some 3 == `Some 4", "Bool", "false");
  /* sides that disagree: the inferred type argument is marked, neither side blamed */
  marked("sides must agree", "1 == \"one\"", "cannot infer the type (==) compares: it is used as Int and as Text");
  /* not polymorphically: a type variable or an abstract type might be a function */
  marked("not at a type variable", "/\\a. \\(x: a) (y: a). x == y", "(==) on a type variable");
  marked("not at an abstract type", "open struct { type t = Int, z = 0 } :> sig { type t, z: t } as C in C.z == C.z", "(==) on abstract type");
  well_typed("an unconstrained comparison is not generalized", "\\x y. x == y", "? -> ? -> Bool", "<fn>");
  well_typed(
    "a list function takes the comparison instead",
    "let rec contains = \\eq x xs. case xs of { [] -> false | y :: r -> if eq x y then true else contains eq x r } in contains (\\a b. a == b) 2 [1, 2, 3]",
    "Bool",
    "true",
  );
  marked("not functions", "(\\n: Int. n) == (\\n: Int. n)", "(==) compares values without functions");
};

/* complete = no own gaps, and none in anything used (Health) */
let test_health = () => {
  let (st, r) =
    tree([
      ("good", Working.Text("1 + 2")),
      ("hole", Working.Text("\\x: Int. if x < 1 then ? else x")),
      ("usesHole", Working.Text("hole 3")),
      ("usesUses", Working.Text("usesHole + 1")),
      ("vague", Working.Text("\\r. r.a + 1")),
      ("usesGood", Working.Text("good * 2")),
    ]);
  let h = p => Health.of_wired(st, at(st, r, Store.L_wired, p));
  let name = d => List.find(p => at(st, r, Store.L_wired, p) == d, ["good", "hole", "usesHole", "usesUses", "vague", "usesGood"]);
  check_bool("good is complete", true, Health.complete(h("good")));
  check_bool("and so is what uses only it", true, Health.complete(h("usesGood")));
  check_int("a hole is an own gap", 1, List.length(h("hole").own.holes));
  check_bool("a user of it has no own gaps", false, Health.has_gaps(h("usesHole").own));
  check_strs("but relies on it", ["hole"], List.map(name, h("usesHole").via));
  check_strs("through others, the source is named", ["hole"], List.map(name, h("usesUses").via));
  check_str("and its value is still fine", "4", value(st, r, "usesUses"));
  check_int("an unknown type is an own gap", 2, List.length(h("vague").own.unknowns));
  /* a binder inference could not fill is reported once, as the mark */
  let (st2, r2) = one("\\x. if x then x + 1 else 0");
  let h2 = Health.of_wired(st2, at(st2, r2, Store.L_wired, "main"));
  check_int("one mark", 1, List.length(h2.own.marks));
  check_bool("not also as an unknown binder", true,
    !List.exists(u => String.ends_with(~suffix="no known type", u), h2.own.unknowns));
};

/* ---- renaming and wiring (Refactor) ------------------------------------ */

let wired_commit = (d: Working.draft) => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let root = Working.commit(st, {...w, draft: d}, "").head;
  let d =
    List.fold_left(
      (d, (dir, child, name, target)) => Working.wire(d, ~dir, ~child, ~name, ~target),
      d,
      Change.autowire_plan(st, root),
    );
  (st, d, Working.commit(st, {...w, draft: d}, "").head);
};

let callers: Working.draft = [
  ("lib", Working.dir([("clamp", Working.Text("\\n: Int. n + 1")), ("use", Working.Text("clamp 1"))])),
  ("pages", Working.dir([("home", Working.Text("lib/clamp 2"))])),
  ("main", Working.Text("lib/clamp 3")),
];

let text_at = (d, p) =>
  switch (Working.item_at(d, split(p))) {
  | Some(Working.Text(s)) => s
  | _ => "<none>"
  };

let values = (st, root) => List.map(value(st, root), ["lib/use", "pages/home", "main"]);

let test_rename_moves_wires = () => {
  let (_, d, _) = wired_commit(callers);
  let (d', notes) = Refactor.rename(~mode=Refactor.Wire, d, ["lib", "clamp"], "bound");
  let (st, _, root) = wired_commit(d');
  check_strs("callers still run", ["2", "3", "4"], values(st, root));
  check_str("a caller below keeps its text", "clamp 1", text_at(d', "lib/use"));
  check_str("a wired caller keeps its text", "lib/clamp 2", text_at(d', "pages/home"));
  check_str("a root term has no container: its text is rewritten", "lib/bound 3", text_at(d', "main"));
  check_bool("notes say what happened: " ++ String.concat("; ", notes), true, List.length(notes) == 3);
  check_bool("including the wires that moved", true,
    List.exists(n => String.starts_with(~prefix="1 wire now aimed at lib/bound", n), notes));
};

let test_rename_rewrites_text = () => {
  let (_, d, _) = wired_commit(callers);
  let (d', _) = Refactor.rename(~mode=Refactor.Rewrite, d, ["lib", "clamp"], "bound");
  let (st, d'', root) = wired_commit(d');
  check_strs("callers still run", ["2", "3", "4"], values(st, root));
  check_str("sibling rewritten", "bound 1", text_at(d', "lib/use"));
  check_str("wired caller rewritten", "lib/bound 2", text_at(d', "pages/home"));
  check_bool("the old wire is gone", true,
    List.assoc_opt("lib/clamp", Option.value(List.assoc_opt("pages", Working.wires_in(d'')), ~default=[])) == None);
  /* after a wire-mode rename the wires are not identities; rewriting still
     makes every caller's text say the new name */
  let (d1, _) = Refactor.rename(~mode=Refactor.Wire, d, ["lib", "clamp"], "bound");
  let (d2, _) = Refactor.rename(~mode=Refactor.Rewrite, d1, ["lib", "bound"], "limit");
  let (st2, _, root2) = wired_commit(d2);
  check_strs("callers still run", ["2", "3", "4"], values(st2, root2));
  check_strs("every caller says limit", ["limit 1", "lib/limit 2", "lib/limit 3"],
    List.map(text_at(d2), ["lib/use", "pages/home", "main"]));
  check_str("a binder named like the old name is not captured",
    "\\clamp. clamp",
    Option.value(Refactor.rename_in_text("\\clamp. clamp", ~from="clamp", ~to_="bound"), ~default="\\clamp. clamp"));
};

/* after wire-mode renames, callers' text names paths that are not there;
   normalizing makes every alias say what it means */
let test_normalize = () => {
  let (_, d, _) = wired_commit(callers);
  let (d1, _) = Refactor.rename(~mode=Refactor.Wire, d, ["lib", "clamp"], "bound");
  let (d2, _) = Refactor.rename(~mode=Refactor.Wire, d1, ["lib"], "util");
  check_int("aliases", 2, List.length(Refactor.aliases(d2)));
  let (d3, notes) = Refactor.normalize(d2);
  check_int("one note per alias: " ++ String.concat("; ", notes), 2, List.length(notes));
  check_int("none left", 0, List.length(Refactor.aliases(d3)));
  check_str("sibling", "bound 1", text_at(d3, "util/use"));
  check_str("wired caller", "util/bound 2", text_at(d3, "pages/home"));
  let (st, _, root) = wired_commit(d3);
  check_strs("everything still runs", ["2", "3", "4"], List.map(value(st, root), ["util/use", "pages/home", "main"]));
};

let test_wire_by_hand = () => {
  let (_, d, _) = wired_commit(callers);
  /* a plain rename: callers are left open */
  let d' = Working.rename_at(d, ["lib", "clamp"], "bound");
  let (st, _, root) = wired_commit(d');
  check_bool("left open", true, Option.is_some(Store.undetermined(st, at(st, root, Store.L_value, "pages/home"))));
  switch (Refactor.wire_name(d', ["pages", "home"], "lib/clamp", "lib/bound")) {
  | Ok(d'') =>
    let (st, _, root) = wired_commit(d'');
    check_str("wired by hand", "3", value(st, root, "pages/home"));
  | Error(e) => Alcotest.fail(e)
  };
  check_bool("a root term cannot be wired", true, Result.is_error(Refactor.wire_name(d', ["main"], "lib/clamp", "lib/bound")));
  check_bool("nor to something missing", true, Result.is_error(Refactor.wire_name(d', ["pages", "home"], "lib/clamp", "lib/nope")));
};

/* Report: a term's status as data (for agents) */
let test_report = () => {
  let d: Working.draft = [
    ("lib", Working.dir([("C", Working.Text("struct { type t = Int, z = 0 } :> sig { type t, z: t }")), ("hole", Working.Text("\\x: Int. if x < 1 then ? else x"))])),
    ("app", Working.dir([
      ("good", Working.Text("1 + 2")),
      ("bad", Working.Text("(\\n: Int. n + 1) \"five\"")),
      ("typo", Working.Text("lib/hol 3")),
      ("uses", Working.Text("lib/hole 3")),
      ("abs", Working.Text("\\c: lib/C.t. c")),
    ])),
  ];
  let (st, d, root) = wired_commit(d);
  let r = p => Report.term(st, d, root, split(p));
  check_str("complete", "complete", Report.status_name(r("app/good").status));
  let bad = r("app/bad");
  check_str("marked", "marked", Report.status_name(bad.status));
  check_strs("located", ["expected Int, found Text @ \"five\""],
    List.map((m: Report.mark) => m.message ++ " @ " ++ m.at, bad.marks));
  check_strs("open, with a suggestion", ["lib/hol (did you mean lib/hole?)"], r("app/typo").open_names);
  check_str("relies", "relies", Report.status_name(r("app/uses").status));
  check_strs("on", ["lib/hole"], r("app/uses").relies_on);
  check_str("partial", "partial", Report.status_name(r("lib/hole").status));
  check_str("types name modules by path", "lib/C.t -> lib/C.t", Option.value(r("app/abs").ty, ~default=""));
  check_bool("json", true, String.starts_with(~prefix="{\"path\": \"app/bad\", \"status\": \"marked\"", Report.to_json(bad)));
};

/* integers; tail calls; a let-bound module is opened */
let test_runtime = () => {
  well_typed("subtraction is integer", "2 - 5", "Int", "-3");
  well_typed("a million tail calls", "let rec count = \\n acc. if n == 0 then acc else count (n - 1) (acc + 1) in count 1000000 0", "Int", "1000000");
  well_typed(
    "a let-bound sealed module, used through its operations",
    "let C = struct { type t = Int, z = 0, s = \\c: t. c + 1, get = \\c: t. c } :> sig { type t, z: t, s: t -> t, get: t -> Int } in C.get (C.s C.z)",
    "Int",
    "1",
  );
  marked("its abstract type may not escape", "let C = struct { type t = Int, z = 0 } :> sig { type t, z: t } in C.z", "abstract type t would escape");
};

let test_holes_from_the_substrate = () => {
  /* a name bound to a term that does not parse: a hole at the use site */
  let (st, r) = tree([("bad", Working.Text("1 +")), ("ok", Working.Text("bad + 1")), ("fine", Working.Text("2"))]);
  check_str("ok has a type", "Int", fst(typed(st, r, "ok")));
  check_bool("ok is indeterminate", true, String.starts_with(~prefix="?(./bad fails: 1:4", value(st, r, "ok")));
  check_str("fine runs", "2", value(st, r, "fine"));
  /* an open name nobody wired is marked unbound */
  let (st, r) = tree([("main", Working.Text("nope + 1"))]);
  check_strs("unbound", ["nope is not bound (an open name nobody wired)"], snd(typed(st, r, "main")));
};

let test_code = () => {
  /* code is per term and content-addressed: two terms that compile the same
     share their code object */
  let (st, r) =
    tree([
      ("a", Working.Text("\\x: Int. x + 1")),
      ("b", Working.Text("\\y. y + 1")),
      ("main", Working.Text("a 1 + b 2")),
    ]);
  check_str("a and b share code", at(st, r, Store.L_code, "a"), at(st, r, Store.L_code, "b"));
  check_str("main runs", "5", value(st, r, "main"));
  /* closures capture */
  well_typed("closure capture", "let k = 10 in let add = \\x: Int. \\y: Int. x + y + k in add 1 2", "Int", "13");
  well_typed("prim section", "(\\f: Int -> Int -> Int. f 2 3) (*)", "Int", "6");
};

/* ---- conflicts and clashes are typed holes -------------------------------- */

let merged = (base, side_a, side_b) => {
  let st = Store.create();
  let w0 = Working.commit(st, {...Working.create(st, ~id="t", ~name="t"), draft: base}, "base");
  let a = Working.commit(st, {...w0, draft: side_a(w0.draft)}, "a").head;
  let b = Working.commit(st, {...w0, draft: side_b(w0.draft)}, "b").head;
  (st, Merge.merge(st, a, b).result);
};

let test_conflict_hole = () => {
  let base = [
    ("x", Working.Text("1")),
    ("use", Working.Text("x + 1")),
    ("guarded", Working.Text("if true then 5 else x + 1")),
  ];
  /* both sides keep x a Nat: the hole has their type, no mark */
  let (st, r) =
    merged(base, d => Working.set_text(d, ["x"], "2"), d => Working.set_text(d, ["x"], "3"));
  check_strs("agreeing sides: no marks", [], snd(typed(st, r, "x")));
  check_str("agreeing sides: the hole is a Int", "Int", fst(typed(st, r, "x")));
  check_strs("its user: no marks", [], snd(typed(st, r, "use")));
  check_str("its user is indeterminate", "?(conflict: 2 sides differ)", value(st, r, "use"));
  check_str("code that does not reach it runs", "5", value(st, r, "guarded"));
  /* the sides disagree on the type: the hole is marked, its users are not */
  let (st, r) =
    merged(base, d => Working.set_text(d, ["x"], "2"), d => Working.set_text(d, ["x"], "\"two\""));
  check_strs("disagreeing sides", ["conflict sides disagree: Int vs Text"], snd(typed(st, r, "x")));
  check_strs("its user: no marks (the hole is ?)", [], snd(typed(st, r, "use")));
  check_str("still runs around it", "5", value(st, r, "guarded"));
};

/* p37, after phase 10: one side adds the term `parse`, the other the
   directory `parse/` (`parse/number`). A name holds both; the merge keeps
   both. In phase 10 the directory was dropped with a note. */
let test_term_and_dir = () => {
  let base = [("one", Working.Text("1"))];
  let (st, r) =
    merged(
      base,
      d => Working.set_text(d, ["parse"], "\\s: Text. #length s"),
      d => Working.set_text(d, ["parse", "number"], "\\s: Text. 42"),
    );
  check_str("the term survives", "Text -> Int", fst(typed(st, r, "parse")));
  check_str("the directory survives", "Text -> Int", fst(typed(st, r, "parse/number")));
  let (st, r) =
    tree([
      ("parse", Working.Text("\\s: Text. #length s")),
      ("parse", Working.dir([("number", Working.Text("\\s: Text. 42"))])),
      ("use", Working.Text("parse \"ab\" + parse/number \"x\"")),
    ]);
  check_strs("both resolve from beside them", [], snd(typed(st, r, "use")));
  check_str("…and run", "44", value(st, r, "use"));
};

/* p37, after phase 10: ours changes a constructor's field type (and its own
   member); theirs adds a member written for the old shape (COL01's remove
   against the red-black tree). The text merges,
   but the result does not check where neither side's did: a conflict. */
let test_stale_member = () => {
  let base = [
    ("T", Working.Text("type T = A Int")),
    ("M", Working.Text("struct { get = \\t: T. case t of { A n -> n } }")),
  ];
  let st = Store.create();
  let w0 = Working.commit(st, {...Working.create(st, ~id="t", ~name="t"), draft: base}, "base");
  let a =
    Working.commit(
      st,
      {
        ...w0,
        draft:
          Working.set_text(
            Working.set_text(w0.draft, ["T"], "type T = A Text"),
            ["M"],
            "struct { get = \\t: T. case t of { A s -> #length s } }",
          ),
      },
      "a",
    ).
      head;
  let b =
    Working.commit(
      st,
      {...w0, draft: Working.set_text(w0.draft, ["M"], "struct { get = \\t: T. case t of { A n -> n }, twice = \\t: T. case t of { A n -> n + n } }")},
      "b",
    ).
      head;
  let rep = Merge.merge(st, a, b);
  check_strs("a conflict, not a clean merge", ["M"], rep.conflicts);
  check_bool("…and said why", true, List.exists(n => String.starts_with(~prefix="M: the two sides merge as text", n), rep.notes));
  /* a text merge that checks is still clean */
  let b2 =
    Working.commit(
      st,
      {...w0, draft: Working.set_text(w0.draft, ["M"], "struct { get = \\t: T. case t of { A n -> n }, one = 1 }")},
      "b2",
    ).
      head;
  check_strs("a member that does not use what changed merges", [], Merge.merge(st, a, b2).conflicts);
};

/* p37, after phase 11: what the messages say about abstract types */
let test_abstract_messages = () => {
  let m = "struct { type map v = [v], empty = /\\v. ([] : [v]) } :> sig { type map v, empty: forall v. map v }";
  let (st, r) =
    tree([
      ("A", Working.Text(m)),
      ("B", Working.Text("struct { type map v = [v], empty = /\\v. ([] : [v]), one = 1 } :> sig { type map v, empty: forall v. map v }")),
      ("skew", Working.Text("(A.empty : B.map Int)")),
      ("eq", Working.Text("let x = {m = (A.empty : A.map Int), n = 1} in x == x")),
    ]);
  let contains = (s, sub) => {
    let (n, k) = (String.length(s), String.length(sub));
    let rec go = i => i + k <= n && (String.sub(s, i, k) == sub || go(i + 1));
    go(0);
  };
  let has = (sub, ms) => List.exists(x => contains(x, sub), ms);
  check_bool("two modules' map: said to be two copies", true, has("two copies of one module", snd(typed(st, r, "skew"))));
  check_bool("(==) on a record holding a map: names it", true, has("holds abstract type", snd(typed(st, r, "eq"))));
  /* a constructor pattern naming fewer fields than it has */
  let (st, r) =
    tree([
      ("T", Working.Text("type T = A Int Int | B")),
      ("few", Working.Text("\\t: T. case t of { A n -> n | B -> 0 }")),
      ("all", Working.Text("\\t: T. case t of { A n _ -> n | B -> 0 }")),
    ]);
  check_bool("too few fields: marked", true, has("A has 2 field(s), the pattern names 1", snd(typed(st, r, "few"))));
  check_strs("each named (`_` for one): fine", [], snd(typed(st, r, "all")));
};

/* ---- hash paths --------------------------------------------------------------- */

let test_hash_paths = () => {
  /* two names for one module hash share its abstract type */
  let (st, r) =
    tree([
      ("A", Working.Text(counter)),
      ("B", Working.Text(counter)),
      ("mix", Working.Text("B.get (A.incr B.empty)")),
    ]);
  check_strs("same hash, same t", [], snd(typed(st, r, "mix")));
  check_str("and it runs", "1", value(st, r, "mix"));
  /* different modules with the same sig do not */
  let other = "struct { type t = Int, empty = 5, incr = \\c: t. c, get = \\c: t. c } :> sig { type t, empty: t, incr: t -> t, get: t -> Int }";
  let (st, r) =
    tree([
      ("A", Working.Text(counter)),
      ("B", Working.Text(other)),
      ("mix", Working.Text("B.get (A.incr B.empty)")),
    ]);
  check_bool("different hash, different t", true, snd(typed(st, r, "mix")) != []);
  /* one open module, wired two ways: two hashes, two types */
  let lib = [("Box", Working.Text("struct { type t = Int, make = \\n: Int. n + base, get = \\b: t. b } :> sig { type t, make: Int -> t, get: t -> Int }"))];
  let app = [
    ("base", Working.Text("1")),
    ("one", Working.dir(lib)),
    ("two", Working.dir(lib)),
    ("same", Working.Text("one/Box.get (one/Box.make 3)")),
    ("crossed", Working.Text("two/Box.get (one/Box.make 3)")),
  ];
  let w = Working.wire(app, ~dir=[], ~child="one", ~name="base", ~target="base");
  let w = Working.wire(w, ~dir=[], ~child="two", ~name="base", ~target="ten");
  let w = [("ten", Working.Text("10")), ...w];
  let (st, r) = tree(w);
  check_strs("one module, one wiring: fine", [], snd(typed(st, r, "same")));
  check_str("value", "4", value(st, r, "same"));
  check_bool("two wirings, two abstract types", true, snd(typed(st, r, "crossed")) != []);
};

/* ---- properties ------------------------------------------------------------ */

let ops = [|Prim.Add, Prim.Sub, Prim.Mul, Prim.Eq, Prim.Lt, Prim.Concat|];

/* any closed linked term, typed or not */
let gen_any: QCheck.Gen.t(Linked.t) = {
  open QCheck.Gen;
  let base_ty = oneof_list([Ty.Nat, Ty.Bool, Ty.Text, Ty.Unknown]);
  let ty =
    oneof([
      base_ty,
      map2((a, b) => Ty.Arrow(a, b), base_ty, base_ty),
      map(a => Ty.List(a), base_ty),
      map2((a, b) => Ty.Record([("a", a), ("b", b)]), base_ty, base_ty),
      map2((a, b) => Ty.Variant([("A", a), ("B", b)]), base_ty, base_ty),
      return(Ty.Sig([("t", Ty.Opaque(0)), ("x", Ty.Val(Ty.Var(0)))])),
      return(Ty.Forall(Ty.Arrow(Ty.Var(0), Ty.Var(0)))),
    ]);
  let rec go = (n, d) => {
    let leaf =
      oneof(
        [
          map(k => Linked.Nat(k), nat_small),
          map(b => Linked.Bool(b), bool),
          return(Linked.Text("s")),
          return(Linked.Nil),
          return(Linked.Hole(Linked.HEmpty)),
          return(Linked.Free("x")),
          map(i => Linked.Prim(ops[i]), int_bound(Array.length(ops) - 1)),
        ]
        @ (n > 0 ? [map(i => Linked.Bound(i), int_bound(n - 1))] : []),
      );
    if (d <= 0) {
      leaf;
    } else {
      let g = go(n, d - 1);
      let g1 = go(n + 1, d - 1);
      oneof_weighted([
        (3, leaf),
        (2, map2((a, b) => Linked.Lam(a, b), option(ty), g1)),
        (3, map2((f, a) => Linked.App(f, a), g, g)),
        (1, map3((c, a, b) => Linked.If(c, a, b), g, g, g)),
        (1, map2((e, b) => Linked.Let(e, b), g, g1)),
        (1, map3((a, e, b) => Linked.LetRec(a, e, b), ty, g1, g1)),
        (1, map2((e, a) => Linked.Asc(e, a), g, ty)),
        (1, map2((a, b) => Linked.Record([("a", a), ("b", b)]), g, g)),
        (1, map2((e, l) => Linked.Proj(e, l), g, oneof_list(["a", "b", "x"]))),
        (1, map2((l, e) => Linked.Inj(l, e), oneof_list(["A", "B"]), g)),
        (1, map3((s, a, b) => Linked.Case(s, [("A", a), ("B", b)]), g, g1, g1)),
        (1, map3((s, a, b) => Linked.ListCase(s, a, b), g, g, go(n + 2, d - 1))),
        (1, map2((a, b) => Linked.Cons(a, b), g, g)),
        (1, map(b => Linked.TLam(b), g)),
        (1, map2((e, a) => Linked.TApp(e, a), g, ty)),
        (1, map3((a, x, y) => Linked.Struct([Linked.MType("t", a), Linked.MVal("x", x), Linked.MVal("y", y)]), base_ty, g, g1)),
        (1, map2((e, a) => Linked.Seal(e, a), g, ty)),
        (1, map2((e, b) => Linked.Open(e, b), g, g1)),
        (1, map2((a, b) => Linked.Hole(Linked.HConflict([Some(a), Some(b)])), g, g)),
      ]);
    };
  };
  sized_size(int_range(2, 6), d => go(0, d));
};

/* a well-typed closed term of the given type (a small fixed type universe) */
let t_rec = Ty.Record([("a", Ty.Nat), ("b", Ty.Bool)]);
let t_var = Ty.Variant([("A", Ty.Nat), ("B", Ty.Bool)]);
let t_fn = Ty.Arrow(Ty.Nat, Ty.Nat);

let gen_typed: QCheck.Gen.t(Linked.t) = {
  open QCheck.Gen;
  let rec go = (env: list(Ty.t), want: Ty.t, d: int): QCheck.Gen.t(Linked.t) => {
    let vars =
      List.concat(List.mapi((i, a) => a == want ? [return(Linked.Bound(i))] : [], env));
    let g = (a, env) => go(env, a, d - 1);
    let bin = (o, a, b) => Linked.App(Linked.App(Linked.Prim(o), a), b);
    let leaves =
      switch (want) {
      | Ty.Nat => [map(k => Linked.Nat(k), nat_small)]
      | Ty.Bool => [map(b => Linked.Bool(b), bool)]
      | Ty.List(_) => [return(Linked.Nil)]
      | _ => []
      };
    let nodes =
      d <= 0 && vars @ leaves != []
        ? []
        : (
          switch (want) {
          | Ty.Nat => [
              map2(bin(Prim.Add), g(Ty.Nat, env), g(Ty.Nat, env)),
              map2(bin(Prim.Mul), g(Ty.Nat, env), g(Ty.Nat, env)),
              map3((c, a, b) => Linked.If(c, a, b), g(Ty.Bool, env), g(Ty.Nat, env), g(Ty.Nat, env)),
              map(r => Linked.Proj(r, "a"), g(t_rec, env)),
              map2((f, a) => Linked.App(f, a), g(t_fn, env), g(Ty.Nat, env)),
              map2((e, b) => Linked.Let(e, b), g(Ty.Bool, env), g(Ty.Nat, [Ty.Bool, ...env])),
              map3(
                (s, a, b) => Linked.Case(s, [("A", a), ("B", b)]),
                g(t_var, env),
                g(Ty.Nat, [Ty.Nat, ...env]),
                g(Ty.Nat, [Ty.Bool, ...env]),
              ),
              map3(
                (s, n, c) => Linked.ListCase(s, n, c),
                g(Ty.List(Ty.Nat), env),
                g(Ty.Nat, env),
                g(Ty.Nat, [Ty.List(Ty.Nat), Ty.Nat, ...env]),
              ),
            ]
          | Ty.Bool => [
              map2(bin(Prim.Lt), g(Ty.Nat, env), g(Ty.Nat, env)),
              map2(bin(Prim.Eq), g(Ty.Nat, env), g(Ty.Nat, env)),
              map(r => Linked.Proj(r, "b"), g(t_rec, env)),
            ]
          | Ty.List(a) => [map2((x, xs) => Linked.Cons(x, xs), g(a, env), g(want, env))]
          | Ty.Record(_) => [
              map2((a, b) => Linked.Record([("b", b), ("a", a)]), g(Ty.Nat, env), g(Ty.Bool, env)),
            ]
          | Ty.Variant(_) => [
              map(n => Linked.Asc(Linked.Inj("A", n), t_var), g(Ty.Nat, env)),
              map(b => Linked.Asc(Linked.Inj("B", b), t_var), g(Ty.Bool, env)),
            ]
          | Ty.Arrow(Ty.Nat, Ty.Nat) => [
              map(b => Linked.Lam(Some(Ty.Nat), b), g(Ty.Nat, [Ty.Nat, ...env])),
              map(a => Linked.App(Linked.Prim(Prim.Add), a), g(Ty.Nat, env)),
              /* the polymorphic identity, instantiated */
              return(Linked.TApp(Linked.TLam(Linked.Lam(Some(Ty.Var(0)), Linked.Bound(0))), Ty.Nat))
              |> map(id => Linked.App(Linked.TApp(Linked.TLam(Linked.Lam(Some(Ty.Var(0)), Linked.Bound(0))), t_fn), Linked.Lam(Some(Ty.Nat), Linked.App(id, Linked.Bound(0))))),
              /* through a sealed module */
              map(
                b =>
                  Linked.Proj(
                    Linked.Seal(
                      Linked.Struct([Linked.MType("t", Ty.Nat), Linked.MVal("f", Linked.Lam(Some(Ty.Nat), b))]),
                      Ty.Sig([("f", Ty.Val(Ty.Arrow(Ty.Nat, Ty.Nat))), ("t", Ty.Opaque(0))]),
                    ),
                    "f",
                  ),
                g(Ty.Nat, [Ty.Nat, ...env]),
              ),
            ]
          | _ => []
          }
        );
    oneof(vars @ leaves @ nodes);
  };
  sized_size(int_range(1, 4), d => go([], Ty.Nat, d));
};

let no_refs: Check.env = {type_of: _ => Ty.Unknown, decl_of: _ => None, alias_of: _ => None};

/* compile and run a closed term outside the store */
let vm_run = (t: Linked.t): option(Value.t) => {
  let c = Code.compile(~global=_ => "", t);
  let cx: Vm.ctx = {
    code_of: h => h == "self" ? Some(c) : None,
    global: _ => Value.Indet("no globals"),
    fuel: ref(5_000),
    cache: Vm.new_cache(),
  };
  switch (Vm.run(cx, "self", c)) {
  | v => Some(v)
  | exception Vm.Out_of_fuel => None
  | exception Stack_overflow => None
  };
};

let interp_run = (t: Linked.t): option(Value.t) =>
  switch (Interp.run(~term_of=_ => None, ~fuel=5_000, t)) {
  | Ok(v) => Some(v)
  | Error(_) => None
  };

let rec blur = (v: Value.t): Value.t =>
  switch (v) {
  | Value.Indet(_) => Value.Indet("")
  | Value.List(vs) => Value.List(List.map(blur, vs))
  | Value.Record(fs) => Value.Record(List.map(((l, v)) => (l, blur(v)), fs))
  | Value.Inj(l, v) => Value.Inj(l, blur(v))
  | Value.Closure(_) => Value.Closure({code: "", fn: 0, env: [||], self: false})
  | v => v
  };

let arb_any = QCheck.make(~print=Linked.show, gen_any);
let arb_typed = QCheck.make(~print=Linked.show, gen_typed);

let prop_total = t => {
  switch (Check.term(no_refs, t)) {
  | (m, _) =>
    Linked.unmark(m) == t
    || QCheck.Test.fail_reportf("ORIG %s\nERASED %s\nTYPED %s", Linked.show(t), Linked.show(Linked.unmark(m)), Linked.show(m))
  | exception e => QCheck.Test.fail_reportf("raised %s", Printexc.to_string(e))
  };
};

let prop_vm_agrees = t => {
  let (m, _) = Check.term(no_refs, t);
  switch (vm_run(m), interp_run(m)) {
  | (Some(a), Some(b)) => blur(a) == blur(b)
  | _ => true /* one ran out of fuel */
  };
};

let prop_well_typed = t => {
  let (m, ty) = Check.term(no_refs, t);
  if (Linked.marks(m) != []) {
    QCheck.Test.fail_reportf("marks: %s", String.concat("; ", List.map(Linked.show_mark, Linked.marks(m))));
  };
  if (ty != Ty.Nat) {
    QCheck.Test.fail_reportf("type %s", Ty.show(ty));
  };
  switch (vm_run(m), interp_run(m)) {
  | (Some(Value.Nat(a)), Some(Value.Nat(b))) => a == b || QCheck.Test.fail_reportf("vm %d, interp %d", a, b)
  | (Some(a), Some(b)) => QCheck.Test.fail_reportf("vm %s, interp %s", Value.show(a), Value.show(b))
  | _ => true
  };
};

/* inference: a well-typed program with every lambda annotation (and every
   let rec annotation) deleted still checks with no marks but inference's
   own, and computes the same value */
let rec unannotate = (t: Linked.t): Linked.t =>
  switch (t) {
  | Lam(_, b) => Lam(None, unannotate(b))
  | LetRec(_, e, b) => LetRec(Ty.Unknown, unannotate(e), unannotate(b))
  | _ => Linked.map_kids(unannotate, a => a, t)
  };

let prop_inferred_runs_the_same = t => {
  let (m, _) = Check.term(no_refs, t);
  let (m', _) = Check.term(no_refs, unannotate(t));
  let others = List.filter(k => switch (k) { | Linked.MUnfillable(_) => false | _ => true }, Linked.marks(m'));
  if (others != []) {
    QCheck.Test.fail_reportf("marks: %s", String.concat("; ", List.map(Linked.show_mark, others)));
  };
  switch (vm_run(m), vm_run(m')) {
  | (Some(a), Some(b)) => a == b || QCheck.Test.fail_reportf("annotated %s, inferred %s", Value.show(a), Value.show(b))
  | _ => true
  };
};

let test_generators_are_not_trivial = () => {
  let rand = Random.State.make([|31|]);
  let any = QCheck.Gen.generate(~rand, ~n=300, gen_any);
  let size = t => Linked.fold((n, _) => n + 1, 0, t);
  let marked = List.filter(t => Linked.marks(fst(Check.term(no_refs, t))) != [], any);
  let big = List.filter(t => size(t) >= 15, any);
  let determinate =
    List.filter(
      t =>
        switch (vm_run(fst(Check.term(no_refs, t)))) {
        | Some(v) => Value.indet(v) == None
        | None => false
        },
      any,
    );
  check_bool("some random terms are marked", true, List.length(marked) > 30);
  /* inference recovers most deleted annotations exactly */
  let typed = QCheck.Gen.generate(~rand, ~n=300, gen_typed);
  let lams = List.filter(t => Linked.fold((n, x) => switch (x) { | Linked.Lam(_) => n + 1 | _ => n }, 0, t) > 0, typed);
  let recovered =
    List.filter(t => {
      let inferred = fst(Check.term(no_refs, unannotate(t)));
      let ann = ref(0);
      let known = ref(0);
      ignore(Linked.fold((n, x) => {
        switch (x) {
        | Linked.Lam(None, _) => incr(ann)
        | Linked.Lam(Some(_), _) => { incr(ann); incr(known) }
        | _ => ()
        };
        n;
      }, 0, inferred));
      known^ == ann^;
    }, lams);
  Printf.printf("inference: %d of %d programs with lambdas had every parameter inferred\n", List.length(recovered), List.length(lams));
  check_bool("most deleted annotations are inferred", true, 2 * List.length(recovered) > List.length(lams));
  check_bool("some are unmarked", true, List.length(marked) < 270);
  check_bool("some are big", true, List.length(big) > 30);
  check_bool("some run to a determinate value", true, List.length(determinate) > 30);
  let typed = QCheck.Gen.generate(~rand, ~n=100, gen_typed);
  check_bool("well-typed terms are not all tiny", true, List.length(List.filter(t => size(t) >= 15, typed)) > 10);
};

/* p37: abstract type constructors in sigs */
let box = "struct { type box a = [a], wrap = /\\a. \\x: a. [x], unwrap = /\\a. \\b: box a. b } :> sig { type box a, wrap: forall a. a -> box a, unwrap: forall a. box a -> [a] }";
let test_parametric = () => {
  let (t, marks) = ty_of(box);
  check_strs("sealed: no marks", [], marks);
  check_str("its sig", "sig { type box a, unwrap: forall b. (box b) -> [b], wrap: forall b. b -> box b }", t);
  let (st, r) =
    tree([
      ("Box", Working.Text(box)),
      ("use", Working.Text("Box.unwrap (Box.wrap 3)")),
      ("ann", Working.Text("\\b: Box.box Int. Box.unwrap b")),
      ("leak", Working.Text("(Box.wrap 3 : [Int])")),
      ("wrongArg", Working.Text("(Box.wrap 3 : Box.box Text)")),
    ]);
  check_strs("use: no marks", [], snd(typed(st, r, "use")));
  check_str("use: [Int]", "[Int]", fst(typed(st, r, "use")));
  check_str("use runs", "[3]", value(st, r, "use"));
  check_strs("annotated with Box.box Int: no marks", [], snd(typed(st, r, "ann")));
  check_bool("leak: the representation is hidden", true, snd(typed(st, r, "leak")) != []);
  check_bool("box Int is not box Text", true, snd(typed(st, r, "wrongArg")) != []);
  /* a witness must take as many parameters as the opaque */
  let (_, m2) = ty_of("struct { type box = [Int], wrap = \\x: Int. [x] } :> sig { type box a, wrap: Int -> box Int }");
  check_bool("arity is checked", true, List.exists(m => String.length(m) > 0, m2));
};

/* p37: functors. A function whose parameter is annotated with a sig takes
   a module; its type is a Pi, since the result's sig mentions O.t. */
let make_box = "\\O: sig { type t, show: t -> Text }. struct { type box = [O.t], wrap = \\x: O.t. [x], unwrap = \\b: box. b, label = \\b: box. \"box\" } :> sig { type box, wrap: O.t -> box, unwrap: box -> [O.t], label: box -> Text }";
let int_t = "struct { type t = Int, show = \\x: Int. \"int\", mk = \\x: Int. x } :> sig { type t, show: t -> Text, mk: Int -> t }";
let text_t = "struct { type t = Text, show = \\x: Text. x, mk = \\x: Text. x } :> sig { type t, show: t -> Text, mk: Text -> t }";

let test_functor = () => {
  let (t, marks) = ty_of(make_box);
  check_strs("the functor: no marks", [], marks);
  check_bool("its type is a Pi", true, String.length(t) > 8 && String.sub(t, 0, 8) == "(%param:");
  let (st, r) =
    tree([
      ("MakeBox", Working.Text(make_box)),
      ("IntT", Working.Text(int_t)),
      ("TextT", Working.Text(text_t)),
      ("IntBox", Working.Text("MakeBox IntT")),
      ("IntBox2", Working.Text("MakeBox IntT")),
      ("TextBox", Working.Text("MakeBox TextT")),
      ("use", Working.Text("IntBox.unwrap (IntBox.wrap (IntT.mk 3))")),
      ("bare", Working.Text("IntBox.wrap 3")),
      ("same", Working.Text("(IntBox.wrap (IntT.mk 1) : IntBox2.box)")),
      ("other", Working.Text("(IntBox.wrap (IntT.mk 1) : TextBox.box)")),
      ("inner", Working.Text("\\M: sig { type t, show: t -> Text }. \\x: M.t. let B = MakeBox M in B.label (B.wrap x)")),
      ("innerLeak", Working.Text("\\M: sig { type t, show: t -> Text }. (MakeBox M).unwrap")),
      ("innerUse", Working.Text("inner IntT (IntT.mk 2)")),
      ("Show", Working.Text("type alias Show = sig { type t, show: t -> Text }")),
      ("named", Working.Text("\\M: Show. \\x: M.t. M.show x")),
      ("namedUse", Working.Text("named IntT (IntT.mk 2)")),
      ("inPlace", Working.Text("MakeBox (struct { type t = Int, show = \\x: Int. \"\" } :> sig { type t, show: t -> Text })")),
    ]);
  check_strs("IntBox: no marks", [], snd(typed(st, r, "IntBox")));
  check_strs("use: no marks", [], snd(typed(st, r, "use")));
  check_str("use runs", "[3]", value(st, r, "use"));
  check_bool("O.t is IntT.t, not Int", true, snd(typed(st, r, "bare")) != []);
  check_strs("one text, one hash, one type (applicative)", [], snd(typed(st, r, "same")));
  check_bool("another argument, another type", true, snd(typed(st, r, "other")) != []);
  check_strs("a functor applied to its own parameter", [], snd(typed(st, r, "inner")));
  check_str("…which is a functor too", "(%param: sig { show: t -> Text, type t }) -> %param.t -> Text", fst(typed(st, r, "inner")));
  check_str("…and runs", "\"box\"", value(st, r, "innerUse"));
  check_bool("box of a module with no name does not escape", true, snd(typed(st, r, "innerLeak")) != []);
  check_strs("a functor's parameter can name its sig (an alias)", [], snd(typed(st, r, "named")));
  check_str("…and runs", "\"int\"", value(st, r, "namedUse"));
  check_bool("an argument whose type has no name outside is marked", true, snd(typed(st, r, "inPlace")) != []);
};

/* p37: a map kernel behind a functor, and a helper written against the
   Map interface (checkouts.re has it wired from a directory above) */
let test_map_interface = () => {
  let make_map = "\\K: Ord. struct { type key = K.t, type map v = [{key: K.t, value: v}], empty = /\\v. ([] : [{key: K.t, value: v}]), insert = /\\v. \\k: K.t. \\x: v. \\m: map v. {key = k, value = x} :: m, fold = /\\v. /\\a. \\f: a -> K.t -> v -> a. \\z: a. \\m: map v. let rec go : a -> [{key: K.t, value: v}] -> a = \\acc. \\es. case es of { [] -> acc | e :: rest -> go (f acc e.key e.value) rest } in go z m } :> sig { type key = K.t, type map v, empty: forall v. map v, insert: forall v. key -> v -> map v -> map v, fold: forall v a. (a -> key -> v -> a) -> a -> map v -> a }";
  let (st, r) =
    tree([
      ("Ord", Working.Text("type alias Ord = sig { type t, compare: t -> t -> Int }")),
      ("Map", Working.Text("type alias Map = sig { type key, type map v, empty: forall v. map v, insert: forall v. key -> v -> map v -> map v, fold: forall v a. (a -> key -> v -> a) -> a -> map v -> a }")),
      ("MakeMap", Working.Text(make_map)),
      ("IntOrd", Working.Text("struct { type t = Int, compare = \\a: Int. \\b: Int. if a < b then -1 else if b < a then 1 else 0 } :> sig { type t = Int, compare: t -> t -> Int }")),
      ("IntMap", Working.Text("MakeMap IntOrd")),
      ("size", Working.Text("\\M: Map. /\\v. \\m: M.map v. M.fold (\\n: Int. \\k: M.key. \\x: v. n + 1) 0 m")),
      ("two", Working.Text("size IntMap (IntMap.insert 1 \"a\" (IntMap.insert 2 \"b\" IntMap.empty))")),
      ("plain", Working.Text("type Color = Red | Green")),
      ("letBound", Working.Text("let m = IntMap.insert 1 \"a\" IntMap.empty in let k = size IntMap m in k")),
      ("MakeSet", Working.Text("\\K: Ord. open MakeMap K as M in struct { type set = M.map {}, empty = (M.empty : M.map {}), insert = \\x: K.t. \\s: set. M.insert x {} s } :> sig { type set, empty: set, insert: K.t -> set -> set }")),
      ("named", Working.Text("\\c: Color. case c of { Red -> 1 | Green -> 2 }")),
    ]);
  check_strs("a helper over the Map interface", [], snd(typed(st, r, "size")));
  let ty = fst(typed(st, r, "size"));
  let suffix = ") -> forall a. (%param.map a) -> Int";
  check_bool("…its type is a Pi over Map", true, String.ends_with(~suffix, ty) && String.starts_with(~prefix="(%param: ", ty));
  check_strs("IntMap matches Map (map keeps its parameter)", [], snd(typed(st, r, "two")));
  check_str("…and runs", "2", value(st, r, "two"));
  check_strs("a parameter of a named type that is not a sig is unchanged", [], snd(typed(st, r, "named")));
  /* phase 10: a let-bound map's type argument was never resolved (map_metas
     skipped Ap), so it was generalized and its uses failed */
  check_strs("a let-bound map, then a helper over it", [], snd(typed(st, r, "letBound")));
  check_str("…its type", "Int", fst(typed(st, r, "letBound")));
  check_strs("open a functor's result inside a functor", [], snd(typed(st, r, "MakeSet")));
  check_str("…its type", "Color -> Int", fst(typed(st, r, "named")));
};

let suites = [
  (
    "p31 language",
    [
      Alcotest.test_case("core", `Quick, test_core),
      Alcotest.test_case("marks", `Quick, test_marks),
      Alcotest.test_case("System F", `Quick, test_system_f),
      Alcotest.test_case("modules", `Quick, test_modules),
      Alcotest.test_case("p37: abstract type constructors", `Quick, test_parametric),
      Alcotest.test_case("p37: functors", `Quick, test_functor),
      Alcotest.test_case("p37: a map kernel and helpers over its interface", `Quick, test_map_interface),
      Alcotest.test_case("substrate holes", `Quick, test_holes_from_the_substrate),
      Alcotest.test_case("usability fixes", `Quick, test_usability),
      Alcotest.test_case("type-hole inference", `Quick, test_inference),
      Alcotest.test_case("complete: a term and what it uses", `Quick, test_health),
      Alcotest.test_case("structural equality", `Quick, test_equality),
      Alcotest.test_case("report: status as data", `Quick, test_report),
      Alcotest.test_case("integers, tail calls, let-bound modules", `Quick, test_runtime),
      Alcotest.test_case("rename moves the wires", `Quick, test_rename_moves_wires),
      Alcotest.test_case("rename can rewrite callers' text", `Quick, test_rename_rewrites_text),
      Alcotest.test_case("wire a name by hand", `Quick, test_wire_by_hand),
      Alcotest.test_case("normalize names", `Quick, test_normalize),
      Alcotest.test_case("code", `Quick, test_code),
      Alcotest.test_case("a merge conflict is a typed hole", `Quick, test_conflict_hole),
      Alcotest.test_case("p37: a term and a directory under one name", `Quick, test_term_and_dir),
      Alcotest.test_case("p37: a text merge that does not check is a conflict", `Quick, test_stale_member),
      Alcotest.test_case("p37: what messages say about abstract types", `Quick, test_abstract_messages),
      Alcotest.test_case("abstract types are hash paths", `Quick, test_hash_paths),
    ],
  ),
  (
    "p31 properties",
    [
      Alcotest.test_case("the generators are not trivial", `Quick, test_generators_are_not_trivial),
      QCheck_alcotest.to_alcotest(
        QCheck.Test.make(~count=1000, ~name="marking is total and erases to its input", arb_any, prop_total),
      ),
      QCheck_alcotest.to_alcotest(
        QCheck.Test.make(~count=1000, ~name="the VM agrees with the interpreter", arb_any, prop_vm_agrees),
      ),
      QCheck_alcotest.to_alcotest(
        QCheck.Test.make(~count=500, ~name="well-typed: no marks, a determinate value, VM = interpreter", arb_typed, prop_well_typed),
      ),
      QCheck_alcotest.to_alcotest(
        QCheck.Test.make(~count=500, ~name="annotations deleted: inferred, same value", arb_typed, prop_inferred_runs_the_same),
      ),
    ],
  ),
];
