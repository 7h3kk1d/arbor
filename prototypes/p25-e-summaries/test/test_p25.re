open P25_substrate;

/* ---- helpers ------------------------------------------------------------ */

let ok_step = (what, s: Pipeline.step) =>
  if (s.failed) {
    Alcotest.failf("%s failed", what);
  };

/* Run one expression through every level in a given context. */
type levels = {
  text: Hash.t,
  cst: Hash.t,
  stree: Hash.t,
  named: Hash.t,
  esummary: Hash.t,
  structure: Hash.t,
  linked: Hash.t,
  value: Hash.t,
  li: Pipeline.link_info,
};

let chain = (~ctx=[], st, src) => {
  let text = Pipeline.text(st, src);
  let cst = Pipeline.parse(st, text);
  ok_step("parse " ++ src, cst);
  let stree = Pipeline.strip(st, cst.output);
  let named = Pipeline.desugar(st, stree.output);
  let esummary = Pipeline.summarise(st, named.output);
  let structure = Pipeline.shape(st, esummary.output);
  let (linked, li) = Pipeline.link(st, Context.of_list(ctx), esummary.output);
  ok_step("link " ++ src, linked);
  let value = Pipeline.eval(st, linked.output);
  {
    text,
    cst: cst.output,
    stree: stree.output,
    named: named.output,
    esummary: esummary.output,
    structure: structure.output,
    linked: linked.output,
    value: value.output,
    li,
  };
};

let show = (st, h) =>
  switch (Store.get(st, h)) {
  | Some(o) => Store.show_obj(o)
  | None => "<missing>"
  };

let hash = Alcotest.testable(Fmt.string, Hash.equal);
let same = (msg, a, b) => Alcotest.check(hash, msg, a, b);
let differ = (msg, a, b) =>
  if (Hash.equal(a, b)) {
    Alcotest.failf("%s: expected different hashes", msg);
  };

let value_is = (st, expected, h) =>
  Alcotest.(check(string))("value", expected, show(st, h));

/* A linked term for a library definition, in an empty context. */
let def = (~ctx=[], st, src) => chain(~ctx, st, src).linked;

/* ---- convergence, one level at a time --------------------------------- */

let test_layout_converges_at_stree = () => {
  let st = Store.create();
  let a = chain(st, "f x 3");
  let b = chain(st, "-- a comment\nf   x\n   3  ");
  differ("text", a.text, b.text);
  differ("cst is lossless", a.cst, b.cst);
  same("syntax tree", a.stree, b.stree);
};

let cst_of = s =>
  switch (Syntax.parse(s)) {
  | Ok(r) => r
  | Error(_) => Alcotest.failf("no parse: %s", s)
  };

let test_cst_is_lossless = () =>
  List.iter(
    s => Alcotest.(check(string))("print . parse", s, Cst.print(cst_of(s))),
    [
      "f x 3",
      "  -- leading comment\n\tf   x\n   3  -- trailing\n",
      "\\f  x .  f ( f x )",
      "let d x = x + x in twice d 3",
      "if 1<2 then [ 1 ,2,3 ] else []",
      "( + ) 1 2 :: 007 :: []",
    ],
  );

let test_cst_prints_as_a_tree = () => {
  Alcotest.(check(string))(
    "tokens and trivia",
    "(app (app f (var (ws ·) x)) (nat (ws ·) 3))",
    Cst.show(cst_of("f x 3")),
  );
  Alcotest.(check(string))(
    "trailing comment hangs off the root",
    "(root (paren \"(\" f \")\") (ws ·) (comment \"-- hi\"))",
    Cst.show(cst_of("(f) -- hi")),
  );
};

let test_stree_prints_as_a_tree = () => {
  let st = Store.create();
  let a = chain(st, "f x 3");
  let b = chain(st, "-- a comment\nf   x\n   3  ");
  let c = chain(st, "(f) (x) (3)");
  Alcotest.(check(string))("tree", "(app (app f x) 3)", show(st, a.stree));
  Alcotest.(check(string))("layout gone", show(st, a.stree), show(st, b.stree));
  Alcotest.(check(string))(
    "parens kept",
    "(app (app (paren f) (paren x)) (paren 3))",
    show(st, c.stree),
  );
  let d = chain(st, "let d x = x + x in twice d 3");
  Alcotest.(check(string))(
    "sugar kept",
    "(let d (x) (infix + x x) (app (app twice d) 3))",
    show(st, d.stree),
  );
};

let test_parens_converge_at_named = () => {
  let st = Store.create();
  let a = chain(st, "f x 3");
  let b = chain(st, "((f) (x)) (3)");
  differ("syntax tree keeps parentheses", a.stree, b.stree);
  same("named", a.named, b.named);
};

let test_sugar_converges_at_named = () => {
  let st = Store.create();
  let pairs = [
    ("\\x y. x", "\\x. \\y. x"),
    ("let f x = x + 1 in f 2", "(\\f. f 2) (\\x. x + 1)"),
    ("1 + 2 * 3", "(+) 1 ((*) 2 3)"),
    ("[1, 2]", "1 :: 2 :: []"),
    ("[]", "[ ]"),
  ];
  List.iter(
    ((l, r)) => {
      let a = chain(st, l);
      let b = chain(st, r);
      same(l ++ " ~ " ++ r, a.named, b.named);
    },
    pairs,
  );
};

let test_alpha_converges_at_esummary = () => {
  let st = Store.create();
  let a = chain(st, "\\x y. x y");
  let b = chain(st, "\\a b. a b");
  differ("named keeps binder names", a.named, b.named);
  same("e-summary", a.esummary, b.esummary);
  same("linked", a.linked, b.linked);
};

let test_structure_forgets_free_names = () => {
  let st = Store.create();
  let a = chain(st, "twice double 3");
  let b = chain(st, "twice inc 3");
  differ("named", a.named, b.named);
  differ("e-summary keeps free names", a.esummary, b.esummary);
  same("structure: one shape, two dependency sets", a.structure, b.structure);
};

/* The structure forgets which free occurrences are the same variable, which
   p23's erased level (?0 ?1 ?2 vs ?0 ?1 ?1) did not. Names survive up to and
   including the e-summary; only linking merges names, and only those bound to
   one target. */
let test_names_merge_only_at_linked = () => {
  let st = Store.create();
  let one = def(st, "1");
  let add = def(st, "\\a b. a + b");
  let ctx = [
    ("f", Context.Term(add)),
    ("x", Context.Term(one)),
    ("y", Context.Term(one)),
  ];
  let a = chain(~ctx, st, "f x y");
  let b = chain(~ctx, st, "f x x");
  differ("named", a.named, b.named);
  differ("e-summary", a.esummary, b.esummary);
  Alcotest.(check(string))(
    "every free name in the e-summary",
    "□ □ □  {f ↦ [[• ·] ·], x ↦ [[· •] ·], y ↦ [· •]}",
    show(st, a.esummary),
  );
  same("structure", a.structure, b.structure);
  same("linked: x and y both name `one`", a.linked, b.linked);
  switch (Store.get(st, a.linked)) {
  | Some(Store.Linked(l)) =>
    Alcotest.(check(int))("two link entries, not three", 2, List.length(l.links));
    Alcotest.(check(option(string)))(
      "one's positions are the union of x's and y's",
      Some("[[· •] •]"),
      Option.map(Postree.show, Varmap.find(l.links, Linked.Ref(one))),
    );
  | _ => Alcotest.fail("not linked")
  };
  value_is(st, "2", a.value);
  /* unbound, the two stay apart all the way */
  let c = chain(st, "f x y");
  let d = chain(st, "f x x");
  differ("unbound: linked keeps residual names", c.linked, d.linked);
};

/* Fig. 1 of the paper: (λx. (λb. x b) x), every subexpression. */
let test_fig1_position_trees = () => {
  let n =
    Named.(Lam("x", App(Lam("b", App(Var("x"), Var("b"))), Var("x"))));
  let node = Esummary.annotate(n);
  let sh = (nd: Esummary.node) => Esummary.show(nd.summary);
  let lam_b_app = List.hd(node.kids);
  let lam_b = List.hd(lam_b_app.kids);
  let xb = List.hd(lam_b.kids);
  Alcotest.(check(string))("(c) x b", "□ □  {b ↦ [· •], x ↦ [• ·]}", sh(xb));
  Alcotest.(check(string))("(d) λb. x b", "λ[· •]. □ □  {x ↦ [• ·]}", sh(lam_b));
  Alcotest.(check(string))(
    "(λb. x b) x: λ is transparent to positions",
    "(λ[· •]. □ □) □  {x ↦ [[• ·] •]}",
    sh(lam_b_app),
  );
  Alcotest.(check(string))("(e) closed", "λ[[• ·] •]. (λ[· •]. □ □) □  {}", sh(node));
  Alcotest.(check(bool))(
    "rebuild is alpha-equal",
    true,
    Esummary.alpha_equal(n, Esummary.rebuild(node.summary)),
  );
};

let test_shadowing = () => {
  let st = Store.create();
  let a = chain(st, "\\x. \\x. x");
  let b = chain(st, "\\y. \\x. x");
  same("inner binder takes the occurrence", a.esummary, b.esummary);
  Alcotest.(check(string))("outer unused", "λ∅. λ•. □  {}", show(st, a.esummary));
};

let test_distinct_programs_converge_on_value = () => {
  let st = Store.create();
  let vs =
    List.map(
      src => chain(st, src).value,
      [
        "5",
        "2 + 3",
        "(\\x y. x + y) 2 3",
        "let x = 2 in x + 3",
        "if 1 < 2 then 5 else 0",
      ],
    );
  List.iter(v => same("value", List.hd(vs), v), vs);
  value_is(st, "5", List.hd(vs));
};

let test_lists_evaluate = () => {
  let st = Store.create();
  let a = chain(st, "[1, 1 + 1, 3]");
  value_is(st, "[1, 2, 3]", a.value);
  same("value", a.value, chain(st, "1 :: 2 :: 3 :: []").value);
};

/* ---- linking ------------------------------------------------------------ */

let test_link_refs_and_shares = () => {
  let st = Store.create();
  let double = def(st, "\\x. x + x");
  let twice = def(st, "\\f x. f (f x)");
  let ctx = [("double", Context.Term(double)), ("twice", Context.Term(twice))];
  let a = chain(~ctx, st, "twice double 3");
  value_is(st, "12", a.value);
  /* an inline lambda alpha-equal to double links to the same term */
  same("\\y. y + y is double", def(st, "\\y. y + y"), double);
  let e = chain(~ctx, st, "twice (\\y. y + y) 3");
  differ("ref vs inline differ at linked", a.linked, e.linked);
  same("but converge on value", a.value, e.value);
};

let test_reduced_context_is_stable = () => {
  let st = Store.create();
  let double = def(st, "\\x. x + x");
  let unrelated = def(st, "42");
  let base = [("double", Context.Term(double))];
  let a = chain(~ctx=base, st, "double 4");
  let hits_before = st.hits;
  let b =
    chain(~ctx=[("zzz", Context.Term(unrelated)), ...base], st, "double 4");
  differ("full context changed", a.li.info.full, b.li.info.full);
  same("reduced context did not", a.li.info.reduced, b.li.info.reduced);
  same("so the linked term did not", a.linked, b.linked);
  Alcotest.(check(bool))("and the link was a cache hit", true, st.hits > hits_before);
  /* both full contexts are recorded as provenance of the one linked term */
  let fulls =
    List.filter_map(
      (e: Store.edge) =>
        e.proc == "link" ? Option.map((c: Store.ctx_info) => c.full, e.ctx) : None,
      Store.edges_into(st, a.linked),
    );
  Alcotest.(check(int))("two provenance edges", 2, List.length(fulls));
};

let test_unbound_stays_free_and_is_stored_failure = () => {
  let st = Store.create();
  let a = chain(st, "f 1");
  Alcotest.(check(string))("linked keeps the name", "?f 1", show(st, a.linked));
  Alcotest.(check(bool))("eval is a stored failure", true, Store.is_failure(st, a.value));
  Alcotest.(check(bool))(
    "with an edge to it",
    true,
    List.exists((e: Store.edge) => e.proc == "eval", Store.edges_into(st, a.value)),
  );
};

let test_parse_failure_is_stored = () => {
  let st = Store.create();
  let th = Pipeline.text(st, "\\x x");
  let s = Pipeline.parse(st, th);
  Alcotest.(check(bool))("failed", true, s.failed);
  Alcotest.(check(string))(
    "message",
    "failed: 1:5 expected '.' after the parameters, found end of input",
    show(st, s.output),
  );
  let again = Pipeline.parse(st, th);
  Alcotest.(check(bool))("memoised like a success", true, again.hit);
};

let test_open_dependency_propagates = () => {
  let st = Store.create();
  let inc = def(st, "\\n. n + step");
  Alcotest.(check(list(string)))("inc is open", ["step"], Store.free_closure(st, inc));
  /* linking to it without step leaves the user open in step */
  let a = chain(~ctx=[("inc", Context.Term(inc))], st, "inc 10");
  Alcotest.(check(list(string)))(
    "propagated up",
    ["step"],
    Store.free_closure(st, a.linked),
  );
  Alcotest.(check(bool))("not evaluable", true, Store.is_failure(st, a.value));
  /* binding step in the user's context fills the dependency: injection */
  let one = def(st, "1");
  let hundred = def(st, "100");
  let b =
    chain(
      ~ctx=[("inc", Context.Term(inc)), ("step", Context.Term(one))],
      st,
      "inc 10",
    );
  let c =
    chain(
      ~ctx=[("inc", Context.Term(inc)), ("step", Context.Term(hundred))],
      st,
      "inc 10",
    );
  value_is(st, "11", b.value);
  value_is(st, "110", c.value);
  same("same named term", b.named, c.named);
  differ("different linked terms", b.linked, c.linked);
  /* the direct context is identical in both -- {inc -> the same open term} --
     so it cannot be the memo key; only the transitive one tells them apart */
  same("direct contexts agree", b.li.info.direct, c.li.info.direct);
  differ("transitive contexts do not", b.li.info.reduced, c.li.info.reduced);
  /* direct vs transitive reduced contexts */
  Alcotest.(check(list(string)))("direct", ["inc"], Context.names(b.li.direct));
  Alcotest.(check(list(string)))(
    "transitive",
    ["inc", "step"],
    Context.names(b.li.reduced),
  );
  /* the instantiated dependency is its own linked object, with an edge */
  let inst =
    List.filter((e: Store.edge) => e.proc == "instantiate", Store.edges_from(st, inc));
  Alcotest.(check(int))("two instantiations of inc", 2, List.length(inst));
};

let test_same_name_unifies = () => {
  let st = Store.create();
  let inc = def(st, "\\n. n + step");
  let dec = def(st, "\\n. n - step");
  let five = def(st, "5");
  let a =
    chain(
      ~ctx=[
        ("inc", Context.Term(inc)),
        ("dec", Context.Term(dec)),
        ("step", Context.Term(five)),
      ],
      st,
      "dec (inc (inc step))",
    );
  /* one `step` everywhere: 5 + 5 + 5 - 5 */
  value_is(st, "10", a.value);
};

let test_rename_entry = () => {
  let st = Store.create();
  let a = chain(~ctx=[("x", Context.Var("y"))], st, "x + 1");
  Alcotest.(check(string))("renamed", "(+) ?y 1", show(st, a.linked));
  let inc = def(st, "\\n. n + step");
  /* a rename applies inside an open dependency too */
  let b =
    chain(
      ~ctx=[("inc", Context.Term(inc)), ("step", Context.Var("delta"))],
      st,
      "inc 1",
    );
  Alcotest.(check(list(string)))("now open in delta", ["delta"], Store.free_closure(st, b.linked));
};

let test_cyclic_context_fails = () => {
  let st = Store.create();
  let f = def(st, "\\n. g n");
  let named = {
    let s = Pipeline.parse(st, Pipeline.text(st, "g 1"));
    let n = Pipeline.desugar(st, Pipeline.strip(st, s.output).output).output;
    Pipeline.summarise(st, n).output;
  };
  /* g bound to a term that needs g */
  let (s, _) = Pipeline.link(st, Context.of_list([("g", Context.Term(f))]), named);
  Alcotest.(check(bool))("link failed", true, s.failed);
};

/* ---- workspace ---------------------------------------------------------- */

let test_seed_workspace = () => {
  let st = Store.create();
  let ws = Seed.workspace;
  let run = (c, k) => Option.get(Workspace.run(st, ws, c, k));
  let value = ch =>
    switch (ch.Workspace.value) {
    | Some(s) => show(st, s.output)
    | None => "<none>"
    };
  List.iter(
    k => Alcotest.(check(string))("main/" ++ k, "12", value(run("main", k))),
    ["a", "b", "c", "d", "e"],
  );
  Alcotest.(check(string))("main/f", "5", value(run("main", "f")));
  Alcotest.(check(string))("main/g", "11", value(run("main", "g")));
  Alcotest.(check(string))("fig1/xy", "2", value(run("fig1", "xy")));
  Alcotest.(check(string))("fig1/xx", "2", value(run("fig1", "xx")));
  Alcotest.(check(list(string)))("fig1/open", ["g"], run("fig1", "open").open_names);
  Alcotest.(check(string))("alt/g", "110", value(run("alt", "g")));
  Alcotest.(check(list(string)))("alt/x open", ["extra"], run("alt", "x").open_names);
  let lib = Option.get(Workspace.find_canvas(ws, "lib"));
  Alcotest.(check(list(string)))(
    "lib's context is not closed",
    ["step"],
    Workspace.canvas_open_names(st, ws, lib),
  );
  let main = Option.get(Workspace.find_canvas(ws, "main"));
  Alcotest.(check(list(string)))("main's is", [], Workspace.canvas_open_names(st, ws, main));
};

let test_live_cell_cycle_reported = () => {
  let st = Store.create();
  let ws: Workspace.t = [
    {
      id: "c",
      name: "c",
      context: [("a", Workspace.Cell("c", "a")), ("b", Workspace.Cell("c", "b"))],
      cells: [
        {id: "a", label: "a", text: "b + 1"},
        {id: "b", label: "b", text: "a + 1"},
        {id: "k", label: "k", text: "2"},
      ],
    },
  ];
  let a = Option.get(Workspace.run(st, ws, "c", "a"));
  Alcotest.(check(list(string)))(
    "a needs itself through b: reported against a",
    ["a"],
    List.map(fst, a.problems),
  );
  Alcotest.(check(list(string)))("and a is left open", ["a"], a.open_names);
  /* k needs neither, so the cycle is not reported against it */
  let k = Option.get(Workspace.run(st, ws, "c", "k"));
  Alcotest.(check(int))("k unaffected", 0, List.length(k.problems));
  switch (k.value) {
  | Some(s) => Alcotest.(check(string))("k evaluates", "2", show(st, s.output))
  | None => Alcotest.fail("no value")
  };
};

/* ---- worktree join ----------------------------------------------------- */

let fig1_entries = e =>
  Worktree.joined(e, Option.get(Workspace.find_canvas(e.Workspace.ws, "fig1")));

let entry = (es: list(Worktree.entry), n) =>
  List.find((en: Worktree.entry) => en.name == n, es);

let test_worktree_join = () => {
  let e = Workspace.create(Store.create());
  ignore(Workspace.update(e, Seed.workspace));
  let es = fig1_entries(e);
  Alcotest.(check(list(string)))(
    "every free name in the worktree",
    ["f", "g", "k", "x", "y"],
    List.map((en: Worktree.entry) => en.name, es),
  );
  let x = entry(es, "x");
  Alcotest.(check(list(string)))(
    "x occurs in three cells",
    ["xy", "xx", "open"],
    List.map(fst, x.uses),
  );
  Alcotest.(check(string))(
    "joined: one branch per cell, then the cell's own tree",
    "[· [[· •] ·] [[· •] •] [[· [· [· •]]] ·]]",
    Postree.show(x.joined),
  );
  Alcotest.(check(string))(
    "k is the worktree's own",
    "local paper",
    Worktree.show_classification(entry(es, "k").classification),
  );
  Alcotest.(check(string))(
    "x is bound elsewhere",
    "lib/one",
    Worktree.show_classification(x.classification),
  );
  Alcotest.(check(string))(
    "g is not bound",
    "unbound",
    Worktree.show_classification(entry(es, "g").classification),
  );
  Alcotest.(check(list(string)))(
    "residual drops local names",
    ["f", "g", "x", "y"],
    List.map((en: Worktree.entry) => en.name, Worktree.residual(es)),
  );
};

let test_worktree_edit_moves_one_branch = () => {
  let e = Workspace.create(Store.create());
  ignore(Workspace.update(e, Seed.workspace));
  let before = entry(fig1_entries(e), "x");
  let ws =
    List.map(
      (c: Workspace.canvas) =>
        c.id != "fig1"
          ? c
          : {
            ...c,
            cells:
              List.map(
                (k: Workspace.cell) =>
                  k.id == "xx" ? {...k, text: "f 3 x"} : k,
                c.cells,
              ),
          },
      Seed.workspace,
    );
  ignore(Workspace.update(e, ws));
  let after = entry(fig1_entries(e), "x");
  let branches = (en: Worktree.entry) =>
    switch (en.joined) {
    | Postree.Kids(os) => List.map(o => Option.map(Postree.show, o), os)
    | Postree.Here => []
    };
  let b = branches(before);
  let a = branches(after);
  List.iteri(
    (i, (ob, oa)) =>
      if (i == 2) {
        Alcotest.(check(bool))("the edited cell's branch moved", true, ob != oa);
      } else {
        Alcotest.(check(option(string)))("other branches did not", ob, oa);
      },
    List.combine(b, a),
  );
};

/* ---- incrementality --------------------------------------------------- */

let set_text = (ws: Workspace.t, cid, kid, text): Workspace.t =>
  List.map(
    (c: Workspace.canvas) =>
      c.id != cid
        ? c
        : {
          ...c,
          cells:
            List.map(
              (k: Workspace.cell) => k.id == kid ? {...k, text} : k,
              c.cells,
            ),
        },
    ws,
  );

let ran_names = ran =>
  List.sort(compare, List.map(((c, k)) => c ++ "/" ++ k, ran));

let ran_is = (msg, expected, ran) =>
  Alcotest.(check(list(string)))(msg, List.sort(compare, expected), ran_names(ran));

let fresh_engine = () => {
  let e = Workspace.create(Store.create());
  let ran = Workspace.update(e, Seed.workspace);
  (e, ran);
};

let test_only_the_edit_reruns = () => {
  let (e, ran) = fresh_engine();
  Alcotest.(check(int))("first update runs every cell", 21, List.length(ran));
  let ws = set_text(Seed.workspace, "main", "a", "twice double 4");
  ran_is("an edit nothing depends on", ["main/a"], Workspace.update(e, ws));
  ran_is("no change, nothing runs", [], Workspace.update(e, ws));
};

let test_cutoff_at_unchanged_link = () => {
  let (e, _) = fresh_engine();
  let before = Option.get(Workspace.chain(e, ("lib", "double")));
  let ws = set_text(Seed.workspace, "lib", "double", "\\x. x + x  -- doubled");
  ran_is("a comment edit stops at the edited cell", ["lib/double"], Workspace.update(e, ws));
  let after = Option.get(Workspace.chain(e, ("lib", "double")));
  differ("new cst", before.cst.output, after.cst.output);
  Alcotest.(check(option(hash)))(
    "same linked term, so no dependent re-ran",
    Workspace.linked_of(before),
    Workspace.linked_of(after),
  );
};

let test_changes_propagate_to_needers = () => {
  let (e, _) = fresh_engine();
  let ws = set_text(Seed.workspace, "lib", "double", "\\x. x * 2");
  ran_is(
    "only cells that need double",
    ["lib/double", "main/a", "main/b", "main/c"],
    Workspace.update(e, ws),
  );
  let ws = set_text(ws, "lib", "one", "2");
  ran_is(
    "step is needed through inc: main/f and main/g, not alt; fig1 binds x, y",
    ["lib/one", "main/f", "main/g", "fig1/xy", "fig1/xx", "fig1/open"],
    Workspace.update(e, ws),
  );
  let g = Option.get(Workspace.chain(e, ("main", "g")));
  Alcotest.(check(string))("new value", "12", show(e.st, Option.get(g.value).output));
};

let test_context_change_reruns_canvas = () => {
  let (e, _) = fresh_engine();
  let ws =
    List.map(
      (c: Workspace.canvas) =>
        c.id == "main"
          ? {...c, context: c.context @ [("zzz", Workspace.Cell("lib", "one"))]} : c,
      Seed.workspace,
    );
  let hits = e.st.hits;
  let ran = Workspace.update(e, ws);
  Alcotest.(check(int))("every main cell, nothing else", 9, List.length(ran));
  Alcotest.(check(bool))(
    "all of them only main",
    true,
    List.for_all(((c, _)) => c == "main", ran),
  );
  Alcotest.(check(bool))("and their links were memo hits", true, e.st.hits > hits);
};

let test_removing_a_live_cell = () => {
  let (e, _) = fresh_engine();
  let ws =
    List.map(
      (c: Workspace.canvas) =>
        c.id == "lib"
          ? {...c, cells: List.filter((k: Workspace.cell) => k.id != "one", c.cells)}
          : c,
      Seed.workspace,
    );
  ran_is(
    "its needers re-run",
    ["main/f", "main/g", "fig1/xy", "fig1/xx", "fig1/open"],
    Workspace.update(e, ws),
  );
  let g = Option.get(Workspace.chain(e, ("main", "g")));
  Alcotest.(check(list(string)))("step is now a problem", ["step"], List.map(fst, g.problems));
  Alcotest.(check(list(string)))("and open", ["step"], g.open_names);
};

/* After any sequence of edits, the engine agrees with a fresh build. Edits
   are confined to lib and main, whose live references cannot form a cycle:
   cycle-breaking depends on run order, so a fresh build may legitimately
   break a cycle elsewhere. */
let edit_pool = [
  "1",
  "2",
  "\\x. x + x",
  "\\x. x * 2",
  "\\n. n + step",
  "twice double 3",
  "twice inc 3 -- c",
  "inc 10",
  "x +",
  "step",
  "double one",
  "\\f x. f (f x)",
];

let edit_cells = [
  ("lib", "double"),
  ("lib", "twice"),
  ("lib", "inc"),
  ("lib", "one"),
  ("main", "a"),
  ("main", "f"),
  ("main", "g"),
];

let prop_incremental_agrees =
  QCheck.Test.make(
    ~name="incremental updates agree with a fresh build",
    ~count=60,
    QCheck.(list_size(Gen.int_range(1, 6), pair(int_bound(6), int_bound(11)))),
    edits => {
      let st = Store.create();
      let e = Workspace.create(st);
      ignore(Workspace.update(e, Seed.workspace));
      let ws =
        List.fold_left(
          (ws, (ci, ti)) => {
            let (c, k) = List.nth(edit_cells, ci);
            let ws = set_text(ws, c, k, List.nth(edit_pool, ti));
            ignore(Workspace.update(e, ws));
            ws;
          },
          Seed.workspace,
          edits,
        );
      let fresh = Workspace.create(st);
      ignore(Workspace.update(fresh, ws));
      let summary = (eng, k) =>
        switch (Workspace.chain(eng, k)) {
        | Some(ch) => (
            Workspace.linked_of(ch),
            Option.map((s: Pipeline.step) => s.output, ch.value),
            List.map(fst, ch.problems),
          )
        | None => (None, None, [])
        };
      List.for_all(
        k => summary(e, k) == summary(fresh, k),
        Workspace.all_keys(ws),
      );
    },
  );

/* ---- properties --------------------------------------------------------- */

/* Random closed-ish terms over a small name pool; renaming every binder
   consistently changes the named hash and never the erased one. */
let gen_named: QCheck.Gen.t(Named.t) =
  QCheck.Gen.(
    sized(
      fix((self, n) => {
        let leaf =
          oneof([
            map(i => Named.Var(List.nth(["x", "y", "f", "g"], i)), int_bound(3)),
            map(k => Named.Nat(k), int_bound(9)),
          ]);
        n <= 0
          ? leaf
          : oneof_weighted([
              (2, leaf),
              (
                2,
                map2(
                  (i, b) => Named.Lam(List.nth(["x", "y"], i), b),
                  int_bound(1),
                  self(n / 2),
                ),
              ),
              (3, map2((f, a) => Named.App(f, a), self(n / 2), self(n / 2))),
            ]);
      }),
    )
  );

let rec rename_binders = (bound: list((string, string)), t: Named.t): Named.t =>
  switch (t) {
  | Named.Var(x) =>
    switch (List.assoc_opt(x, bound)) {
    | Some(y) => Named.Var(y)
    | None => t
    }
  | Named.Lam(x, b) =>
    let y = "b" ++ string_of_int(List.length(bound)) ++ "_" ++ x;
    Named.Lam(y, rename_binders([(x, y), ...bound], b));
  | Named.App(f, a) => Named.App(rename_binders(bound, f), rename_binders(bound, a))
  | Named.If(c, a, b) =>
    Named.If(rename_binders(bound, c), rename_binders(bound, a), rename_binders(bound, b))
  | Named.Nat(_)
  | Named.Prim(_) => t
  };

let es_hash = t => Store.hash_obj(Store.Esummary(Esummary.summarise(t)));
let st_hash = t => Structure.hash(Esummary.summarise(t).structure);

let prop_alpha =
  QCheck.Test.make(
    ~name="alpha-renaming never moves the e-summary hash",
    ~count=300,
    QCheck.make(~print=Named.show, gen_named),
    t => es_hash(t) == es_hash(rename_binders([], t)),
  );

let prop_rebuild =
  QCheck.Test.make(
    ~name="rebuild (summarise e) is alpha-equal to e",
    ~count=300,
    QCheck.make(~print=Named.show, gen_named),
    t => Esummary.alpha_equal(t, Esummary.rebuild(Esummary.summarise(t))),
  );

/* Rename every free occurrence of x to zz. */
let rec rename_free = (x, bound, t: Named.t): Named.t =>
  switch (t) {
  | Named.Var(y) when y == x && !List.mem(x, bound) => Named.Var("zz")
  | Named.Var(_) => t
  | Named.Lam(y, b) => Named.Lam(y, rename_free(x, [y, ...bound], b))
  | Named.App(f, a) => Named.App(rename_free(x, bound, f), rename_free(x, bound, a))
  | Named.If(c, a, b) =>
    Named.If(rename_free(x, bound, c), rename_free(x, bound, a), rename_free(x, bound, b))
  | Named.Nat(_)
  | Named.Prim(_) => t
  };

let prop_free_rename =
  QCheck.Test.make(
    ~name="renaming a free variable moves the e-summary, never the structure",
    ~count=300,
    QCheck.make(~print=Named.show, gen_named),
    t => {
      let free = Named.free_names(t);
      List.for_all(
        x => {
          let t' = rename_free(x, [], t);
          st_hash(t) == st_hash(t') && es_hash(t) != es_hash(t');
        },
        free,
      );
    },
  );

let prop_roundtrip =
  QCheck.Test.make(
    ~name="reparsing a printed named term gives it back, and the cst prints the text",
    ~count=300,
    QCheck.make(~print=Named.show, gen_named),
    t =>
    switch (Syntax.parse(Named.show(t))) {
    | Ok(c) =>
      Named.of_stree(Stree.of_cst(c.body)) == t && Cst.print(c) == Named.show(t)
    | Error(_) => false
    }
  );

/* ---- the sharing ladder ------------------------------------------------ */

let contains = (s, sub) => {
  let n = String.length(sub);
  let rec go = i =>
    i + n <= String.length(s) && (String.sub(s, i, n) == sub || go(i + 1));
  go(0);
};

let seed_chains = () => {
  let e = Workspace.create(Store.create());
  ignore(Workspace.update(e, Seed.workspace));
  (e, Workspace.chains(e));
};

let titles = keys => List.map(((c, k)) => c ++ "/" ++ k, keys);

let class_of = (st, chains, l, key) =>
  List.find(
    (c: Ladder.klass) => List.mem(key, c.members),
    Ladder.classes(st, chains, l),
  );

let ladder_levels = Ladder.[Named, Esummary, Structure, Varmap, Linked, Value];

let test_ladder_classes = () => {
  let (e, chains) = seed_chains();
  let st = e.st;
  Alcotest.(check(list(string)))(
    "one structure for the twice _ 3 family",
    ["main/a", "main/b", "main/c", "main/f"],
    titles(class_of(st, chains, Ladder.Structure, ("main", "a")).members),
  );
  Alcotest.(check(list(string)))(
    "the varmap separates twice inc 3",
    ["main/a", "main/b", "main/c"],
    titles(class_of(st, chains, Ladder.Varmap, ("main", "a")).members),
  );
  Alcotest.(check(bool))(
    "the empty varmap is not a class",
    true,
    List.for_all(
      (c: Ladder.klass) => !Ladder.trivial(st, c.hash),
      Ladder.classes(st, chains, Ladder.Varmap),
    ),
  );
  Alcotest.(check(bool))(
    "a failure is not a shared object",
    true,
    Ladder.get(st, Option.get(Workspace.chain(e, ("fig1", "open"))), Ladder.Value) == None,
  );
};

let marks_at = (st, ws, chains, kind, level) =>
  List.filter(
    (m: Ladder.mark) => m.kind == kind && m.level == level,
    Ladder.marks(st, ws, chains, ladder_levels),
  );

let test_ladder_split_at_linked = () => {
  let (e, chains) = seed_chains();
  let splits = marks_at(e.st, e.ws, chains, Ladder.Split, Ladder.Linked);
  let g =
    List.find(
      (m: Ladder.mark) => List.mem([("main", "g")], m.groups),
      splits,
    );
  Alcotest.(check(list(list(string))))(
    "inc 10 falls apart at linked",
    [["main/g"], ["alt/g"]],
    List.map(titles, g.groups),
  );
  Alcotest.(check(list(string)))(
    "because step is bound differently",
    ["context: step ↦ lib/one vs alt/hundred"],
    g.why,
  );
  Alcotest.(check(bool))(
    "only linked splits",
    true,
    List.for_all(
      (m: Ladder.mark) => m.kind == Ladder.Merge || m.level == Ladder.Linked,
      Ladder.marks(e.st, e.ws, chains, ladder_levels),
    ),
  );
};

let test_ladder_merges_explained = () => {
  let (e, chains) = seed_chains();
  let st = e.st;
  let at = (kind, level, key) =>
    List.find(
      (m: Ladder.mark) => List.exists(g => List.mem(key, g), m.groups),
      marks_at(st, e.ws, chains, kind, level),
    );
  let s = at(Ladder.Merge, Ladder.Structure, ("main", "f"));
  Alcotest.(check(list(string)))(
    "structure merge: the varmaps differ",
    ["same shape; free names {double} vs {inc}"],
    s.why,
  );
  let l = at(Ladder.Merge, Ladder.Linked, ("fig1", "xy"));
  Alcotest.(check(bool))(
    "linked merge: names to one target (" ++ String.concat(" / ", l.why) ++ ")",
    true,
    contains(List.hd(l.why), "x, y ↦ lib/one"),
  );
  let v = at(Ladder.Merge, Ladder.Value, ("main", "d"));
  Alcotest.(check(bool))(
    "value merge",
    true,
    contains(List.hd(v.why), "one result: 12"),
  );
};

let test_ladder_hidden_levels_walked = () => {
  let (e, chains) = seed_chains();
  /* named hidden: a/b/c merge at the e-summary straight from the cst; the
     explanation is for the step where they actually converge */
  let ms =
    List.filter(
      (m: Ladder.mark) =>
        m.level == Ladder.Esummary && List.exists(g => List.mem(("main", "c"), g), m.groups),
      Ladder.marks(e.st, e.ws, chains, Ladder.[Text, Cst, Esummary]),
    );
  Alcotest.(check(list(string)))(
    "a~b: layout; a~c: parentheses -- the step where each converges",
    ["layout and comments only", "sugar or parentheses only"],
    (List.hd(ms)).why,
  );
};

let test_ladder_order = () => {
  let (e, chains) = seed_chains();
  let main = List.filter((ch: Workspace.chain) => ch.canvas_id == "main", chains);
  let ordered = Ladder.order(e.st, main, ladder_levels);
  Alcotest.(check(int))(
    "structure and value bars are unbroken",
    0,
    Ladder.fragments(e.st, ordered, Ladder.[Structure, Value]),
  );
  Alcotest.(check(bool))(
    "no worse than workspace order",
    true,
    Ladder.fragments(e.st, ordered, ladder_levels)
    <= Ladder.fragments(e.st, main, ladder_levels),
  );
};

let test_varmap_shared_across_shapes = () => {
  let e = Workspace.create(Store.create());
  let ws: Workspace.t = [
    {
      id: "w",
      name: "w",
      context: [],
      cells: [
        {id: "p", label: "", text: "inc 10"},
        {id: "q", label: "", text: "inc (1 + 2)"},
      ],
    },
  ];
  ignore(Workspace.update(e, ws));
  let chains = Workspace.chains(e);
  let vm = class_of(e.st, chains, Ladder.Varmap, ("w", "p"));
  Alcotest.(check(int))("one varmap", 2, List.length(vm.members));
  let st = class_of(e.st, chains, Ladder.Structure, ("w", "p"));
  Alcotest.(check(int))("two structures", 1, List.length(st.members));
  let m =
    List.find(
      (m: Ladder.mark) => m.level == Ladder.Varmap,
      Ladder.marks(e.st, e.ws, chains, ladder_levels),
    );
  Alcotest.(check(bool))(
    "explained by shape",
    true,
    contains(List.hd(m.why), "same free names in the same places"),
  );
};

let () =
  Alcotest.run(
    "p25",
    [
      (
        "levels",
        [
          Alcotest.test_case("cst is lossless", `Quick, test_cst_is_lossless),
          Alcotest.test_case("cst prints as a tree", `Quick, test_cst_prints_as_a_tree),
          Alcotest.test_case("layout converges at syntax tree", `Quick, test_layout_converges_at_stree),
          Alcotest.test_case("syntax tree prints as a tree", `Quick, test_stree_prints_as_a_tree),
          Alcotest.test_case("parens converge at named", `Quick, test_parens_converge_at_named),
          Alcotest.test_case("sugar converges at named", `Quick, test_sugar_converges_at_named),
          Alcotest.test_case("alpha converges at e-summary", `Quick, test_alpha_converges_at_esummary),
          Alcotest.test_case("structure forgets free names", `Quick, test_structure_forgets_free_names),
          Alcotest.test_case("names merge only at linked", `Quick, test_names_merge_only_at_linked),
          Alcotest.test_case("fig. 1 position trees", `Quick, test_fig1_position_trees),
          Alcotest.test_case("shadowing", `Quick, test_shadowing),
          Alcotest.test_case("programs converge on value", `Quick, test_distinct_programs_converge_on_value),
          Alcotest.test_case("lists evaluate", `Quick, test_lists_evaluate),
          Alcotest.test_case("parse failure is stored", `Quick, test_parse_failure_is_stored),
        ],
      ),
      (
        "linking",
        [
          Alcotest.test_case("refs and sharing", `Quick, test_link_refs_and_shares),
          Alcotest.test_case("reduced context is stable", `Quick, test_reduced_context_is_stable),
          Alcotest.test_case("unbound stays free", `Quick, test_unbound_stays_free_and_is_stored_failure),
          Alcotest.test_case("open dependency propagates", `Quick, test_open_dependency_propagates),
          Alcotest.test_case("same name unifies", `Quick, test_same_name_unifies),
          Alcotest.test_case("rename entry", `Quick, test_rename_entry),
          Alcotest.test_case("cyclic context fails", `Quick, test_cyclic_context_fails),
        ],
      ),
      (
        "workspace",
        [
          Alcotest.test_case("seed workspace", `Quick, test_seed_workspace),
          Alcotest.test_case("live-cell cycle reported", `Quick, test_live_cell_cycle_reported),
        ],
      ),
      (
        "worktree",
        [
          Alcotest.test_case("joined varmap", `Quick, test_worktree_join),
          Alcotest.test_case("an edit moves one branch", `Quick, test_worktree_edit_moves_one_branch),
        ],
      ),
      (
        "ladder",
        [
          Alcotest.test_case("classes", `Quick, test_ladder_classes),
          Alcotest.test_case("split at linked", `Quick, test_ladder_split_at_linked),
          Alcotest.test_case("merges explained", `Quick, test_ladder_merges_explained),
          Alcotest.test_case("hidden levels walked", `Quick, test_ladder_hidden_levels_walked),
          Alcotest.test_case("column order", `Quick, test_ladder_order),
          Alcotest.test_case("varmap shared across shapes", `Quick, test_varmap_shared_across_shapes),
        ],
      ),
      (
        "incremental",
        [
          Alcotest.test_case("only the edit re-runs", `Quick, test_only_the_edit_reruns),
          Alcotest.test_case("cutoff at an unchanged link", `Quick, test_cutoff_at_unchanged_link),
          Alcotest.test_case("changes reach their needers", `Quick, test_changes_propagate_to_needers),
          Alcotest.test_case("context change re-runs the canvas", `Quick, test_context_change_reruns_canvas),
          Alcotest.test_case("removing a live cell", `Quick, test_removing_a_live_cell),
        ],
      ),
      (
        "properties",
        List.map(
          QCheck_alcotest.to_alcotest,
          [
            prop_alpha,
            prop_rebuild,
            prop_free_rename,
            prop_roundtrip,
            prop_incremental_agrees,
          ],
        ),
      ),
    ],
  );
