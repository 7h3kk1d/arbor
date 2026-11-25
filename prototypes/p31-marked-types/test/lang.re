/* p31: the typed language — marked checking, System F, modules, the
 * compiler and VM. */

open P31_substrate;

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
  well_typed("nat", "1 + 2 * 3", "Nat", "7");
  well_typed("annotated lambda", "(\\n: Nat. n + 1) 41", "Nat", "42");
  well_typed("unannotated lambda synthesizes ?", "\\n. n + 1", "? -> Nat", "<fn>");
  well_typed("if", "if 1 < 2 then \"yes\" else \"no\"", "Text", "\"yes\"");
  well_typed("text", "\"ab\" ++ \"cd\"", "Text", "\"abcd\"");
  well_typed("let", "let x = 5 in let f (y: Nat) = x * y in f 3", "Nat", "15");
  well_typed("list", "[1, 2, 3]", "[Nat]", "[1, 2, 3]");
  well_typed("record", "{b = true, a = 1}", "{a: Nat, b: Bool}", "{a = 1, b = true}");
  well_typed("projection", "{a = 1, b = 2}.b", "Nat", "2");
  well_typed(
    "let rec over a list",
    "let rec sum : [Nat] -> Nat = \\xs. case xs of { [] -> 0 | x :: rest -> x + sum rest } in sum [1, 2, 3, 4]",
    "Nat",
    "10",
  );
  well_typed(
    "variants and case",
    "let f : <Some: Nat | None: {}> -> Nat = \\o. case o of { `Some n -> n | `None u -> 0 } in f (`Some 7) + f (`None {})",
    "Nat",
    "7",
  );
  well_typed("holes are typed ?", "(? : Nat) + 1", "Nat", "?(?)");
};

let test_marks = () => {
  marked("adding a bool", "1 + true", "expected Nat, found Bool");
  marked("applying a nat", "3 4", "applied a Nat");
  marked("if branches differ", "if true then 1 else \"x\"", "branches disagree");
  marked("no such field", "{a = 1}.b", "no field or component b");
  marked("missing case arm", "(\\o: <A: Nat | B: Nat>. case o of { `A n -> n }) (`A 1)", "case misses `B");
  marked("unknown type", "\\x: Foo. x", "unknown type Foo");
  /* marks are local: the rest still runs */
  let src = "let bad = \\u: {}. 1 + true in {ok = 2 + 3, bad = bad}.ok";
  let (_, marks) = ty_of(src);
  check_bool("a mark", true, marks != []);
  check_str("the unmarked part still runs", "5", run(src));
  check_str("the marked part is indeterminate when reached", "?(expected Nat, found Bool)",
    run("1 + true"));
};

let test_system_f = () => {
  well_typed("identity", "(/\\a. \\x: a. x) @Nat 3", "Nat", "3");
  well_typed("forall type", "/\\a. \\x: a. x", "forall a. a -> a", "<fn>");
  marked("wrong instantiation", "(/\\a. \\x: a. x) @Bool 3", "expected Bool, found Nat");
  marked("type-applying a nat", "3 @Nat", "type-applied a Nat");
  well_typed(
    "polymorphic map",
    "let rec map : forall a. forall b. (a -> b) -> [a] -> [b] = /\\a. /\\b. \\f xs. case xs of { [] -> [] | x :: rest -> f x :: map @a @b f rest } in map @Nat @Bool (\\n. n < 2) [1, 2, 3]",
    "[Bool]",
    "[true, false, false]",
  );
  /* α-equivalent foralls hash alike */
  let (st, r) = tree([("a", Working.Text("/\\a. \\x: a. x")), ("b", Working.Text("/\\b. \\y: b. y"))]);
  check_str("α-equivalent terms share a linked hash", at(st, r, Store.L_linked, "a"), at(st, r, Store.L_linked, "b"));
};

let counter = "struct { type t = Nat, empty = 0, incr = \\c: t. c + 1, get = \\c: t. c } :> sig { type t, empty: t, incr: t -> t, get: t -> Nat }";

let test_modules = () => {
  well_typed(
    "a struct's sig is manifest",
    "struct { type t = Nat, x = 1 }",
    "sig { type t = Nat, x: Nat }",
    "{x = 1}",
  );
  let (t, marks) = ty_of(counter);
  check_strs("sealed: no marks", [], marks);
  check_str("sealed sig", "sig { empty: t, get: t -> Nat, incr: t -> t, type t }", t);
  /* through a ref, the abstract type is the path @h.t */
  let (st, r) =
    tree([
      ("Counter", Working.Text(counter)),
      ("use", Working.Text("Counter.get (Counter.incr (Counter.incr Counter.empty))")),
      ("leak", Working.Text("Counter.incr 3")),
      ("ann", Working.Text("\\c: Counter.t. Counter.get c")),
    ]);
  check_strs("use: no marks", [], snd(typed(st, r, "use")));
  check_str("use: Nat", "Nat", fst(typed(st, r, "use")));
  check_str("use runs", "2", value(st, r, "use"));
  check_bool("leak: the representation is hidden", true,
    List.exists(m => String.starts_with(~prefix="expected @", m), snd(typed(st, r, "leak"))));
  check_strs("annotated with Counter.t: no marks", [], snd(typed(st, r, "ann")));
  /* sig component order does not change a type's hash */
  let (st2, r2) =
    tree([
      ("x", Working.Text("\\m: sig { type t, a: t, b: t -> Nat }. 1")),
      ("y", Working.Text("\\m: sig { b: t -> Nat, type t, a: t }. 1")),
    ]);
  check_str("sig order", at(st2, r2, Store.L_linked, "x"), at(st2, r2, Store.L_linked, "y"));
  /* local open: types may not escape */
  well_typed("open, used inside", "open " ++ counter ++ " as C in C.get (C.incr C.empty)", "Nat", "1");
  marked("open, escaping", "open " ++ counter ++ " as C in C.empty", "abstract type t would escape");
  /* sealing errors */
  marked("missing component", "struct { x = 1 } :> sig { x: Nat, y: Nat }", "does not match the sig: no component y");
  marked("wrong manifest", "struct { type t = Nat } :> sig { type t = Bool }", "does not match the sig: type t = Nat, not Bool");
  /* width: a sealed module drops a component statically but runs */
  well_typed("width subtyping", "(struct { x = 1, y = 2 } :> sig { x: Nat }).x", "Nat", "1");
};

let test_holes_from_the_substrate = () => {
  /* a name bound to a term that does not parse: a hole at the use site */
  let (st, r) = tree([("bad", Working.Text("1 +")), ("ok", Working.Text("bad + 1")), ("fine", Working.Text("2"))]);
  check_str("ok has a type", "Nat", fst(typed(st, r, "ok")));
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
      ("a", Working.Text("\\x: Nat. x + 1")),
      ("b", Working.Text("\\y. y + 1")),
      ("main", Working.Text("a 1 + b 2")),
    ]);
  check_str("a and b share code", at(st, r, Store.L_code, "a"), at(st, r, Store.L_code, "b"));
  check_str("main runs", "5", value(st, r, "main"));
  /* closures capture */
  well_typed("closure capture", "let k = 10 in let add = \\x: Nat. \\y: Nat. x + y + k in add 1 2", "Nat", "13");
  well_typed("prim section", "(\\f: Nat -> Nat -> Nat. f 2 3) (*)", "Nat", "6");
};

let suites = [
  (
    "p31 language",
    [
      Alcotest.test_case("core", `Quick, test_core),
      Alcotest.test_case("marks", `Quick, test_marks),
      Alcotest.test_case("System F", `Quick, test_system_f),
      Alcotest.test_case("modules", `Quick, test_modules),
      Alcotest.test_case("substrate holes", `Quick, test_holes_from_the_substrate),
      Alcotest.test_case("code", `Quick, test_code),
    ],
  ),
];
