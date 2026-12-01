/* p35: a directory of files as a view of a party; a party on disk */

open P37_substrate;

let check_str = (msg, a, b) => Alcotest.(check(string))(msg, a, b);
let check_bool = (msg, a, b) => Alcotest.(check(bool))(msg, a, b);
let check_int = (msg, a, b) => Alcotest.(check(int))(msg, a, b);

let counter = ref(0);
let tmp = name => {
  incr(counter);
  let d =
    Filename.concat(
      Filename.get_temp_dir_name(),
      Printf.sprintf("p35-%s-%d-%d", name, Random.int(1_000_000), counter^),
    );
  Disk.mkdirs(d);
  d;
};

let rec files_under = (root, rel) => {
  let dir = rel == "" ? root : Filename.concat(root, rel);
  List.concat_map(
    f => {
      let r = rel == "" ? f : rel ++ "/" ++ f;
      if (f == ".arbor") {
        [];
      } else if (Sys.is_directory(Filename.concat(root, r))) {
        files_under(root, r);
      } else {
        [r];
      };
    },
    List.sort(compare, Array.to_list(Sys.readdir(dir))),
  );
};

/* the demo's app tree: files out, files in, the same draft and the same head */
let test_round_trip = () => {
  let w = Demo.world();
  let p = w.app;
  let wt = w.app_wt;
  let root = tmp("round");
  let draft = Change.redraft(p, wt, ~base=wt.base, ~head=wt.head);
  Checkout.write(root, draft);
  let fs = files_under(root, "");
  check_bool("wiring is written as ~wires files", true, List.exists(f => Filename.basename(f) == "~wires", fs));
  check_bool("unopened dependencies as .sealed files", true, List.exists(f => Filename.check_suffix(f, ".sealed"), fs));
  check_bool("an opened dependency as a directory", true, List.exists(f => String.starts_with(~prefix="deps/comments/", f), fs));
  let back = Checkout.read(root, ~head=draft);
  check_bool("read back: the same draft", true, back == draft);
  let wt' = Change.edit(p, {...wt, draft}, _ => back);
  check_str("built: the same head (nothing was edited)", wt.head, wt'.head);
};

/* p36: a conflicted term is written with its sides; text beside it resolves it */
let test_conflict_files = () => {
  let st = Remote.party("c").st;
  let t = s => Some(Store.put(st, Store.Text(s)));
  let h =
    Store.put(st, Store.Conflict(Store.L_text, {adds: [t("\\t. t ++ \"!\"\n"), None], removes: [t("\\t. t\n")]}));
  let draft = [("ui", Working.Dir({from: None, graft: false, items: [("label", Working.Sealed(Namespace.Term(h)))]}))];
  let root = tmp("conflict");
  Checkout.write(~st, root, draft);
  let f = Filename.concat(root, "ui/label.conflict");
  check_bool("written as ui/label.conflict", true, Sys.file_exists(f));
  let c = Disk.read_file(f);
  let has = sub => {
    let n = String.length(sub);
    let rec go = i => i + n <= String.length(c) && (String.sub(c, i, n) == sub || go(i + 1));
    go(0);
  };
  check_bool("it shows a side's text", true, has("t ++ \"!\""));
  check_bool("and that the other side removed it", true, has("removed it"));
  check_bool("and what it was before", true, has("before (what both sides started from)"));
  check_bool("read back untouched: the same conflict", true, Checkout.read(root, ~head=draft) == draft);
  Disk.write_file(Filename.concat(root, "ui/label.p37"), "\\t. t\n");
  let resolved = Checkout.read(root, ~head=draft);
  check_bool(
    "text written beside it wins",
    true,
    resolved == [("ui", Working.Dir({from: None, graft: false, items: [("label", Working.Text("\\t. t\n"))]}))],
  );
  Checkout.write(~st, root, resolved);
  check_bool("and the conflict file goes", false, Sys.file_exists(f));
};

/* every text-level object of the demo's stores survives the disk encoding */
let test_encoding = () => {
  let w = Demo.world();
  let n = ref(0);
  List.iter(
    (st: Store.t) =>
      Hashtbl.iter(
        (h, o) =>
          if (Store.is_text_level(o)) {
            incr(n);
            switch (Option.bind(Disk.encode(o), Disk.decode)) {
            | Some(o') when Store.hash_obj(o') == h => ()
            | _ => Alcotest.failf("object %s does not survive: %s", Hash.short(h), Store.show_obj(o))
            };
          },
        st.objects,
      ),
    [w.app.st, w.mate.st, w.reg.party.st],
  );
  check_bool("hundreds of objects", true, n^ > 300);
};

/* a party saved and loaded; a file edited by hand is refused */
let test_disk = () => {
  let w = Demo.world();
  let root = tmp("disk");
  ignore(Disk.save_objects(root, w.app.st));
  Disk.save_state(root, {name: "app", base: w.app_wt.base, head: w.app_wt.head, change: None, msg: "", opened: w.app_wt.opened});
  Disk.save_oplog(root, w.app.log);
  let (st, refused) = Disk.load_store(root);
  check_int("nothing refused", 0, refused);
  check_bool("the head is there", true, Store.mem(st, w.app_wt.head));
  let s = Option.get(Disk.load_state(root));
  check_str("the state", w.app_wt.head, s.head);
  check_int("the oplog", List.length(w.app.log.ops), List.length(Disk.load_oplog(root, "app").ops));
  /* the same values from the reloaded store: only text travels, the rest is derived again */
  let v = (st, h) => Option.map(Store.show_obj, Option.bind(Translate.term_at(st, Translate.at(st, Store.L_value, h), ["pages", "home"]), Store.get(st)));
  check_bool("derived again, the same value", true, v(st, w.app_wt.head) == v(w.app.st, w.app_wt.head));
  /* tamper */
  let dir = Disk.objects_dir(root);
  let victim = Array.to_list(Sys.readdir(dir)) |> List.find(f => String.starts_with(~prefix="text", Disk.read_file(Filename.concat(dir, f))));
  Disk.write_file(Filename.concat(dir, victim), "text\nsomething else");
  let (_, refused) = Disk.load_store(root);
  check_int("an edited object is refused", 1, refused);
};

/* edits to files are snapshots of the current change */
let test_snapshots = () => {
  let p = Remote.party("t");
  let wt = Working.create(p.st, ~id="t", ~name="t");
  let root = tmp("snap");
  Disk.mkdirs(Filename.concat(root, "lib"));
  let write = (f, s) => Disk.write_file(Filename.concat(root, f), s);
  write("lib/double.p37", "\\x: Int. x * 2");
  let take = (wt: Working.t) => {
    let hd = Change.redraft(p, wt, ~base=wt.base, ~head=wt.head);
    let fd = Checkout.read(root, ~head=hd);
    fd == hd ? wt : Change.autowire(p, Change.edit(p, {...wt, draft: hd}, _ => fd));
  };
  let wt1 = take(wt);
  write("lib/double.p37", "\\x: Int. x + x");
  let wt2 = take(wt1);
  check_bool("a second edit is another commit", true, wt1.head != wt2.head);
  check_bool("…of the same change", true, wt1.change == wt2.change && wt1.change != None);
  check_str("…amending it: one commit on the line", "1", string_of_int(List.length(Translate.history(p.st, wt2.head))));
  /* a term in a directory using a sibling directory's term is wired, and the wire is a file */
  write("app/main.p37", "lib/double 21");
  let wt3 = take(wt2);
  Checkout.write(root, Change.redraft(p, wt3, ~base=wt3.base, ~head=wt3.head));
  check_bool("autowired, and written as ~wires", true, String.length(Disk.read_file(Filename.concat(root, "~wires"))) > 0);
  check_bool("unchanged when read again", true, take(wt3).head == wt3.head);
};

/* found by the solo baseline: a bare polymorphic constructor in one branch */
let test_branches = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let wt =
    Working.commit(st, {...w, draft: [
      ("Maybe", Working.Text("type Maybe a = Nothing | Just a")),
      ("map", Working.Text("/\\a b. \\(f: a -> b) (m: Maybe a). case m of { Nothing -> Maybe.Nothing | Just x -> Maybe.Just (f x) }")),
      ("pick", Working.Text("\\c: Bool. if c then Maybe.Nothing else Maybe.Just 1")),
    ]}, "");
  let marks = p =>
    switch (Option.bind(Translate.term_at(st, Translate.at(st, Store.L_typed, wt.head), [p]), Store.get(st))) {
    | Some(Store.Typed(m, _)) => List.length(Linked.marks(m))
    | _ => -1
    };
  check_int("a case whose first arm is a bare Nothing", 0, marks("map"));
  check_int("an if whose first branch is a bare Nothing", 0, marks("pick"));
};

/* p36: what phase 1 asked for in the language */
let test_phase1_language = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let t = s => Working.Text(s);
  let wt =
    Working.commit(st, {...w, draft: [
      ("Dict", t("type alias Dict v = [{key: Int, value: v}]")),
      ("Maybe", t("type Maybe a = Nothing | Just a")),
      ("Opt", t("type alias Opt = Maybe Int")),
      ("Loop", t("type alias Loop = [Loop]")),
      ("keys", t("/\\v. \\d: Dict v. let rec go = \\xs: Dict v. case xs of { [] -> [] | e :: rest -> e.key :: go rest } in go d")),
      ("check", t("[expect keys [{key = 1, value = true}, {key = -2, value = false}] == [1, -2],\n expect ((Maybe.Just 3 : Opt) : Maybe Int) == Maybe.Just 3,\n expect (\\a: Int. \\b: Int. a - b) 0 -3 == 3,\n expect 5-3 == 2,\n expect #show (Maybe.Just -1) == \"`Just {_0 = -1}\"]")),
    ]}, "");
  let marks = p =>
    switch (Option.bind(Translate.term_at(st, Translate.at(st, Store.L_typed, wt.head), [p]), Store.get(st))) {
    | Some(Store.Typed(m, _)) => List.length(Linked.marks(m))
    | _ => -1
    };
  check_int("an alias is transparent: field access through it", 0, marks("keys"));
  check_bool("an alias cannot refer to itself", true, marks("Loop") > 0);
  check_str("aliases, negative literals, #show", "pass",
    Option.fold(~none="-", ~some=(x: Testing.test) => Testres.outcome_name(x.result.outcome), Testing.at_path(st, wt.head, ["check"])));
};

/* p36, before phase 3: a catch-all arm; a merge with a message */
let test_phase2_fixes = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let t = s => Working.Text(s);
  let wt =
    Working.commit(st, {...w, draft: [
      ("Shape", t("type Shape = Circle Int | Square Int | Dot")),
      ("area", t("\\s: Shape. case s of { Circle r -> 3 * r * r | _ -> 0 }")),
      ("same", t("\\s: Shape. case s of { Square n -> Shape.Square (n + 1) | _ -> s }")),
      ("check", t("[expect area (Shape.Circle 2) == 12,\n expect area Shape.Dot == 0,\n expect same Shape.Dot == Shape.Dot,\n expect same (Shape.Square 1) == Shape.Square 2]")),
    ]}, "");
  let marks = p =>
    switch (Option.bind(Translate.term_at(st, Translate.at(st, Store.L_typed, wt.head), [p]), Store.get(st))) {
    | Some(Store.Typed(m, _)) => List.length(Linked.marks(m))
    | _ => -1
    };
  check_int("a case with _ is exhaustive", 0, marks("area"));
  check_int("_ binds the whole value, at the scrutinee's type", 0, marks("same"));
  check_str("_ takes every tag no arm names", "pass",
    Option.fold(~none="-", ~some=(x: Testing.test) => Testres.outcome_name(x.result.outcome), Testing.at_path(st, wt.head, ["check"])));
  let a = wt.head;
  let b = Working.commit(st, {...wt, base: a, draft: wt.draft @ [("more", t("1"))]}, "more").head;
  check_str("without a message, a merge fast-forwards", b, Merge.merge(st, a, b).result);
  let r = Merge.merge(~msg="take more", st, a, b).result;
  check_bool(
    "with one, it is a merge commit carrying it",
    true,
    switch (Store.get_causal(st, r)) {
    | Some(Causal.Commit({msg, parents, _})) => msg == "take more" && parents == [a, b]
    | _ => false
    },
  );
};

/* p36, after phase 3: rename by occurrence, through the CST */
let test_rename_occurrences = () => {
  let rn = (s, f, t) => Option.value(Refactor.rename_in_text(s, ~from=f, ~to_=t), ~default="(none)");
  check_str("type annotations, kept layout and comments",
    "-- adds\n\\a: Point. \\b: Point. {x = a.x + b.x, y = a.y + b.y}",
    rn("-- adds\n\\a: Vec. \\b: Vec. {x = a.x + b.x, y = a.y + b.y}", "Vec", "Point"));
  check_str("a bound use is left alone", "\\x: Int. (\\g: Int. g) x", rn("\\x: Int. (\\g: Int. g) x", "g", "h"));
  check_str("free uses rename, the shadowed one does not",
    "inc 1 + (\\add: Int. add) 2",
    rn("add 1 + (\\add: Int. add) 2", "add", "inc"));
  check_str("capture is refused", "(none)", rn("\\inc: Int. add inc", "add", "inc"));
  check_str("a type's own name follows, with its recursive uses",
    "type Tree2 a = Leaf | Node (Tree2 a) a (Tree2 a)",
    Option.value(Refactor.rename_declared("type Tree a = Leaf | Node (Tree a) a (Tree a)", ~from="Tree", ~to_="Tree2"), ~default="(none)"));
  /* below the text nothing changes: the renamed declaration and its users
     type to the same objects */
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let t = s => Working.Text(s);
  let wt = Working.commit(st, {...w, draft: [
    ("Vec", t("type alias Vec = {x: Int, y: Int}")),
    ("add", t("\\a: Vec. \\b: Vec. {x = a.x + b.x, y = a.y + b.y}")),
  ]}, "");
  let (d', _) = Refactor.rename(~mode=Refactor.Rewrite, wt.draft, ["Vec"], "Point");
  let wt' = Working.commit(st, {...wt, base: wt.head, draft: d'}, "rename");
  let typed = (wt: Working.t, p) => Translate.term_at(st, Translate.at(st, Store.L_typed, wt.head), [p]);
  check_bool("the user's typed object is unchanged", true, typed(wt, "add") == typed(wt', "add") && typed(wt, "add") != None);
  check_bool("the declaration's too (its name is a binder)", true, typed(wt, "Vec") == typed(wt', "Point"));
  /* p36: counted in terms at the typed level, the rename is one move */
  let (_, ch) = Moves.changes(st, wt.head, st, wt'.head);
  check_str("at the typed level a rename is one move", "Vec→Point", String.concat(" ", List.map(Moves.show, ch)));
};

/* after phase 5: two sides that only added to one list merge */
let test_listmerge = () => {
  let m = (b, o, t) => Option.value(Treemerge.texts(~base=b, ~one=o, ~other=t), ~default="(conflict)");
  check_str("both appended: one side's list, then the other's new items",
    "([a, b, c, d] : [Int])", m("([a, b] : [Int])", "([a, b, c] : [Int])", "([a, b, d] : [Int])"));
  check_str("one side already has the other's: that side",
    "[a, b, c]", m("[a]", "[a, b, c]", "[a, b]"));
  check_str("layout kept, under a let",
    "let s = 1 in\n[ expect x,\n  expect y,\n  expect z ]",
    m("let s = 1 in\n[ expect x ]", "let s = 1 in\n[ expect x,\n  expect y ]", "let s = 1 in\n[ expect x,\n  expect z ]"));
  check_str("a removal stays a conflict", "(conflict)", m("[a, b]", "[a]", "[a, b, c]"));
  /* after phase 6: below the term */
  check_str("changes to different parts of a term merge", "let s = 2 in [a, b, c]", m("let s = 1 in [a]", "let s = 2 in [a, b]", "let s = 1 in [a, c]"));
  check_str("both changed the same part differently: a conflict", "(conflict)", m("let s = 1 in [a]", "let s = 2 in [a]", "let s = 3 in [a]"));
  check_str("checks appended and an inner list grown, on both sides (phase 6's cardsWork)",
    "[ expect x,\n  expect names == [\"a\", \"b\", \"c\"],\n  expect y,\n  expect z ]",
    m("[ expect x,\n  expect names == [\"a\"] ]",
      "[ expect x,\n  expect names == [\"a\", \"b\"],\n  expect y ]",
      "[ expect x,\n  expect names == [\"a\", \"c\"],\n  expect z ]"));
  check_str("two balance passes on different cards of one term",
    "{sapling = 2, well = 4, ladder = 1}", m("{sapling = 3, well = 3, ladder = 1}", "{sapling = 2, well = 3, ladder = 1}", "{sapling = 3, well = 4, ladder = 1}"));
  check_str("layout of different tokens combines", "-- five\nf  5", m("f 5", "f  5", "-- five\nf 5"));
  check_str("a moved item is a conflict, not a guess", "(conflict)", m("[a, b, c]", "[b, a, c]", "[a, b, c, d]"));
};

/* after phase 7: a record field rewritten everywhere */
let test_rewrite = () => {
  let r = (f, t, s) => Option.fold(~none="(none)", ~some=((s, n)) => s ++ " #" ++ string_of_int(n), Rewrite.text(~field=f, ~template=t, s));
  check_str("a field's value, wrapped", "{name = \"a\", cost = {base = 3, perSeason = 0}} #1",
    r("cost", "{base = _, perSeason = 0}", "{name = \"a\", cost = 3}"));
  check_str("a compound value is parenthesised", "{cost = {base = (1 + 2), perSeason = 0}} #1",
    r("cost", "{base = _, perSeason = 0}", "{cost = 1 + 2}"));
  check_str("in an update too, and layout kept", "-- c\n{ s with cost = {base = 4, perSeason = 0} } #1",
    r("cost", "{base = _, perSeason = 0}", "-- c\n{ s with cost = 4 }"));
  check_str("other fields untouched; none found", "(none)", r("cost", "{base = _}", "{price = 3}"));
};

/* after phase 8: floats, the same on every platform */
/* p37, after phase 11: comments merge line by line */
let test_comment_merge = () => {
  let m = (b, o, x) => Option.value(Treemerge.texts(~base=b, ~one=o, ~other=x), ~default="CONFLICT");
  check_str("both extended one line",
    "-- a model: text; hist undo; recent edits\ntype alias M = {text: Text, hist: Int, recent: Int}",
    m("-- a model: text\ntype alias M = {text: Text}",
      "-- a model: text; hist undo\ntype alias M = {text: Text, hist: Int}",
      "-- a model: text; recent edits\ntype alias M = {text: Text, recent: Int}"));
  check_str("both added lines",
    "-- a model\n-- hist: undo\n-- recent: edits\ntype alias M = {text: Text, hist: Int, recent: Int}",
    m("-- a model\ntype alias M = {text: Text}",
      "-- a model\n-- hist: undo\ntype alias M = {text: Text, hist: Int}",
      "-- a model\n-- recent: edits\ntype alias M = {text: Text, recent: Int}"));
  check_str("one line rewritten two ways: a conflict", "CONFLICT",
    m("-- old\n1", "-- one way\n1", "-- another\n1"));
};

/* p37, after phase 10: a type rewritten wherever it is written */
let test_rewrite_type = () => {
  let r = (s) => Option.map(fst, Rewrite.types(~from="{rows: [[Text]], sel: Int}", ~to_="Model", s));
  check_str("fields in another order, in an annotation", "\\m: Model. m.sel", Option.value(r("\\m: {sel: Int, rows: [[Text]]}. m.sel"), ~default="-"));
  check_str("in an arrow and an ascription", "\\f: Model -> Int. f ({rows = [], sel = 1} : Model)",
    Option.value(r("\\f: {rows: [[Text]], sel: Int} -> Int. f ({rows = [], sel = 1} : {rows: [[Text]], sel: Int})"), ~default="-"));
  check_bool("another record is left alone", true, r("\\m: {rows: [[Text]]}. m") == None);
  check_str("a type that is not atomic is parenthesised", "\\f: [(Int -> Int)]. f",
    Option.value(Option.map(fst, Rewrite.types(~from="Fn", ~to_="Int -> Int", "\\f: [Fn]. f")), ~default="-"));
};

/* p37, after phase 11: a field added to every record of a type */
let test_add_field = () => {
  let add = s => Option.map(fst, Rewrite.add_field(~labels=["header", "rows"], ~field="name", ~default="\"\"", s));
  check_str("inline", "({header = [], rows = [], name = \"\"} : T)", Option.value(add("({header = [], rows = []} : T)"), ~default="-"));
  check_str("fields in any order", "{rows = [], header = [], name = \"\"}", Option.value(add("{rows = [], header = []}"), ~default="-"));
  check_str("laid out like the last field", "{\n  header = [],\n  rows = [],\n  name = \"\"\n}", Option.value(add("{\n  header = [],\n  rows = []\n}"), ~default="-"));
  check_bool("another record is left alone", true, add("{header = [], rows = [], extra = 1}") == None);
  check_str("nested", "[{header = [], rows = [], name = \"\"}]", Option.value(add("[{header = [], rows = []}]"), ~default="-"));
};

let test_floats = () => {
  check_str("shows its kind", "3.0", Flt.show(3.0));
  check_str("reads back exactly", "0.30000000000000004", Flt.show(0.1 +. 0.2));
  check_bool("decimal syntax only", true, Flt.parse("1_000") == None && Flt.parse("0x10") == None && Flt.parse("-2.5e3") == Some(-2500.0));
  check_bool("round half to even", true, Flt.round_even(2.5) == 2.0 && Flt.round_even(3.5) == 4.0 && Flt.round_even(-2.5) == -2.0);
  check_bool("outside Int is no Int", true, Flt.to_int(Float.trunc, 3.0e9) == None && Flt.to_int(Float.trunc, -1.5) == Some(-1));
  check_bool("one NaN", true, Flt.bytes(Float.nan) == Flt.bytes(0.0 /. 0.0) && Flt.same(Float.nan, -. Float.nan));
};

/* p37: a functor's parameter names its sig through an alias reached by
   wiring, from a directory above: the name is filled only after linking */
let test_wired_sig = () => {
  let p = Remote.party("t");
  let wt = Working.create(p.st, ~id="t", ~name="t");
  let root = tmp("sig");
  Disk.mkdirs(Filename.concat(root, "col/map"));
  let write = (f, s) => Disk.write_file(Filename.concat(root, f), s);
  write("col/Map.p37", "type alias Map = sig { type key, type map v, empty: forall v. map v, insert: forall v. key -> v -> map v -> map v, fold: forall v a. (a -> key -> v -> a) -> a -> map v -> a }");
  write("col/IntMap.p37", "struct { type key = Int, type map v = [{key: Int, value: v}], empty = /\\v. ([] : [{key: Int, value: v}]), insert = /\\v. \\k: Int. \\x: v. \\m: map v. {key = k, value = x} :: m, fold = /\\v. /\\a. \\f: a -> Int -> v -> a. \\z: a. \\m: map v. let rec go : a -> [{key: Int, value: v}] -> a = \\acc. \\es. case es of { [] -> acc | e :: rest -> go (f acc e.key e.value) rest } in go z m } :> sig { type key = Int, type map v, empty: forall v. map v, insert: forall v. key -> v -> map v -> map v, fold: forall v a. (a -> key -> v -> a) -> a -> map v -> a }");
  write("col/map/size.p37", "\\M: Map. /\\v. \\m: M.map v. M.fold (\\n: Int. \\k: M.key. \\x: v. n + 1) 0 m");
  write("check.p37", "expect col/map/size col/IntMap (col/IntMap.insert 1 \"a\" (col/IntMap.insert 2 \"b\" col/IntMap.empty)) == 2");
  let hd = Change.redraft(p, wt, ~base=wt.base, ~head=wt.head);
  let wt = Change.autowire(p, Change.edit(p, {...wt, draft: hd}, _ => Checkout.read(root, ~head=hd)));
  check_str("a helper reaching Map from above is a functor over it", "pass",
    Option.fold(~none="-", ~some=(x: Testing.test) => Testres.outcome_name(x.result.outcome), Testing.at_path(p.st, wt.head, ["check"])));
};

/* p37, phase 10: two proposals add different members to one module, one in
   the middle; struct and sig members are unordered, so it is a union */
let test_member_merge = () => {
  let b = "struct { a = 1, b = 2 } :> sig { a: Int, b: Int }";
  let o = "struct { a = 1, b = 2, c = 3 } :> sig { a: Int, b: Int, c: Int }";
  let x = "struct { a = 1, r = 9, b = 2 } :> sig { a: Int, r: Int, b: Int }";
  switch (Treemerge.texts(~base=b, ~one=o, ~other=x)) {
  | Some(m) => check_str("both members, ours' order then theirs'", "struct { a = 1, b = 2, c = 3, r = 9 } :> sig { a: Int, b: Int, c: Int, r: Int }", m)
  | None => Alcotest.fail("conflict")
  };
  let x2 = "struct { a = 1, b = 2, c = 4 } :> sig { a: Int, b: Int, c: Int }";
  check_bool("one name added twice, differently: a conflict", true, Treemerge.texts(~base=b, ~one=o, ~other=x2) == None);
  /* phase 10's editors: both sides add a message and its arm */
  let tb = "type Msg = Edit Text | Save";
  let to_ = "type Msg = Edit Text | Save | Undo";
  let tx = "type Msg = Edit Text | Sort Int | Save";
  switch (Treemerge.texts(~base=tb, ~one=to_, ~other=tx)) {
  | Some(m) => check_str("constructors: both added", "type Msg = Edit Text | Save | Undo | Sort Int", m)
  | None => Alcotest.fail("constructors conflicted")
  };
  let ub = "\\m: Msg. \\s: Int. case m of {\n  Edit t -> s\n| Save -> 0\n| _ -> s\n}";
  let uo = "\\m: Msg. \\s: Int. case m of {\n  Edit t -> s\n| Save -> 0\n| Undo -> s - 1\n| _ -> s\n}";
  let ux = "\\m: Msg. \\s: Int. case m of {\n  Edit t -> s\n| Sort k -> k\n| Save -> 0\n| _ -> s\n}";
  switch (Treemerge.texts(~base=ub, ~one=uo, ~other=ux)) {
  | Some(m) => check_str("arms: both added, before the catch-all", "\\m: Msg. \\s: Int. case m of {\n  Edit t -> s\n| Save -> 0\n| Undo -> s - 1\n| Sort k -> k\n| _ -> s\n}", m)
  | None => Alcotest.fail("arms conflicted")
  };
  /* both changed one arm differently: still a conflict */
  let uo2 = "\\m: Msg. \\s: Int. case m of {\n  Edit t -> s + 1\n| Save -> 0\n| _ -> s\n}";
  let ux2 = "\\m: Msg. \\s: Int. case m of {\n  Edit t -> s + 2\n| Save -> 0\n| _ -> s\n}";
  check_bool("one arm changed two ways: a conflict", true, Treemerge.texts(~base=ub, ~one=uo2, ~other=ux2) == None);
};

let suites = [
  (
    "p35 checkouts",
    [
      Alcotest.test_case("files out and in: the same draft, the same head", `Quick, test_round_trip),
      Alcotest.test_case("every text-level object survives the disk", `Quick, test_encoding),
      Alcotest.test_case("a party on disk; tampering refused", `Quick, test_disk),
      Alcotest.test_case("edits to files snapshot the current change", `Quick, test_snapshots),
      Alcotest.test_case("polymorphic branches are instantiated before joining", `Quick, test_branches),
      Alcotest.test_case("aliases, negative literals, #show", `Quick, test_phase1_language),
      Alcotest.test_case("a conflict as a file with its sides; text resolves it", `Quick, test_conflict_files),
      Alcotest.test_case("a catch-all arm; a merge with a message", `Quick, test_phase2_fixes),
      Alcotest.test_case("rename by occurrence; nothing below the text changes", `Quick, test_rename_occurrences),
      Alcotest.test_case("a merge below the term", `Quick, test_listmerge),
      Alcotest.test_case("a record field rewritten everywhere", `Quick, test_rewrite),
      Alcotest.test_case("floats, the same on every platform", `Quick, test_floats),
      Alcotest.test_case("p37: a functor's sig named from a directory above", `Quick, test_wired_sig),
      Alcotest.test_case("p37: module members merge by name", `Quick, test_member_merge),
      Alcotest.test_case("p37: a type rewritten wherever it is written", `Quick, test_rewrite_type),
      Alcotest.test_case("p37: comments merge line by line", `Quick, test_comment_merge),
      Alcotest.test_case("p37: a field added to every record of a type", `Quick, test_add_field),
    ],
  ),
];
