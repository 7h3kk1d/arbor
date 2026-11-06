/* A narrated walk through p24, for showing people.
 *
 *   dune exec demo/demo.exe              run straight through
 *   dune exec demo/demo.exe -- --pause   wait for Enter between scenes
 *
 * Four agents share one store. Nothing runs concurrently in this process:
 * "at the same time" means two agents write from the same snapshot of the
 * world, which is exactly what concurrency looks like to the substrate. */

open P24_substrate;
open Record;

let pause = Array.exists(a => a == "--pause", Sys.argv);
let color = Unix.isatty(Unix.stdout) && Sys.getenv_opt("NO_COLOR") == None;

let sgr = (code, s) => color ? "\027[" ++ code ++ "m" ++ s ++ "\027[0m" : s;
let bold = sgr("1");
let dim = sgr("2");
let red = sgr("31");
let green = sgr("32");
let yellow = sgr("33");
let blue = sgr("34");
let magenta = sgr("35");
let cyan = sgr("36");

let agent_color =
  fun
  | "A" => blue
  | "B" => magenta
  | "C" => green
  | "D" => cyan
  | _ => (s => s);

let agent = a => bold(agent_color(a, a));

let scene_no = ref(0);
let scene = (title, blurb) => {
  if (pause && scene_no^ > 0) {
    print_string(dim("\n  [Enter for the next scene] "));
    flush(stdout);
    ignore(input_line(stdin));
  };
  incr(scene_no);
  print_endline("");
  print_endline(bold(yellow(Printf.sprintf("━━ %d. %s ", scene_no^, title) ++ String.concat("", List.init(max(0, 60 - String.length(title)), _ => "━")))));
  List.iter(l => print_endline("  " ++ l), blurb);
  print_endline("");
};

let say = s => print_endline("  " ++ s);
let note = s => print_endline("  " ++ dim(s));

/* ---- the world ---------------------------------------------------------- */

let w = World.create();
let all = () => World.index(w);

let own = (canvas, actor): World.view => {canvas, logs: [actor]};
let lib = own("lib", "A");
let sim = own("sim", "B");
let main: World.view = {canvas: "main", logs: ["C", "D"]};

let inc = World.mint("A", "inc");
let succ = World.mint("A", "succ");
let tick = World.mint("B", "tick");
let advance = World.mint("B", "advance");
let f = World.mint("C", "f");

let text_of = th =>
  switch (Store.get(w.st, th)) {
  | Some(Store.Text(s)) => "\"" ++ s ++ "\""
  | _ => Hash.short(th)
  };

let cell_s = c => c.owner ++ ":" ++ c.name;

let entry_s =
  fun
  | Live(c) => "live " ++ cell_s(c)
  | Published(c) => "published " ++ cell_s(c)
  | Pinned(h) => "pinned " ++ Hash.short(h)
  | Rename(y) => "?" ++ y;

let decl_s =
  fun
  | Place(c, k) => "place " ++ cell_s(c) ++ " in " ++ k
  | Unplace(c) => "unplace " ++ cell_s(c)
  | Point(c, th) => cell_s(c) ++ " := " ++ text_of(th)
  | Publish(c, lh, _) => "publish " ++ cell_s(c) ++ " as " ++ Hash.short(lh)
  | Bind(k, p, e) => k ++ ": " ++ path_to_string(p) ++ " ↦ " ++ entry_s(e)
  | Unbind(k, p) => k ++ ": unbind " ++ path_to_string(p)
  | Wire(k, p, n) => k ++ ": wire " ++ path_to_string(p) ++ " = " ++ n;

let rec_line = h => {
  let r = World.get_record(w, h);
  let sup =
    switch (r.supersedes) {
    | [] => ""
    | hs => dim("  replaces " ++ String.concat(", ", List.map(h => Hash.short(~len=6, h), hs)))
    };
  dim(Hash.short(~len=6, h)) ++ "  " ++ decl_s(r.decl) ++ sup;
};

/* An agent writes, seeing the world as `sees`. Prints the record. */
let write = (~sees=?, ~rationale=?, a, view, d) => {
  let sees =
    switch (sees) {
    | Some(s) => s
    | None => all()
    };
  let h = World.write(w, ~actor=a, ~sees, ~view, ~rationale?, d);
  say(agent(a) ++ " writes  " ++ rec_line(h));
  h;
};

let point = (~sees=?, a, view, c, src) =>
  write(~sees?, a, view, Point(c, Pipeline.text(w.st, src)));

let publish = (a, view, c) => {
  let ch = World.run(w, all(), view, c);
  switch (World.linked_of(ch), ch.text) {
  | (Some(lh), Some(th)) => ignore(write(a, view, Publish(c, lh, th)))
  | _ => say(agent(a) ++ " cannot publish " ++ cell_s(c) ++ ": it does not link")
  };
};

let show_requirements = (ch: World.chain) =>
  List.iter(
    (r: World.requirement) => {
      let how =
        switch (r.how) {
        | World.By_name => "by name"
        | World.Exact => "bound at this path"
        | World.Wired(n) => "wired to " ++ n
        | World.Collided => red("COLLIDED: left open")
        };
      let filled =
        switch (r.filled) {
        | Some(Context.Term(h)) => "→ " ++ Hash.short(~len=6, h)
        | Some(Context.Var(y)) => "→ ?" ++ y
        | None => "→ (free)"
        };
      say(
        Printf.sprintf(
          "    %-12s scope %-4s  %-20s %s",
          path_to_string(r.path),
          r.scope,
          how,
          dim(filled),
        ),
      );
    },
    ch.requirements,
  );

/* Show what f is, as main sees it. */
let show_f = (~sees=?, ~requirements=false, ()) => {
  let idx =
    switch (sees) {
    | Some(s) => s
    | None => all()
    };
  let ch = World.run(w, idx, main, f);
  let v =
    switch (ch.value) {
    | Some(s) when !s.failed => bold(green(World.show_value(w, ch)))
    | _ => red(World.show_value(w, ch))
    };
  say(bold("f = tick (inc 0)") ++ "   in main  ⇒  " ++ v);
  if (requirements) {
    show_requirements(ch);
  };
  List.iter(
    ((x, group)) =>
      say(
        "    "
        ++ red("collision on " ++ x)
        ++ ": "
        ++ String.concat(
             " vs ",
             List.map((r: World.requirement) => path_to_string(r.path) ++ " (" ++ r.scope ++ ")", group),
           ),
      ),
    ch.collisions,
  );
  List.iter(p => say("    " ++ yellow("problem: " ++ p)), ch.problems);
  ch;
};

let show_heads = (view: World.view, k) => {
  let hs = World.heads_in(all(), view, k);
  say(
    Printf.sprintf("current heads of %s: %d", (switch (k) { | K_binding(c, p) => "(" ++ c ++ ", " ++ path_to_string(p) ++ ")" | _ => "key" }), List.length(hs)),
  );
  List.iter(h => say("    " ++ rec_line(h) ++ dim("   by " ++ String.concat(", ", World.authors(w, h)))), hs);
};

let show_logs = () =>
  List.iter(
    a => {
      let l = Hashtbl.find(w.logs, a);
      say(agent(a) ++ dim(Printf.sprintf("'s log (%d records, only %s ever wrote to it)", l.length, a)));
      List.iter(h => say("    " ++ rec_line(h)), List.rev(l.entries));
    },
    World.actors(w),
  );

/* ---- the scenes --------------------------------------------------------- */

let () = {
  print_endline(bold("\np24 — four agents, one store, no overwrites"));
  say(dim("A owns canvas lib · B owns canvas sim · C owns canvas main · D pairs with C on main"));

  scene(
    "Two libraries, two meanings of `step`",
    [
      "A and B each write a function that is open in `step`: it needs someone",
      "to supply `step` later. They mean different things by it.",
    ],
  );
  ignore(write("A", lib, Place(inc, "lib")));
  ignore(point("A", lib, inc, "\\x. step x"));
  ignore(write("A", lib, Place(succ, "lib")));
  ignore(point("A", lib, succ, "\\n. n + 1"));
  ignore(write("B", sim, Place(tick, "sim")));
  ignore(point("B", sim, tick, "\\s. step s"));
  ignore(write("B", sim, Place(advance, "sim")));
  ignore(point("B", sim, advance, "\\s. s * 2"));
  note("Every line above is a record: an immutable object in the store. Nothing is a mutable slot.");
  print_endline("");
  say("Publishing is a separate, deliberate act. It records the exact linked term:");
  List.iter(c => publish("A", lib, c), [inc, succ]);
  List.iter(c => publish("B", sim, c), [tick, advance]);
  print_endline("");
  say("Look at the hashes: A's inc and B's tick published " ++ bold("the same linked term") ++ ".");
  say("\\x. step x and \\s. step s are identical code. Content addressing cannot");
  say("tell them apart; only who wrote them, and what they meant by step, can.");

  scene(
    "C uses both, and binds `step` once",
    [
      "C writes f = tick (inc 0) and follows A's and B's published functions.",
      "Then C binds `step` by name, the way one would in a single-author codebase.",
    ],
  );
  ignore(write("C", own("main", "C"), Place(f, "main")));
  ignore(point("C", own("main", "C"), f, "tick (inc 0)"));
  ignore(write("C", main, Bind("main", ["inc"], Published(inc))));
  ignore(write("C", main, Bind("main", ["tick"], Published(tick))));
  let step_by_name = write("C", main, Bind("main", ["step"], Published(succ)));
  print_endline("");
  ignore(show_f(~requirements=true, ()));
  print_endline("");
  say("p23 would have filled " ++ bold("both") ++ " steps with that one binding and returned a");
  say("wrong answer silently. Here, inc's step (scope lib) and tick's step (scope sim)");
  say("came from different authors, so they " ++ red("collide") ++ ": f stays open in");
  say(bold("inc/step") ++ " and " ++ bold("tick/step") ++ ", and says so.");

  scene(
    "C and D settle it at the same moment",
    [
      "Both agents look at the same snapshot and each fills one path.",
      "Different keys, so there is nothing to conflict.",
    ],
  );
  let snapshot = all();
  ignore(write(~sees=snapshot, "C", main, Unbind("main", ["step"])));
  ignore(write(~sees=snapshot, "C", main, Bind("main", ["inc", "step"], Published(succ))));
  ignore(write(~sees=snapshot, "D", main, Bind("main", ["tick", "step"], Published(advance))));
  print_endline("");
  ignore(show_f(~requirements=true, ()));
  note("inc 0 = succ 0 = 1;  tick 1 = advance 1 = 2");
  ignore(step_by_name);

  scene(
    "A drafts; main does not notice until A publishes",
    [
      "A edits inc. The first draft does not even parse. main follows A's",
      "*published* inc, so neither draft reaches it.",
    ],
  );
  ignore(point("A", lib, inc, "\\x. step (x +"));
  ignore(show_f());
  ignore(point("A", lib, inc, "\\x. step (x + 10)"));
  ignore(show_f());
  print_endline("");
  say("A is happy and publishes:");
  publish("A", lib, inc);
  ignore(show_f());
  note("inc 0 = succ (0 + 10) = 11;  tick 11 = 22");

  scene(
    "C and D make the same decision at the same moment",
    [
      "Both decide to pin tick to the exact term they are using now.",
      "A record's identity is its decision and what it replaces, not its author,",
      "so both writes produce the same record.",
    ],
  );
  let tick_now =
    switch (World.linked_of(World.run(w, all(), sim, tick))) {
    | Some(h) => h
    | None => failwith("tick does not link")
    };
  let snapshot = all();
  let p1 = write(~sees=snapshot, "C", main, Bind("main", ["tick"], Pinned(tick_now)));
  let p2 = write(~sees=snapshot, "D", main, Bind("main", ["tick"], Pinned(tick_now)));
  print_endline("");
  say(p1 == p2 ? green("Same hash: one record, two authors. No conflict.") : red("different hashes?!"));
  show_heads(main, K_binding("main", ["tick"]));

  scene(
    "B changes tick; C and D disagree",
    [
      "B publishes a new tick. C wants to follow it; D wants to keep the pinned,",
      "tested one. They write at the same moment. Under last-writer-wins one of",
      "them would silently lose. Here both decisions survive as two heads.",
    ],
  );
  ignore(point("B", sim, tick, "\\s. step (step s)"));
  publish("B", sim, tick);
  print_endline("");
  let snapshot = all();
  ignore(write(~sees=snapshot, "C", main, Bind("main", ["tick"], Published(tick))));
  ignore(
    write(
      ~sees=snapshot,
      ~rationale="keep the tick we tested",
      "D",
      main,
      Bind("main", ["tick"], Pinned(tick_now)),
    ),
  );
  print_endline("");
  show_heads(main, K_binding("main", ["tick"]));
  print_endline("");
  ignore(show_f());
  note("The divergence is a stored failure on f, not an error that stops anyone else.");
  print_endline("");
  say("Either agent can link f under each head before choosing (cached, so cheap):");
  List.iter(
    ((h, ch)) =>
      say("    if " ++ rec_line(h) ++ "   then f = " ++ bold(World.show_value(w, ch))),
    World.speculate(w, all(), main, f, ["tick"]),
  );

  scene(
    "D resolves it",
    [
      "D looks at both outcomes and agrees with C. The resolving record names",
      "both heads as the records it replaces: that list *is* the merge.",
    ],
  );
  ignore(write("D", main, ~rationale="new tick checked: 4 is right", Bind("main", ["tick"], Published(tick))));
  show_heads(main, K_binding("main", ["tick"]));
  ignore(show_f());
  note("tick is now \\s. step (step s) with step = advance, so tick 11 = 11 * 2 * 2");

  scene(
    "What actually happened",
    [
      "Every agent only ever appended to its own log. Nothing was overwritten,",
      "and every superseded decision is still there, cited by what replaced it.",
    ],
  );
  show_logs();
  print_endline("");
  say(
    Printf.sprintf(
      "store: %d objects · %d translations cached · %d cache hits",
      Hashtbl.length(w.st.objects),
      w.st.misses,
      w.st.hits,
    ),
  );
  print_endline("");
};
