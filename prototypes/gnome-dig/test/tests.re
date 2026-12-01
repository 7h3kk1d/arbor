/* p32: tests as a first-class part of a tree — `expect`, the test level,
 * results, coverage, history, reuse. */

open P37_substrate;

let split = p => String.split_on_char('/', p);
let check_str = (msg, a, b) => Alcotest.(check(string))(msg, a, b);
let check_strs = (msg, a, b) => Alcotest.(check(list(string)))(msg, a, b);
let check_bool = (msg, a, b) => Alcotest.(check(bool))(msg, a, b);
let check_int = (msg, a, b) => Alcotest.(check(int))(msg, a, b);

/* a tree, wired as the editor wires it */
let wired = (st, w: Working.t, d: Working.draft, msg) => {
  let root = Working.commit(st, {...w, draft: d}, msg).head;
  let d =
    List.fold_left(
      (d, (dir, child, name, target)) => Working.wire(d, ~dir, ~child, ~name, ~target),
      d,
      Change.autowire_plan(st, root),
    );
  let wt = Working.commit(st, {...w, draft: d}, msg);
  (wt, d);
};

let tree = (d: Working.draft) => {
  let st = Store.create();
  let (wt, _) = wired(st, Working.create(st, ~id="t", ~name="t"), d, "");
  (st, wt.head);
};

let t = s => Working.Text(s);

let outcome = (st, root, path) =>
  switch (Testing.at_path(st, root, split(path))) {
  | Some(x) => Testres.outcome_name(x.result.outcome)
  | None => "not a test"
  };

let test = (st, root, path) =>
  switch (Testing.at_path(st, root, split(path))) {
  | Some(x) => x
  | None => Alcotest.failf("%s is not a test", path)
  };

let typed = (st, root, path) =>
  switch (Option.bind(Translate.term_at(st, Translate.at(st, Store.L_typed, root), split(path)), Store.get(st))) {
  | Some(Store.Typed(m, ty)) => (Ty.show(ty), List.map(Linked.show_mark, Linked.marks(m)))
  | _ => ("<none>", [])
  };

/* ---- the language: expect ----------------------------------------------- */

let test_expect = () => {
  let (st, r) =
    tree([
      ("eq", t("expect 1 + 1 == 2")),
      ("b", t("expect 1 < 2")),
      ("many", t("[expect 1 == 1, expect \"a\" ++ \"b\" == \"ab\"]")),
      ("notbool", t("expect 3")),
      ("fns", t("expect (\\x: Int. x) == (\\x: Int. x)")),
      ("plain", t("1 + 1")),
    ]);
  check_str("expect a == b : Test", "Test", fst(typed(st, r, "eq")));
  check_str("expect e : Test", "Test", fst(typed(st, r, "b")));
  check_str("a list of checks : [Test]", "[Test]", fst(typed(st, r, "many")));
  check_strs("expect wants a Bool", ["expected Bool, found Int"], snd(typed(st, r, "notbool")));
  check_bool("== on functions is marked under expect too", true, snd(typed(st, r, "fns")) != []);
  check_str("pass", "pass", outcome(st, r, "eq"));
  check_str("pass (Bool)", "pass", outcome(st, r, "b"));
  check_str("pass (two checks)", "pass", outcome(st, r, "many"));
  check_str("a plain term is not a test", "not a test", outcome(st, r, "plain"));
  let (st2, r2) = tree([("f", t("\\x: Int. (expect x == 1 : Test)"))]);
  check_str("Test is a type name", "Int -> Test", fst(typed(st2, r2, "f")));
};

/* ---- outcomes ------------------------------------------------------------- */

let test_outcomes = () => {
  let (st, r) =
    tree([
      ("pass", t("[expect 2 * 3 == 6]")),
      ("fail", t("[expect 2 * 3 == 6, expect 2 + 3 == 6]")),
      ("undecided", t("[expect 1 == 1, expect ? == 3]")),
      ("marked", t("[expect 1 == 1, expect 1 + true == 2]")),
      ("empty", t("([] : [Test])")),
      ("spin", t("let rec f = \\n: Int. f n in expect f 1 == 1")),
    ]);
  check_str("all hold", "pass", outcome(st, r, "pass"));
  check_str("one does not", "fail", outcome(st, r, "fail"));
  let f = test(st, r, "fail");
  check_strs("the failing check: actual and expected", ["5", "6"],
    switch (List.nth(f.checks, 1)) {
    | {actual, expected: Some(e), _} => [actual, e]
    | _ => []
    });
  check_str("a hole reached in a check", "indeterminate", outcome(st, r, "undecided"));
  check_str("a type error makes it broken", "broken", outcome(st, r, "marked"));
  check_int("…its checks are still kept", 2, List.length(test(st, r, "marked").checks));
  check_str("no checks is broken", "broken", outcome(st, r, "empty"));
  Pipeline.fuel_limit := 10_000;
  let (st2, r2) = tree([("spin", t("let rec f = \\n: Int. f n in expect f 1 == 1"))]);
  check_str("out of fuel is broken", "broken", outcome(st2, r2, "spin"));
  Pipeline.fuel_limit := 10_000_000;
  ignore(st);
};

/* ---- quoting checks --------------------------------------------------------- */

let test_quotes = () => {
  let (st, r) =
    tree([
      ("lib", Working.dir([("clamp", t("\\lo hi x. if x < lo then lo else if hi < x then hi else x"))])),
      ("helpers", Working.dir([("same", t("\\a: Int. \\b: Int. expect a == b"))])),
      (
        "test",
        Working.dir([
          ("clamp", t("[expect lib/clamp 0 10 42 == 10,\n expect lib/clamp 0 10 (0 - 3) == 1]")),
          ("via", t("[helpers/same 1 1, helpers/same 1 2]")),
          ("arms", t("case [1, 2] of { x :: r -> expect x == 1 | [] -> expect false }")),
        ]),
      ),
    ]);
  let c = test(st, r, "test/clamp");
  check_strs("quoted as written, in order", ["expect lib/clamp 0 10 42 == 10", "expect lib/clamp 0 10 (0 - 3) == 1"],
    List.map((c: Testing.check) => c.label, c.checks));
  let v = test(st, r, "test/via");
  check_strs("a check written in another term says where", ["helpers/same", "helpers/same"],
    List.map((c: Testing.check) => Option.value(c.in_, ~default="-"), v.checks));
  check_str("…and is quoted from there", "expect a == b", List.hd(v.checks).label);
  check_str("fails on the second", "fail", outcome(st, r, "test/via"));
  /* a list case's arms are reordered by desugaring; numbering is not */
  check_str("numbered in source order", "expect x == 1", List.hd(test(st, r, "test/arms").checks).label);
};

/* ---- coverage -------------------------------------------------------------- */

let test_tested_by = () => {
  let (st, r) =
    tree([
      ("base", t("\\x: Int. x * 2")),
      ("mid", t("\\x: Int. base x + 1")),
      ("other", t("7")),
      ("test", Working.dir([("midWorks", t("expect mid 3 == 7"))])),
    ]);
  let cov = Testing.tested_by(st, r);
  let by = p => List.map(((p, _)) => String.concat("/", p), Option.value(List.assoc_opt(split(p), cov), ~default=[]));
  check_strs("a direct use", ["test/midWorks"], by("mid"));
  check_strs("through another term", ["test/midWorks"], by("base"));
  check_strs("unused", [], by("other"));
  check_strs("a test does not cover itself", [], by("test/midWorks"));
};

/* ---- reuse: a result is a function of the typed hash ---------------------------- */

let test_reuse = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let d0 = [("double", t("\\x: Int. x * 2")), ("other", t("1")), ("check", t("expect double 4 == 8"))];
  let (w1, _) = wired(st, w, d0, "one");
  let r1 = w1.head;
  ignore(Testing.results(st, r1));
  let misses = st.misses;
  let (w2, _) = wired(st, w1, Working.set_text(d0, ["other"], "2"), "two");
  let r2 = w2.head;
  check_bool("an unrelated edit reuses the result", true,
    Testing.reuse(st, ~base=r1, r2, ["check"]) == Testing.Reused);
  check_str("same result object", (test(st, r1, "check")).hash, (test(st, r2, "check")).hash);
  ignore(misses);
  let (w3, _) = wired(st, w2, Working.set_text(d0, ["double"], "\\x: Int. x + x"), "three");
  check_bool("editing what it uses reruns it", true,
    Testing.reuse(st, ~base=r2, w3.head, ["check"]) == Testing.Rerun);
  check_str("…and it still passes", "pass", outcome(st, w3.head, "check"));
  let (w4, _) = wired(st, w3, d0 @ [("check2", t("expect true"))], "four");
  check_bool("a new test is new", true, Testing.reuse(st, ~base=w3.head, w4.head, ["check2"]) == Testing.New);
};

/* ---- results belong to the wired term ---------------------------------------------- */

let test_wired = () => {
  /* the same library, with the same test, in two trees that wire its open
     name `step` differently */
  let lib = Working.dir([("t", t("expect step 1 == 2"))]);
  let (sa, ra) = tree([("step", t("\\x: Int. x + 1")), ("lib", lib)]);
  let (sb, rb) = tree([("step", t("\\x: Int. x")), ("lib", lib)]);
  let linked = (st, r) => Translate.term_at(st, Translate.at(st, Store.L_linked, r), ["lib", "t"]);
  check_bool("one linked object in both trees", true, linked(sa, ra) == linked(sb, rb));
  check_str("passes where step adds one", "pass", outcome(sa, ra, "lib/t"));
  check_str("fails where step is the identity", "fail", outcome(sb, rb, "lib/t"));
};

/* ---- history ---------------------------------------------------------------------- */

let test_history = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let d = [("inc", t("\\x: Int. x + 1")), ("note", t("1")), ("check", t("expect inc 1 == 2"))];
  let (w1, _) = wired(st, w, d, "good");
  let (w2, _) = wired(st, w1, Working.set_text(d, ["inc"], "\\x: Int. x + 2"), "break inc");
  let (w3, _) = wired(st, w2, Working.set_text(Working.set_text(d, ["inc"], "\\x: Int. x + 2"), ["note"], "2"), "unrelated");
  let h = Testing.history(st, w3.head, ["check"]);
  check_strs("one result per commit",
    ["pass", "fail", "fail"],
    List.map((m: Testing.moment) => Option.fold(~none="-", ~some=Testres.outcome_name, m.outcome), h));
  check_str("it broke at the commit that changed inc", "break inc",
    Option.fold(~none="-", ~some=(m: Testing.moment) => m.msg, Testing.broke_at(h)));
  let (w4, _) = wired(st, w3, Working.set_text(d, ["note"], "2"), "fix");
  check_bool("passing now: nothing broke", true, Testing.broke_at(Testing.history(st, w4.head, ["check"])) == None);
};

/* ---- roll-ups and the gate ------------------------------------------------------------ */

let test_rollup = () => {
  let (st, r) =
    tree([
      ("a", Working.dir([("t1", t("expect true")), ("t2", t("expect false"))])),
      ("b", Working.dir([("t3", t("expect true"))])),
    ]);
  let all = Testing.results(st, r);
  check_str("whole tree", "2✓ 1✗", Testing.show_counts(Testing.rollup(all, [])));
  check_str("one directory", "1✓ 1✗", Testing.show_counts(Testing.rollup(all, ["a"])));
  check_str("another", "1✓", Testing.show_counts(Testing.rollup(all, ["b"])));
  check_bool("the gate is closed", false, Testing.gate(all));
  check_bool("open below b", true, Testing.gate(List.filter((x: Testing.test) => List.hd(x.path) == "b", all)));
  check_bool("no tests passes the gate", true, Testing.gate([]));
  check_bool("…unless one is needed", false, Testing.gate(~need_one=true, []));
};

/* ---- the demo world's tests (what the UI opens on) ----------------------------------- */

let test_demo = () => {
  let w = Demo.world();
  let st = w.app.st;
  let root = w.app_wt.head;
  let got = List.map((x: Testing.test) => (String.concat("/", x.path), Testres.outcome_name(x.result.outcome)), Testing.results(st, root));
  let find = p => Option.value(List.assoc_opt(p, got), ~default="missing");
  List.iter(((p, o)) => Printf.printf("  %s %s\n", p, o), got);
  check_str("home page: broken again by the base upgrade and the launch", "fail", find("test/homePage"));
  check_str("slug: broken by base 2.0.0", "fail", find("test/slug"));
  check_str("excerpt", "pass", find("test/excerpt"));
  check_str("tags", "pass", find("test/tags"));
  check_str("views reaches a mark", "indeterminate", find("test/views"));
  check_str("site has a type error", "broken", find("test/site"));
  check_str("kit's own tests run in the app", "pass", find("deps/kit/listTests"));
  /* p33: property tests are library code: a seeded generator and a map */
  check_str("kit's property tests: a search tree's list is sorted", "pass", find("deps/kit/treeProps"));
  check_str("…and holds what was inserted", "pass", find("deps/kit/memberProps"));
  check_bool("forty generated cases", true,
    switch (Testing.at_path(st, root, ["deps", "kit", "treeProps"])) {
    | Some(x) => List.length(x.checks) == 40
    | None => false
    });
  let h = Testing.history(st, root, ["test", "slug"]);
  check_str("slug broke at the base upgrade", "base 2.0.0: excerpts on the home page",
    Option.fold(~none="-", ~some=(m: Testing.moment) => m.msg, Testing.broke_at(h)));
  let h = Testing.history(st, root, ["test", "homePage"]);
  List.iter((m: Testing.moment) => Printf.printf("  %s: %s\n", m.msg, Option.fold(~none="-", ~some=Testres.outcome_name, m.outcome)), h);
};

let suites = [
  (
    "p37 tests",
    [
      Alcotest.test_case("expect", `Quick, test_expect),
      Alcotest.test_case("outcomes", `Quick, test_outcomes),
      Alcotest.test_case("checks quoted from the text", `Quick, test_quotes),
      Alcotest.test_case("tested by: derived from refs", `Quick, test_tested_by),
      Alcotest.test_case("a result is reused until what it uses changes", `Quick, test_reuse),
      Alcotest.test_case("results belong to the wired term", `Quick, test_wired),
      Alcotest.test_case("history and where it broke", `Quick, test_history),
      Alcotest.test_case("roll-ups and the gate", `Quick, test_rollup),
      Alcotest.test_case("the demo world's tests", `Quick, test_demo),
    ],
  ),
];
