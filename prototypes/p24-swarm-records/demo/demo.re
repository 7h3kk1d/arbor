/* A narrated walk through p24, for showing people.
 *
 *   dune exec demo/demo.exe              run straight through
 *   dune exec demo/demo.exe -- --pause   wait for Enter between scenes
 *   dune exec demo/demo.exe -- --json F  write a step-by-step trace to F,
 *                                         for the browser replay (public/)
 *
 * Four agents share one store. Nothing runs concurrently in this process:
 * "at the same time" means two agents write from the same snapshot of the
 * world, which is exactly what concurrency looks like to the substrate. */

open P24_substrate;
open Record;

let pause = Array.exists(a => a == "--pause", Sys.argv);
let json_path = {
  let rec find = i =>
    if (i >= Array.length(Sys.argv) - 1) {
      None;
    } else if (Sys.argv[i] == "--json") {
      Some(Sys.argv[i + 1]);
    } else {
      find(i + 1);
    };
  find(1);
};
let tracing = json_path != None;
let color =
  !tracing && Unix.isatty(Unix.stdout) && Sys.getenv_opt("NO_COLOR") == None;
let emit = s =>
  if (!tracing) {
    print_endline(s);
  };

/* ---- the trace (for the browser) ---------------------------------------- */

type json =
  | Str(string)
  | Num(int)
  | Bool(bool)
  | Arr(list(json))
  | Obj(list((string, json)))
  | Null;

let rec json_s = j =>
  switch (j) {
  | Str(s) =>
    let b = Buffer.create(String.length(s) + 2);
    Buffer.add_char(b, '"');
    String.iter(
      c =>
        switch (c) {
        | '"' => Buffer.add_string(b, "\\\"")
        | '\\' => Buffer.add_string(b, "\\\\")
        | '\n' => Buffer.add_string(b, "\\n")
        | c when Char.code(c) < 0x20 =>
          Buffer.add_string(b, Printf.sprintf("\\u%04x", Char.code(c)))
        | c => Buffer.add_char(b, c)
        },
      s,
    );
    Buffer.add_char(b, '"');
    Buffer.contents(b);
  | Num(n) => string_of_int(n)
  | Bool(x) => x ? "true" : "false"
  | Null => "null"
  | Arr(xs) => "[" ++ String.concat(",", List.map(json_s, xs)) ++ "]"
  | Obj(kvs) =>
    "{"
    ++ String.concat(",", List.map(((k, v)) => json_s(Str(k)) ++ ":" ++ json_s(v), kvs))
    ++ "}"
  };

let pending: ref(list(json)) = ref([]); /* lines since the last step, newest first */
let steps: ref(list(json)) = ref([]);
let current_scene = ref((0, "", []));
let snapshot: ref(unit => json) = ref(() => Null);

let line = (kind, s) => pending := [Obj([("kind", Str(kind)), ("text", Str(s))]), ...pending^];

/* Close a step: everything said since the last one, plus the state now. */
let checkpoint = (~kind, ~record=?, ~extra=Null, ()) => {
  let (n, title, blurb) = current_scene^;
  steps :=
    [
      Obj([
        ("scene", Num(n)),
        ("title", Str(title)),
        ("blurb", Arr(List.map(l => Str(l), blurb))),
        ("kind", Str(kind)),
        ("lines", Arr(List.rev(pending^))),
        ("record", switch (record) { | Some(h) => Str(h) | None => Null }),
        ("extra", extra),
        ("state", snapshot^()),
      ]),
      ...steps^,
    ];
  pending := [];
};

/* narration said before an action is its own step */
let flush_narration = () =>
  if (pending^ != []) {
    checkpoint(~kind="narration", ());
  };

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
  if (tracing && scene_no^ > 1) {
    flush_narration();
  };
  current_scene := (scene_no^, title, blurb);
  emit("");
  emit(bold(yellow(Printf.sprintf("━━ %d. %s ", scene_no^, title) ++ String.concat("", List.init(max(0, 60 - String.length(title)), _ => "━")))));
  List.iter(l => emit("  " ++ l), blurb);
  emit("");
  if (tracing) {
    checkpoint(~kind="scene", ());
  };
};

let say = s => {
  emit("  " ++ s);
  line("say", s);
};
let note = s => {
  emit("  " ++ dim(s));
  line("note", s);
};
let blank = () => emit("");

/* ---- the world ---------------------------------------------------------- */

let w = World.create();
let all = () => World.index(w);

let own = (namespace, actor): World.view => {namespace, logs: [actor]};
let lib = own("lib", "A");
let sim = own("sim", "B");
let main: World.view = {namespace: "main", logs: ["C", "D"]};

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

let definition_s = c => c.owner ++ ":" ++ c.name;

let entry_s =
  fun
  | Live(c) => "live " ++ definition_s(c)
  | Published(c) => "published " ++ definition_s(c)
  | Pinned(h) => "pinned " ++ Hash.short(h)
  | Rename(y) => "?" ++ y;

let decl_s =
  fun
  | Home(c, k) => "home " ++ definition_s(c) ++ " in " ++ k
  | Unhome(c) => "unhome " ++ definition_s(c)
  | Point(c, th) => definition_s(c) ++ " := " ++ text_of(th)
  | Publish(c, lh, _) => "publish " ++ definition_s(c) ++ " as " ++ Hash.short(lh)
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
  flush_narration();
  let h = World.write(w, ~actor=a, ~sees, ~view, ~rationale?, d);
  say(agent(a) ++ " writes  " ++ rec_line(h));
  checkpoint(~kind="write", ~record=h, ());
  h;
};

let point = (~sees=?, a, view, c, src) =>
  write(~sees?, a, view, Point(c, Pipeline.text(w.st, src)));

let publish = (a, view, c) => {
  let ch = World.run(w, all(), view, c);
  switch (World.linked_of(ch), ch.text) {
  | (Some(lh), Some(th)) => ignore(write(a, view, Publish(c, lh, th)))
  | _ => say(agent(a) ++ " cannot publish " ++ definition_s(c) ++ ": it does not link")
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

/* Run `f` with its terminal lines kept out of the trace: the browser draws
   that state from the snapshot instead. Then close a step. */
let as_view = (~caption, ~extra=Null, f) => {
  flush_narration();
  let r = f();
  pending := [];
  line("say", caption);
  checkpoint(~kind="view", ~extra, ());
  r;
};

/* Show what f is, as main sees it. */
let show_f_ = (~sees=?, ~requirements=false, ()) => {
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

let show_f = (~sees=?, ~requirements=false, ()) =>
  as_view(~caption="main re-reads f", () => show_f_(~sees?, ~requirements, ()));

let show_heads_ = (view: World.view, k) => {
  let hs = World.heads_in(all(), view, k);
  say(
    Printf.sprintf("current heads of %s: %d", (switch (k) { | K_binding(c, p) => "(" ++ c ++ ", " ++ path_to_string(p) ++ ")" | _ => "key" }), List.length(hs)),
  );
  List.iter(h => say("    " ++ rec_line(h) ++ dim("   by " ++ String.concat(", ", World.authors(w, h)))), hs);
};

let show_heads = (view: World.view, k) =>
  as_view(~caption="the heads of main's binding for tick", () => show_heads_(view, k));

let show_logs_ = () =>
  List.iter(
    a => {
      let l = Hashtbl.find(w.logs, a);
      say(agent(a) ++ dim(Printf.sprintf("'s log (%d records, only %s ever wrote to it)", l.length, a)));
      List.iter(h => say("    " ++ rec_line(h)), List.rev(l.entries));
    },
    World.actors(w),
  );

let show_logs = () => as_view(~caption="every log, in full", show_logs_);

/* ---- the snapshot each trace step carries -------------------------------- */

let kind_of =
  fun
  | Home(_) | Unhome(_) => "home"
  | Point(_) => "point"
  | Publish(_) => "publish"
  | Bind(_) => "bind"
  | Unbind(_) => "unbind"
  | Wire(_) => "wire";

let () =
  snapshot :=
    (
      () => {
        let idx = all();
        let ch = World.run(w, idx, main, f);
        let ok =
          switch (ch.value) {
          | Some(s) => !s.failed
          | None => false
          };
        let how =
          fun
          | World.By_name => "by name"
          | World.Exact => "bound at this path"
          | World.Wired(n) => "wired to " ++ n
          | World.Collided => "collided";
        let filled =
          fun
          | Some(Context.Term(h)) => Str(Hash.short(~len=6, h))
          | Some(Context.Var(y)) => Str("?" ++ y)
          | None => Null;
        let bindings =
          Hashtbl.fold(
            (k, _, acc) =>
              switch (k) {
              | K_binding("main", p) => [p, ...acc]
              | _ => acc
              },
            idx.by_key,
            [],
          )
          |> List.sort(compare)
          |> List.map(p =>
               Obj([
                 ("path", Str(path_to_string(p))),
                 (
                   "heads",
                   Arr(List.map(h => Str(h), World.heads_in(idx, main, K_binding("main", p)))),
                 ),
               ])
             );
        let definition_state = (v: World.view, c) => {
          let text =
            switch (World.heads_in(idx, v, K_point(c))) {
            | [h] =>
              switch (World.decl_of(idx, h)) {
              | Point(_, th) => text_of(th)
              | _ => ""
              }
            | _ => ""
            };
          let published =
            switch (World.heads_in(idx, v, K_publish(c))) {
            | [h] =>
              switch (World.decl_of(idx, h)) {
              | Publish(_, lh, th) => Obj([("linked", Str(Hash.short(~len=6, lh))), ("text", Str(text_of(th)))])
              | _ => Null
              }
            | _ => Null
            };
          Obj([
            ("definition", Str(definition_s(c))),
            ("owner", Str(c.owner)),
            ("namespace", Str(v.namespace)),
            ("text", Str(text)),
            ("published", published),
          ]);
        };
        Obj([
          (
            "logs",
            Obj(
              List.map(
                a => (a, Arr(List.rev_map(h => Str(h), (Hashtbl.find(w.logs, a): World.log).entries))),
                ["A", "B", "C", "D"] |> List.filter(a => Hashtbl.mem(w.logs, a)),
              ),
            ),
          ),
          (
            "f",
            Obj([
              ("text", Str("tick (inc 0)")),
              ("placed", Bool(World.definitions(idx, main) != [])),
              ("value", Str(World.show_value(w, ch))),
              ("ok", Bool(ok)),
              (
                "requirements",
                Arr(
                  List.map(
                    (r: World.requirement) =>
                      Obj([
                        ("path", Str(path_to_string(r.path))),
                        ("scope", Str(r.scope)),
                        ("how", Str(how(r.how))),
                        ("filled", filled(r.filled)),
                      ]),
                    ch.requirements,
                  ),
                ),
              ),
              (
                "collisions",
                Arr(
                  List.map(
                    ((x, group)) =>
                      Obj([
                        ("name", Str(x)),
                        (
                          "members",
                          Arr(
                            List.map(
                              (r: World.requirement) => Str(path_to_string(r.path) ++ " (" ++ r.scope ++ ")"),
                              group,
                            ),
                          ),
                        ),
                      ]),
                    ch.collisions,
                  ),
                ),
              ),
              ("divergent", Arr(List.map(((p, _)) => Str(path_to_string(p)), ch.divergent))),
              ("problems", Arr(List.map(p => Str(p), ch.problems))),
            ]),
          ),
          ("bindings", Arr(bindings)),
          (
            "definitions",
            Arr(
              [definition_state(lib, inc), definition_state(lib, succ), definition_state(sim, tick), definition_state(sim, advance)]
              @ [definition_state(main, f)],
            ),
          ),
        ]);
      }
    );

let records_json = () => {
  let hs =
    Hashtbl.fold(
      (h, o, acc) =>
        switch (o) {
        | Store.Record(_) => [h, ...acc]
        | _ => acc
        },
      w.st.objects,
      [],
    );
  Obj(
    List.map(
      h => {
        let r = World.get_record(w, h);
        let ms = Option.value(~default=[], Hashtbl.find_opt(w.meta, h));
        (
          h,
          Obj([
            ("short", Str(Hash.short(~len=6, h))),
            ("text", Str(decl_s(r.decl))),
            ("kind", Str(kind_of(r.decl))),
            ("supersedes", Arr(List.map(x => Str(x), r.supersedes))),
            ("authors", Arr(List.map(a => Str(a), World.authors(w, h)))),
            (
              "rationale",
              Arr(List.filter_map((m: World.meta) => Option.map(x => Str(x), m.rationale), ms)),
            ),
          ]),
        );
      },
      hs,
    ),
  );
};

/* ---- the scenes --------------------------------------------------------- */

let () = {
  emit(bold("\np24 — four agents, one store, no overwrites"));
  say(dim("A owns namespace lib · B owns namespace sim · C owns namespace main · D pairs with C on main"));

  scene(
    "Two libraries, two meanings of `step`",
    [
      "A and B each write a function that is open in `step`: it needs someone",
      "to supply `step` later. They mean different things by it.",
    ],
  );
  ignore(write("A", lib, Home(inc, "lib")));
  ignore(point("A", lib, inc, "\\x. step x"));
  ignore(write("A", lib, Home(succ, "lib")));
  ignore(point("A", lib, succ, "\\n. n + 1"));
  ignore(write("B", sim, Home(tick, "sim")));
  ignore(point("B", sim, tick, "\\s. step s"));
  ignore(write("B", sim, Home(advance, "sim")));
  ignore(point("B", sim, advance, "\\s. s * 2"));
  note("Every line above is a record: an immutable object in the store. Nothing is a mutable slot.");
  blank();
  say("Publishing is a separate, deliberate act. It records the exact linked term:");
  List.iter(c => publish("A", lib, c), [inc, succ]);
  List.iter(c => publish("B", sim, c), [tick, advance]);
  blank();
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
  ignore(write("C", own("main", "C"), Home(f, "main")));
  ignore(point("C", own("main", "C"), f, "tick (inc 0)"));
  ignore(write("C", main, Bind("main", ["inc"], Published(inc))));
  ignore(write("C", main, Bind("main", ["tick"], Published(tick))));
  let step_by_name = write("C", main, Bind("main", ["step"], Published(succ)));
  blank();
  ignore(show_f(~requirements=true, ()));
  blank();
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
  blank();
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
  blank();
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
  blank();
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
  blank();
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
  blank();
  show_heads(main, K_binding("main", ["tick"]));
  blank();
  ignore(show_f());
  note("The divergence is a stored failure on f, not an error that stops anyone else.");
  blank();
  say("Either agent can link f under each head before choosing (cached, so cheap):");
  let alts = World.speculate(w, all(), main, f, ["tick"]);
  List.iter(
    ((h, ch)) =>
      emit("      if " ++ rec_line(h) ++ "   then f = " ++ bold(World.show_value(w, ch))),
    alts,
  );
  checkpoint(
    ~kind="speculate",
    ~extra=
      Arr(
        List.map(
          ((h, ch)) => Obj([("record", Str(h)), ("value", Str(World.show_value(w, ch)))]),
          alts,
        ),
      ),
    (),
  );

  scene(
    "D resolves it",
    [
      "D looks at both outcomes and agrees with C. The resolving record names",
      "both heads as the records it replaces: that list *is* the merge.",
    ],
  );
  ignore(write("D", main, ~rationale="checked both: 44 is what we want", Bind("main", ["tick"], Published(tick))));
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
  blank();
  say(
    Printf.sprintf(
      "store: %d objects · %d translations cached · %d cache hits",
      Hashtbl.length(w.st.objects),
      w.st.misses,
      w.st.hits,
    ),
  );
  blank();
  switch (json_path) {
  | None => ()
  | Some(path) =>
    flush_narration();
    let oc = open_out(path);
    output_string(
      oc,
      "window.TRACE = "
      ++ json_s(Obj([("steps", Arr(List.rev(steps^))), ("records", records_json())]))
      ++ ";\n",
    );
    close_out(oc);
    Printf.printf("wrote %d steps to %s\n", List.length(steps^), path);
  };
};
