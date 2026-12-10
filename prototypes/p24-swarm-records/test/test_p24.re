open P24_substrate;
open Record;

/* ---- helpers ------------------------------------------------------------ */

let hash = Alcotest.testable(Fmt.string, Hash.equal);
let same = (msg, a, b) => Alcotest.check(hash, msg, a, b);
let differ = (msg, a, b) =>
  if (Hash.equal(a, b)) {
    Alcotest.failf("%s: expected different hashes", msg);
  };

/* An actor's own namespace: reads only its own log. */
let own = (namespace, actor): World.view => {namespace, logs: [actor]};

let everything = w => World.index(w);

/* Home a new definition with some text, as its owner. */
let new_definition = (w, v: World.view, c: definition, src) => {
  ignore(World.write(w, ~actor=c.owner, ~sees=everything(w), ~view=v, Home(c, v.namespace)));
  ignore(World.point(w, ~actor=c.owner, ~sees=everything(w), ~view=v, c, src));
};

let edit = (w, ~actor, v, c, src) =>
  ignore(World.point(w, ~actor, ~sees=everything(w), ~view=v, c, src));

let bind = (w, ~actor, v: World.view, path, e) =>
  World.write(w, ~actor, ~sees=everything(w), ~view=v, Bind(v.namespace, path_of_string(path), e));

let publish = (w, v, c) =>
  switch (World.publish(w, ~sees=everything(w), ~view=v, c)) {
  | Some(h) => h
  | None => Alcotest.failf("%s does not link", show_definition(c))
  };

let run = (w, v, c) => World.run(w, everything(w), v, c);

let value = (w, v, c) => World.show_value(w, run(w, v, c));

let value_is = (w, v, c, expected) =>
  Alcotest.(check(string))(show_definition(c), expected, value(w, v, c));

let open_names = (w: World.t, ch: World.chain) =>
  switch (World.linked_of(ch)) {
  | Some(h) => Store.free_closure(w.st, h) |> List.sort(compare)
  | None => []
  };

/* ---- the levels still converge (unchanged from p23) -------------------- */

let levels = (st, src) => {
  let t = Pipeline.text(st, src);
  let c = Pipeline.parse(st, t);
  let s = Pipeline.strip(st, c.output);
  let n = Pipeline.desugar(st, s.output);
  let e = Pipeline.erase(st, s.output);
  (c.output, s.output, n.output, e.output);
};

let test_levels_converge = () => {
  let st = Store.create();
  let (c1, s1, _, _) = levels(st, "f x 3");
  let (c2, s2, _, _) = levels(st, "-- note\nf   x\n 3");
  differ("cst is lossless", c1, c2);
  same("layout converges at syntax tree", s1, s2);
  let (_, s3, n3, _) = levels(st, "let f x = x + 1 in f 2");
  let (_, s4, n4, _) = levels(st, "(\\f. f 2) (\\x. x + 1)");
  differ("sugar kept in syntax tree", s3, s4);
  same("sugar converges at named", n3, n4);
  let (_, _, n5, e5) = levels(st, "\\x. x");
  let (_, _, n6, e6) = levels(st, "\\y. y");
  differ("names kept", n5, n6);
  same("alpha converges at erased", e5, e6);
};

/* ---- records ------------------------------------------------------------ */

let test_identical_decisions_converge = () => {
  let w = World.create();
  let main = {World.namespace: "main", logs: ["C", "D"]};
  let r0 = bind(w, ~actor="C", main, "x", Rename("y"));
  let sees = everything(w);
  let a = World.write(w, ~actor="C", ~sees, ~view=main, Bind("main", ["x"], Rename("z")));
  let b = World.write(w, ~actor="D", ~sees, ~view=main, Bind("main", ["x"], Rename("z")));
  same("one record", a, b);
  Alcotest.(check(list(hash)))(
    "one head",
    [a],
    World.heads_in(everything(w), main, K_binding("main", ["x"])),
  );
  Alcotest.(check(list(string)))(
    "both asserted it",
    ["C", "D"],
    World.authors(w, a),
  );
  Alcotest.(check(list(hash)))("it supersedes r0", [r0], World.get_record(w, a).supersedes);
};

let test_supersedes_must_share_key = () => {
  let w = World.create();
  let r = bind(w, ~actor="C", own("main", "C"), "x", Rename("y"));
  switch (
    World.append(w, ~actor="C", ~supersedes=[r], Bind("main", ["other"], Rename("y")))
  ) {
  | _ => Alcotest.fail("accepted a record superseding another key")
  | exception (World.Bad_record(_)) => ()
  };
};

let test_logs_are_single_writer = () => {
  let w = World.create();
  let lib = own("lib", "A");
  let inc = World.mint("A", "inc");
  new_definition(w, lib, inc, "\\x. x + 1");
  let main = own("main", "C");
  ignore(bind(w, ~actor="C", main, "inc", Published(inc)));
  /* C writing into A's namespace lands in C's log; A's own view of lib does not
     read it */
  ignore(bind(w, ~actor="C", {namespace: "lib", logs: ["C"]}, "step", Rename("q")));
  let idx = everything(w);
  Alcotest.(check(list(hash)))(
    "A's view of lib has no step binding",
    [],
    World.heads_in(idx, lib, K_binding("lib", ["step"])),
  );
  let a_log = (Hashtbl.find(w.logs, "A"): World.log).entries;
  let c_log = (Hashtbl.find(w.logs, "C"): World.log).entries;
  Alcotest.(check(bool))(
    "no record of C's is in A's log",
    true,
    List.for_all(h => !List.mem(h, a_log), c_log),
  );
};

/* ---- the worked example ------------------------------------------------- */

/* Four agents. A owns lib, B owns sim, C owns main, D pairs with C. */
type example = {
  w: World.t,
  lib: World.view,
  sim: World.view,
  main: World.view,
  inc: definition,
  succ: definition,
  tick: definition,
  advance: definition,
  f: definition,
};

let example = () => {
  let w = World.create();
  let lib = own("lib", "A");
  let sim = own("sim", "B");
  let main = {World.namespace: "main", logs: ["C", "D"]};
  let inc = World.mint("A", "inc");
  let succ = World.mint("A", "succ");
  let tick = World.mint("B", "tick");
  let advance = World.mint("B", "advance");
  let f = World.mint("C", "f");
  new_definition(w, lib, inc, "\\x. step x");
  new_definition(w, lib, succ, "\\n. n + 1");
  new_definition(w, sim, tick, "\\s. step s");
  new_definition(w, sim, advance, "\\s. s * 2");
  List.iter(c => ignore(publish(w, lib, c)), [inc, succ]);
  List.iter(c => ignore(publish(w, sim, c)), [tick, advance]);
  new_definition(w, own("main", "C"), f, "tick (inc 0)");
  ignore(bind(w, ~actor="C", main, "inc", Published(inc)));
  ignore(bind(w, ~actor="C", main, "tick", Published(tick)));
  {w, lib, sim, main, inc, succ, tick, advance, f};
};

let test_collision_is_reported_not_unified = () => {
  let x = example();
  /* main also binds `step`: p23 would have filled both requirements with it */
  ignore(bind(x.w, ~actor="C", x.main, "step", Published(x.succ)));
  let ch = run(x.w, x.main, x.f);
  Alcotest.(check(list(string)))(
    "one collision, on step",
    ["step"],
    List.map(fst, ch.collisions),
  );
  Alcotest.(check(list(string)))(
    "both left open under their paths",
    ["inc/step", "tick/step"],
    open_names(x.w, ch),
  );
  Alcotest.(check(bool))(
    "value fails: open",
    true,
    switch (ch.value) {
    | Some(s) => s.failed
    | None => true
    },
  );
};

let test_paths_settle_a_collision = () => {
  let x = example();
  /* C and D fill one path each, concurrently: different keys, no divergence */
  let sees = everything(x.w);
  ignore(
    World.write(x.w, ~actor="C", ~sees, ~view=x.main, Bind("main", ["inc", "step"], Published(x.succ))),
  );
  ignore(
    World.write(x.w, ~actor="D", ~sees, ~view=x.main, Bind("main", ["tick", "step"], Published(x.advance))),
  );
  let ch = run(x.w, x.main, x.f);
  Alcotest.(check(list(string)))("no collision", [], List.map(fst, ch.collisions));
  Alcotest.(check(list(string)))("no divergence", [], List.map(((p, _)) => path_to_string(p), ch.divergent));
  value_is(x.w, x.main, x.f, "2");
};

let test_drafts_do_not_reach_followers = () => {
  let x = example();
  ignore(bind(x.w, ~actor="C", x.main, "inc/step", Published(x.succ)));
  ignore(bind(x.w, ~actor="C", x.main, "tick/step", Published(x.advance)));
  value_is(x.w, x.main, x.f, "2");
  let before = World.linked_of(run(x.w, x.main, x.f));
  /* A drafts: a parse failure, then a different function */
  edit(x.w, ~actor="A", x.lib, x.inc, "\\x. step (x +");
  edit(x.w, ~actor="A", x.lib, x.inc, "\\x. step (x + 10)");
  Alcotest.(check(option(hash)))(
    "main unchanged by drafts",
    before,
    World.linked_of(run(x.w, x.main, x.f)),
  );
  ignore(publish(x.w, x.lib, x.inc));
  value_is(x.w, x.main, x.f, "22");
};

let test_live_follows_drafts = () => {
  let x = example();
  ignore(bind(x.w, ~actor="C", x.main, "inc", Live(x.inc)));
  ignore(bind(x.w, ~actor="C", x.main, "inc/step", Published(x.succ)));
  ignore(bind(x.w, ~actor="C", x.main, "tick/step", Published(x.advance)));
  value_is(x.w, x.main, x.f, "2");
  edit(x.w, ~actor="A", x.lib, x.inc, "\\x. step (x + 10)");
  value_is(x.w, x.main, x.f, "22");
};

let test_wire_unifies_explicitly = () => {
  let x = example();
  ignore(bind(x.w, ~actor="C", x.main, "step", Published(x.succ)));
  let sees = everything(x.w);
  ignore(World.write(x.w, ~actor="C", ~sees, ~view=x.main, Wire("main", ["inc", "step"], "step")));
  ignore(World.write(x.w, ~actor="C", ~sees, ~view=x.main, Wire("main", ["tick", "step"], "step")));
  let ch = run(x.w, x.main, x.f);
  Alcotest.(check(list(string)))("no collision", [], List.map(fst, ch.collisions));
  /* tick (inc 0) with step = succ: succ (succ 0) */
  value_is(x.w, x.main, x.f, "2");
};

let test_divergence_and_resolution = () => {
  let x = example();
  ignore(bind(x.w, ~actor="C", x.main, "inc/step", Published(x.succ)));
  ignore(bind(x.w, ~actor="C", x.main, "tick/step", Published(x.advance)));
  let tick_now =
    switch (World.linked_of(run(x.w, x.sim, x.tick))) {
    | Some(h) => h
    | None => Alcotest.fail("tick does not link")
    };
  /* both pin tick concurrently: identical, one record */
  let sees = everything(x.w);
  let pin = Bind("main", ["tick"], Pinned(tick_now));
  let p1 = World.write(x.w, ~actor="C", ~sees, ~view=x.main, pin);
  let p2 = World.write(x.w, ~actor="D", ~sees, ~view=x.main, pin);
  same("identical pins are one record", p1, p2);
  /* B republishes tick as something else */
  edit(x.w, ~actor="B", x.sim, x.tick, "\\s. step (step s)");
  ignore(publish(x.w, x.sim, x.tick));
  /* now C and D disagree, concurrently */
  let sees = everything(x.w);
  let follow = Bind("main", ["tick"], Published(x.tick));
  let old_pin = Bind("main", ["tick"], Pinned(tick_now));
  let rc = World.write(x.w, ~actor="C", ~sees, ~view=x.main, follow);
  let rd =
    World.append(x.w, ~actor="D", ~supersedes=[p1], ~rationale="keep the tested tick", old_pin);
  differ("different decisions", rc, rd);
  let ch = run(x.w, x.main, x.f);
  Alcotest.(check(int))("one divergent key", 1, List.length(ch.divergent));
  Alcotest.(check(bool))(
    "the link is a stored failure",
    true,
    switch (ch.link) {
    | Some((s, _)) => s.failed
    | None => false
    },
  );
  /* speculation: one chain per head */
  let alts = World.speculate(x.w, everything(x.w), x.main, x.f, ["tick"]);
  Alcotest.(check(list(string)))(
    "candidate values",
    ["2", "4"],
    List.map(((_, ch)) => World.show_value(x.w, ch), alts) |> List.sort(compare),
  );
  /* anyone resolves it: supersede both heads */
  ignore(World.write(x.w, ~actor="D", ~sees=everything(x.w), ~view=x.main, follow));
  Alcotest.(check(int))(
    "one head",
    1,
    List.length(World.heads_in(everything(x.w), x.main, K_binding("main", ["tick"]))),
  );
  value_is(x.w, x.main, x.f, "4");
};

let test_heads_that_resolve_alike_do_not_conflict = () => {
  let x = example();
  ignore(bind(x.w, ~actor="C", x.main, "inc/step", Published(x.succ)));
  ignore(bind(x.w, ~actor="C", x.main, "tick/step", Published(x.advance)));
  let tick_now =
    switch (World.linked_of(run(x.w, x.sim, x.tick))) {
    | Some(h) => h
    | None => Alcotest.fail("tick does not link")
    };
  let sees = everything(x.w);
  ignore(World.write(x.w, ~actor="C", ~sees, ~view=x.main, Bind("main", ["tick"], Pinned(tick_now))));
  ignore(World.write(x.w, ~actor="D", ~sees, ~view=x.main, Bind("main", ["tick"], Live(x.tick))));
  Alcotest.(check(int))(
    "two heads",
    2,
    List.length(World.heads_in(everything(x.w), x.main, K_binding("main", ["tick"]))),
  );
  let ch = run(x.w, x.main, x.f);
  Alcotest.(check(int))("but no divergence", 0, List.length(ch.divergent));
  value_is(x.w, x.main, x.f, "2");
};

/* ---- scopes ------------------------------------------------------------- */

let test_same_scope_unifies = () => {
  /* p23's dependency injection: lib's twice and inc are both open in step,
     one scope, so main's one binding fills both */
  let w = World.create();
  let lib = own("lib", "A");
  let main = own("main", "C");
  let twice = World.mint("A", "twice");
  let inc = World.mint("A", "inc");
  let one = World.mint("A", "one");
  new_definition(w, lib, twice, "\\f x. f (f (x + step))");
  new_definition(w, lib, inc, "\\n. n + step");
  new_definition(w, lib, one, "1");
  List.iter(c => ignore(publish(w, lib, c)), [twice, inc, one]);
  let g = World.mint("C", "g");
  new_definition(w, main, g, "twice inc 10");
  ignore(bind(w, ~actor="C", main, "twice", Published(twice)));
  ignore(bind(w, ~actor="C", main, "inc", Published(inc)));
  ignore(bind(w, ~actor="C", main, "step", Published(one)));
  let ch = run(w, main, g);
  Alcotest.(check(list(string)))("no collision", [], List.map(fst, ch.collisions));
  value_is(w, main, g, "13");
};

let test_referrer_counts_as_a_scope = () => {
  let w = World.create();
  let lib = own("lib", "A");
  let main = own("main", "C");
  let inc = World.mint("A", "inc");
  new_definition(w, lib, inc, "\\n. n + step");
  ignore(publish(w, lib, inc));
  let one = World.mint("C", "one");
  new_definition(w, main, one, "1");
  let g = World.mint("C", "g");
  new_definition(w, main, g, "inc step");
  ignore(bind(w, ~actor="C", main, "inc", Published(inc)));
  ignore(bind(w, ~actor="C", main, "step", Live(one)));
  let ch = run(w, main, g);
  Alcotest.(check(list(string)))("collision", ["step"], List.map(fst, ch.collisions));
  ignore(
    World.write(w, ~actor="C", ~sees=everything(w), ~view=main, Wire("main", ["inc", "step"], "step")),
  );
  value_is(w, main, g, "2");
};

let test_unbound_dependency_name_propagates = () => {
  /* no binding anywhere: inc's step stays `step`, the referrer is open in
     it, and a later binding fills it */
  let w = World.create();
  let lib = own("lib", "A");
  let main = own("main", "C");
  let inc = World.mint("A", "inc");
  new_definition(w, lib, inc, "\\n. n + step");
  ignore(publish(w, lib, inc));
  let g = World.mint("C", "g");
  new_definition(w, main, g, "inc 1");
  ignore(bind(w, ~actor="C", main, "inc", Published(inc)));
  Alcotest.(check(list(string)))("open in step", ["step"], open_names(w, run(w, main, g)));
};

let test_cycles = () => {
  let w = World.create();
  let main = own("main", "C");
  let st = w.st;
  /* a pinned term free in step, pinned as step: the pin is its own scope, so
     the definition's step and the pin's step collide rather than loop */
  let named =
    Pipeline.desugar(
      st,
      Pipeline.strip(st, Pipeline.parse(st, Pipeline.text(st, "step + 1")).output).output,
    );
  let (l, _) = Pipeline.link(st, [], named.output);
  let g = World.mint("C", "g");
  new_definition(w, main, g, "step");
  let r = bind(w, ~actor="C", main, "step", Pinned(l.output));
  Alcotest.(check(list(string)))(
    "pin: collision",
    ["step"],
    List.map(fst, run(w, main, g).collisions),
  );
  /* within one scope it is a cycle: a live definition bound as the name it needs */
  let a = World.mint("C", "a");
  new_definition(w, main, a, "step + 1");
  ignore(World.append(w, ~actor="C", ~supersedes=[r], Bind("main", ["step"], Live(a))));
  let ch = run(w, main, g);
  Alcotest.(check(bool))(
    "live: cycle reported",
    true,
    List.exists(p => String.length(p) >= 7 && String.sub(p, 0, 7) == "cyclic:", ch.problems),
  );
  Alcotest.(check(list(string)))("no collision", [], List.map(fst, ch.collisions));
};

/* ---- horizons ----------------------------------------------------------- */

let test_horizon_hides_unseen_records = () => {
  let x = example();
  ignore(bind(x.w, ~actor="C", x.main, "inc/step", Published(x.succ)));
  ignore(bind(x.w, ~actor="C", x.main, "tick/step", Published(x.advance)));
  let a_len = (Hashtbl.find(x.w.logs, "A"): World.log).length;
  edit(x.w, ~actor="A", x.lib, x.inc, "\\x. step (x + 10)");
  ignore(publish(x.w, x.lib, x.inc));
  let behind = World.index(~horizon=[("A", a_len)], x.w);
  Alcotest.(check(string))("behind", "2", World.show_value(x.w, World.run(x.w, behind, x.main, x.f)));
  Alcotest.(check(string))("caught up", "22", value(x.w, x.main, x.f));
};

/* ---- properties --------------------------------------------------------- */

/* A random scenario: actors over two namespaces, each step one record. Replay
   it into two worlds in different orders (each actor's own order kept, since
   a log is an actor's sequence) and compare everything a view computes. */
type op =
  | Op_point(int, int) /* definition, text */
  | Op_bind(int, int, int) /* actor, name, entry choice */
  | Op_publish(int);

let texts = [|"1", "x + 1", "step", "inc 2", "\\n. n + step", "x y", "(", "inc x"|];
let names = [|"x", "y", "step", "inc"|];

let scenario_definitions = [|
  World.mint("A", "c0"),
  World.mint("A", "c1"),
  World.mint("B", "c2"),
  World.mint("B", "c3"),
|];

let namespace_of_definition = i => i < 2 ? "lib" : "main";
let actors = [|"A", "B", "C"|];

/* Run a scenario. Each actor sees everything so far, except that writes in
   the same round (k consecutive ops) are concurrent: they see the state at
   the round's start. Returns the records each actor appended, in order. */
let play = (ops: list(op)) => {
  let w = World.create();
  Array.iteri(
    (i, c) => {
      let v = own(namespace_of_definition(i), c.owner);
      new_definition(w, v, c, "1");
    },
    scenario_definitions,
  );
  let round = ref(everything(w));
  List.iteri(
    (k, op) => {
      if (k mod 3 == 0) {
        round := everything(w);
      };
      let sees = round^;
      switch (op) {
      | Op_point(ci, ti) =>
        let c = scenario_definitions[ci];
        let v = own(namespace_of_definition(ci), c.owner);
        ignore(World.point(w, ~actor=c.owner, ~sees, ~view=v, c, texts[ti]));
      | Op_bind(ai, ni, e) =>
        let a = actors[ai];
        let v = {World.namespace: "main", logs: ["B", "C"]};
        let entry =
          switch (e mod 3) {
          | 0 => Live(scenario_definitions[e mod 4])
          | 1 => Published(scenario_definitions[e mod 4])
          | _ => Rename(names[e mod 4])
          };
        ignore(World.write(w, ~actor=a, ~sees, ~view=v, Bind("main", [names[ni]], entry)));
      | Op_publish(ci) =>
        let c = scenario_definitions[ci];
        ignore(World.publish(w, ~sees, ~view=own(namespace_of_definition(ci), c.owner), c));
      };
    },
    ops,
  );
  w;
};

let observe = (w: World.t) => {
  let idx = everything(w);
  let views = [
    own("lib", "A"),
    {World.namespace: "main", logs: ["B", "C"]},
    own("main", "B"),
  ];
  List.concat_map(
    (v: World.view) =>
      List.map(
        (ch: World.chain) =>
          (
            v.namespace ++ "/" ++ show_definition(ch.definition),
            Option.value(~default="-", World.linked_of(ch)),
            List.length(ch.divergent),
          ),
        World.run_view(w, idx, v),
      ),
    views,
  );
};

/* Replay the records of `w` into a fresh world, logs interleaved in another
   order; record hashes do not depend on order, so supersedes still match. */
let replay = (w: World.t, ~seed) => {
  let w' = World.create();
  /* share the object table: texts and linked terms are content-addressed */
  Hashtbl.iter((h, o) => Hashtbl.replace(w'.st.objects, h, o), w.st.objects);
  let rng = Random.State.make([|seed|]);
  let queues =
    World.actors(w)
    |> List.map(a => (a, ref(List.rev((Hashtbl.find(w.logs, a): World.log).entries))));
  let rec go = () => {
    let live = List.filter(((_, q)) => q^ != [], queues);
    switch (live) {
    | [] => ()
    | _ =>
      let (a, q) = List.nth(live, Random.State.int(rng, List.length(live)));
      switch (q^) {
      | [h, ...rest] =>
        q := rest;
        let r = World.get_record(w, h);
        ignore(World.append(w', ~actor=a, ~supersedes=r.supersedes, r.decl));
      | [] => ()
      };
      go();
    };
  };
  go();
  w';
};

let gen_op =
  QCheck.Gen.(
    oneof_weighted([
      (3, map2((c, t) => Op_point(c, t), int_bound(3), int_bound(Array.length(texts) - 1))),
      (3, map3((a, n, e) => Op_bind(a, n, e), int_bound(2), int_bound(3), int_bound(11))),
      (2, map(c => Op_publish(c), int_bound(3))),
    ])
  );

let show_op =
  fun
  | Op_point(c, t) => Printf.sprintf("point c%d %S", c, texts[t])
  | Op_bind(a, n, e) => Printf.sprintf("%s binds %s (%d)", actors[a], names[n], e)
  | Op_publish(c) => Printf.sprintf("publish c%d", c);

let arb_ops =
  QCheck.make(
    ~print=ops => String.concat("; ", List.map(show_op, ops)),
    QCheck.Gen.(list_size(int_range(1, 18), gen_op)),
  );

let prop_order_independent =
  QCheck.Test.make(
    ~name="views depend on the record set, not the delivery order",
    ~count=150,
    arb_ops,
    ops => {
      let w = play(ops);
      let a = observe(w);
      List.for_all(seed => observe(replay(w, ~seed)) == a, [1, 2, 3]);
    },
  );

let prop_no_silent_cross_scope_unification =
  QCheck.Test.make(
    ~name="no requirement is filled by name from a group with two scopes",
    ~count=150,
    arb_ops,
    ops => {
      let w = play(ops);
      let idx = everything(w);
      List.for_all(
        (v: World.view) =>
          List.for_all(
            (ch: World.chain) => {
              let filled_by_name =
                List.filter(
                  (r: World.requirement) => r.how == World.By_name && r.filled != None,
                  ch.requirements,
                );
              List.for_all(
                (r: World.requirement) => {
                  let x = last(r.path);
                  let scopes =
                    List.filter(
                      (r': World.requirement) => r'.how == World.By_name && last(r'.path) == x,
                      ch.requirements,
                    )
                    |> List.map((r': World.requirement) => r'.scope)
                    |> List.sort_uniq(compare);
                  List.length(scopes) == 1;
                },
                filled_by_name,
              );
            },
            World.run_view(w, idx, v),
          ),
        [own("lib", "A"), {World.namespace: "main", logs: ["B", "C"]}],
      );
    },
  );

let prop_agreement_converges =
  QCheck.Test.make(
    ~name="actors making the same decision from the same state do not diverge",
    ~count=100,
    QCheck.(pair(arb_ops, pair(int_bound(3), int_bound(11)))),
    ((ops, (ni, e))) => {
      let w = play(ops);
      let v = {World.namespace: "main", logs: ["B", "C"]};
      let sees = everything(w);
      let d = Bind("main", [names[ni]], Rename(names[e mod 4]));
      let a = World.write(w, ~actor="B", ~sees, ~view=v, d);
      let b = World.write(w, ~actor="C", ~sees, ~view=v, d);
      Hash.equal(a, b)
      && World.heads_in(everything(w), v, K_binding("main", [names[ni]])) == [a];
    },
  );

let () =
  Alcotest.run(
    "p24",
    [
      ("levels", [Alcotest.test_case("levels converge", `Quick, test_levels_converge)]),
      (
        "records",
        [
          Alcotest.test_case("identical decisions converge", `Quick, test_identical_decisions_converge),
          Alcotest.test_case("supersedes must share a key", `Quick, test_supersedes_must_share_key),
          Alcotest.test_case("logs are single-writer", `Quick, test_logs_are_single_writer),
          Alcotest.test_case("divergence and resolution", `Quick, test_divergence_and_resolution),
          Alcotest.test_case("heads alike do not conflict", `Quick, test_heads_that_resolve_alike_do_not_conflict),
          Alcotest.test_case("horizon hides unseen records", `Quick, test_horizon_hides_unseen_records),
        ],
      ),
      (
        "following",
        [
          Alcotest.test_case("drafts do not reach followers", `Quick, test_drafts_do_not_reach_followers),
          Alcotest.test_case("live follows drafts", `Quick, test_live_follows_drafts),
        ],
      ),
      (
        "scopes",
        [
          Alcotest.test_case("collision reported, not unified", `Quick, test_collision_is_reported_not_unified),
          Alcotest.test_case("paths settle a collision", `Quick, test_paths_settle_a_collision),
          Alcotest.test_case("wire unifies explicitly", `Quick, test_wire_unifies_explicitly),
          Alcotest.test_case("same scope unifies", `Quick, test_same_scope_unifies),
          Alcotest.test_case("referrer counts as a scope", `Quick, test_referrer_counts_as_a_scope),
          Alcotest.test_case("unbound dependency name propagates", `Quick, test_unbound_dependency_name_propagates),
          Alcotest.test_case("cycles", `Quick, test_cycles),
        ],
      ),
      (
        "properties",
        List.map(
          QCheck_alcotest.to_alcotest,
          [prop_order_independent, prop_no_silent_cross_scope_unification, prop_agreement_converges],
        ),
      ),
    ],
  );
