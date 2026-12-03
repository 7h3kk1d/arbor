open P37_substrate;

/* ---- helpers ------------------------------------------------------------ */

let split = p => String.split_on_char('/', p);

let term = (st, h, path): Hash.t =>
  switch (Translate.term_at(st, h, split(path))) {
  | Some(t) => t
  | None => Alcotest.failf("no term %s", path)
  };

let shown = (st, h) =>
  switch (Store.get(st, h)) {
  | Some(o) => Store.show_obj(o)
  | None => "<missing>"
  };

let value = (st, h, path) =>
  shown(st, term(st, Translate.at(st, Store.L_value, h), path));

/* a value as a string: the number, or "error: <why>" */
let num = (st, root, path) =>
  switch (Fixtures.value(st, root, path)) {
  | Ok(n) => string_of_int(n)
  | Error(m) => "error: " ++ m
  };

let commits = (st, h) => Translate.history(st, h);

let nth_value = (st, h, i) => {
  let (_, v, _) = List.nth(commits(st, h), i);
  v;
};

let check_hash = (msg, a, b) => Alcotest.(check(string))(msg, a, b);
/* p31: merge commits keep their parents in order (ours first), so merging
   either way round gives the same tree in a different commit */
let check_same_tree = (msg, st, a, b) => {
  let tree = h => Working.draft_of(~froms=false, ~base=None, st, h);
  Alcotest.(check(bool))(msg ++ ": same tree", true, tree(a) == tree(b));
  Alcotest.(check(bool))(msg ++ ": different commits", true, a != b);
};
let differ = (msg, a, b) =>
  if (a == b) {
    Alcotest.failf("%s: both %s", msg, Hash.short(a));
  };
let check_str = (msg, a, b) => Alcotest.(check(string))(msg, a, b);
let check_strs = (msg, a, b) => Alcotest.(check(list(string)))(msg, a, b);
let check_int = (msg, a, b) => Alcotest.(check(int))(msg, a, b);
let check_bool = (msg, a, b) => Alcotest.(check(bool))(msg, a, b);
let starts = (msg, prefix, s) =>
  if (!String.starts_with(~prefix, s)) {
    Alcotest.failf("%s: expected %S…, got %S", msg, prefix, s);
  };
let contains = (msg, sub, s) => {
  let n = String.length(sub);
  let rec go = i =>
    i + n <= String.length(s) && (String.sub(s, i, n) == sub || go(i + 1));
  if (!go(0)) {
    Alcotest.failf("%s: %S not in %S", msg, sub, s);
  };
};

let slot = (st, root, path) =>
  switch (Translate.descend(st, root, split(path))) {
  | Some(h) => h
  | None => Alcotest.failf("no slot %s", path)
  };

/* ---- the p26 script, nested only --------------------------------------- */

open Working;

let set = (d, n, i) =>
  List.mem_assoc(n, d)
    ? List.map(((k, j)) => k == n ? (k, i) : (k, j), d) : d @ [(n, i)];

let lib1 = [
  ("double", Text("\\x. x + x")),
  ("twice", Text("\\f x. f (f x)")),
  ("inc", Text("\\n. n + step")),
  ("step", Text("1")),
];
let s1 = [("main", Text("lib/twice lib/double 3")), ("lib", dir(lib1))];
let lib2 = set(lib1, "double", Text("-- doubles its argument\n\\x.   x + x"));
let s2 = set(s1, "lib", dir(lib2));
let lib3 = set(lib2, "step", Text("2"));
let s3 = set(s2, "lib", dir(lib3));
let s4 = set(s3, "main", Text("lib/twice lib/inc 3"));
let lib5 = set(lib3, "scale", Text("\\n. n * factor"));
let s5 =
  set(s4, "lib", dir(lib5))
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

let seeded = () => {
  let st = Store.create();
  let wt =
    List.fold_left(
      (wt, (d, msg)) => Working.commit(st, {...wt, draft: d}, msg),
      Working.create(st, ~id="n", ~name="nested"),
      script,
    );
  (st, wt);
};

let one_tree = (st, draft) =>
  Working.commit(st, {...Working.create(st, ~id="t", ~name="t"), draft}, "").head;

let test_hash_deterministic = () => {
  let head = () => snd(seeded()).head;
  check_hash("two fresh stores agree", head(), head());
};

let test_init_differs_by_level = () => {
  let st = Store.create();
  differ(
    "Init@text vs Init@value",
    Store.put(st, Store.Causal(Store.L_text, Causal.Init)),
    Store.put(st, Store.Causal(Store.L_value, Causal.Init)),
  );
};

let test_message_hashed = () => {
  let st = Store.create();
  let wt = {...Working.create(st, ~id="w", ~name="w"), draft: [("one", Text("1"))]};
  differ("same edit, other message", Working.commit(st, wt, "a").head, Working.commit(st, wt, "b").head);
};

let test_root_only_edit_keeps_lib = () => {
  let (st, wt) = seeded();
  let lib_at = i => Option.get(Translate.descend(st, nth_value(st, wt.head, i), ["lib"]));
  check_hash("lib causal unchanged by commit 6", lib_at(4), lib_at(5));
  differ("lib causal moves at commit 3", lib_at(1), lib_at(2));
};

let test_lib_history_is_its_own = () => {
  let (st, wt) = seeded();
  let lib = Translate.history_at(st, Store.L_text, wt.head, ["lib"]);
  check_int("root has 6 commits", 6, List.length(Translate.history_at(st, Store.L_text, wt.head, [])));
  check_strs(
    "lib's own messages",
    ["lib and main", "reformat double", "step = 2", "open scale, filled at the root"],
    List.map((c: Translate.column) => c.msg, lib),
  );
};

let test_causal_map_preserves_messages = () => {
  let (st, wt) = seeded();
  let msgs = h => List.map(((_, _, m)) => m, commits(st, h));
  check_strs("same messages", msgs(wt.head), msgs(Translate.at(st, Store.L_value, wt.head)));
};

let test_comment_only_commit = () => {
  let (st, wt) = seeded();
  let at = (level, i) => nth_value(st, Translate.at(st, level, wt.head), i);
  let lib_ns = (level, i) =>
    Option.get(Translate.ns_of(st, Option.get(Translate.descend(st, at(level, i), ["lib"]))));
  check_hash("lib namespace converges at named", lib_ns(Store.L_named, 0), lib_ns(Store.L_named, 1));
  differ("root namespace does not (lib's causal stuttered)", at(Store.L_named, 0), at(Store.L_named, 1));
};

let test_values_over_time = () => {
  let (st, wt) = seeded();
  let vh = Translate.at(st, Store.L_value, wt.head);
  let over = path => List.map(((_, v, _)) => shown(st, term(st, v, path)), commits(st, vh));
  check_strs("main", ["12", "12", "12", "7", "7", "10"], over("main"));
  check_strs("lib/step", ["1", "1", "2", "2", "2", "2"], over("lib/step"));
};

/* p26 left lib/scale open in `factor` for main2 to fill. p30: it stays
   open until a container wires it; then main2 evaluates */
let test_open_until_wired = () => {
  let (st, wt) = seeded();
  let r = term(st, Translate.at(st, Store.L_resolved, wt.head), "lib/scale");
  check_str("factor is open in lib", "\\n. (*) n factor", shown(st, r));
  check_strs("so lib/scale is open", ["factor"], Store.free_closure(st, term(st, Translate.at(st, Store.L_linked, wt.head), "lib/scale")));
  check_bool("main2 does not evaluate", true, Option.is_some(Store.undetermined(st, term(st, Translate.at(st, Store.L_value, wt.head), "main2"))));
  let wired = Working.commit(st, {...wt, draft: Working.wire(wt.draft, ~dir=[], ~child="lib", ~name="factor", ~target="factor")}, "wire lib").head;
  check_str("wired at the root: main2", "30", value(st, wired, "main2"));
  /* the wiring is the root's: lib itself is untouched */
  check_hash("lib unchanged by its container's wiring",
    Option.get(Translate.descend(st, wt.head, ["lib"])), Option.get(Translate.descend(st, wired, ["lib"])));
};

/* every level up to linked translates a directory on its own; only wired
   (what its containers make of it) depends on where it is */
let test_compositional = () => {
  let (st, wt) = seeded();
  let wt = {...wt, draft: Working.wire(wt.draft, ~dir=[], ~child="lib", ~name="factor", ~target="factor")};
  let root = Working.commit(st, wt, "wire lib").head;
  let lib = Option.get(Translate.descend(st, root, ["lib"]));
  let alone = level => Translate.at(st, level, lib);
  let inside = level => Option.get(Translate.descend(st, Translate.at(st, level, root), ["lib"]));
  List.iter(
    level => check_hash(Store.level_name(level), alone(level), inside(level)),
    [Store.L_text, Store.L_cst, Store.L_stree, Store.L_named, Store.L_resolved, Store.L_linked],
  );
  differ("wired: its container fills it", alone(Store.L_wired), inside(Store.L_wired));
};

/* a package is one object at every level, wherever it is: grafted at two
   sites, or mounted as a plain directory */
let test_package_is_one_object = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let blog = w.v("blog", "v2");
  let root =
    Change.edit(w.app, Change.new_change(w.app, w.app_wt), d =>
      Working.add(Working.graft(d, ["other", "blog"], blog), ["plain", "blog"], Working.Sealed(Namespace.Child(blog)))
    ).head;
  List.iter(
    level =>
      List.iter(
        site =>
          check_hash(
            Store.level_name(level) ++ " at " ++ String.concat("/", site),
            Translate.at(st, level, blog),
            Option.get(Translate.descend(st, Translate.at(st, level, root), site)),
          ),
        [["deps", "blog"], ["other", "blog"], ["plain", "blog"]],
      ),
    [Store.L_named, Store.L_resolved, Store.L_linked],
  );
  let r = term(st, Translate.at(st, Store.L_resolved, root), "deps/blog/postUrl");
  check_str("resolved: a path down from blog's own root", "\\n. (*) (./deps/base/slugify n) 10", shown(st, r));
  check_str("the app's own term", "./deps/blog/postUrl 1", shown(st, term(st, Translate.at(st, Store.L_resolved, root), "viaBlog")));
};

let test_unknown_name_stays_free = () => {
  let st = Store.create();
  let h = one_tree(st, [("a", Text("b + 1"))]);
  check_strs("free", ["b"], Store.free_closure(st, term(st, Translate.at(st, Store.L_linked, h), "a")));
};

/* nothing is looked up above a directory: sub/a sees its own k, and the
   root's only through the root's wiring, which may also rename */
let test_no_upward_lookup = () => {
  let st = Store.create();
  let h = one_tree(st, [("k", Text("5")), ("sub", dir([("k", Text("7")), ("a", Text("k"))])), ("b", Text("sub/a"))]);
  check_str("sub/a sees its own k", "7", value(st, h, "sub/a"));
  let d = [("k", Text("5")), ("j", Text("9")), ("sub", dir([("a", Text("k"))]))];
  check_bool("the root's k is not found by looking up", true, Option.is_some(Store.undetermined(st, term(st, Translate.at(st, Store.L_value, one_tree(st, d)), "sub/a"))));
  check_str("wired to it", "5", value(st, one_tree(st, Working.wire(d, ~dir=[], ~child="sub", ~name="k", ~target="k")), "sub/a"));
  check_str("wired to another name", "9", value(st, one_tree(st, Working.wire(d, ~dir=[], ~child="sub", ~name="k", ~target="j")), "sub/a"));
  /* through two levels: the middle passes an unwired name up */
  let d2 = [("k", Text("5")), ("m", dir([("sub", dir([("a", Text("k + 1"))]))]))];
  check_str("an unwired name passes up", "6", value(st, one_tree(st, Working.wire(d2, ~dir=[], ~child="m", ~name="k", ~target="k")), "m/sub/a"));
  /* a cycle through wiring fails its members */
  let d3 = [("a", Text("sub/b")), ("sub", dir([("b", Text("x"))]))];
  check_bool("cycle through wiring", true,
    Option.is_some(Store.undetermined(st, term(st, Translate.at(st, Store.L_value, one_tree(st, Working.wire(d3, ~dir=[], ~child="sub", ~name="x", ~target="a"))), "a"))));
};

/* both sides wire one name differently: the merge keeps a clash with both
   choices and the base; the name fails saying so; wiring it resolves it */
let test_wiring_clash = () => {
  let p = Remote.party("p");
  let base =
    Change.new_change(p, Change.edit(p, Working.create(p.st, ~id="w", ~name="w"), _ =>
      [("k", Text("5")), ("j", Text("9")), ("sub", dir([("a", Text("k + 1"))]))]));
  let wire = (target, wt) => Change.edit(p, wt, d => Working.wire(d, ~dir=[], ~child="sub", ~name="k", ~target));
  let a = wire("k", base);
  let b = wire("j", base);
  let (m, rep) = Change.merge_into(p, a, b.head);
  check_strs("reported", ["sub/: wiring of k"], rep.conflicts);
  let root_ns = Option.get(Store.get_ns(p.st, Option.get(Translate.head_ns(p.st, m.head))));
  check_bool("kept as a clash with both sides", true,
    switch (List.assoc_opt("k", Namespace.wires_of(root_ns, "sub"))) {
    | Some(Namespace.Clash({sides: [Some("j"), Some("k")], base: None})) => true
    | _ => false
    });
  let v = shown(p.st, term(p.st, Translate.at(p.st, Store.L_value, m.head), "sub/a"));
  check_bool("the name fails, naming the choices: " ++ v, true,
    Str.string_match(Str.regexp(".*wiring conflict for k: ⚠ j | k"), v, 0));
  check_str("wiring it again resolves it", "10", value(p.st, wire("j", m).head, "sub/a"));
  check_same_tree("either way round", p.st, Merge.merge(p.st, a.head, b.head).result, Merge.merge(p.st, b.head, a.head).result);
};

/* the editor's wiring: what upward lookup found, recorded */
let test_autowire = () => {
  let p = Remote.party("p");
  let wt = Change.edit(p, Working.create(p.st, ~id="w", ~name="w"), _ =>
    [("k", Text("5")), ("m", dir([("k", Text("1")), ("sub", dir([("a", Text("k + 1")), ("b", Text("z"))]))]))]);
  let wt = Change.autowire(p, wt);
  check_str("wired at the lowest directory holding k (m's, not the root's)", "2", value(p.st, wt.head, "m/sub/a"));
  check_strs("what nothing holds stays open, at the root", ["z"],
    Translate.open_names(p.st, Translate.at(p.st, Store.L_resolved, wt.head)));
};

let test_cycle_fails_only_its_members = () => {
  let st = Store.create();
  let h = one_tree(st, [("a", Text("b")), ("b", Text("a")), ("c", Text("2 + 3"))]);
  let lh = Translate.at(st, Store.L_linked, h);
  check_bool("a fails", true, Store.is_failure(st, term(st, lh, "a")));
  check_bool("b fails", true, Store.is_failure(st, term(st, lh, "b")));
  check_str("c", "5", value(st, h, "c"));
};

let test_qualified_deep = () => {
  let st = Store.create();
  let h = one_tree(st, [("x", Text("a/b/c + 1")), ("a", dir([("b", dir([("c", Text("41"))]))]))]);
  check_str("x", "42", value(st, h, "x"));
};

let test_checkout_then_commit_is_noop = () => {
  let (st, wt) = seeded();
  let wt = Working.checkout(st, wt, wt.head);
  check_hash("head unchanged", wt.head, Working.commit(st, wt, "nothing").head);
};

let show_changes = cs =>
  List.map(
    fun
    | Translate.Added(p, _) => "+ " ++ p
    | Translate.Removed(p, _) => "- " ++ p
    | Translate.Changed(p, _, _) => "~ " ++ p
    | Translate.History_only(p, _, _) => "⟲ " ++ p
    | Translate.Regrafted(p, _, _) => "⇢ " ++ p,
    cs,
  );

let test_diff = () => {
  let (st, wt) = seeded();
  let d = (level, i) => {
    let (c, _, _) = List.nth(commits(st, wt.head), i);
    show_changes(Translate.commit_diff(st, level, c));
  };
  check_strs("2 @text", ["~ lib/double"], d(Store.L_text, 1));
  check_strs("2 @named: lib's history moved, not its namespace", ["⟲ lib/"], d(Store.L_named, 1));
  check_strs("5 @text", ["+ factor", "+ lib/scale", "+ main2"], d(Store.L_text, 4));
};

/* ---- substrate: hashing, ancestry, stubs -------------------------------- */

let test_parents_hashed_in_order = () => {
  let st = Store.create();
  let v = Store.put(st, Store.Ns(Store.L_text, Namespace.empty(ChildCausal)));
  let a = Pipeline.text(st, "a") and b = Pipeline.text(st, "b");
  let c = ps => Store.put(st, Store.Causal(Store.L_text, Causal.Commit({value: v, msg: "", change: "", parents: ps})));
  differ("[a,b] vs [b,a]", c([a, b]), c([b, a]));
};

let test_graft_is_hashed = () => {
  let st = Store.create();
  let c = Working.init(st);
  let ns = e => Store.put(st, Store.Ns(Store.L_text, Namespace.make(~wires=[], ChildCausal, [("d", e)])));
  differ("Child vs Graft of one causal", ns(Namespace.Child(c)), ns(Namespace.Graft(c)));
};

let test_ancestry_across_missing = () => {
  let (st, wt) = seeded();
  let ids = List.map(((c, _, _)) => c, commits(st, wt.head));
  let c1 = List.nth(ids, 0) and c5 = List.nth(ids, 4) and c6 = List.nth(ids, 5);
  /* a store holding only commits 5 and 6 */
  let st2 = Store.create();
  List.iter(h => ignore(Store.insert_verified(st2, h, Option.get(Store.get(st, h)))), [c5, c6]);
  let c4 = List.nth(ids, 3);
  check_bool("4 is an ancestor of 6 (named by 5)", true, Dag.is_ancestor(st2, c4, c6) == Dag.Yes);
  check_bool("1 is unknown past 4", true, Dag.is_ancestor(st2, c1, c6) == Dag.Unknown(c4));
};

let test_fetch_limits_and_forgery = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let blog2 = w.v("blog", "v2");
  check_bool("blog v2 fetched", true, Store.mem(st, blog2));
  let blog1 = w.v("blog", "v1");
  check_bool("blog v2's parent (v1) left behind: depth 1", false, Store.mem(st, blog1));
  check_bool("but named by v2", true, Dag.parents(st, blog2) == Some([blog1]));
  /* own code only: grafts are skipped */
  let q = Remote.party("q");
  let f = Remote.fetch(~into=q, ~from=[w.app], ~limits=Remote.own_code, w.app_wt.head);
  check_int("six grafts left sealed", 6, List.length(f.left_sealed));
  /* a forged object is refused */
  let liar = Remote.party("liar");
  let bad = Pipeline.text(liar.st, "\\n. n");
  Hashtbl.replace(liar.st.objects, blog2, Option.get(Store.get(liar.st, bad)));
  let r = Remote.party("r");
  let f = Remote.fetch(~into=r, ~from=[liar], ~limits=Remote.shallow, blog2);
  check_bool("forged root refused", true, f.absent == [blog2] && !Store.mem(r.st, blog2));
};

let test_no_stale_memo_after_fetch = () => {
  let w = Fixtures.world();
  let q = Remote.party("q");
  let root = w.app_wt.head;
  ignore(Remote.fetch(~into=q, ~from=[w.app], ~limits=Remote.own_code, root));
  starts("unavailable before", "error: unavailable: deps/stats/readingTime", num(q.st, root, "viaStats"));
  ignore(Remote.fetch(~into=q, ~from=[w.reg.party], ~limits=Remote.shallow, root));
  check_str("available after", "3", num(q.st, root, "viaStats"));
};

let test_no_dependency_confusion = () => {
  let w = Fixtures.world();
  let q = Remote.party("q");
  let root = w.app_wt.head;
  /* the app's code and its own deps/base (v3), and stats -- but not stats'
     own deps/base (v1) */
  ignore(Remote.fetch(~into=q, ~from=[w.app], ~limits=Remote.own_code, root));
  ignore(Remote.fetch(~into=q, ~from=[w.app], ~limits=Remote.shallow, w.v("base", "v3")));
  ignore(Remote.fetch(~into=q, ~from=[w.app], ~limits=Remote.own_code, w.v("stats", "v1")));
  let v = num(q.st, root, "viaStats");
  if (v == "4") {
    Alcotest.fail("stats' deps/base/wordCount was filled from the app's v3");
  };
  starts("viaStats fails visibly", "error:", v);
  let lstats = term(q.st, Translate.at(q.st, Store.L_linked, root), "deps/stats/readingTime");
  starts("readingTime is unavailable", "failed: unavailable: deps/base/wordCount", shown(q.st, lstats));
  check_str("direct still works", "3", num(q.st, root, "direct"));
};

/* ---- every edit is a commit --------------------------------------------- */

let test_edits_amend_one_change = () => {
  let p = Remote.party("p");
  let wt = Working.create(p.st, ~id="w", ~name="w");
  let wt = Change.edit(p, {...wt, msg: "first"}, _ => s1);
  let wt = Change.new_change(p, wt);
  let n0 = List.length(commits(p.st, wt.head));
  let wt = Change.edit(p, wt, d => Working.set_text(d, ["lib", "step"], "2"));
  let h1 = wt.head;
  let wt = Change.edit(p, wt, d => Working.set_text(d, ["lib", "step"], "3"));
  check_int("one history entry for the change", n0 + 1, List.length(commits(p.st, wt.head)));
  let ch = Option.get(wt.change);
  check_int("two versions", 2, List.length(Oplog.versions(p.log, ch)));
  check_bool("both versions stored", true, Store.mem(p.st, h1) && Store.mem(p.st, wt.head));
  /* lib conses once per change too: its commit amends */
  check_int("lib: one commit per change", 2, List.length(Translate.history_at(p.st, Store.L_text, wt.head, ["lib"])));
  check_str("value", "3", value(p.st, wt.head, "lib/step"));
  /* undo restores the previous version exactly */
  let wt = Change.undo(p, wt);
  check_hash("undo", h1, wt.head);
  check_str("value after undo", "2", value(p.st, wt.head, "lib/step"));
  let wt = Change.edit(p, wt, d => Working.set_text(d, ["main"], "lib/step"));
  check_int("still one entry", n0 + 1, List.length(commits(p.st, wt.head)));
  /* a new change is a new entry */
  let wt = Change.edit(p, Change.new_change(p, wt), d => Working.set_text(d, ["factor"], "1"));
  check_int("new change", n0 + 2, List.length(commits(p.st, wt.head)));
  let ids = List.filter_map(((_, _, c)) => c, Change.log_view(p, wt));
  check_int("each entry has its own change id", 3, List.length(List.sort_uniq(compare, ids)));
};

let test_comment_edit_amends_no_stutter = () => {
  let p = Remote.party("p");
  let wt = Change.edit(p, Working.create(p.st, ~id="w", ~name="w"), _ => s1);
  let wt = Change.new_change(p, wt);
  /* within one change: a real edit then a comment-only one */
  let wt = Change.edit(p, wt, d => Working.set_text(d, ["lib", "step"], "2"));
  let wt = Change.edit(p, wt, d => Working.set_text(d, ["lib", "double"], "-- c\n\\x. x + x"));
  check_int("lib: two commits, no stutter", 2, List.length(Translate.history_at(p.st, Store.L_text, wt.head, ["lib"])));
};

/* ---- scenarios ---------------------------------------------------------- */

/* (a) three versions of Base at once */
let test_diamond_three_versions = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let root = w.app_wt.head;
  List.iter(
    ((p, v)) => check_str(p, v, num(st, root, p)),
    [("viaBlog", "30"), ("viaStats", "3"), ("direct", "3"), ("slug", "3"),
     ("cmt", "161"), ("srch", "71"), ("log", "1005"), ("pad", "1005")],
  );
  let lh = Translate.at(st, Store.L_linked, root);
  check_hash("blog's slugify (v2) is the app's (v3): one object",
    term(st, lh, "deps/blog/deps/base/slugify"), term(st, lh, "deps/base/slugify"));
  differ("stats' wordCount (v1) is not the app's (v3)",
    term(st, lh, "deps/stats/deps/base/wordCount"), term(st, lh, "deps/base/wordCount"));
  differ("leftPad v1 and v3 differ as text",
    term(st, root, "deps/liba/deps/base/leftPad"), term(st, root, "deps/base/leftPad"));
  check_hash("but are one linked term",
    term(st, lh, "deps/liba/deps/base/leftPad"), term(st, lh, "deps/base/leftPad"));
  let ns = p => Option.get(Translate.ns_of(st, slot(st, root, p)));
  differ("base v1 vs v2", ns("deps/stats/deps/base"), ns("deps/blog/deps/base"));
  differ("base v2 vs v3", ns("deps/blog/deps/base"), ns("deps/base"));
};

/* (b) override one library's pin: comments onto base v2, search left */
let override = (w: Fixtures.world) => {
  let app = w.app;
  let wt = Change.new_change(app, w.app_wt);
  let wt = Result.get_ok(Change.open_(app, ~from=[w.reg.party], wt, ["deps", "comments"]));
  ignore(Remote.fetch(~into=app, ~from=[w.reg.party], ~limits=Remote.shallow, w.v("base", "v2")));
  Change.edit(app, {...wt, msg: "comments: escapeHtml fix"}, d =>
    Working.graft(d, ["deps", "comments", "deps", "base"], w.v("base", "v2"))
  );
};

let test_override_one_pin = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let before = w.app_wt.head;
  let wt = override(w);
  check_str("cmt uses the fix", "262", num(st, wt.head, "cmt"));
  check_str("srch untouched", "71", num(st, wt.head, "srch"));
  check_hash("search slot unchanged", slot(st, before, "deps/search"), slot(st, wt.head, "deps/search"));
  let patch = slot(st, wt.head, "deps/comments");
  check_bool("patch sits on comments v1", true, Dag.parents(st, patch) == Some([w.v("comments", "v1")]));
  check_bool("patch belongs to the change", true, Store.change_of(w.app.st, patch) == wt.change);
  check_strs("only the app has it", ["app"], Remote.who_has([w.reg.party, w.app], patch));
  /* the slot is still a graft: a patched dependency */
  let deps = Option.get(Translate.view(st, slot(st, wt.head, "deps")));
  check_bool("still a Graft", true, Namespace.find_slot(deps, "comments") == Some(Namespace.Graft(patch)));
  /* opening without editing changes nothing */
  let wt0 = Change.new_change(w.app, w.app_wt);
  let wt1 = Result.get_ok(Change.open_(w.app, wt0, ["deps", "blog"]));
  check_hash("open is a no-op", wt0.head, Change.edit(w.app, wt1, d => d).head);
};

/* (c) left-pad: base is unlisted */
let test_unlist = () => {
  let w = Fixtures.world();
  let reg = w.reg;
  let b1 = w.v("base", "v1") and b3 = w.v("base", "v3");
  let root = w.app_wt.head;
  Registry.unlist(reg, ~pkg="base");
  check_bool("base can no longer be looked up", true, Registry.lookup(reg, ~pkg="base", ~version="v1") == None);
  check_str("the app still runs", "1005", num(w.app.st, root, "log"));
  /* a teammate's fresh checkout: the app's code from the app, the rest from
     the registry, by hash */
  let mate = Remote.party("mate");
  let f = Remote.fetch(~into=mate, ~from=[w.app], ~limits=Remote.own_code, root);
  starts("before fetching deps", "error:", num(mate.st, root, "log"));
  List.iter(
    c => check_strs("who can serve " ++ Hash.short(c), ["registry", "app"], Remote.who_has([reg.party, w.app, mate], c)),
    f.left_sealed,
  );
  ignore(Remote.fetch(~into=mate, ~from=[reg.party], ~limits=Remote.shallow, root));
  List.iter(
    ((p, v)) => check_str("mate " ++ p, v, num(mate.st, root, p)),
    [("log", "1005"), ("pad", "1005"), ("direct", "3"), ("viaStats", "3")],
  );
  /* who still pins base v1, for a yank to reach */
  let r = Query.registry_reaching(reg, b1);
  List.iter(p => check_bool(p, true, List.mem(p, r)), ["liba@v1", "stats@v1", "search@v1", "comments@v1"]);
  check_bool("base itself is unlisted", false, List.exists(p => String.starts_with(~prefix="base@", p), r));
  check_strs("nothing listed pins v3", [], Query.registry_reaching(reg, b3));
};

/* (d) parseTimestamp: who still reaches the buggy version */
let test_who_reaches_old = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let root = w.app_wt.head;
  let old_text = term(st, w.v("base", "v1"), "parseTimestamp");
  check_strs(
    "paths to the old text",
    ["deps/comments/deps/base/parseTimestamp", "deps/liba/deps/base/parseTimestamp",
     "deps/search/deps/base/parseTimestamp", "deps/stats/deps/base/parseTimestamp"],
    Query.paths_to(st, root, old_text),
  );
  let old_linked = term(st, Translate.at(st, Store.L_linked, w.v("base", "v1")), "parseTimestamp");
  let users = Query.users(st, Store.L_linked, root, old_linked);
  check_bool("cmt uses it", true, List.mem("cmt", users));
  check_bool("srch uses it", true, List.mem("srch", users));
  check_bool("log does not", false, List.mem("log", users));
  /* search republishes against base v2; the app takes it */
  let search2 =
    Registry.publish(w.reg, ~pkg="search", ~version="v2",
      Fixtures.with_base(w.v("base", "v2"),
        [("applyFilters", Text("\\q. deps/base/parseQuery q + deps/base/parseTimestamp q"))]));
  ignore(Remote.fetch(~into=w.app, ~from=[w.reg.party], ~limits=Remote.shallow, search2));
  let wt = Change.edit(w.app, Change.new_change(w.app, w.app_wt), d => Working.graft(d, ["deps", "search"], search2));
  check_bool("search no longer reaches it", false,
    List.mem("deps/search/deps/base/parseTimestamp", Query.paths_to(st, wt.head, old_text)));
  check_bool("srch no longer uses it", false, List.mem("srch", Query.users(st, Store.L_linked, wt.head, old_linked)));
  check_str("srch with the fix", "72", num(st, wt.head, "srch"));
};

/* (e) upgrade a patched dependency: rebase carries the patch */
let test_upgrade_rebases_patch = () => {
  let w = Fixtures.world();
  let app = w.app;
  let wt = Change.new_change(app, override(w));
  let patch = slot(app.st, wt.head, "deps/comments");
  let change = Store.change_of(app.st, patch);
  let c2 = w.v("comments", "v2") and c3 = w.v("comments", "v3");
  ignore(Remote.fetch(~into=app, ~from=[w.reg.party], ~limits=Remote.shallow, c2));
  ignore(Remote.fetch(~into=app, ~from=[w.reg.party], ~limits=Remote.shallow, c3));
  /* onto v2 (a feature, no fix): the patch survives */
  let (wt2, r) = Change.upgrade(app, wt, ["deps", "comments"], ~onto=c2);
  check_int("one patch rewritten", 1, List.length(r.rewritten));
  let patch2 = slot(app.st, wt2.head, "deps/comments");
  check_bool("patch sits on v2", true, Dag.parents(app.st, patch2) == Some([c2]));
  check_bool("same change id", true, Store.change_of(app.st, patch2) == change);
  check_str("feature + fix", "263", num(app.st, wt2.head, "cmt"));
  /* a second party replaying the same patch gets the same commit */
  let mate = Remote.party("mate");
  ignore(Remote.fetch(~into=mate, ~from=[app], ~limits=Remote.full, patch));
  ignore(Remote.fetch(~into=mate, ~from=[w.reg.party], ~limits=Remote.full, c2));
  check_hash("convergent rebase", patch2, Rebase.rebase(mate.st, mate.log, ~head=patch, ~onto=c2).head);
  /* onto v3 (upstream took the fix): the patch drops out */
  let (wt3, r) = Change.upgrade(app, wt, ["deps", "comments"], ~onto=c3);
  check_bool("dropped", true, r.dropped == [patch]);
  check_hash("the slot is exactly upstream v3", c3, slot(app.st, wt3.head, "deps/comments"));
  check_bool("oplog records the drop", true, Oplog.dropped(app.log, Option.get(change)) == Some(c3));
  check_str("value", "263", num(app.st, wt3.head, "cmt"));
};

/* (f) merge */
let two_sides = (w: Fixtures.world, fa, fb) => {
  let mate = Remote.party("mate");
  let base = w.app_wt.head;
  ignore(Remote.fetch(~into=mate, ~from=[w.app, w.reg.party], ~limits=Remote.full, base));
  let a = Change.edit(w.app, Change.new_change(w.app, w.app_wt), fa(w.app)).head;
  let mwt = Change.on(mate, ~id="m", ~name="mate", base);
  let b = Change.edit(mate, mwt, fb(mate)).head;
  ignore(Remote.fetch(~into=w.app, ~from=[mate, w.reg.party], ~limits=Remote.full, b));
  (a, b);
};

let test_merge_disjoint_and_convergent = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let (a, b) =
    two_sides(w,
      _ => d => Working.set_text(d, ["slug"], "deps/base/slugify 2"),
      _ => d => Working.set_text(d, ["pad"], "deps/base/leftPad 6"));
  let m = Merge.merge(st, a, b);
  check_strs("no conflicts", [], m.conflicts);
  check_str("slug from a", "4", num(st, m.result, "slug"));
  check_str("pad from b", "1006", num(st, m.result, "pad"));
  check_int("two parents", 2, List.length(Option.get(Dag.parents(st, m.result))));
  check_same_tree("merge(a,b) ~ merge(b,a)", st, m.result, Merge.merge(st, b, a).result);
};

let test_merge_conflict_term = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let (a, b) =
    two_sides(w,
      _ => d => Working.set_text(d, ["direct"], "deps/base/wordCount 2"),
      _ => d => Working.set_text(d, ["direct"], "deps/base/wordCount 3"));
  let m = Merge.merge(st, a, b);
  check_strs("conflict at direct", ["direct"], m.conflicts);
  check_bool("a conflict term is committed", true, Store.is_conflict(st, term(st, m.result, "direct")));
  contains("direct fails", "conflict", num(st, m.result, "direct"));
  check_str("the rest works", "30", num(st, m.result, "viaBlog"));
  check_same_tree("either way round", st, m.result, Merge.merge(st, b, a).result);
};

let test_layout_conflict_resolves_at_syntax_tree = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let (a, b) =
    two_sides(w,
      _ => d => Working.set_text(d, ["pad"], "deps/base/leftPad  5"),
      /* after phase 6 the sides' layouts must clash on one token to stay a
         conflict: a comment above the term (the old other side) now
         combines with the spacing below it (Treemerge) */
      _ => d => Working.set_text(d, ["pad"], "deps/base/leftPad   5"));
  let m = Merge.merge(st, a, b);
  check_strs("a text conflict, kept", ["pad"], m.conflicts);
  let at = level => term(st, Translate.at(st, level, m.result), "pad");
  check_bool("conflict at text", true, Store.is_conflict(st, at(Store.L_text)));
  check_bool("conflict at cst", true, Store.is_conflict(st, at(Store.L_cst)));
  check_bool("one syntax tree", false, Store.is_conflict(st, at(Store.L_stree)));
  check_str("and a value", "1005", num(st, m.result, "pad"));
  /* both sides' text survive in the conflict */
  switch (Store.get(st, at(Store.L_text))) {
  | Some(Store.Conflict(_, {adds, removes})) =>
    check_int("two adds", 2, List.length(adds));
    check_int("one remove (the base)", 1, List.length(removes))
  | _ => Alcotest.fail("not a conflict")
  };
};

let conflict_of = (st, h) =>
  switch (Store.get(st, h)) {
  | Some(Store.Conflict(_, c)) => c
  | _ => Alcotest.failf("not a conflict: %s", shown(st, h))
  };

let test_delete_vs_modify = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let (a, b) =
    two_sides(w,
      _ => d => Working.remove(d, ["direct"]),
      _ => d => Working.set_text(d, ["direct"], "deps/base/wordCount 2"));
  let m = Merge.merge(st, a, b);
  check_strs("conflict", ["direct"], m.conflicts);
  let c = conflict_of(st, term(st, m.result, "direct"));
  check_bool("one side is absent", true, List.mem(None, c.adds));
  check_bool("the edit is a side", true, List.mem(Some(Pipeline.text(st, "deps/base/wordCount 2")), c.adds));
  check_bool("no marker objects", true, List.for_all(h => !Store.is_failure(st, h), Store.conflict_terms(c)));
  contains("direct fails", "conflict", num(st, m.result, "direct"));
  check_same_tree("either way round", st, m.result, Merge.merge(st, b, a).result);
};

/* a deletion is decided at text: against a reformat it stays a conflict
   all the way up, even though the reformat means nothing above cst */
let test_delete_vs_reformat_stays_a_conflict = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let (a, b) =
    two_sides(w,
      _ => d => Working.remove(d, ["pad"]),
      _ => d => Working.set_text(d, ["pad"], "deps/base/leftPad    5"));
  let m = Merge.merge(st, a, b);
  check_strs("conflict", ["pad"], m.conflicts);
  List.iter(
    level => {
      let h = term(st, Translate.at(st, level, m.result), "pad");
      check_bool("conflict at " ++ Store.level_name(level), true, Store.is_conflict(st, h));
      check_bool("with the removal as a side at " ++ Store.level_name(level), true,
        List.mem(None, conflict_of(st, h).adds));
    },
    [Store.L_text, Store.L_cst, Store.L_stree, Store.L_named],
  );
  starts("linking reports it", "error: conflict: removed on one side, changed on the other", num(st, m.result, "pad"));
};

let test_reformat_vs_change_resolves_at_syntax_tree = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let (a, b) =
    two_sides(w,
      _ => d => Working.set_text(d, ["pad"], "deps/base/leftPad    5"),
      _ => d => Working.set_text(d, ["pad"], "deps/base/leftPad 6"));
  let m = Merge.merge(st, a, b);
  /* after phase 6 (Treemerge): the reformatting and the change combine at
     text, as a line merge would, where before the conflict was kept at
     text and resolved at the syntax tree */
  check_strs("no conflict", [], m.conflicts);
  check_str("both kept: the layout and the change", "deps/base/leftPad    6",
    switch (Store.get(st, term(st, m.result, "pad"))) { | Some(Store.Text(s)) => s | _ => "?" });
  check_str("to the meaningful change", "1006", num(st, m.result, "pad"));
};

/* jj's example: a conflict C + (B − A), rebased from C onto D, is
   D + (B − A), with no trace of C */
let test_rebased_conflict_simplifies = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let txt = s => Pipeline.text(st, "deps/base/wordCount " ++ s);
  let (s1, s2) =
    two_sides(w,
      _ => d => Working.set_text(d, ["direct"], "deps/base/wordCount 2"),
      _ => d => Working.set_text(d, ["direct"], "deps/base/wordCount 3"));
  let m = Merge.merge(st, s1, s2);
  let conflict_h = term(st, m.result, "direct");
  /* K: on top of side 2 (direct = C), a change that sets direct to the
     conflict B + C − A, i.e. C + (B − A) */
  let k =
    Change.edit(w.app, Change.on(w.app, ~id="k", ~name="k", s2), d =>
      Working.update_at(d, ["direct"], _ => Some(Sealed(Namespace.Term(conflict_h))))
    ).head;
  /* D: from the original base, direct = D */
  let dh =
    Change.edit(w.app, Change.on(w.app, ~id="d", ~name="d", w.app_wt.head), d =>
      Working.set_text(d, ["direct"], "deps/base/wordCount 4")
    ).head;
  let r = Option.get(Merge.pick(st, ~commit=k, ~onto=dh));
  let c = conflict_of(st, term(st, r.result, "direct"));
  check_bool("adds are D and B", true, c.adds == List.sort(compare, [Some(txt("2")), Some(txt("4"))]));
  check_bool("removes are A", true, c.removes == [Some(txt("1"))]);
  check_bool("no trace of C", false, List.mem(txt("3"), Store.conflict_terms(c)));
  /* picking it back onto C's line and then resolving by hand is an edit */
  let fixed =
    Change.edit(w.app, Change.on(w.app, ~id="f", ~name="f", r.result), d =>
      Working.set_text(d, ["direct"], "deps/base/wordCount 5")
    ).head;
  check_str("resolved by editing", "15", num(st, fixed, "direct"));
};

let test_merge_regraft_fast_forwards = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let c2 = w.v("comments", "v2") and c3 = w.v("comments", "v3");
  let (a, b) =
    two_sides(w,
      _ => d => Working.graft(d, ["deps", "comments"], c2),
      _ => d => Working.graft(d, ["deps", "comments"], c3));
  let m = Merge.merge(st, a, b);
  check_hash("the later version wins", c3, slot(st, m.result, "deps/comments"));
  check_bool("as a fast-forward", true, List.mem("deps/comments", m.ffs));
};

let test_merge_inside_a_dependency = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let reg = w.reg.party;
  let opened = (p, d) =>
    Result.get_ok(Change.open_(p, ~from=[reg], {...Working.create(p.st, ~id="x", ~name="x"), draft: d}, ["deps", "comments"])).draft;
  let (a, b) =
    two_sides(w,
      p => d => Working.set_text(opened(p, d), ["deps", "comments", "render"], "\\x. deps/base/escapeHtml x"),
      p => d => Working.set_text(opened(p, d), ["deps", "comments", "helper"], "7"));
  let m = Merge.merge(st, a, b);
  check_strs("no conflicts", [], m.conflicts);
  let c = slot(st, m.result, "deps/comments");
  check_int("a merge commit inside comments' causal", 2, List.length(Option.get(Dag.parents(st, c))));
  check_str("render edit kept", "101", num(st, m.result, "cmt"));
  check_str("helper kept", "7", num(st, m.result, "deps/comments/helper"));
  let deps = Option.get(Translate.view(st, slot(st, m.result, "deps")));
  check_bool("still a graft", true, Namespace.find_slot(deps, "comments") == Some(Namespace.Graft(c)));
};

/* ---- working-tree operations for the interface ------------------------ */

let test_opened_grafts_stay_open = () => {
  let w = Fixtures.world();
  let app = w.app;
  let path = ["deps", "comments"];
  let is_open = (wt: Working.t) =>
    switch (Working.item_at(wt.draft, path)) {
    | Some(Dir({graft: true, _})) => true
    | _ => false
    };
  let wt = Result.get_ok(Change.open_(app, ~from=[w.reg.party], Change.new_change(app, w.app_wt), path));
  let wt = Change.edit(app, wt, d => Working.set_text(d, path @ ["render"], "\\x. deps/base/escapeHtml x"));
  let patch1 = slot(app.st, wt.head, "deps/comments");
  let wt = Change.new_change(app, wt);
  check_bool("open after new_change", true, is_open(wt));
  /* the next change's edit stacks a second patch on the first */
  let wt = Change.edit(app, wt, d => Working.set_text(d, path @ ["helper"], "1"));
  let patch2 = slot(app.st, wt.head, "deps/comments");
  check_bool("second patch on the first", true, Dag.parents(app.st, patch2) == Some([patch1]));
  /* and editing again in the same change amends it */
  let wt = Change.edit(app, wt, d => Working.set_text(d, path @ ["helper"], "2"));
  check_bool("amended, still on the first", true,
    Dag.parents(app.st, slot(app.st, wt.head, "deps/comments")) == Some([patch1]));
  let wt = Change.undo(app, wt);
  check_bool("open after undo", true, is_open(wt));
  check_hash("undo restored patch 2", patch2, slot(app.st, wt.head, "deps/comments"));
};

let test_rebase_change_in_progress = () => {
  let w = Fixtures.world();
  let app = w.app;
  let (_, mate_head) =
    two_sides(w, _ => d => d, _ => d => Working.set_text(d, ["pad"], "deps/base/leftPad 6"));
  /* the app is mid-change, editing slug, when the teammate's commit lands */
  let wt = Change.edit(app, Change.new_change(app, w.app_wt), d => Working.set_text(d, ["slug"], "deps/base/slugify 2"));
  let change = wt.change;
  let n = List.length(commits(app.st, wt.head));
  let (wt, r) = Change.rebase_onto(app, wt, ~onto=mate_head);
  check_int("one commit replayed", 1, List.length(r.rewritten));
  check_hash("the change now sits on the teammate's", mate_head, wt.base);
  check_bool("same change, still in progress", true, wt.change == change && wt.head != wt.base);
  check_str("slug (ours)", "4", num(app.st, wt.head, "slug"));
  check_str("pad (theirs)", "1006", num(app.st, wt.head, "pad"));
  /* editing again amends the rebased change */
  let wt = Change.edit(app, wt, d => Working.set_text(d, ["slug"], "deps/base/slugify 3"));
  check_int("still one entry on top", n + 1, List.length(commits(app.st, wt.head)));
  check_hash("on the teammate's", mate_head, Option.get(Working.first_parent(app.st, wt.head)));
};

let test_merge_into_working_tree = () => {
  let w = Fixtures.world();
  let app = w.app;
  let (a, b) =
    two_sides(w,
      _ => d => Working.set_text(d, ["slug"], "deps/base/slugify 2"),
      _ => d => Working.set_text(d, ["pad"], "deps/base/leftPad 6"));
  let wt = Change.on(app, ~id="a", ~name="a", a);
  let (wt, m) = Change.merge_into(app, wt, b);
  check_hash("the merge is the new base", m.result, wt.base);
  check_bool("nothing in progress", true, wt.head == wt.base && wt.change == None);
  check_bool("the merge is a change", true, Store.change_of(app.st, m.result) != None);
  let wt = Change.edit(app, wt, d => Working.set_text(d, ["log"], "deps/liba/log 6"));
  check_hash("the next edit sits on the merge", m.result, Option.get(Working.first_parent(app.st, wt.head)));
  check_str("both sides and the edit", "4 1006 1006",
    num(app.st, wt.head, "slug") ++ " " ++ num(app.st, wt.head, "pad") ++ " " ++ num(app.st, wt.head, "log"));
};

let test_graft_diff_and_labels = () => {
  let w = Fixtures.world();
  let app = w.app;
  let st = app.st;
  let label = h => Option.value(Registry.label(w.reg, ~st, h), ~default="?");
  check_str("v1", "comments@v1", label(w.v("comments", "v1")));
  let wt = Change.new_change(app, override(w));
  let patch = slot(st, wt.head, "deps/comments");
  check_str("a patch", "comments@v1 + 1 patch", label(patch));
  check_strs("the change shows a re-graft, not term edits",
    ["⇢ deps/comments/"], show_changes(Translate.commit_diff(st, Store.L_text, wt.head)));
  let c2 = w.v("comments", "v2");
  ignore(Remote.fetch(~into=app, ~from=[w.reg.party], ~limits=Remote.shallow, c2));
  let (wt2, _) = Change.upgrade(app, wt, ["deps", "comments"], ~onto=c2);
  check_str("rebased patch", "comments@v2 + 1 patch", label(slot(st, wt2.head, "deps/comments")));
  check_strs("upgrade diff", ["⇢ deps/comments/"], show_changes(Translate.commit_diff(st, Store.L_text, wt2.head)));
  /* adding a dependency is an added slot */
  let wt3 = Change.edit(app, Change.new_change(app, wt2), d => Working.graft(d, ["deps", "blog1"], w.v("blog", "v1")));
  check_strs("added graft", ["+ deps/blog1/"], show_changes(Translate.commit_diff(st, Store.L_text, wt3.head)));
};

let test_squash = () => {
  let p = Remote.party("p");
  let wt = Change.edit(p, {...Working.create(p.st, ~id="w", ~name="w"), msg: "first"}, _ => s1);
  let wt = Change.edit(p, Change.describe(p, Change.new_change(p, wt), "step two"), d => Working.set_text(d, ["lib", "step"], "2"));
  let below = Option.get(wt.change);
  let wt = Change.edit(p, Change.new_change(p, wt), d => Working.set_text(d, ["main"], "lib/step"));
  let n = List.length(commits(p.st, wt.head));
  let wt = Result.get_ok(Change.squash(p, wt));
  check_int("one entry fewer", n - 1, List.length(commits(p.st, wt.head)));
  let (_, _, msg) = List.nth(commits(p.st, wt.head), n - 2);
  check_str("the change below keeps its message", "step two", msg);
  check_str("with both edits", "2", value(p.st, wt.head, "main"));
  check_bool("the change below was rewritten", true, Store.change_of(p.st, wt.head) == Some(below));
  check_int("lib still one commit per change", 2, List.length(Translate.history_at(p.st, Store.L_text, wt.head, ["lib"])));
  /* squashing an edit that undoes the change below drops it */
  let wt = Change.edit(p, wt, d => Working.set_text(Working.set_text(d, ["lib", "step"], "1"), ["main"], "lib/twice lib/double 3"));
  let wt = Result.get_ok(Change.squash(p, wt));
  check_int("both gone", n - 2, List.length(commits(p.st, wt.head)));
  check_bool("recorded as dropped", true, Oplog.dropped(p.log, below) == Some(wt.head));
};

/* the UI case: a patch carried onto v3 conflicts, the resolution takes
   upstream's side in a later change, and squashing drops both */
let test_squash_resolved_patch_drops_out = () => {
  let w = Fixtures.world();
  let app = w.app;
  let path = ["deps", "comments"];
  let wt = Result.get_ok(Change.open_(app, ~from=[w.reg.party], Change.new_change(app, w.app_wt), path));
  let wt = Change.edit(app, wt, d => Working.set_text(d, path @ ["render"], "\\x. deps/base/escapeHtml x + deps/base/parseTimestamp x + 1000"));
  let patch = slot(app.st, wt.head, "deps/comments");
  let change = Store.change_of(app.st, patch);
  let wt = Change.new_change(app, wt);
  let c3 = w.v("comments", "v3");
  ignore(Remote.fetch(~into=app, ~from=[w.reg.party], ~limits=Remote.full, c3));
  let (wt, r) = Change.upgrade(app, wt, path, ~onto=c3);
  check_strs("conflict", ["render"], r.conflicts);
  /* resolve by taking upstream's text, in this (later) change */
  let up = term(app.st, c3, "render");
  let up_text = switch (Store.get(app.st, up)) { | Some(Store.Text(s)) => s | _ => "" };
  let wt = Result.get_ok(Change.open_(app, wt, path));
  let wt = Change.edit(app, wt, d => Working.set_text(d, path @ ["render"], up_text));
  let label = h => Option.value(Registry.label(w.reg, ~st=app.st, h), ~default="?");
  check_str("two commits on v3", "comments@v3 + 2 patches", label(slot(app.st, wt.head, "deps/comments")));
  let wt = Result.get_ok(Change.squash_graft(app, wt, path));
  check_hash("the slot is exactly v3", c3, slot(app.st, wt.head, "deps/comments"));
  check_bool("the patch's change dropped into v3", true, Oplog.dropped(app.log, Option.get(change)) == Some(c3));
  check_str("value", "263", num(app.st, wt.head, "cmt"));
};

/* ---- change ids are part of the commit ---------------------------------- */

let test_change_id_hashed = () => {
  let st = Store.create();
  let v = Store.put(st, Store.Ns(Store.L_text, Namespace.empty(ChildCausal)));
  let i = Working.init(st);
  let c = change => Store.put(st, Store.Causal(Store.L_text, Causal.Commit({value: v, msg: "m", change, parents: [i]})));
  differ("same content, other change", c("a-1"), c("b-1"));
};

let test_change_travels_with_the_commit = () => {
  let w = Fixtures.world();
  let app = w.app;
  let wt = Change.new_change(app, override(w));
  let patch = slot(app.st, wt.head, "deps/comments");
  let change = Store.change_of(app.st, patch);
  check_bool("the patch carries its change", true, change != None);
  let c2 = w.v("comments", "v2");
  ignore(Remote.fetch(~into=app, ~from=[w.reg.party], ~limits=Remote.full, c2));
  let (wt2, _) = Change.upgrade(app, wt, ["deps", "comments"], ~onto=c2);
  let patch2 = slot(app.st, wt2.head, "deps/comments");
  /* a teammate fetches the rebased patch: no oplog, the change is on it */
  let mate = Remote.party("mate");
  ignore(Remote.fetch(~into=mate, ~from=[app], ~limits=Remote.shallow, patch2));
  check_bool("the teammate sees the change", true, Store.change_of(mate.st, patch2) == change);
  check_bool("and it has no log of it", true, mate.log.ops == []);
};

/* p31: parents are ordered (ours first), so two parties who merge each
   other's work get the same tree in two different merge commits, not one
   shared commit as in p29/p30 */
let test_cross_merges_same_tree = () => {
  let w = Fixtures.world();
  let (a, b) =
    two_sides(w,
      _ => d => Working.set_text(d, ["slug"], "deps/base/slugify 2"),
      _ => d => Working.set_text(d, ["pad"], "deps/base/leftPad 6"));
  let m1 = Merge.merge(w.app.st, a, b).result;
  let other = Remote.party("other");
  ignore(Remote.fetch(~into=other, ~from=[w.app, w.reg.party], ~limits=Remote.full, a));
  ignore(Remote.fetch(~into=other, ~from=[w.app, w.reg.party], ~limits=Remote.full, b));
  let m2 = Merge.merge(other.st, b, a).result;
  ignore(Remote.fetch(~into=w.app, ~from=[other], ~limits=Remote.full, m2));
  check_same_tree("made elsewhere, other order", w.app.st, m1, m2);
  check_bool("ours first", true, Dag.parents(w.app.st, m1) == Some([a, b]));
  check_bool("two commits, two change ids (not a divergent change)", true,
    Store.change_of(w.app.st, m1) != Store.change_of(w.app.st, m2));
  check_bool("its change is derived from both sides", true,
    switch (Store.change_of(w.app.st, m1)) { | Some(c) => String.starts_with(~prefix="merge(", c) | None => false });
};

/* the gap the oplog-only design had: a change in progress, rebased, whose
   commits inside an opened dependency the log did not know by path */
let test_rebased_change_still_amends_inside_a_graft = () => {
  let w = Fixtures.world();
  let app = w.app;
  let path = ["deps", "comments"];
  let (_, mate_head) =
    two_sides(w, _ => d => d, _ => d => Working.set_text(d, ["pad"], "deps/base/leftPad 6"));
  let wt = Result.get_ok(Change.open_(app, ~from=[w.reg.party], Change.new_change(app, w.app_wt), path));
  let wt = Change.edit(app, wt, d => Working.set_text(d, path @ ["render"], "\\x. 1"));
  let (wt, _) = Change.rebase_onto(app, wt, ~onto=mate_head);
  let wt = Change.edit(app, wt, d => Working.set_text(d, path @ ["render"], "\\x. 2"));
  check_bool("the dependency's patch still sits on the pinned version", true,
    Dag.parents(app.st, slot(app.st, wt.head, "deps/comments")) == Some([w.v("comments", "v1")]));
  check_str("value", "2", num(app.st, wt.head, "cmt"));
};

/* ---- conflict labels, derived from history ----------------------------- */

let labels_at = (~name=?, st, root, path) => {
  let dir = List.rev(List.tl(List.rev(split(path))));
  let n = List.hd(List.rev(split(path)));
  let d = Option.get(Translate.descend(st, root, dir));
  let c = conflict_of(st, term(st, root, path));
  Labels.for_conflict(~name?, st, ~dir=d, ~name=n, c);
};

let test_labels_for_a_merge = () => {
  let w = Fixtures.world();
  let st = w.app.st;
  let (a, b) =
    two_sides(w,
      _ => d => Working.set_text(d, ["direct"], "deps/base/wordCount 2"),
      _ => d => Working.set_text(d, ["direct"], "deps/base/wordCount 3"));
  let m = Merge.merge(st, a, b);
  let (adds, removes) = labels_at(st, m.result, "direct");
  let has = (l, sub) => List.exists(x => { let n = String.length(sub); let rec go = i => i + n <= String.length(x) && (String.sub(x, i, n) == sub || go(i + 1)); go(0) }, l);
  check_bool("one side is the app's change", true, has(adds, "app-"));
  check_bool("one side is the teammate's", true, has(adds, "mate-"));
  check_bool("the base is the merge base", true, has(removes, "base: app-1"));
  /* the same conflict, carried into a later commit, keeps its labels */
  let later = Change.edit(w.app, Change.on(w.app, ~id="l", ~name="l", m.result), d => Working.set_text(d, ["slug"], "deps/base/slugify 9")).head;
  check_bool("labels follow the history, not the hash", true, labels_at(st, later, "direct") == (adds, removes));
};

let test_labels_for_a_rebased_patch = () => {
  let w = Fixtures.world();
  let app = w.app;
  let path = ["deps", "comments"];
  let wt = Result.get_ok(Change.open_(app, ~from=[w.reg.party], Change.new_change(app, w.app_wt), path));
  let wt = Change.describe(app, wt, "comments: bigger");
  let wt = Change.edit(app, wt, d => Working.set_text(d, path @ ["render"], "\\x. deps/base/escapeHtml x + deps/base/parseTimestamp x + 1000"));
  let change = Option.get(wt.change);
  let wt = Change.new_change(app, wt);
  let c3 = w.v("comments", "v3");
  ignore(Remote.fetch(~into=app, ~from=[w.reg.party], ~limits=Remote.full, c3));
  let (wt, _) = Change.upgrade(app, wt, path, ~onto=c3);
  let name = h => Registry.label(w.reg, ~st=app.st, h);
  let (adds, removes) = labels_at(~name, app.st, wt.head, "deps/comments/render");
  check_strs("sides: upstream, and the rebased change",
    List.sort(compare, ["comments@v3 (rebase destination)", change ++ " “comments: bigger” (rebased change)"]),
    List.sort(compare, adds));
  check_strs("base", ["base: what " ++ change ++ " “comments: bigger” was made on"], removes);
};

/* ---- property: a subtree means the same wherever it is mounted ---------

   For random trees T (with open names, names into children, cycles) and
   random apps around them: T mounted as a plain directory, one level or two
   down, or grafted, with the app autowired (its containers wire what they
   can), has exactly T's own resolved and linked forms. Only wired depends
   on where T is. */

module G = QCheck.Gen;

let pool = ["a", "b", "c", "x/a", "x/b", "x/y/c", "y/c", "deps/q/a", "k", "nope"];

let gen_body =
  G.(
    pair(int_range(0, 9), list_size(int_range(0, 3), oneof_list(pool)))
    >|= (((n, refs)) => String.concat(" + ", [string_of_int(n), ...refs]))
  );

/* for each directory, a few of a, b, c, k with bodies */
let gen_tree =
  G.(
    flatten_list(
      List.map(
        d => list_size(int_range(0, 3), pair(oneof_list(["a", "b", "c", "k"]), gen_body)) >|= (es => (d, es)),
        ["", "x", "x/y", "y"],
      ),
    )
  );

let draft_of_tree = t =>
  List.fold_left(
    (d, (dir, es)) => {
      let segs = dir == "" ? [] : String.split_on_char('/', dir);
      List.fold_left((d, (n, body)) => Working.set_text(d, segs @ [n], body), d, es);
    },
    [],
    t,
  );

let show_tree = t =>
  String.concat(
    "; ",
    List.map(((d, es)) => d ++ ":{" ++ String.concat(", ", List.map(((n, b)) => n ++ "=" ++ b, es)) ++ "}", t),
  );

let arb_mount =
  QCheck.make(
    ~print=((t, app, how)) => "T " ++ show_tree(t) ++ "\napp " ++ show_tree(app) ++ "\nmount " ++ string_of_int(how),
    G.(triple(gen_tree, gen_tree, int_range(0, 2))),
  );

let mounted_anywhere = ((t, app, how)) => {
  let p = Remote.party("p");
  let tree = Working.commit(p.st, {...Working.create(p.st, ~id="t", ~name="t"), draft: draft_of_tree(t)}, "t").head;
  let site = List.nth([["m"], ["x", "y", "m"], ["deps", "m"]], how);
  let entry = how == 2 ? Namespace.Graft(tree) : Namespace.Child(tree);
  let wt = Change.edit(p, Working.create(p.st, ~id="a", ~name="a"), _ =>
    Working.update_at(draft_of_tree(app), site, _ => Some(Working.Sealed(entry))));
  let root = Change.autowire(p, wt).head;
  List.for_all(
    level => Translate.descend(p.st, Translate.at(p.st, level, root), site) == Some(Translate.at(p.st, level, tree)),
    [Store.L_resolved, Store.L_linked],
  );
};

/* the generator is not vacuous: trees have open names, and some get wired */
let test_generator_makes_open_trees = () => {
  let rand = Random.State.make([|30|]);
  let opened = ref(0);
  for (_ in 1 to 50) {
    let st = Store.create();
    let t = G.generate1(~rand, gen_tree);
    let h = one_tree(st, draft_of_tree(t));
    if (Translate.open_names(st, Translate.at(st, Store.L_resolved, h)) != []) {
      incr(opened);
    };
  };
  check_bool("most trees are open", true, opened^ > 30);
};

/* ---- the demo world (what the UI opens on) ------------------------------ */

/* terms that do not evaluate for a reason other than a type error the
   checker marked (p31: a marked term is kept, and is indeterminate) */
let failing = (st, root) => {
  let typed = Translate.flatten(st, Translate.at(st, Store.L_typed, root));
  let marked = p =>
    switch (Option.bind(List.assoc_opt(p, typed), Store.get(st))) {
    | Some(Store.Typed(m, _)) => Linked.marks(m) != []
    | _ => false
    };
  Translate.flatten(st, Translate.at(st, Store.L_value, root))
  |> List.filter(((p, h)) => Option.is_some(Store.undetermined(st, h)) && !marked(p))
  |> List.map(((p, _)) => String.concat("/", p));
};

let test_demo_world = () => {
  let d = Demo.world();
  let st = d.app.st;
  check_strs("every app term evaluates (but for marks)", [], failing(st, d.app_wt.head));
  check_bool("lib/peek, marked, is indeterminate", true,
    Option.is_some(Store.undetermined(st, Option.get(Translate.term_at(st, Translate.at(st, Store.L_value, d.app_wt.head), ["lib", "peek"])))));
  let typed_peek = Option.get(Translate.term_at(st, Translate.at(st, Store.L_typed, d.app_wt.head), ["lib", "peek"]));
  check_bool("lib/peek is marked, not rejected", true,
    switch (Store.get(st, typed_peek)) {
    | Some(Store.Typed(m, _)) => Linked.marks(m) != []
    | _ => false
    });
  check_strs("every teammate term evaluates", [], failing(d.mate.st, d.mate_wt.head));
  check_strs("so does every app commit", [],
    List.concat_map(((h, _, _)) => failing(st, h), commits(st, d.app_wt.head)));
  /* p32: one more, the change that catches the home page test up; p34: and
     the apps */
  check_int("sixteen changes on the first-parent line (one a merge)", 16, List.length(commits(st, d.app_wt.head)));
  check_int("base: three releases (and latest)", 3,
    List.length(List.filter(((p, _, _)) => p == "base", Registry.listed(d.reg))) - 1);
  let label = (st, h) => Option.value(Registry.label(d.reg, ~st, h), ~default="?");
  check_str("comments carries its patch", "comments@1.1.0 + 1 patch", label(st, slot(st, d.app_wt.head, "deps/comments")));
  check_str("blog", "blog@1.1.0", label(st, slot(st, d.app_wt.head, "deps/blog")));
  check_str("three levels of grafts", "base@1.1.0", label(st, slot(st, d.app_wt.head, "deps/blog/deps/markdown/deps/base")));
  /* upgrading to 1.2.0, which pins base 1.1.0 upstream, drops the patch */
  let c120 = Option.get(Registry.lookup(d.reg, ~pkg="comments", ~version="1.2.0"));
  ignore(Remote.fetch(~into=d.app, ~from=[d.reg.party], ~limits=Remote.full, c120));
  let (up, r) = Change.upgrade(d.app, d.app_wt, ["deps", "comments"], ~onto=c120);
  check_int("the patch drops out", 1, List.length(r.dropped));
  check_hash("the slot is the release", c120, slot(st, up.head, "deps/comments"));
  /* the teammate's page size conflicts with the app's */
  ignore(Remote.fetch(~into=d.app, ~from=[d.mate], ~limits=Remote.full, d.mate_wt.head));
  let (_, m) = Change.merge_into(d.app, d.app_wt, d.mate_wt.head);
  check_strs("merging the teammate", ["config/postsPerPage"], m.conflicts);
};

/* p31: upgrading a dependency that renamed things — kit 2.0.0 renames
   option/withDefault (gone) and list/sum (its name now means something else) */
let test_upgrade_advice = () => {
  let d = Demo.world();
  let p = d.app;
  let st = p.st;
  let dep = ["deps", "kit"];
  let k1 = slot(st, d.app_wt.head, "deps/kit");
  let k2 = Option.get(Registry.lookup(d.reg, ~pkg="kit", ~version="2.0.0"));
  ignore(Remote.fetch(~into=p, ~from=[d.reg.party], ~limits=Remote.full, k2));
  let show = (r: Refactor.renamed) =>
    String.concat("/", r.from) ++ " -> " ++ String.concat("/", r.to_) ++ (r.reused ? " (reused)" : "");
  check_strs("renames found by unchanged text", ["list/sum -> list/total (reused)", "option/withDefault -> option/orElse"],
    List.sort(compare, List.map(show, Refactor.dep_renames(st, k1, k2))));
  let (up, _) = Change.upgrade(p, d.app_wt, dep, ~onto=k2);
  check_bool("upgraded as is, the app's use of list/sum is now wrong", true,
    String.starts_with(~prefix="error", num(st, up.head, "smoke/tags")));
  let advice = Refactor.upgrade_advice(st, up.draft, dep, k1, k2);
  /* p32: the app's test/tags uses option/withDefault too */
  check_strs("only renames the app uses", ["list/sum -> list/total (reused)", "option/withDefault -> option/orElse"],
    List.sort(compare, List.map(((r, _)) => show(r), advice)));
  let text = (wt: Working.t, path) =>
    switch (Working.item_at(wt.draft, split(path))) {
    | Some(Working.Text(s)) => s
    | _ => "<none>"
    };
  /* rewrite the callers' text */
  let rw = Change.edit(p, up, dr => fst(Refactor.follow_renames(~mode=Refactor.Rewrite, dr, dep, advice)));
  check_bool("rewritten", true, Str.string_match(Str.regexp(".*deps/kit/list/total"), text(rw, "pages/tagCount"), 0));
  check_str("and it runs", "12", num(st, rw.head, "smoke/tags"));
  /* or keep the old name, wired to the new one */
  let wi = Change.edit(p, up, dr => fst(Refactor.follow_renames(~mode=Refactor.Wire, dr, dep, advice)));
  check_bool("text kept", true, Str.string_match(Str.regexp(".*deps/kit/list/sum"), text(wi, "pages/tagCount"), 0));
  check_str("and it runs", "12", num(st, wi.head, "smoke/tags"));
};

/* Setting a dependency's version, either way; merging two trees that both
   changed it, as `git pull --rebase` over what the registry published. */
let test_versions = () => {
  let d = Demo.world();
  let p = d.app;
  let st = p.st;
  let upstream = Registry.upstream(d.reg);
  let label = h => Option.value(Registry.label(d.reg, ~st, h), ~default="?");
  let v = ver => {
    let c = Option.get(Registry.lookup(d.reg, ~pkg="comments", ~version=ver));
    ignore(Remote.fetch(~into=p, ~from=[d.reg.party], ~limits=Remote.full, c));
    c;
  };
  let (c100, c120) = (v("1.0.0"), v("1.2.0"));
  let path = ["deps", "comments"];
  let at = (wt: Working.t) => slot(st, wt.head, "deps/comments");
  let cur = at(d.app_wt);
  let set = (wt, onto) =>
    Change.set_version(~upstream, ~from=?Registry.upstream_point(d.reg, ~st, at(wt)), p, wt, path, ~onto);
  let merge = (a: Working.t, b: Working.t) => Change.merge_into(~upstream, p, a, b.head);
  let has = (wt: Working.t, name) =>
    List.mem_assoc(path @ [name], Translate.flatten(st, Translate.at(st, Store.L_text, wt.head)));
  /* downgrade: the patch is replayed onto 1.0.0, keeping its change id */
  let (down, r) = set(d.app_wt, c100);
  check_str("downgraded, patch carried", "comments@1.0.0 + 1 patch", label(at(down)));
  check_int("one patch replayed", 1, List.length(r.rewritten));
  check_bool("same change id", true, Store.change_of(st, at(down)) == Store.change_of(st, cur));
  check_strs("the app still evaluates", [], failing(st, down.head));
  /* pin to an exact commit on the line, between releases: the patch is
     replayed there too, and the label names the commit */
  let unreleased =
    switch (Store.get_causal(st, c100)) {
    | Some(Causal.Commit({parents: [p0], _})) => p0
    | _ => failwith("1.0.0 has a parent")
    };
  let (pinned, _) = set(d.app_wt, unreleased);
  let l = label(at(pinned));
  check_bool("named by package and commit, with its patch: " ++ l, true,
    String.length(l) > 9 && String.sub(l, 0, 9) == "comments#" && Filename.check_suffix(l, " + 1 patch"));
  check_strs("and it still evaluates", [], failing(st, pinned.head));
  /* replaying from the common base instead replays upstream's own commits */
  let (wrong, _) = Change.upgrade(p, d.app_wt, path, ~onto=c100);
  check_bool("the common-base rule gets a downgrade wrong", true, label(at(wrong)) != "comments@1.0.0 + 1 patch");
  /* both moved, differently: a version conflict, either way round */
  let (up, _) = set(d.app_wt, c120);
  check_str("upgraded, patch dropped", "comments@1.2.0", label(at(up)));
  let (m, rep) = merge(down, up);
  check_strs("downgrade vs upgrade conflicts", ["deps/comments"], rep.conflicts);
  check_bool("held as a version conflict", true, Merge.is_version_conflict(st, at(m)));
  check_bool("code using it no longer evaluates", true, failing(st, m.head) != []);
  check_same_tree("the same conflict either way", st,
    Merge.merge(~upstream, st, down.head, up.head).result, Merge.merge(~upstream, st, up.head, down.head).result);
  /* they upgraded, I added a patch: my patch goes on their version (the old
     pin patch is upstream in 1.2.0 and drops out), whichever way round */
  let opened = Result.get_ok(Change.open_(p, d.app_wt, path));
  let seven = Change.edit(p, {...opened, msg: "comments: a seven"}, dr => Working.set_text(dr, path @ ["seven"], "7"));
  let (m1, rep1) = merge(seven, up);
  let (m2, _) = merge(up, seven);
  check_strs("no conflict", [], rep1.conflicts);
  check_str("their version plus my patch", "comments@1.2.0 + 1 patch", label(at(m1)));
  check_hash("the same either way", at(m1), at(m2));
  /* both patched the same version: mine on top of theirs */
  let eight = Change.edit(p, {...opened, msg: "comments: an eight"}, dr => Working.set_text(dr, path @ ["eight"], "8"));
  let (m3, rep3) = merge(seven, eight);
  check_strs("patch vs patch: no conflict", [], rep3.conflicts);
  check_str("one line: theirs, then mine", "comments@1.1.0 + 3 patches", label(at(m3)));
  check_bool("both patches", true, has(m3, "seven") && has(m3, "eight"));
  check_str("mine on top", "comments: a seven",
    switch (Store.get_causal(st, at(m3))) {
    | Some(Causal.Commit({msg, _})) => msg
    | _ => "?"
    });
  /* removed on one side, moved on the other: a version conflict */
  let removed = Change.edit(p, d.app_wt, dr => Working.remove(dr, path));
  let (_, rep4) = merge(removed, up);
  check_strs("removed vs moved conflicts", ["deps/comments"], rep4.conflicts);
  /* unlisting changes nothing: same merges, same labels */
  let before = (Merge.merge(~upstream, st, down.head, up.head).result, Merge.merge(~upstream, st, seven.head, up.head).result);
  Registry.unlist(d.reg, ~pkg="comments");
  let upstream = Registry.upstream(d.reg);
  let after = (Merge.merge(~upstream, st, down.head, up.head).result, Merge.merge(~upstream, st, seven.head, up.head).result);
  check_bool("merges are the same after unlisting", true, before == after);
  check_str("labels survive unlisting", "comments@1.0.0 + 1 patch", label(at(down)));
  /* the registry is a tree like any other: a party that fetched it tells
     upstream from content, without asking the registry */
  let q = Remote.party("q");
  ignore(Remote.fetch(~into=q, ~from=[d.reg.party], ~limits=Remote.full, d.reg.root.head));
  let theirs = Registry.upstream_in(q.st, d.reg.root.head);
  check_bool("releases are upstream", true, theirs(c100) && theirs(c120));
  check_bool("so is the tip of a package's line", true,
    theirs(Option.get(Registry.head(d.reg, ~pkg="comments"))));
  check_bool("a local patch is not", false, theirs(at(seven)));
  check_bool("the same answer as the registry's own", true,
    List.for_all(h => theirs(h) == upstream(h), [c100, c120, cur, at(seven), at(down)]));
};

/* (g) shallow checkout */
let test_shallow = () => {
  let w = Fixtures.world();
  /* grafting fetches nothing */
  let q = Remote.party("q");
  let wt = Change.edit(q, Working.create(q.st, ~id="q", ~name="q"), d => Working.graft(d, ["deps", "blog"], w.v("blog", "v2")));
  check_bool("blog not fetched", false, Store.mem(q.st, w.v("blog", "v2")));
  starts("blog unavailable", "error:", num(q.st, wt.head, "deps/blog/postUrl"));
  /* opening fetches one level: comments' own code, not its deps */
  let r = Remote.party("r");
  let root = w.app_wt.head;
  ignore(Remote.fetch(~into=r, ~from=[w.app], ~limits=Remote.own_code, root));
  let rwt = Change.on(r, ~id="r", ~name="r", root);
  let rwt = Result.get_ok(Change.open_(r, ~from=[w.reg.party], rwt, ["deps", "comments"]));
  check_bool("comments' head fetched", true, Store.mem(r.st, w.v("comments", "v1")));
  check_bool("its base not", false, Store.mem(r.st, w.v("base", "v1")));
  check_bool("blog not", false, Store.mem(r.st, w.v("blog", "v2")));
  check_bool("inner deps/base stays sealed", true,
    Working.item_at(rwt.draft, ["deps", "comments", "deps", "base"]) == Some(Sealed(Namespace.Graft(w.v("base", "v1")))));
};

let () =
  Alcotest.run(
    "p37",
    [
      (
        "p26, nested",
        [
          Alcotest.test_case("hashing is deterministic", `Quick, test_hash_deterministic),
          Alcotest.test_case("Init differs by level", `Quick, test_init_differs_by_level),
          Alcotest.test_case("message is hashed", `Quick, test_message_hashed),
          Alcotest.test_case("root-only edit keeps lib", `Quick, test_root_only_edit_keeps_lib),
          Alcotest.test_case("lib has its own history", `Quick, test_lib_history_is_its_own),
          Alcotest.test_case("causal map preserves messages", `Quick, test_causal_map_preserves_messages),
          Alcotest.test_case("comment-only commit stutters lib", `Quick, test_comment_only_commit),
          Alcotest.test_case("values over time", `Quick, test_values_over_time),
          Alcotest.test_case("a name is open until wired", `Quick, test_open_until_wired),
          Alcotest.test_case("compositional up to linked", `Quick, test_compositional),
          Alcotest.test_case("a package is one object", `Quick, test_package_is_one_object),
          Alcotest.test_case("unknown name stays free", `Quick, test_unknown_name_stays_free),
          Alcotest.test_case("no upward lookup; wiring", `Quick, test_no_upward_lookup),
          Alcotest.test_case("the editor's autowire", `Quick, test_autowire),
          Alcotest.test_case("a wiring clash is kept", `Quick, test_wiring_clash),
          Alcotest.test_case("cycle fails only its members", `Quick, test_cycle_fails_only_its_members),
          Alcotest.test_case("qualified names, deep", `Quick, test_qualified_deep),
          Alcotest.test_case("checkout + commit is a no-op", `Quick, test_checkout_then_commit_is_noop),
          Alcotest.test_case("diff", `Quick, test_diff),
        ],
      ),
      (
        "substrate",
        [
          Alcotest.test_case("parents hashed in order", `Quick, test_parents_hashed_in_order),
          Alcotest.test_case("graft is hashed", `Quick, test_graft_is_hashed),
          Alcotest.test_case("ancestry across a missing commit", `Quick, test_ancestry_across_missing),
          Alcotest.test_case("fetch limits; forgery refused", `Quick, test_fetch_limits_and_forgery),
          Alcotest.test_case("no stale memo after a fetch", `Quick, test_no_stale_memo_after_fetch),
          Alcotest.test_case("no dependency confusion", `Quick, test_no_dependency_confusion),
        ],
      ),
      (
        "every edit is a commit",
        [
          Alcotest.test_case("edits amend one change; undo", `Quick, test_edits_amend_one_change),
          Alcotest.test_case("comment edit amends, no stutter", `Quick, test_comment_edit_amends_no_stutter),
        ],
      ),
      (
        "scenarios",
        [
          Alcotest.test_case("(a) diamond: three versions", `Quick, test_diamond_three_versions),
          Alcotest.test_case("(b) override one library's pin", `Quick, test_override_one_pin),
          Alcotest.test_case("(c) left-pad: unlisting", `Quick, test_unlist),
          Alcotest.test_case("(d) who still reaches the old version", `Quick, test_who_reaches_old),
          Alcotest.test_case("(e) upgrade rebases a patch", `Quick, test_upgrade_rebases_patch),
          Alcotest.test_case("(f) merge: disjoint, convergent", `Quick, test_merge_disjoint_and_convergent),
          Alcotest.test_case("(f) merge: conflict term", `Quick, test_merge_conflict_term),
          Alcotest.test_case("(f) merge: layout conflict ends at syntax tree", `Quick, test_layout_conflict_resolves_at_syntax_tree),
          Alcotest.test_case("(f) merge: delete vs modify is an absent side", `Quick, test_delete_vs_modify),
          Alcotest.test_case("(f) merge: reformat vs change resolves at syntax tree", `Quick, test_reformat_vs_change_resolves_at_syntax_tree),
          Alcotest.test_case("(f) merge: delete vs reformat stays a conflict", `Quick, test_delete_vs_reformat_stays_a_conflict),
          Alcotest.test_case("(f) a rebased conflict simplifies (jj)", `Quick, test_rebased_conflict_simplifies),
          Alcotest.test_case("(f) merge: re-graft fast-forwards", `Quick, test_merge_regraft_fast_forwards),
          Alcotest.test_case("(f) merge inside a dependency", `Quick, test_merge_inside_a_dependency),
          Alcotest.test_case("(g) shallow checkout", `Quick, test_shallow),
        ],
      ),
      ("demo", [Alcotest.test_case("the demo world", `Quick, test_demo_world)]),
      ("versions", [Alcotest.test_case("set a version either way; merge as pull --rebase", `Quick, test_versions)]),
      (
        "properties",
        [
          QCheck_alcotest.to_alcotest(
            QCheck.Test.make(~count=300, ~name="a subtree means the same wherever it is mounted", arb_mount, mounted_anywhere),
          ),
          Alcotest.test_case("the generator makes open trees", `Quick, test_generator_makes_open_trees),
        ],
      ),
      (
        "working-tree operations",
        [
          Alcotest.test_case("opened grafts stay open", `Quick, test_opened_grafts_stay_open),
          Alcotest.test_case("rebase the change in progress", `Quick, test_rebase_change_in_progress),
          Alcotest.test_case("merge into the working tree", `Quick, test_merge_into_working_tree),
          Alcotest.test_case("graft diff and version labels", `Quick, test_graft_diff_and_labels),
          Alcotest.test_case("squash into the change below", `Quick, test_squash),
          Alcotest.test_case("squash drops a resolved patch", `Quick, test_squash_resolved_patch_drops_out),
          Alcotest.test_case("the change id is hashed", `Quick, test_change_id_hashed),
          Alcotest.test_case("the change travels with the commit", `Quick, test_change_travels_with_the_commit),
          Alcotest.test_case("cross merges: same tree, ours first", `Quick, test_cross_merges_same_tree),
          Alcotest.test_case("upgrade advice: renames in a new version", `Quick, test_upgrade_advice),
          Alcotest.test_case("a rebased change still amends inside a graft", `Quick, test_rebased_change_still_amends_inside_a_graft),
          Alcotest.test_case("labels for a merge", `Quick, test_labels_for_a_merge),
          Alcotest.test_case("labels for a rebased patch", `Quick, test_labels_for_a_rebased_patch),
        ],
      ),
    ]
    @ Lang.suites
    @ Tests.suites
    @ Data.suites
    @ Apps.suites
    @ Checkouts.suites
    @ Store_db.suites,
  );
