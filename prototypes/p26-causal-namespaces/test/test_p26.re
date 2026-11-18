open P26_substrate;

/* ---- helpers ------------------------------------------------------------ */

let split = p => String.split_on_char('/', p);

/* The hash of the term at a slash path, in a namespace or (the head of) a
   causal. */
let term = (st, h, path): Hash.t => {
  let parts = split(path);
  let rec last = l =>
    switch (l) {
    | [x] => ([], x)
    | [x, ...r] =>
      let (d, n) = last(r);
      ([x, ...d], n);
    | [] => assert(false)
    };
  let (dir, name) = last(parts);
  switch (Option.bind(Translate.descend(st, h, dir), Translate.view(st))) {
  | Some(ns) =>
    switch (Namespace.find(ns, name)) {
    | Some(Namespace.Term(t)) => t
    | _ => Alcotest.failf("no term %s", path)
    }
  | None => Alcotest.failf("no namespace for %s", path)
  };
};

let shown = (st, h) =>
  switch (Store.get(st, h)) {
  | Some(o) => Store.show_obj(o)
  | None => "<missing>"
  };

/* The value of a term at the head of h. */
let value = (st, h, path) =>
  shown(st, term(st, Translate.at(st, Store.L_value, h), path));

let commits = (st, h) => Translate.history(st, h);

let nth_value = (st, h, i) => {
  let (_, v, _) = List.nth(commits(st, h), i);
  v;
};

let check_hash = (msg, a, b) => Alcotest.(check(string))(msg, a, b);
let differ = (msg, a, b) =>
  if (a == b) {
    Alcotest.failf("%s: both %s", msg, Hash.short(a));
  };

let seeded = () => {
  let st = Store.create();
  let ws = Seed.workspace(st);
  let get = id => List.find((w: Working.t) => w.id == id, ws);
  (st, get("unison"), get("git"), get("plain"));
};

/* ---- namespaces and causals --------------------------------------------- */

let test_hash_deterministic = () => {
  let heads = () => {
    let st = Store.create();
    List.map((w: Working.t) => w.head, Seed.workspace(st));
  };
  Alcotest.(check(list(string)))("two fresh stores agree", heads(), heads());
};

let test_init_differs_by_level = () => {
  let st = Store.create();
  let a = Store.put(st, Store.Causal(Store.L_text, Causal.Init));
  let b = Store.put(st, Store.Causal(Store.L_value, Causal.Init));
  differ("Init@text vs Init@value", a, b);
};

let test_child_sort_hashed = () => {
  let st = Store.create();
  let t = Pipeline.text(st, "1");
  let es = [("one", Namespace.Term(t))];
  let a = Store.put(st, Store.Ns(Store.L_text, Namespace.make(ChildTree, es)));
  let b =
    Store.put(st, Store.Ns(Store.L_text, Namespace.make(ChildCausal, es)));
  differ("same entries, different child sort", a, b);
};

let test_message_hashed = () => {
  let st = Store.create();
  let wt = Working.create(st, ~id="w", ~name="w", Working.Rooted);
  let wt = {...wt, draft: [("one", Working.Text("1"))]};
  let a = Working.commit(st, wt, "first");
  let b = Working.commit(st, wt, "other message");
  differ("same change, different message", a.head, b.head);
};

let test_nested_root_only_edit_keeps_lib = () => {
  let (st, nested, _, _) = seeded();
  /* commit 6 edits only main */
  let lib_at = i =>
    Option.get(Translate.descend(st, nth_value(st, nested.head, i), ["lib"]));
  check_hash("lib causal unchanged by commit 6", lib_at(4), lib_at(5));
  /* commit 3 edits lib/step: lib conses */
  differ("lib causal moves at commit 3", lib_at(1), lib_at(2));
};

let test_nested_lib_history_is_its_own = () => {
  let (st, nested, _, _) = seeded();
  let root = Translate.history_at(st, Store.L_text, nested.head, []);
  let lib = Translate.history_at(st, Store.L_text, nested.head, ["lib"]);
  Alcotest.(check(int))("root has 6 commits", 6, List.length(root));
  /* lib changed in commits 1, 2, 3, 5 */
  Alcotest.(check(list(string)))(
    "lib's own messages",
    ["lib and main", "reformat double", "step = 2", "open scale, filled at the root"],
    List.map((c: Translate.column) => c.msg, lib),
  );
};

let test_rooted_path_history_is_projection = () => {
  let (st, nested, rooted, _) = seeded();
  let msgs = (h, path) =>
    List.map(
      (c: Translate.column) => c.msg,
      Translate.history_at(st, Store.L_text, h, path),
    );
  Alcotest.(check(list(string)))(
    "git-like lib history = root commits where lib changed",
    msgs(nested.head, ["lib"]),
    msgs(rooted.head, ["lib"]),
  );
  /* but the ids differ: rooted columns are root commits */
  let ids = h =>
    List.map(
      (c: Translate.column) => c.id,
      Translate.history_at(st, Store.L_text, h, ["lib"]),
    );
  let root_ids =
    List.map(((id, _, _)) => id, Translate.history(st, rooted.head));
  List.iter(
    id =>
      if (!List.mem(id, root_ids)) {
        Alcotest.fail("rooted lib column is not a root commit");
      },
    ids(rooted.head),
  );
};

let test_plain_has_one_column = () => {
  let (st, _, _, plain) = seeded();
  Alcotest.(check(int))(
    "one column",
    1,
    List.length(Translate.history_at(st, Store.L_text, plain.head, [])),
  );
};

/* ---- translation -------------------------------------------------------- */

let test_causal_map_preserves_shape = () => {
  let (st, nested, rooted, _) = seeded();
  List.iter(
    h => {
      let msgs = h => List.map(((_, _, m)) => m, commits(st, h));
      let v = Translate.at(st, Store.L_value, h);
      Alcotest.(check(list(string)))("same messages", msgs(h), msgs(v));
    },
    [nested.head, rooted.head],
  );
};

let test_comment_only_commit_converges_at_named = () => {
  let (st, nested, rooted, _) = seeded();
  let at = (h, level, i) => nth_value(st, Translate.at(st, level, h), i);
  /* rooted: the whole tree converges at named */
  differ("rooted text 1 vs 2", at(rooted.head, Store.L_text, 0), at(rooted.head, Store.L_text, 1));
  check_hash("rooted named 1 vs 2", at(rooted.head, Store.L_named, 0), at(rooted.head, Store.L_named, 1));
  check_hash("rooted value 1 vs 2", at(rooted.head, Store.L_value, 0), at(rooted.head, Store.L_value, 1));
  /* nested: lib's *namespace* converges, but lib's causal does not -- the
     named history of lib gains a commit whose value equals its parent's --
     so the root namespace, which holds lib's causal, does not converge */
  let lib_ns = (level, i) =>
    Option.get(
      Translate.ns_of(st, Option.get(Translate.descend(st, at(nested.head, level, i), ["lib"]))),
    );
  check_hash("nested lib namespace, named", lib_ns(Store.L_named, 0), lib_ns(Store.L_named, 1));
  differ("nested root namespace, named", at(nested.head, Store.L_named, 0), at(nested.head, Store.L_named, 1));
};

let test_layout_edit_stops_at_syntax_tree = () => {
  let (st, _, rooted, _) = seeded();
  let at = (level, i) => nth_value(st, Translate.at(st, level, rooted.head), i);
  /* commit 2 reformats lib/double and adds a comment: the cst (lossless)
     sees it; the syntax tree (trivia dropped) does not */
  differ("cst 1 vs 2", at(Store.L_cst, 0), at(Store.L_cst, 1));
  check_hash("syntax tree 1 vs 2", at(Store.L_stree, 0), at(Store.L_stree, 1));
};

let test_values_over_time = () => {
  let (st, nested, _, _) = seeded();
  let vh = Translate.at(st, Store.L_value, nested.head);
  let over = path =>
    List.map(((_, v, _)) => shown(st, term(st, v, path)), commits(st, vh));
  Alcotest.(check(list(string)))(
    "main",
    ["12", "12", "12", "7", "7", "10"],
    over("main"),
  );
  Alcotest.(check(list(string)))(
    "lib/step",
    ["1", "1", "2", "2", "2", "2"],
    over("lib/step"),
  );
};

let test_unchanged_dependent_keeps_hash = () => {
  let (st, nested, _, _) = seeded();
  /* commit 3 changes lib/step; main (= twice lib/double 3) does not use it */
  let lh = Translate.at(st, Store.L_linked, nested.head);
  let main_at = i => term(st, nth_value(st, lh, i), "main");
  check_hash("main's linked term across commit 3", main_at(1), main_at(2));
  let inc_at = i => term(st, nth_value(st, lh, i), "lib/inc");
  differ("lib/inc's linked term across commit 3", inc_at(1), inc_at(2));
};

let test_open_term_filled_by_user = () => {
  let (st, nested, rooted, _) = seeded();
  List.iter(
    h => {
      let v = value(st, h, "lib/scale");
      if (!String.starts_with(~prefix="failed: open", v)) {
        Alcotest.failf("lib/scale should be open, got %s", v);
      };
      Alcotest.(check(string))("main2", "30", value(st, h, "main2"));
    },
    [nested.head, rooted.head],
  );
};

let test_compositional = () => {
  let (st, nested, rooted, _) = seeded();
  /* translate lib on its own, and compare with lib inside the translated root */
  List.iter(
    h => {
      let lib = Option.get(Translate.descend(st, h, ["lib"]));
      List.iter(
        level => {
          let alone = Translate.at(st, level, lib);
          let inside =
            Option.get(Translate.descend(st, Translate.at(st, level, h), ["lib"]));
          check_hash(Store.level_name(level), alone, inside);
        },
        Translate.levels,
      );
    },
    [nested.head, rooted.head],
  );
};

let test_terms_shared_across_shapes = () => {
  let (st, nested, rooted, plain) = seeded();
  List.iter(
    level => {
      let a = term(st, Translate.at(st, level, nested.head), "lib/inc");
      let b = term(st, Translate.at(st, level, rooted.head), "lib/inc");
      let c = term(st, Translate.at(st, level, plain.head), "lib/inc");
      check_hash("nested vs rooted", a, b);
      check_hash("rooted vs plain", b, c);
    },
    Translate.levels,
  );
  /* but the root namespaces differ: child sort */
  differ(
    "nested vs rooted head namespace",
    nth_value(st, nested.head, 5),
    nth_value(st, rooted.head, 5),
  );
};

/* ---- scope -------------------------------------------------------------- */

let one_tree = (st, draft) => {
  let wt = Working.create(st, ~id="t", ~name="t", Working.Plain);
  Working.commit(st, {...wt, draft}, "").head;
};

let test_parse_error_carried_up = () => {
  let st = Store.create();
  let h = one_tree(st, [("bad", Working.Text("(1 +"))]);
  List.iter(
    level =>
      if (level != Store.L_text && !Store.is_failure(st, term(st, Translate.at(st, level, h), "bad"))) {
        Alcotest.failf("not a failure at %s", Store.level_name(level));
      },
    Translate.levels,
  );
};

let test_unknown_name_stays_free = () => {
  let st = Store.create();
  let h = one_tree(st, [("a", Working.Text("b + 1"))]);
  let l = term(st, Translate.at(st, Store.L_linked, h), "a");
  Alcotest.(check(list(string)))("free", ["b"], Store.free_closure(st, l));
};

let test_no_upward_lookup = () => {
  let st = Store.create();
  let h =
    one_tree(
      st,
      [("k", Working.Text("5")), ("sub", Working.Dir([("a", Working.Text("k"))]))],
    );
  let l = term(st, Translate.at(st, Store.L_linked, h), "sub/a");
  Alcotest.(check(list(string)))(
    "sub/a does not see the root's k",
    ["k"],
    Store.free_closure(st, l),
  );
};

let test_cycle_fails_only_its_members = () => {
  let st = Store.create();
  let h =
    one_tree(
      st,
      [
        ("a", Working.Text("b")),
        ("b", Working.Text("a")),
        ("c", Working.Text("2 + 3")),
      ],
    );
  let lh = Translate.at(st, Store.L_linked, h);
  if (!Store.is_failure(st, term(st, lh, "a"))) {
    Alcotest.fail("a should fail");
  };
  if (!Store.is_failure(st, term(st, lh, "b"))) {
    Alcotest.fail("b should fail");
  };
  Alcotest.(check(string))("c", "5", value(st, h, "c"));
};

let test_qualified_deep = () => {
  let st = Store.create();
  let h =
    one_tree(
      st,
      [
        ("x", Working.Text("a/b/c + 1")),
        ("a", Working.Dir([("b", Working.Dir([("c", Working.Text("41"))]))])),
      ],
    );
  Alcotest.(check(string))("x", "42", value(st, h, "x"));
};

/* ---- working trees ------------------------------------------------------ */

let test_checkout_then_commit_is_noop = () => {
  let (st, nested, rooted, _) = seeded();
  List.iter(
    (wt: Working.t) => {
      let wt = Working.checkout(st, wt, wt.head);
      if (Working.dirty(st, wt)) {
        Alcotest.fail("fresh checkout is dirty");
      };
      let wt' = Working.commit(st, wt, "nothing");
      check_hash("head unchanged", wt.head, wt'.head);
    },
    [nested, rooted],
  );
};

let test_checkout_old_then_commit_reverts = () => {
  let (st, nested, rooted, _) = seeded();
  let revert = (wt: Working.t) => {
    let (old, _, _) = List.hd(commits(st, wt.head));
    Working.commit(st, Working.checkout(st, wt, old), "revert");
  };
  let r = revert(rooted);
  Alcotest.(check(int))("one more commit", 7, List.length(commits(st, r.head)));
  check_hash(
    "rooted: revert restores the tree hash",
    nth_value(st, rooted.head, 0),
    nth_value(st, r.head, 6),
  );
  /* nested: the content is restored but lib's history is longer, so the
     root namespace (which holds lib's causal) is a new object */
  let n = revert(nested);
  differ(
    "nested: revert gives a new root namespace",
    nth_value(st, nested.head, 0),
    nth_value(st, n.head, 6),
  );
  Alcotest.(check(bool))(
    "nested: same content",
    true,
    Working.sort_draft(Working.draft_of(st, nth_value(st, nested.head, 0)))
    == Working.sort_draft(Working.draft_of(st, n.head)),
  );
};

let show_changes = cs =>
  List.map(
    fun
    | Translate.Added(p, _) => "+ " ++ p
    | Translate.Removed(p, _) => "- " ++ p
    | Translate.Changed(p, _, _) => "~ " ++ p
    | Translate.History_only(p, _, _) => "⟲ " ++ p,
    cs,
  );

let test_diff_by_level = () => {
  let (st, nested, rooted, _) = seeded();
  let d = (h, level, i) => {
    let (c, _, _) = List.nth(commits(st, h), i);
    show_changes(Translate.commit_diff(st, level, c));
  };
  let l = Alcotest.(list(string));
  /* commit 2, the reformat: a text change only */
  Alcotest.check(l, "rooted 2 @text", ["~ lib/double"], d(rooted.head, Store.L_text, 1));
  Alcotest.check(l, "rooted 2 @named", [], d(rooted.head, Store.L_named, 1));
  Alcotest.check(l, "rooted 2 @value", [], d(rooted.head, Store.L_value, 1));
  /* in nested, lib's history moved but its namespace did not */
  Alcotest.check(l, "nested 2 @named", ["⟲ lib/"], d(nested.head, Store.L_named, 1));
  /* commit 3, step = 2: inc's value follows */
  Alcotest.check(l, "rooted 3 @named", ["~ lib/step"], d(rooted.head, Store.L_named, 2));
  Alcotest.check(
    l,
    "rooted 3 @value",
    ["~ lib/inc", "~ lib/step"],
    d(rooted.head, Store.L_value, 2),
  );
  /* commit 1 adds everything */
  Alcotest.check(l, "rooted 1 @text", ["+ lib/", "+ main"], d(rooted.head, Store.L_text, 0));
  /* commit 5 */
  Alcotest.check(
    l,
    "nested 5 @text",
    ["+ factor", "+ lib/scale", "+ main2"],
    d(nested.head, Store.L_text, 4),
  );
};

let test_diff_between_any_two = () => {
  let (st, nested, rooted, _) = seeded();
  let ids = h => List.map(((c, _, _)) => c, commits(st, h));
  let d = (h, level, i, j) =>
    show_changes(Translate.diff_between(st, level, List.nth(ids(h), i), List.nth(ids(h), j)));
  let l = Alcotest.(list(string));
  /* commit 2 -> commit 6 at text: everything from 3, 4, 5 and 6 at once */
  Alcotest.check(
    l,
    "rooted 2 -> 6 @text",
    ["+ factor", "+ lib/scale", "~ lib/step", "~ main", "+ main2"],
    d(rooted.head, Store.L_text, 1, 5),
  );
  /* commit 1 -> commit 2 is commit 2's own diff */
  Alcotest.check(l, "1 -> 2 equals commit 2", d(rooted.head, Store.L_text, 0, 1),
    show_changes(Translate.commit_diff(st, Store.L_text, List.nth(ids(rooted.head), 1))));
  /* nested: lib's history moved twice between 1 and 2 at named, contents same */
  Alcotest.check(l, "nested 1 -> 2 @named", ["⟲ lib/"], d(nested.head, Store.L_named, 0, 1));
  /* a commit against itself is empty */
  Alcotest.check(l, "6 -> 6", [], d(nested.head, Store.L_value, 5, 5));
};

let test_qualified_lexing = () => {
  let st = Store.create();
  /* `/` joins only between identifier parts */
  let h = one_tree(st, [("f", Working.Text("\\x.x")), ("g", Working.Text("f 3"))]);
  Alcotest.(check(string))("g", "3", value(st, h, "g"));
};

let () =
  Alcotest.run(
    "p26",
    [
      (
        "structure",
        [
          Alcotest.test_case("hashing is deterministic", `Quick, test_hash_deterministic),
          Alcotest.test_case("Init differs by level", `Quick, test_init_differs_by_level),
          Alcotest.test_case("child sort is hashed", `Quick, test_child_sort_hashed),
          Alcotest.test_case("message is hashed", `Quick, test_message_hashed),
          Alcotest.test_case("nested: root-only edit keeps lib", `Quick, test_nested_root_only_edit_keeps_lib),
          Alcotest.test_case("nested: lib has its own history", `Quick, test_nested_lib_history_is_its_own),
          Alcotest.test_case("rooted: path history is a projection", `Quick, test_rooted_path_history_is_projection),
          Alcotest.test_case("plain: one column", `Quick, test_plain_has_one_column),
        ],
      ),
      (
        "translation",
        [
          Alcotest.test_case("causal map preserves messages", `Quick, test_causal_map_preserves_shape),
          Alcotest.test_case("comment-only commit converges", `Quick, test_comment_only_commit_converges_at_named),
          Alcotest.test_case("values over time", `Quick, test_values_over_time),
          Alcotest.test_case("layout edit stops at the syntax tree", `Quick, test_layout_edit_stops_at_syntax_tree),
          Alcotest.test_case("parse error carried up", `Quick, test_parse_error_carried_up),
          Alcotest.test_case("unchanged dependent keeps its hash", `Quick, test_unchanged_dependent_keeps_hash),
          Alcotest.test_case("open term filled by its user", `Quick, test_open_term_filled_by_user),
          Alcotest.test_case("compositional", `Quick, test_compositional),
          Alcotest.test_case("terms shared across shapes", `Quick, test_terms_shared_across_shapes),
          Alcotest.test_case("diff by level", `Quick, test_diff_by_level),
          Alcotest.test_case("diff between any two commits", `Quick, test_diff_between_any_two),
        ],
      ),
      (
        "scope",
        [
          Alcotest.test_case("unknown name stays free", `Quick, test_unknown_name_stays_free),
          Alcotest.test_case("no upward lookup", `Quick, test_no_upward_lookup),
          Alcotest.test_case("cycle fails only its members", `Quick, test_cycle_fails_only_its_members),
          Alcotest.test_case("qualified names, deep", `Quick, test_qualified_deep),
          Alcotest.test_case("lambda dot still lexes", `Quick, test_qualified_lexing),
        ],
      ),
      (
        "working",
        [
          Alcotest.test_case("checkout + commit is a no-op", `Quick, test_checkout_then_commit_is_noop),
          Alcotest.test_case("checkout old + commit reverts", `Quick, test_checkout_old_then_commit_reverts),
        ],
      ),
    ],
  );
