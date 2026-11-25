/* p31 on the command line, for agents.
 *
 *   p35 status DIR [--json] [--fuel N] [PATH ...]
 *   p35 rename DIR FROM TO
 *
 * Every `*.p35` file under DIR is a term, named by its path without the
 * extension (`lib/clamp.p35` is `lib/clamp`). The whole directory is one
 * snapshot (a batch of edits is checked together), names are wired the way
 * the editor wires them, and each term's status is printed: one line each,
 * or a JSON array with --json (see `Report`). With PATHs, only those terms.
 * Exit code 0 when every reported term is complete, 1 otherwise.
 *
 * `rename` renames the term or directory FROM (a path) to TO (a name) and
 * rewrites every caller's text to say the new name (files hold no wiring,
 * so the rename cannot be kept as a wire), then prints what changed. */

open P35_substrate;

let rec read_dir = (dir: string): Working.draft =>
  Sys.readdir(dir)
  |> Array.to_list
  |> List.sort(compare)
  |> List.filter_map(f => {
       let p = Filename.concat(dir, f);
       if (Sys.is_directory(p)) {
         Some((f, Working.dir(read_dir(p))));
       } else if (Filename.check_suffix(f, ".p35")) {
         let ic = open_in_bin(p);
         let s = really_input_string(ic, in_channel_length(ic));
         close_in(ic);
         Some((Filename.chop_suffix(f, ".p35"), Working.Text(String.trim(s))));
       } else {
         None;
       };
     });

/* snapshot, wire what is open where a directory above holds it, again until
   nothing changes */
let build = (d: Working.draft) => {
  let st = Store.create();
  let w = Working.create(st, ~id="cli", ~name="cli");
  let rec go = (d, n) => {
    let root = Working.commit(st, {...w, draft: d}, "").head;
    switch (Change.autowire_plan(st, root)) {
    | [] => (d, root)
    | _ when n == 0 => (d, root)
    | plan =>
      go(
        List.fold_left((d, (dir, child, name, target)) => Working.wire(d, ~dir, ~child, ~name, ~target), d, plan),
        n - 1,
      )
    };
  };
  let (d, root) = go(d, 8);
  (st, d, root);
};

let rec mkdirs = d =>
  if (!Sys.file_exists(d)) {
    mkdirs(Filename.dirname(d));
    Sys.mkdir(d, 0o755);
  };

let file_of = (dir, path) => Filename.concat(dir, String.concat("/", path) ++ ".p35");

/* write the terms that changed, remove the ones that went */
let write_back = (dir, before: Working.draft, after: Working.draft) => {
  let all = d => List.map(((dt, k, s)) => (dt @ [k], s), Refactor.terms(d));
  let (b, a) = (all(before), all(after));
  List.iter(
    ((p, _)) =>
      if (!List.mem_assoc(p, a)) {
        Sys.remove(file_of(dir, p));
      },
    b,
  );
  List.iter(
    ((p, s)) =>
      if (List.assoc_opt(p, b) != Some(s)) {
        let f = file_of(dir, p);
        mkdirs(Filename.dirname(f));
        let oc = open_out_bin(f);
        output_string(oc, s ++ "\n");
        close_out(oc);
      },
    a,
  );
  /* directories left empty by the move */
  let rec prune = d =>
    if (Sys.is_directory(d)) {
      Array.iter(f => prune(Filename.concat(d, f)), Sys.readdir(d));
      if (Sys.readdir(d) == [||] && d != dir) {
        Sys.rmdir(d);
      };
    };
  prune(dir);
};

let rec flag = (name, args) =>
  switch (args) {
  | [f, v, ..._] when f == name => Some(v)
  | [_, ...rest] => flag(name, rest)
  | [] => None
  };

let rec drop_flags = args =>
  switch (args) {
  | ["--fuel", _, ...rest] => drop_flags(rest)
  | ["--json", ...rest] => drop_flags(rest)
  | [a, ...rest] => [a, ...drop_flags(rest)]
  | [] => []
  };

let () =
  switch (Array.to_list(Sys.argv) |> List.tl) {
  | ["rename", dir, from, to_] =>
    /* wired as `status` wires it, so the uses across directories are found */
    let (_, d, _) = build(read_dir(dir));
    let (d', notes) = Refactor.rename(~mode=Refactor.Rewrite, d, String.split_on_char('/', from), to_);
    if (d' == d) {
      List.iter(prerr_endline, notes);
      exit(1);
    };
    write_back(dir, d, d');
    List.iter(print_endline, ["renamed " ++ from ++ " to " ++ to_, ...notes]);
  | ["status", dir, ...rest] =>
    let json = List.mem("--json", rest);
    Option.iter(n => Pipeline.fuel_limit := int_of_string(n), flag("--fuel", rest));
    let only = drop_flags(rest);
    let (st, d, root) = build(read_dir(dir));
    let reports =
      only == []
        ? Report.tree(st, d, root)
        : List.map(p => Report.term(st, d, root, String.split_on_char('/', p)), only);
    if (json) {
      print_endline("[" ++ String.concat(",\n ", List.map(Report.to_json, reports)) ++ "]");
    } else {
      List.iter(r => print_endline(Report.to_line(r)), reports);
    };
    /* p32: the gate is every term complete and every test passing */
    let tests = Testing.results(st, root);
    if (!json) {
      print_endline("tests: " ++ Testing.show_counts(Testing.rollup(tests, [])));
    };
    exit(List.for_all((r: Report.t) => r.status == Report.Complete, reports) && Testing.gate(tests) ? 0 : 1);
  /* p34: run an app on a script (a term holding a list of its messages):
     each model on the way, and the last view as text */
  | ["run", dir, app, ...rest] =>
    let views = List.mem("--views", rest);
    let script = List.filter(a => a != "--views", rest);
    let (st, _, root) = build(read_dir(dir));
    let typed = p => Translate.term_at(st, Translate.at(st, Store.L_typed, root), String.split_on_char('/', p));
    switch (Option.map(Host.load(st), typed(app))) {
    | None => prerr_endline("no term " ++ app); exit(2);
    | Some(Error(why)) => prerr_endline(app ++ ": " ++ why); exit(1);
    | Some(Ok(a)) =>
      let msgs =
        switch (script) {
        | [] => []
        | [sp, ..._] =>
          switch (Option.bind(Translate.term_at(st, Translate.at(st, Store.L_value, root), String.split_on_char('/', sp)), Store.get(st))) {
          | Some(Store.Value(Value.List(ms))) => ms
          | Some(Store.Value(v)) => prerr_endline(sp ++ " is not a list of messages: " ++ Value.show(v)); exit(2);
          | _ => prerr_endline("no value for " ++ sp); exit(2);
          }
        };
      let show_view = m => Host.render_text(~indent="    ", Host.node(Host.view_value(st, a, m)));
      List.iteri(
        (i, (msg, model)) => {
          print_endline(
            Printf.sprintf("%d. %s  →  %s", i, Option.fold(~none="init", ~some=Value.show, msg), Value.show(model)),
          );
          if (views) {
            print_endline(show_view(model));
          };
        },
        Host.run(st, a, msgs),
      );
      if (!views) {
        let (_, last) = List.nth(Host.run(st, a, msgs), List.length(msgs));
        print_endline("view:\n" ++ show_view(last));
      };
    };
  /* p32: every test with its checks; exit 0 when they all pass */
  | ["test", dir, ...rest] =>
    let json = List.mem("--json", rest);
    Option.iter(n => Pipeline.fuel_limit := int_of_string(n), flag("--fuel", rest));
    let only = List.map(String.split_on_char('/'), drop_flags(rest));
    let (st, _, root) = build(read_dir(dir));
    let tests =
      List.filter((t: Testing.test) => only == [] || List.exists(p => Testing.is_prefix(p, t.path), only), Testing.results(st, root));
    if (json) {
      print_endline("[" ++ String.concat(",\n ", List.map(Report.test_json, tests)) ++ "]");
    } else {
      List.iter(t => print_endline(Report.test_line(t)), tests);
      print_endline(string_of_int(List.length(tests)) ++ " tests: " ++ Testing.show_counts(Testing.rollup(tests, [])));
    };
    exit(Testing.gate(tests) ? 0 : 1);
  | _ =>
    prerr_endline(
      "usage: p35 status DIR [--json] [--fuel N] [PATH ...]\n       p35 test DIR [--json] [--fuel N] [PATH ...]\n       p35 run DIR APP [SCRIPT] [--views]\n       p35 rename DIR FROM TO",
    );
    exit(2);
  };
