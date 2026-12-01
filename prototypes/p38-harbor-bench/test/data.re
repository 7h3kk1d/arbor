/* p33: declared recursive types, record update, 32-bit Int, division,
 * built-ins. */

open P38_substrate;

let split = p => String.split_on_char('/', p);
let check_str = (msg, a, b) => Alcotest.(check(string))(msg, a, b);
let check_strs = (msg, a, b) => Alcotest.(check(list(string)))(msg, a, b);
let check_bool = (msg, a, b) => Alcotest.(check(bool))(msg, a, b);

let t = s => Working.Text(s);

let wired = (st, w: Working.t, d: Working.draft, msg) => {
  let root = Working.commit(st, {...w, draft: d}, msg).head;
  let d =
    List.fold_left(
      (d, (dir, child, name, target)) => Working.wire(d, ~dir, ~child, ~name, ~target),
      d,
      Change.autowire_plan(st, root),
    );
  Working.commit(st, {...w, draft: d}, msg);
};

let tree = (d: Working.draft) => {
  let st = Store.create();
  let wt = wired(st, Working.create(st, ~id="t", ~name="t"), d, "");
  (st, wt.head);
};

let at = (st, root, level, path) =>
  switch (Translate.term_at(st, Translate.at(st, level, root), split(path))) {
  | Some(h) => h
  | None => Alcotest.failf("no term %s", path)
  };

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

let tree_decl = "type Tree a = Leaf | Node (Tree a) a (Tree a)";
let insert =
  "let rec insert : Int -> Tree Int -> Tree Int = \\x t.\n"
  ++ "  case t of { Leaf -> Tree.Node Tree.Leaf x Tree.Leaf\n"
  ++ "            | Node l y r -> if x < y then Tree.Node (insert x l) y r\n"
  ++ "                            else if y < x then Tree.Node l y (insert x r) else t }\nin insert";
let to_list =
  "let rec toList : forall a. Tree a -> [a] = /\\a. \\t.\n"
  ++ "  case t of { Leaf -> [] | Node l x r -> toList @a l } in toList";

/* ---- declarations -------------------------------------------------------------- */

let test_declarations = () => {
  let (st, r) =
    tree([
      ("Tree", t(tree_decl)),
      ("insert", t(insert)),
      ("one", t("insert 5 Tree.Leaf")),
      ("leaf", t("Tree.Leaf")),
      ("node", t("Tree.Node")),
      ("size", t("let rec size = \\t: Tree Int. case t of { Leaf -> 0 | Node l x r -> size l + 1 + size r } in size")),
      ("three", t("size (insert 2 (insert 9 (insert 5 Tree.Leaf)))")),
      ("toList", t(to_list)),
    ]);
  check_str("a declaration's type is its kind", "type of 1 parameter", fst(typed(st, r, "Tree")));
  check_str("it evaluates to a type", "‹a type›", value(st, r, "Tree"));
  let named = p => Ty.with_names(h => h == at(st, r, Store.L_wired, "Tree") ? Some("Tree") : None, () => fst(typed(st, r, p)));
  check_str("a constructor is a generic function", "forall a. (Tree a) -> a -> (Tree a) -> Tree a", named("node"));
  check_str("a nullary constructor is a generic value", "forall a. Tree a", named("leaf"));
  check_str("built and inserted", "`Node {_0 = `Leaf {}, _1 = 5, _2 = `Leaf {}}", value(st, r, "one"));
  check_strs("insert: no marks", [], snd(typed(st, r, "insert")));
  check_str("recursion over it", "3", value(st, r, "three"));
  check_strs("generic over it", [], snd(typed(st, r, "toList")));
};

/* ---- identity: a declaration is its hash ------------------------------------------ */

let test_identity = () => {
  let (st, r) =
    tree([
      ("Tree", t(tree_decl)),
      /* renamed, parameters renamed, constructors reordered */
      ("Bush", t("type B x = Node (B x) x (B x) | Leaf")),
      ("Other", t("type O a = Leaf | Node (O a) a (O a) | Extra")),
      ("fromBush", t("\\b: Bush Int. (b : Tree Int)")),
      ("fromOther", t("\\o: Other Int. (o : Tree Int)")),
      ("literal", t("(`Leaf {} : Tree Int)")),
    ]);
  let linked = p => at(st, r, Store.L_linked, p);
  check_bool("identical declarations are one object", true, linked("Tree") == linked("Bush"));
  check_strs("so one type: a Bush is a Tree", [], snd(typed(st, r, "fromBush")));
  check_bool("a different declaration is another type", true, snd(typed(st, r, "fromOther")) != []);
  check_strs("a tag literal fits the declaration's structure", [], snd(typed(st, r, "literal")));
};

/* ---- marks ---------------------------------------------------------------------- */

let test_marks = () => {
  let (st, r) =
    tree([
      ("Shape", t("type Shape = Circle Int | Square Int")),
      ("missing", t("\\s: Shape. case s of { Circle r -> r }")),
      ("noSuch", t("Shape.Triangle 3")),
      ("wrongField", t("Shape.Circle \"big\"")),
      ("arity", t("type Bad = Wrap (Shape Int)")),
      ("dup", t("type D = A | A")),
      ("holes", t("[Shape.Circle ?, Shape.Square 2]")),
    ]);
  check_strs("a case that misses a constructor", ["case misses `Square"], snd(typed(st, r, "missing")));
  check_strs("no such constructor", ["no tag Triangle in the expected variant"], snd(typed(st, r, "noSuch")));
  check_strs("a field of the wrong type", ["expected Int, found Text"], snd(typed(st, r, "wrongField")));
  check_bool("a type applied to the wrong number of arguments", true, snd(typed(st, r, "arity")) != []);
  check_strs("duplicate constructors", ["duplicate label A"], snd(typed(st, r, "dup")));
  check_strs("a hole in a constructor's field: no mark", [], snd(typed(st, r, "holes")));
  check_bool("…and its value is indeterminate where reached", true,
    String.starts_with(~prefix="[`Circle {_0 = ?(", value(st, r, "holes")));
};

/* ---- equality, update, numbers, text ---------------------------------------------------- */

let test_values = () => {
  let (st, r) =
    tree([
      ("Tree", t(tree_decl)),
      ("eq", t("expect Tree.Node Tree.Leaf 1 Tree.Leaf == Tree.Node Tree.Leaf 1 Tree.Leaf")),
      ("upd", t("let p = {x = 1, y = 2} in {p with y = 7}")),
      ("badUpd", t("{ {x = 1} with z = 2 }")),
      ("div", t("[7 / 2, (0 - 7) / 2, 7 % 3, (0 - 7) % 3]")),
      ("zero", t("1 / 0")),
      ("wrap", t("2147483647 + 1")),
      ("text", t("[#showInt (#length \"héllo\"), #slice 2 10 \"abcdef\", #showInt (#compareText \"a\" \"b\")]")),
      ("partial", t("let len = #length in len \"four\"")),
      ("noBuiltin", t("#nope 1")),
    ]);
  check_str("declared values compare structurally", "✓", value(st, r, "eq"));
  check_str("record update", "{x = 1, y = 7}", value(st, r, "upd"));
  check_strs("updating a field it lacks", ["no field or component z"], snd(typed(st, r, "badUpd")));
  check_str("division rounds down; modulo takes the divisor's sign", "[3, -4, 1, 2]", value(st, r, "div"));
  check_str("division by zero is indeterminate", "?(division by zero)", value(st, r, "zero"));
  check_str("Int is 32 bits and wraps", "-2147483648", value(st, r, "wrap"));
  check_str("text built-ins (bytes)", "[\"6\", \"cdef\", \"-1\"]", value(st, r, "text"));
  check_str("a built-in is a function", "4", value(st, r, "partial"));
  check_bool("an unknown built-in is marked", true, snd(typed(st, r, "noBuiltin")) != []);
};

/* ---- merges: a new constructor is not a conflict, it is marks ---------------------------- */

let test_merge_constructor = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let base = [
    ("Shape", t("type Shape = Circle Int | Square Int")),
    ("area", t("\\s: Shape. case s of { Circle r -> 3 * r * r | Square a -> a * a }")),
  ];
  let w0 = wired(st, w, base, "base");
  let a = wired(st, w0, Working.set_text(base, ["Shape"], "type Shape = Circle Int | Square Int | Tri Int Int"), "a: triangles").head;
  let b =
    wired(st, w0, base @ [("perimeter", t("\\s: Shape. case s of { Circle r -> 6 * r | Square a -> 4 * a }"))], "b: perimeter").head;
  let m = Merge.merge(st, a, b);
  check_strs("no conflicts: different entries", [], m.conflicts);
  check_strs("area now misses the new constructor", ["case misses `Tri"], snd(typed(st, m.result, "area")));
  check_strs("so does the other side's new function", ["case misses `Tri"], snd(typed(st, m.result, "perimeter")));
  /* both sides add a constructor: p33 made this a conflict on the
     declaration; p38 (after phase 10) merges constructors by name, so both
     are added and the cases that miss them are marked */
  let c = wired(st, w0, Working.set_text(base, ["Shape"], "type Shape = Circle Int | Square Int | Hex Int"), "c: hexagons").head;
  let m2 = Merge.merge(st, a, c);
  check_strs("two new constructors: both added", [], m2.conflicts);
  check_strs("area misses both", ["case misses `Hex, `Tri"], snd(typed(st, m2.result, "area")));
};

let suites = [
  (
    "p33 recursive data",
    [
      Alcotest.test_case("declarations, constructors, patterns", `Quick, test_declarations),
      Alcotest.test_case("a declaration is its hash", `Quick, test_identity),
      Alcotest.test_case("marks and holes", `Quick, test_marks),
      Alcotest.test_case("equality, update, numbers, text", `Quick, test_values),
      Alcotest.test_case("merging a new constructor", `Quick, test_merge_constructor),
    ],
  ),
];
