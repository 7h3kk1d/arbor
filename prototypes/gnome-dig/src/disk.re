/* p35: a party on disk.
 *
 * Only what a party authors is stored (text-level objects: text terms,
 * conflicts, text namespaces and causals); every other level is derived
 * again when needed, as between parties (p29). Each object is a file named
 * by its hash, and is verified against it when read: a file edited by hand
 * is refused, not believed.
 *
 *   <checkout>/.arbor/objects/<hash>   one text-level object
 *   <checkout>/.arbor/state            base, head, change, message, opened grafts
 *   <checkout>/.arbor/oplog            how changes evolved (Oplog)
 *   <checkout>/.arbor/events.jsonl     what was done here (one JSON object a line)
 *
 * gnome-dig: or, where the command line has a database (`backend`, set by
 * bin/p37 from the p37_db library), the objects, the state and the oplog in
 * one SQLite file, <checkout>/.arbor/arbor.db, in the same encodings. The
 * substrate itself never links SQLite (the web builds use it too).
 *
 * The encoding is line-based; a message or a text is last and runs to the
 * end of the file, so it needs no escaping. */

let (+/+) = Filename.concat;

let rec mkdirs = d =>
  if (!Sys.file_exists(d)) {
    mkdirs(Filename.dirname(d));
    Sys.mkdir(d, 0o755);
  };

let read_file = p => {
  let ic = open_in_bin(p);
  let s = really_input_string(ic, in_channel_length(ic));
  close_in(ic);
  s;
};

let rng = lazy(Random.State.make_self_init());

/* written whole, then moved into place: a reader in another process (a
   fetch) sees the old file or the new one, never half of one */
let write_file = (p, s) => {
  mkdirs(Filename.dirname(p));
  let tmp = p ++ ".tmp" ++ string_of_int(Random.State.bits(Lazy.force(rng)));
  let oc = open_out_bin(tmp);
  output_string(oc, s);
  close_out(oc);
  Sys.rename(tmp, p);
};

let append_file = (p, s) => {
  mkdirs(Filename.dirname(p));
  let oc = open_out_gen([Open_append, Open_creat, Open_binary], 0o644, p);
  output_string(oc, s);
  close_out(oc);
};

let arbor = root => root +/+ ".arbor";
let objects_dir = root => arbor(root) +/+ "objects";

/* ---- objects ---------------------------------------------------------------- */

let opt_hash =
  fun
  | Some(h) => h
  | None => "-";
let hash_opt =
  fun
  | "-" => None
  | h => Some(h);

let encode_wire = (child, name, w: Namespace.wire) =>
  switch (w) {
  | Namespace.To(z) => Printf.sprintf("w %s %s to %s", child, name, z)
  | Namespace.Clash({base, sides}) =>
    Printf.sprintf(
      "w %s %s clash %s %s",
      child,
      name,
      opt_hash(base),
      String.concat(" ", List.map(opt_hash, sides)),
    )
  };

let encode = (o: Store.obj): option(string) =>
  switch (o) {
  | Store.Text(s) => Some("text\n" ++ s)
  | Store.Ns(Store.L_text, ns) =>
    let sort =
      switch (ns.sort) {
      | Namespace.ChildTree => "tree"
      | Namespace.ChildCausal => "causal"
      };
    let entries =
      List.map(
        ((n, e)) =>
          switch (e) {
          | Namespace.Term(h) => "e " ++ n ++ " T " ++ h
          | Namespace.Child(h) => "e " ++ n ++ " C " ++ h
          | Namespace.Graft(h) => "e " ++ n ++ " G " ++ h
          },
        ns.entries,
      );
    let wires = List.concat_map(((c, ws)) => List.map(((n, w)) => encode_wire(c, n, w), ws), ns.wires);
    Some(String.concat("\n", ["ns " ++ sort, ...entries @ wires]));
  | Store.Causal(Store.L_text, Causal.Init) => Some("init")
  | Store.Causal(Store.L_text, Causal.Commit({value, msg, change, parents})) =>
    Some(
      Printf.sprintf(
        "commit %s %s %d %s\n%s",
        value,
        change == "" ? "-" : change,
        List.length(parents),
        String.concat(" ", parents),
        msg,
      ),
    )
  | Store.Conflict(Store.L_text, {adds, removes}) =>
    Some(
      "conflict\nadds "
      ++ String.concat(" ", List.map(opt_hash, adds))
      ++ "\nremoves "
      ++ String.concat(" ", List.map(opt_hash, removes)),
    )
  | _ => None
  };

let words = s => List.filter(w => w != "", String.split_on_char(' ', s));

let decode = (s: string): option(Store.obj) => {
  let (first, rest) =
    switch (String.index_opt(s, '\n')) {
    | Some(i) => (String.sub(s, 0, i), String.sub(s, i + 1, String.length(s) - i - 1))
    | None => (s, "")
    };
  let lines = String.split_on_char('\n', rest);
  switch (words(first)) {
  | ["text"] => Some(Store.Text(rest))
  | ["init"] => Some(Store.Causal(Store.L_text, Causal.Init))
  | ["commit", value, change, n, ...parents] when List.length(parents) == int_of_string(n) =>
    Some(Store.Causal(Store.L_text, Causal.Commit({value, msg: rest, change: change == "-" ? "" : change, parents})))
  | ["conflict"] =>
    let field = k =>
      List.concat_map(
        l =>
          switch (words(l)) {
          | [w, ...hs] when w == k => List.map(hash_opt, hs)
          | _ => []
          },
        lines,
      );
    Some(Store.Conflict(Store.L_text, {adds: field("adds"), removes: field("removes")}));
  | ["ns", sort] =>
    let entries =
      List.filter_map(
        l =>
          switch (words(l)) {
          | ["e", n, "T", h] => Some((n, Namespace.Term(h)))
          | ["e", n, "C", h] => Some((n, Namespace.Child(h)))
          | ["e", n, "G", h] => Some((n, Namespace.Graft(h)))
          | _ => None
          },
        lines,
      );
    let wires =
      List.filter_map(
        l =>
          switch (words(l)) {
          | ["w", c, n, "to", z] => Some((c, (n, Namespace.To(z))))
          | ["w", c, n, "clash", base, ...sides] =>
            Some((c, (n, Namespace.Clash({base: hash_opt(base), sides: List.map(hash_opt, sides)}))))
          | _ => None
          },
        lines,
      );
    let children = List.sort_uniq(compare, List.map(fst, wires));
    let wires = List.map(c => (c, List.filter_map(((c', w)) => c' == c ? Some(w) : None, wires)), children);
    Some(
      Store.Ns(
        Store.L_text,
        Namespace.make(~wires, sort == "tree" ? Namespace.ChildTree : Namespace.ChildCausal, entries),
      ),
    );
  | _ => None
  };
};

/* write every text-level object the store holds that the disk lacks */
let save_objects_files = (root: string, st: Store.t): int => {
  let dir = objects_dir(root);
  mkdirs(dir);
  Hashtbl.fold(
    (h, o, n) =>
      if (Store.is_text_level(o) && !Sys.file_exists(dir +/+ h)) {
        switch (encode(o)) {
        | Some(s) =>
          write_file(dir +/+ h, s);
          n + 1;
        | None => n
        };
      } else {
        n;
      },
    st.objects,
    0,
  );
};

/* read every object into a fresh store; a file that does not hash to its
   name is refused (counted, not loaded) */
let load_store_files = (root: string): (Store.t, int) => {
  let st = Store.create();
  let dir = objects_dir(root);
  let refused = ref(0);
  if (Sys.file_exists(dir)) {
    Array.iter(
      h =>
        switch (decode(read_file(dir +/+ h))) {
        | Some(o) =>
          if (!Store.insert_verified(st, h, o)) {
            incr(refused);
          }
        | None => incr(refused)
        },
      Sys.readdir(dir),
    );
  };
  (st, refused^);
};

/* ---- the working tree's state ---------------------------------------------------- */

type state = {
  name: string,
  base: Hash.t,
  head: Hash.t,
  change: option(string),
  msg: string,
  opened: list(list(string)),
};

let state_text = (s: state) =>
    String.concat(
      "\n",
      [
        "name " ++ s.name,
        "base " ++ s.base,
        "head " ++ s.head,
        "change " ++ Option.value(s.change, ~default="-"),
        ...List.map(p => "opened " ++ String.concat("/", p), s.opened),
      ]
      @ ["msg " ++ String.escaped(s.msg)],
    );

let save_state_files = (root, s: state) => write_file(arbor(root) +/+ "state", state_text(s));

let state_of_text = (text: string): option(state) => {
  {
    let lines = String.split_on_char('\n', text);
    let get = k =>
      List.find_map(
        l => {
          let n = String.length(k) + 1;
          String.length(l) >= n && String.sub(l, 0, n) == k ++ " " ? Some(String.sub(l, n, String.length(l) - n)) : None;
        },
        lines,
      );
    let all = k =>
      List.filter_map(
        l => {
          let n = String.length(k) + 1;
          String.length(l) >= n && String.sub(l, 0, n) == k ++ " " ? Some(String.sub(l, n, String.length(l) - n)) : None;
        },
        lines,
      );
    switch (get("base"), get("head")) {
    | (Some(base), Some(head)) =>
      Some({
        name: Option.value(get("name"), ~default="party"),
        base,
        head,
        change: Option.bind(get("change"), c => c == "-" ? None : Some(c)),
        msg: Option.fold(~none="", ~some=Scanf.unescaped, get("msg")),
        opened: List.map(String.split_on_char('/'), all("opened")),
      })
    | _ => None
    };
  };
};

let load_state_files = (root): option(state) => {
  let p = arbor(root) +/+ "state";
  Sys.file_exists(p) ? state_of_text(read_file(p)) : None;
};

/* ---- the oplog -------------------------------------------------------------------- */

let encode_commits = (cs: Oplog.commits) =>
  String.concat(" ", List.map(((p, h)) => "/" ++ String.concat("/", p) ++ "=" ++ h, cs));

let decode_commits = (ws: list(string)): Oplog.commits =>
  List.filter_map(
    w =>
      switch (String.index_opt(w, '=')) {
      | Some(i) =>
        let p = String.sub(w, 1, i - 1);
        Some((p == "" ? [] : String.split_on_char('/', p), String.sub(w, i + 1, String.length(w) - i - 1)))
      | None => None
      },
    ws,
  );

let oplog_text = (log: Oplog.t) =>
    String.concat(
      "\n",
      [
        "next " ++ string_of_int(log.next),
        ...List.map(
             (op: Oplog.op) =>
               switch (op) {
               | New({change, head, commits}) => String.concat(" ", ["new", change, head, encode_commits(commits)])
               | Rewrite({change, old_, new_, commits, why}) =>
                 String.concat(" ", ["rewrite", change, old_, new_, String.escaped(why) |> String.map(c => c == ' ' ? '_' : c), encode_commits(commits)])
               | Drop({change, old_, into}) => String.concat(" ", ["drop", change, old_, into])
               },
             log.ops,
           ),
      ],
    );

let save_oplog_files = (root, log: Oplog.t) => write_file(arbor(root) +/+ "oplog", oplog_text(log));

let oplog_of_text = (party, text: string): Oplog.t => {
  let log = Oplog.create(party);
  {
    List.iter(
      l =>
        switch (words(l)) {
        | ["next", n] => log.next = int_of_string(n)
        | ["new", change, head, ...cs] => Oplog.append(log, New({change, head, commits: decode_commits(cs)}))
        | ["rewrite", change, old_, new_, why, ...cs] =>
          Oplog.append(log, Rewrite({change, old_, new_, why, commits: decode_commits(cs)}))
        | ["drop", change, old_, into] => Oplog.append(log, Drop({change, old_, into}))
        | _ => ()
        },
      String.split_on_char('\n', text),
    );
  };
  log;
};

let load_oplog_files = (root, party): Oplog.t => {
  let p = arbor(root) +/+ "oplog";
  oplog_of_text(party, Sys.file_exists(p) ? read_file(p) : "");
};

/* ---- events ------------------------------------------------------------------------ */

let log_event = (root, json: string) => {
  append_file(arbor(root) +/+ "events.jsonl", json ++ "\n");
  /* a shared log for a harness that watches several parties */
  switch (Sys.getenv_opt("ARBOR_EVENTS")) {
  | Some(p) when p != "" => append_file(p, json ++ "\n")
  | _ => ()
  };
};

/* ---- gnome-dig: where a checkout keeps these: its files, or a database --------------- */

type backend = {
  /* this checkout keeps them in the database */
  uses: string => bool,
  b_save_objects: (string, Store.t) => int,
  b_load_store: string => (Store.t, int),
  b_save_state: (string, state) => unit,
  b_load_state: string => option(state),
  b_save_oplog: (string, Oplog.t) => unit,
  b_load_oplog: (string, string) => Oplog.t,
};

let backend: ref(option(backend)) = ref(None);

let via = root =>
  switch (backend^) {
  | Some(b) when b.uses(root) => Some(b)
  | _ => None
  };

let save_objects = (root, st) =>
  switch (via(root)) {
  | Some(b) => b.b_save_objects(root, st)
  | None => save_objects_files(root, st)
  };
let load_store = root =>
  switch (via(root)) {
  | Some(b) => b.b_load_store(root)
  | None => load_store_files(root)
  };
let save_state = (root, s) =>
  switch (via(root)) {
  | Some(b) => b.b_save_state(root, s)
  | None => save_state_files(root, s)
  };
let load_state = root =>
  switch (via(root)) {
  | Some(b) => b.b_load_state(root)
  | None => load_state_files(root)
  };
let save_oplog = (root, log) =>
  switch (via(root)) {
  | Some(b) => b.b_save_oplog(root, log)
  | None => save_oplog_files(root, log)
  };
let load_oplog = (root, party) =>
  switch (via(root)) {
  | Some(b) => b.b_load_oplog(root, party)
  | None => load_oplog_files(root, party)
  };
