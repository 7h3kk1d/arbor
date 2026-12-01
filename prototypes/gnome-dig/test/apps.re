/* p34: apps — the host recognises an app by type, runs it, reads its view */

open P37_substrate;

let check_str = (msg, a, b) => Alcotest.(check(string))(msg, a, b);
let check_strs = (msg, a, b) => Alcotest.(check(list(string)))(msg, a, b);
let check_bool = (msg, a, b) => Alcotest.(check(bool))(msg, a, b);
let check_int = (msg, a, b) => Alcotest.(check(int))(msg, a, b);

let t = s => Working.Text(s);
let host = List.map(((n, s)) => (n, t(s)), Host.decls);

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

let typed = (st, root, path) =>
  Option.get(Translate.term_at(st, Translate.at(st, Store.L_typed, root), String.split_on_char('/', path)));

let counter = n =>
  "{ init = " ++ n ++ ",\n  update = \\m: Msg. \\n: Int. case m of { Inc -> n + 1 | Dec -> n - 1 },\n"
  ++ "  view = \\n: Int. host/Node.El \"p\" [host/Attr.OnClick Msg.Inc] [host/Node.Txt (#showInt n)] }";

let tree = (st, w, extra) =>
  wired(st, w, [("host", Working.dir(host)), ("Msg", t("type Msg = Inc | Dec")), ("app", t(counter("0")))] @ extra, "");

let test_recognise = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let wt =
    tree(st, w, [
      ("notApp", t("{ init = 0, update = \\m: Int. \\n: Int. n, view = \\n: Int. n }")),
      /* the same declarations under another name are the host's Node */
      ("mine", Working.dir([("Html", t("type Html msg = Txt Text | El Text [Attr msg] [Html msg] | Canvas Int Int [Shape] | Paint Int Int [Draw]")),
                            ("Attr", t(List.assoc("Attr", Host.decls))), ("Shape", t(List.assoc("Shape", Host.decls))),
                            ("Draw", t(List.assoc("Draw", Host.decls))), ("Stop", t(List.assoc("Stop", Host.decls)))])),
      ("viaMine", t("{ init = 1, update = \\m: Int. \\n: Int. n, view = \\n: Int. mine/Html.Txt \"x\" }")),
    ]);
  check_bool("a counter is an app", true, Host.is_app(st, typed(st, wt.head, "app")));
  check_bool("a record whose view returns Int is not", false, Host.is_app(st, typed(st, wt.head, "notApp")));
  check_bool("the host's Node renamed is still the host's Node", true, Host.is_app(st, typed(st, wt.head, "viaMine")));
};

let test_run = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let wt = tree(st, w, [("script", t("[Msg.Inc, Msg.Inc, Msg.Dec]"))]);
  let a = Result.get_ok(Host.load(st, typed(st, wt.head, "app")));
  let msgs =
    switch (Store.get(st, Option.get(Translate.term_at(st, Translate.at(st, Store.L_value, wt.head), ["script"])))) {
    | Some(Store.Value(Value.List(ms))) => ms
    | _ => []
    };
  check_strs("each model on the way", ["0", "1", "2", "1"], List.map(((_, m)) => Value.show(m), Host.run(st, a, msgs)));
  let v = Host.node(Host.view_value(st, a, Value.Nat(5)));
  check_str("the view as text", "<p onclick=`Inc {}> 5", Host.render_text(v));
  /* the message a click sends is a value: applying it is the update */
  switch (v) {
  | Host.El(_, [Host.OnClick(m)], _) => check_str("clicking increments", "6", Value.show(Host.step(st, a, Value.Nat(5), m)))
  | _ => Alcotest.fail("no click handler")
  };
};

/* p37, after phase 11: using an app as a person does */
let test_use = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let form =
    "{ init = {n = 0, name = \"\"},\n"
    ++ "  update = \\m: Msg2. \\s: {n: Int, name: Text}. case m of { Add -> {s with n = s.n + 1} | Name t -> {s with name = t} },\n"
    ++ "  view = \\s: {n: Int, name: Text}. host/Node.El \"div\" [] [host/Node.Txt (\"count \" ++ #showInt s.n), "
    ++ "host/Node.El \"button\" [host/Attr.OnClick Msg2.Add] [host/Node.Txt \"Add one\"], "
    ++ "host/Node.El \"input\" [host/Attr.Title \"your name\", host/Attr.Value s.name, host/Attr.OnInput (\\t: Text. Msg2.Name t)] [], "
    ++ "host/Node.Txt (\"hello \" ++ s.name)] }";
  let wt = tree(st, w, [("Msg2", t("type Msg2 = Add | Name Text")), ("form", t(form))]);
  let a = Result.get_ok(Host.load(st, typed(st, wt.head, "form")));
  let o = Use.run(st, a, ["click Add", "click add one", "type name Ada", "expect count 2", "expect hello Ada", "expect-no count 3"]);
  check_int("every gesture worked", 0, o.failed);
  check_str("the view as a user sees it", "count 2  [Add one]  ⟨1 your name: Ada⟩  hello Ada", Use.show(Host.node(Host.view_value(st, a, o.model))));
  let o = Use.run(st, a, ["click Remove", "type 2 x", "expect count 9"]);
  check_int("a button, a box and a check that are not there", 3, o.failed);
  check_bool("…saying what there is", true, List.exists(l => Use.contains(l, "the buttons are: [Add one]"), o.said));
};

/* p37, after phase 12: a person's session, recorded as gestures (the play
   page's report), replays to the same model; two buttons with one label are
   told apart, and a box is named by its title */
let test_recorded_gestures = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let form =
    "{ init = {n = 0, name = \"\"},\n"
    ++ "  update = \\m: Msg2. \\s: {n: Int, name: Text}. case m of { Add -> {s with n = s.n + 1} | Sub -> {s with n = s.n - 1} | Name t -> {s with name = t} },\n"
    ++ "  view = \\s: {n: Int, name: Text}. host/Node.El \"div\" [] [host/Node.Txt (\"count \" ++ #showInt s.n), "
    ++ "host/Node.El \"button\" [host/Attr.OnClick Msg2.Add] [host/Node.Txt \"go\"], "
    ++ "host/Node.El \"button\" [host/Attr.OnClick Msg2.Sub] [host/Node.Txt \"go\"], "
    ++ "host/Node.El \"input\" [host/Attr.Title \"your name\", host/Attr.Value s.name, host/Attr.OnInput (\\t: Text. Msg2.Name t)] []] }";
  let wt = tree(st, w, [("Msg2", t("type Msg2 = Add | Sub | Name Text")), ("form", t(form))]);
  let a = Result.get_ok(Host.load(st, typed(st, wt.head, "form")));
  /* what a person did: the first "go", the second "go" twice, typed a name */
  let m = ref(a.init);
  let gs = ref([]);
  let click = i => {
    gs := gs^ @ [Option.get(Use.gesture_of_click(st, a, m^, i))];
    switch (Use.resolve(st, a, m^, List.nth(gs^, List.length(gs^) - 1))) {
    | Use.AClick(j, msg) =>
      check_int("the gesture names the button clicked", i, j);
      m := Host.step(st, a, m^, msg);
    | _ => Alcotest.fail("not a click")
    };
  };
  click(0);
  click(1);
  click(1);
  let g = Option.get(Use.gesture_of_type(st, a, m^, 0, "Ada Lovelace"));
  check_str("a box by its title", "type \"your name\" Ada Lovelace", g);
  check_strs("the second of two buttons with one label", ["click go", "click go#2", "click go#2"], gs^);
  let o = Use.run(st, a, gs^ @ [g, "expect count -1", "tick 3"]);
  check_int("the replay reaches the same view (no timer: tick fails)", 1, o.failed);
  check_str("…and the same model", "{n = -1, name = \"Ada Lovelace\"}", Value.show(o.model));
};

/* p37, after phase 13: the text view shows selection, and leaves out what a
   person cannot see (a stylesheet, a hidden element) */
let test_view_selection_hidden = () => {
  let el = (tag, attrs, ks) => Host.El(tag, attrs, ks);
  let v =
    el("div", [], [
      el("style", [], [Host.Txt(".tab { color: red }")]),
      el("button", [Host.Class("tab selected"), Host.OnClick(Value.Nat(0))], [Host.Txt("Rows")]),
      el("button", [Host.Class("tab"), Host.OnClick(Value.Nat(1))], [Host.Txt("Columns")]),
      el("div", [Host.Style("display", "none")], [el("button", [Host.OnClick(Value.Nat(2))], [Host.Txt("Secret")])]),
      el("td", [Host.Class("selected")], [Host.Txt("36")]),
    ]);
  check_str("selected marked, hidden and style left out", "  [Rows] (selected)\n  [Columns]\n    36 (selected)", Use.show(v));
  check_int("a hidden button is not a control", 2, List.length(Use.controls(v)));
};

let test_reload = () => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let wt = tree(st, w, []);
  let a = Result.get_ok(Host.load(st, typed(st, wt.head, "app")));
  /* an edit to the app that keeps its model's type: a session may keep its model */
  let wt2 = wired(st, wt, Working.set_text(wt.draft, ["app"], counter("10")), "init 10");
  let a2 = Result.get_ok(Host.load(st, typed(st, wt2.head, "app")));
  check_bool("a new app", true, a.typed != a2.typed);
  check_bool("same model type: keep the model", true, Host.same_model(a, a2));
  let wt3 =
    wired(st, wt, Working.set_text(wt.draft, ["app"],
      "{ init = \"\", update = \\m: Msg. \\s: Text. s, view = \\s: Text. host/Node.Txt s }"), "text model");
  let a3 = Result.get_ok(Host.load(st, typed(st, wt3.head, "app")));
  check_bool("another model type: restart", false, Host.same_model(a, a3));
  check_bool("models are content-addressed", true, Host.value_hash(Value.Nat(3)) == Host.value_hash(Value.Nat(3)));
};

let test_demo_apps = () => {
  let d = Demo.world();
  let st = d.app.st;
  let a =
    switch (Host.load(st, typed(st, d.app_wt.head, "play/seeds/app"))) {
    | Ok(a) => a
    | Error(why) => Alcotest.failf("seeds: %s", why)
    };
  let after_left = Host.step(st, a, a.init, Value.Inj("Key", Value.record([("_0", Value.Text("ArrowLeft"))])));
  check_str("a key moves the basket", "65",
    switch (after_left) {
    | Value.Record(fs) => Value.show(List.assoc("basket", fs))
    | _ => "?"
    });
  check_int("two subscriptions: a tick and the keys", 2, List.length(Host.subs(st, a, a.init)));
  /* passing tests are not enough: the scripted tests passed while the views
     named an unwired host (only update was exercised) */
  List.iter(
    p =>
      check_str(p ++ " is complete", "complete", {
        let r = Report.term(st, d.app_wt.draft, d.app_wt.head, String.split_on_char('/', p));
        r.status == Report.Complete ? "complete" : Report.to_line(r);
      }),
    ["play/seeds/app", "play/counter/app", "play/seeds/test", "play/counter/test"],
  );
  switch (Host.node(Host.view_value(st, a, a.init))) {
  | Host.El("div", _, [Host.Canvas(200, 200, shapes), _]) => check_int("four shapes", 4, List.length(shapes))
  | n => Alcotest.failf("unexpected view: %s", Host.render_text(n))
  };
};

let test_deep_recursion = () => {
  /* p34: the VM's control stack is data: a non-tail recursion a million
     deep, and a tail loop of four million steps */
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let wt =
    wired(st, w, [
      ("deep", t("let rec count = \\n: Int. if n == 0 then 0 else 1 + count (n - 1) in count 1000000")),
      ("loop", t("let rec loop = \\n: Int. \\acc: Int. if n == 0 then acc else loop (n - 1) (acc + 1) in loop 4000000 0")),
    ], "");
  let v = p => Store.show_obj(Option.get(Store.get(st, Option.get(Translate.term_at(st, Translate.at(st, Store.L_value, wt.head), [p])))));
  check_str("deep", "1000000", v("deep"));
  check_str("loop", "4000000", v("loop"));
};

let suites = [
  (
    "p34 apps",
    [
      Alcotest.test_case("an app is recognised by type", `Quick, test_recognise),
      Alcotest.test_case("run, view, click", `Quick, test_run),
      Alcotest.test_case("p37: use an app as a person does", `Quick, test_use),
      Alcotest.test_case("p37: a recorded session replays", `Quick, test_recorded_gestures),
      Alcotest.test_case("p37: the view shows selection, not what is hidden", `Quick, test_view_selection_hidden),
      Alcotest.test_case("an edit keeps the model when its type is unchanged", `Quick, test_reload),
      Alcotest.test_case("the demo's seed catcher", `Quick, test_demo_apps),
      Alcotest.test_case("deep and long recursion", `Quick, test_deep_recursion),
    ],
  ),
];
