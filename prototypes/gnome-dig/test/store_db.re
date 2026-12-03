/* gnome-dig: a checkout's store in SQLite (P37_db.Arbordb): the history
   round-trips, an older checkout's files migrate, and the evaluation cache
   answers a later run with what a cold run computes. */
open P37_substrate;
module A = P37_db.Arbordb;

let fresh_dir = name => {
  let d = Filename.concat(Filename.get_temp_dir_name(), Printf.sprintf("p37-db-%s-%d-%d", name, Unix.getpid(), Random.bits()));
  Disk.mkdirs(d);
  d;
};

let committed = () => {
  let st = Store.create();
  let draft = [
    ("double", Working.Text("\\n. n * 2")),
    ("main", Working.Text("double 21")),
    ("loop", Working.Text("let rec f = \\n: Int. f n in f 1")),
  ];
  let wt = Working.commit(st, {...Working.create(st, ~id="d", ~name="d"), draft}, "first");
  let wt = Working.commit(st, {...wt, draft: Working.set_text(wt.draft, ["main"], "double 22")}, "second");
  (st, wt);
};

let text_objects = (st: Store.t) =>
  Hashtbl.fold((h, o, acc) => Store.is_text_level(o) ? [h, ...acc] : acc, st.objects, []) |> List.sort(compare);

let state_of = (wt: Working.t): Disk.state => {name: wt.name, base: wt.base, head: wt.head, change: Some("d-1"), msg: "a message\nover two lines", opened: [["deps", "x"]]};

let test_history_round_trip = () => {
  let root = fresh_dir("rt");
  let (st, wt) = committed();
  let n = A.save_objects(root, st);
  Alcotest.(check(int))("every text object written", List.length(text_objects(st)), n);
  Alcotest.(check(int))("written once", 0, A.save_objects(root, st));
  A.backend.b_save_state(root, state_of(wt));
  let (st2, refused) = A.load_store(root);
  Alcotest.(check(int))("none refused", 0, refused);
  Alcotest.(check(list(string)))("the same objects", text_objects(st), text_objects(st2));
  Alcotest.(check(bool))("the same state", true, A.backend.b_load_state(root) == Some(state_of(wt)));
  Alcotest.(check(bool))("a database checkout uses it", true, A.uses(root));
};

let test_migrate = () => {
  let root = fresh_dir("mig");
  let (st, wt) = committed();
  ignore(Disk.save_objects_files(root, st));
  Disk.save_state_files(root, state_of(wt));
  let log = Oplog.create("d");
  Disk.save_oplog_files(root, log);
  Alcotest.(check(bool))("files: not yet the database", false, A.uses(root));
  switch (A.migrate(root)) {
  | Ok((n, refused)) =>
    Alcotest.(check(int))("moved them all", List.length(text_objects(st)), n);
    Alcotest.(check(int))("none refused", 0, refused);
  | Error(m) => Alcotest.fail(m)
  };
  Alcotest.(check(bool))("now the database", true, A.uses(root));
  Alcotest.(check(bool))("the state moved", true, A.backend.b_load_state(root) == Some(state_of(wt)));
  Alcotest.(check(bool))("a second migrate refuses", true, Result.is_error(A.migrate(root)));
};

/* every term's value, as shown */
let values = (st, head) => {
  let vh = Translate.at(st, Store.L_value, head);
  List.map(p => (p, Option.fold(~none="-", ~some=h => Option.fold(~none="<missing>", ~some=Store.show_obj, Store.get(st, h)), Translate.term_at(st, vh, [p]))), ["double", "main", "loop"]);
};

let test_cache = () => {
  let root = fresh_dir("cache");
  let (st, wt) = committed();
  let cold = values(st, wt.head);
  Alcotest.(check(bool))("the cold run computed", true, A.flush(root, st) > 0);
  /* a later run: only the authored objects, the rest from the cache */
  let later = Store.create();
  Hashtbl.iter((h, o) => if (Store.is_text_level(o)) { Hashtbl.replace(later.objects, h, o) }, st.objects);
  A.attach(root, later);
  let warm = values(later, wt.head);
  Alcotest.(check(list(pair(string, string))))("the same values", cold, warm);
  Alcotest.(check(int))("nothing computed again", 0, later.misses);
  /* fuel is part of a run's key: a smaller budget is not answered from a bigger one */
  let small = Store.create();
  Hashtbl.iter((h, o) => if (Store.is_text_level(o)) { Hashtbl.replace(small.objects, h, o) }, st.objects);
  A.attach(root, small);
  let f0 = Pipeline.fuel_limit^;
  Pipeline.fuel_limit := 50;
  let v = values(small, wt.head);
  Pipeline.fuel_limit := f0;
  Alcotest.(check(bool))("ran again under the smaller budget", true, small.misses > 0);
  Alcotest.(check(string))("main still computes", List.assoc("main", cold), List.assoc("main", v));
};

let suites = [
  (
    "gnome-dig store in SQLite",
    [
      Alcotest.test_case("the history round-trips", `Quick, test_history_round_trip),
      Alcotest.test_case("an older checkout migrates", `Quick, test_migrate),
      Alcotest.test_case("the cache answers a later run", `Quick, test_cache),
    ],
  ),
];
