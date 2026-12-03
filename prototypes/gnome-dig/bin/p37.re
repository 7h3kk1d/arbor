/* p37 on the command line: a checkout of a party, for agents (and people).
 *
 * A checkout is a directory of files (see Checkout) over a party kept in
 * .arbor/ (see Disk). Every command first takes the files in: if they
 * differ from the head's draft, that is an edit, snapshotted as a commit on
 * the current change (jj's working copy, taken whenever it is looked at),
 * and open names are wired the way the editor wires them. Then it does its
 * work, saves, rewrites the files if the head moved, and appends an event.
 *
 *   p37 init [NAME]               make this directory a checkout (adopts *.p37 files)
 *   p37 clone SRC DEST            a checkout of another checkout's head
 *   p37 status [--json] [--all] [PATH…]   the terms needing a look (--all: every term); exit 0: all complete, all tests pass
 *   p37 test [--json] [PATH…]     each test and its checks; exit 0: all pass
 *   p37 run APP [SCRIPT] [--views]  an app's models on a script, and its view as text
 *   p37 log                       changes, newest first, with their tests
 *   p37 diff                      what the current change did, by path
 *   p37 describe MSG              say what the current change is for
 *   p37 new                       close the change; the next edit starts another
 *   p37 undo                      the current change's previous version
 *   p37 fetch SRC                 copy SRC's head (and all it reaches) into this store
 *   p37 merge SRC                 fetch, then merge SRC's head in
 *   p37 rebase SRC                fetch, then move this line onto SRC's head
 *   p37 graft PATH SRC [COMMIT]   depend on SRC's head (or COMMIT) at PATH
 *   p37 open PATH                 unfold a dependency, to patch it
 *   p37 rename FROM TO            rename, rewriting callers
 *   p37 head                      the head commit's hash
 *
 * p36, the swarm's board (in $ARBOR_BOARD; roles in $ARBOR_ROLES):
 *   p37 board                     tasks you may take, and yours
 *   p37 board show ID | claim ID | comment ID TEXT | propose ID | done ID EVIDENCE
 *   p37 friction TEXT             report something arbor made harder than it should be
 *   p37 release NAME              tag the head (others graft SRC@NAME)
 *
 * -C DIR runs in another checkout. */

open P37_substrate;

type co = {
  root: string,
  p: Remote.party,
  mutable wt: Working.t,
};

/* p36: inside a command, a failure is raised so its event is still logged
   (phase 1: failed grafts left no trace in events.jsonl) */
exception Failed(string);
let in_command = ref(false);
let fail = m =>
  if (in_command^) {
    raise(Failed(m));
  } else {
    prerr_endline(m);
    exit(2);
  };

/* the releases a checkout has made */
let releases = dir => {
  let d = Filename.concat(Disk.arbor(dir), "releases");
  /* v2 before v10 (phase 5: they were sorted as text) */
  let num = r =>
    String.length(r) > 1 && r.[0] == 'v' && String.for_all(ch => ch >= '0' && ch <= '9', String.sub(r, 1, String.length(r) - 1))
      ? int_of_string(String.sub(r, 1, String.length(r) - 1)) : max_int;
  Sys.file_exists(d) ? List.sort((a, b) => compare((num(a), a), (num(b), b)), Array.to_list(Sys.readdir(d))) : [];
};

/* this checkout's releases of a commit */
let released_as = (root, h) =>
  List.filter(r => String.trim(Disk.read_file(Filename.concat(Filename.concat(Disk.arbor(root), "releases"), r))) == h, releases(root));

/* the checkouts beside this one, with their releases */
let siblings = root => {
  let parent = Filename.dirname(root);
  List.filter_map(
    f => {
      let d = Filename.concat(parent, f);
      Sys.is_directory(d) && Disk.load_state(d) != None
        ? Some(d ++ "  releases: " ++ (releases(d) == [] ? "none" : String.concat(" ", releases(d)))) : None;
    },
    List.sort(compare, Array.to_list(Sys.readdir(parent))),
  );
};

let open_co = (root): co => {
  switch (Disk.load_state(root)) {
  | None => fail(root ++ " is not a checkout (p37 init makes one)")
  | Some(s) =>
    let (st, refused) = Disk.load_store(root);
    if (refused > 0) {
      prerr_endline(Printf.sprintf("warning: %d object file(s) did not match their hash and were ignored", refused));
    };
    let p: Remote.party = {name: s.name, st, log: Disk.load_oplog(root, s.name)};
    let wt0: Working.t = {
      id: s.name,
      name: s.name,
      base: s.base,
      head: s.head,
      change: s.change,
      msg: s.msg,
      draft: [],
      opened: s.opened,
    };
    /* gnome-dig: what earlier runs computed, asked for as this one misses it,
       and what this one computes written back as it ends (P37_NOCACHE=1: neither) */
    if (Sys.getenv_opt("P37_NOCACHE") == None) {
      P37_db.Arbordb.attach(root, st);
      at_exit(() => {
        let t0 = Unix.gettimeofday();
        let n = P37_db.Arbordb.flush(root, st);
        if (Sys.getenv_opt("P37_CACHE_STATS") != None) {
          prerr_endline(Printf.sprintf("cache: %d arrows reused, %d written (%.2f s)", P37_db.Arbordb.(cache(root).reused), n, Unix.gettimeofday() -. t0));
        };
      });
    };
    let wt = {...wt0, draft: Change.redraft(p, wt0, ~base=s.base, ~head=s.head)};
    {root, p, wt};
  };
};

let save = (c: co) => {
  ignore(Disk.save_objects(c.root, c.p.st));
  Disk.save_state(
    c.root,
    {name: c.wt.name, base: c.wt.base, head: c.wt.head, change: c.wt.change, msg: c.wt.msg, opened: c.wt.opened},
  );
  Disk.save_oplog(c.root, c.p.log);
};

let head_draft = (c: co) => Change.redraft(c.p, c.wt, ~base=c.wt.base, ~head=c.wt.head);

/* take the files in: an edit if they differ, then wire what is open */
let snapshot = (c: co): bool => {
  let hd = head_draft(c);
  let fd = Checkout.read(c.root, ~head=hd);
  let before = c.wt.head;
  if (fd != hd) {
    c.wt = Change.edit(c.p, {...c.wt, draft: hd}, _ => fd);
  };
  c.wt = Change.autowire(c.p, c.wt);
  c.wt.head != before;
};

/* after phase 5: which side of each conflict was whose, recorded by the
   merge or rebase that made it, in .arbor/conflict-sides: "conflict yours
   theirs what…" (a side "-" had no such term) */
let sides_file = root => Filename.concat(Disk.arbor(root), "conflict-sides");

let load_sides = (root): list((Hash.t, Checkout.sides)) =>
  Sys.file_exists(sides_file(root))
    ? List.filter_map(
        l =>
          switch (Disk.words(l)) {
          | [h, y, t, ...what] =>
            let side = x => x == "-" ? None : Some(x);
            Some((h, {Checkout.yours: side(y), theirs: side(t), what: String.concat(" ", what)}))
          | _ => None
          },
        String.split_on_char('\n', Disk.read_file(sides_file(root))),
      )
    : [];

let record_sides = (c: co, ~before, ~other, ~what, conflicts: list(string)) =>
  List.iter(
    p => {
      let segs = String.split_on_char('/', p);
      switch (Translate.term_at(c.p.st, c.wt.head, segs)) {
      | Some(h) when (switch (Store.get(c.p.st, h)) { | Some(Store.Conflict(_)) => true | _ => false }) =>
        let o = x => Option.value(x, ~default="-");
        Disk.append_file(
          sides_file(c.root),
          String.concat(" ", [h, o(Translate.term_at(c.p.st, before, segs)), o(Translate.term_at(c.p.st, other, segs)), what]) ++ "\n",
        );
      | _ => ()
      };
    },
    conflicts,
  );

let write_files = (c: co) => {
  let sides = load_sides(c.root);
  Checkout.write(~st=c.p.st, ~sides=h => List.assoc_opt(h, sides), c.root, head_draft(c));
};

/* ---- events -------------------------------------------------------------------- */

let js = Report.json_string;

/* p36: what a command adds to its event (a merge's conflicts, a claim) */
let extra: ref(list((string, string))) = ref([]);

let event = (~code=0, c: co, ~cmd, ~args, ~before, ~snapshotted) => {
  let changed =
    before == c.wt.head ? [] : List.map(Translate.change_path, Translate.diff_between(c.p.st, Store.L_text, before, c.wt.head));
  let tests = Testing.results(c.p.st, c.wt.head);
  let k = Testing.rollup(tests, []);
  let reuse =
    switch (Testcount.parent(c.p.st, c.wt.head)) {
    | Some(base) =>
      let r = x => List.length(List.filter((t: Testing.test) => Testing.reuse(c.p.st, ~base, c.wt.head, t.path) == x, tests));
      Printf.sprintf("{\"rerun\": %d, \"reused\": %d, \"new\": %d}", r(Testing.Rerun), r(Testing.Reused), r(Testing.New));
    | None => "null"
    };
  Disk.log_event(
    c.root,
    Report.json_obj([
      ("t", Printf.sprintf("%.3f", Unix.gettimeofday())),
      ("party", js(c.wt.name)),
      ("cmd", js(cmd)),
      ("args", Report.json_list(js, args)),
      ("before", js(before)),
      ("after", js(c.wt.head)),
      ("change", Report.json_opt(c.wt.change)),
      ("snapshot", snapshotted ? "true" : "false"),
      ("changed", Report.json_list(js, changed)),
      (
        "tests",
        Printf.sprintf("{\"pass\": %d, \"fail\": %d, \"indeterminate\": %d, \"broken\": %d}", k.pass, k.fail, k.indeterminate, k.broken),
      ),
      ("reuse", reuse),
      ("exit", string_of_int(code)),
      ...extra^,
    ]),
  );
};

/* ---- the other party ------------------------------------------------------------------ */

/* SRC, or SRC@RELEASE (a tag the other party made with `p37 release`) */
/* ~settled: the source's last closed change, not its change in progress
   (phase 6: contributors cloned orchard mid-merge, with its unresolved
   conflict, and every proposal then carried a fix to it) */
let other = (~settled=false, src: string): (Remote.party, Hash.t) => {
  let (dir, release) =
    switch (String.rindex_opt(src, '@')) {
    | Some(i) => (String.sub(src, 0, i), Some(String.sub(src, i + 1, String.length(src) - i - 1)))
    | None => (src, None)
    };
  switch (Disk.load_state(dir)) {
  | None =>
    fail(dir ++ " is not a checkout. Checkouts beside this one:\n  " ++ String.concat("\n  ", siblings(Sys.getcwd())))
  | Some(s) =>
    let (st, _) = Disk.load_store(dir);
    let head =
      switch (release) {
      /* phase 9: and the newest closed change with no unresolved conflict:
         a merge closes its change at once, conflicts and all, and clones
         taken mid-merge inherited them */
      | None =>
        let has_conflict = h =>
          List.exists(
            ((_, t)) =>
              switch (Store.get(st, t)) {
              | Some(Store.Conflict(_)) => true
              | _ => false
              },
            Translate.flatten(st, h),
          );
        let rec clean = (h, k) =>
          k > 100 || !has_conflict(h)
            ? h
            : (switch (Working.first_parent(st, h)) {
               | Some(p) => clean(p, k + 1)
               | None => h
               });
        settled ? clean(s.base, 0) : s.head;
      | Some(r) =>
        let f = Filename.concat(Filename.concat(Disk.arbor(dir), "releases"), r);
        Sys.file_exists(f)
          ? String.trim(Disk.read_file(f))
          : fail(dir ++ " has no release " ++ r ++ "; its releases: " ++ (releases(dir) == [] ? "none yet" : String.concat(" ", releases(dir))));
      };
    ({name: s.name, st, log: Oplog.create(s.name)}, head);
  };
};

let board = () =>
  switch (Sys.getenv_opt("ARBOR_BOARD")) {
  | Some(b) when b != "" => b
  | _ => fail("no board: ARBOR_BOARD is not set")
  };
let roles = () =>
  switch (Sys.getenv_opt("ARBOR_ROLES")) {
  | Some(r) => List.filter(x => x != "", String.split_on_char(',', r))
  | None => []
  };

let fetch = (~at=?, ~settled=false, c: co, src) => {
  let (o, head) = other(~settled, src);
  let head = Option.value(at, ~default=head);
  let f = Remote.fetch(~into=c.p, ~from=[o], ~limits=Remote.full, head);
  (head, f);
};

/* after phase 6: every term's status and every test's outcome, to say what
   a merge broke (two merged cards were written against a Card type the other
   side had changed; the merge said "0 conflicts" and nothing flagged them) */
let health = (c: co) => (
  List.map((r: Report.t) => (r.path, r), Report.tree(c.p.st, c.wt.draft, c.wt.head)),
  List.map((t: Testing.test) => (Testing.path_str(t.path), t.result.outcome), Testing.results(c.p.st, c.wt.head)),
);

let why = (r: Report.t) =>
  Report.status_name(r.status)
  ++ (
    switch (r.marks, r.failure, r.open_names) {
    | ([m, ..._], _, _) => ": " ++ m.message
    | ([], Some(f), _) => ": " ++ f
    | ([], None, [x, ..._]) => ": open " ++ x
    | _ => ""
    }
  );

/* what was complete (or is new) before and is not now; tests that passed
   (or are new) and do not now. Roots are named: a term whose own problem is
   a mark, a failure, an open name or a hole, and a test that fails. What
   only relies on a broken term, or only became indeterminate through one,
   is counted (phase 7: a conflict's dependents filled ~60 lines) */
let broken_by = (~before as (terms0, tests0), ~after as (terms1, tests1), ~except) => {
  let newly =
    List.filter(
      ((p, r: Report.t)) =>
        r.status != Report.Complete && !List.mem(p, except)
        && (switch (List.assoc_opt(p, terms0)) { | Some((r0: Report.t)) => r0.status == Report.Complete | None => true }),
      terms1,
    );
  let downstream = (r: Report.t) => r.status == Report.Relies || r.status == Report.Indeterminate;
  let roots = List.filter_map(((p, r: Report.t)) => downstream(r) ? None : Some(p ++ " (" ++ why(r) ++ ")"), newly);
  let users = List.length(List.filter(((_, r)) => downstream(r), newly));
  let tests_newly =
    List.filter(
      ((p, o)) => o != Testres.Pass && (switch (List.assoc_opt(p, tests0)) { | Some(o0) => o0 == Testres.Pass | None => true }),
      tests1,
    );
  let failing = List.filter_map(((p, o)) => o == Testres.Fail || o == Testres.Broken ? Some(p ++ " (" ++ Testres.outcome_name(o) ++ ")") : None, tests_newly);
  let undecided = List.length(List.filter(((_, o)) => o == Testres.Indeterminate, tests_newly));
  let tail =
    users + undecided == 0
      ? []
      : [Printf.sprintf("%s%d term(s) and %d test(s) that only use what is broken or in conflict", roots == [] ? "" : "and ", users, undecided)];
  (roots @ tail, failing);
};

/* p36, phase 5: the head a checkout proposed, if it has an open proposal on
   the board (the earliest, by task). A merge takes that, not the checkout's
   current head: a contributor keeps working after proposing, and its clone
   may be mid-rebase with conflicts by the time the maintainer merges. */
let proposed_head = (src: string): option((string, Hash.t)) =>
  switch (Sys.getenv_opt("ARBOR_BOARD")) {
  | Some(b) when b != "" && Sys.file_exists(b) =>
    let base = p => Filename.basename(String.length(p) > 1 && p.[String.length(p) - 1] == '/' ? String.sub(p, 0, String.length(p) - 1) : p);
    List.find_map(
      (t: Board.task) =>
        switch (t.proposal, t.done_) {
        | (Some(pr), None) =>
          switch (Disk.words(pr)) {
          | [co, h, ..._] when base(co) == base(src) => Some((t.id, h))
          | _ => None
          }
        | _ => None
        },
      Board.all(b),
    )
  | _ => None
  };

/* the terms of a commit that hold a Conflict object */
let conflicted = (st, h): list(string) =>
  List.filter_map(
    ((p, t)) =>
      switch (Store.get(st, t)) {
      | Some(Store.Conflict(_)) => Some(String.concat("/", p))
      | _ => None
      },
    Translate.flatten(st, h),
  );

/* ---- printing --------------------------------------------------------------------------- */

let rec flag = (name, args) =>
  switch (args) {
  | [f, v, ..._] when f == name => Some(v)
  | [_, ...rest] => flag(name, rest)
  | [] => None
  };

let rec drop_flags = args =>
  switch (args) {
  | ["--fuel", _, ...rest] => drop_flags(rest)
  | [a, ...rest] when String.length(a) > 1 && String.sub(a, 0, 2) == "--" => drop_flags(rest)
  | [a, ...rest] => [a, ...drop_flags(rest)]
  | [] => []
  };

let path = s => String.split_on_char('/', s);

/* p36: free text (a description, evidence, a comment): the words, or a file
   with -F (phase 2: unquoted evidence with ; or ( was refused by the shell
   check, three times) */
let text_of = (root, words) =>
  switch (words) {
  | ["-F", f, ..._] =>
    let f = Filename.is_relative(f) ? Filename.concat(root, f) : f;
    Sys.file_exists(f) ? String.trim(Disk.read_file(f)) : fail("no file " ++ f ++ " (-F reads the text from a file you wrote)");
  | ws => String.concat(" ", ws)
  };

/* p36: the grafts in a draft: (path, commit, opened) */
let rec graft_slots = (~at=[], d: Working.draft) =>
  List.concat_map(
    ((n, it)) =>
      switch (it) {
      | Working.Sealed(Namespace.Graft(h)) => [(at @ [n], h, false)]
      | Working.Dir({graft: true, from: Some(h), _}) => [(at @ [n], h, true)]
      | Working.Dir(sub) => graft_slots(~at=at @ [n], sub.items)
      | _ => []
      },
    d,
  );

/* what differs between two commits of a package, at the typed level */
let content_diff = (sa, a, sb, b): (int, list(string)) => {
  let (n, ch) = Moves.changes(sa, a, sb, b);
  (n, List.map(Moves.show, ch));
};

/* p36: which package and version a graft is, from the checkouts beside
   this one: (package, version or None, the package's latest version). A
   commit that is not a release is named by its change id's package
   (phase 3: lanterns stayed on core v4 after v5, and nothing said so) */
let pinned = (c: co, h: Hash.t): option((string, string, option(string), option(string))) => {
  let parent = Filename.dirname(c.root);
  let sibs = List.filter_map(f => {
      let d = Filename.concat(parent, f);
      Sys.is_directory(d) && d != c.root ? Option.map((s: Disk.state) => (s.name, d), Disk.load_state(d)) : None;
    }, Array.to_list(Sys.readdir(parent)));
  let rels = d => List.map(r => (r, String.trim(Disk.read_file(Filename.concat(Filename.concat(Disk.arbor(d), "releases"), r)))), releases(d));
  let is_v = n => String.length(n) > 1 && n.[0] == 'v' && String.for_all(ch => ch >= '0' && ch <= '9', String.sub(n, 1, String.length(n) - 1));
  let latest = d => List.fold_left((m, (r, _)) => is_v(r) && (m == None || int_of_string(String.sub(r, 1, String.length(r) - 1)) > int_of_string(String.sub(Option.get(m), 1, String.length(Option.get(m)) - 1))) ? Some(r) : m, None, rels(d));
  /* a commit released more than once is its newest release (phase 4:
     lanterns v5 and v6 tag one commit, and status called a graft of v6
     "v5, behind: v6 is out") */
  let vnum = r => int_of_string(String.sub(r, 1, String.length(r) - 1));
  switch (List.find_map(((n, d)) => {
      let vs = List.filter_map(((r, rh)) => rh == h && is_v(r) ? Some(r) : None, rels(d));
      vs == [] ? None : Some((n, d, List.fold_left((m, r) => vnum(r) > vnum(m) ? r : m, List.hd(vs), vs)));
    }, sibs)) {
  | Some((n, d, r)) => Some((n, d, Some(r), latest(d)))
  | None =>
    switch (Store.change_of(c.p.st, h)) {
    | Some(ch) =>
      switch (String.rindex_opt(ch, '-')) {
      | Some(i) =>
        let n = String.sub(ch, 0, i);
        Option.map(((_, d)) => (n, d, None, latest(d)), List.find_opt(((n', _)) => n' == n, sibs));
      | None => None
      }
    | None => None
    };
  };
};

/* how far a pinned commit is from a release of its package, in terms */
let distance = (c: co, h: Hash.t, d: string, release: string): option((int, list(string))) => {
  let f = Filename.concat(Filename.concat(Disk.arbor(d), "releases"), release);
  if (!Sys.file_exists(f)) {
    None;
  } else {
    let (st, _) = Disk.load_store(d);
    Some(content_diff(c.p.st, h, st, String.trim(Disk.read_file(f))));
  };
};

let show_diff = ds => {
  let n = List.length(ds);
  String.concat(" ", List.filteri((i, _) => i < 6, ds)) ++ (n > 6 ? " …" : "");
};

/* a graft, said in a line: "core v4, behind: v6 is out; 2 of 41 terms
   differ (…)". Behind means terms differ, not that a bigger number exists */
let pin_line = (c: co, at: string, h: Hash.t): string => {
  let behind = (d, l, what) =>
    switch (distance(c, h, d, l)) {
    | Some((_, [])) => what ++ " (" ++ l ++ " is out, with the same terms: nothing to move)"
    | Some((m, ds)) =>
      what ++ ", behind: " ++ l ++ " is out; " ++ string_of_int(List.length(ds)) ++ " of " ++ string_of_int(m)
      ++ " entries differ (" ++ show_diff(ds) ++ ") (p37 graft " ++ at ++ " " ++ d ++ "@" ++ l ++ ")"
    | None => what ++ ", behind: " ++ l ++ " is out (p37 graft " ++ at ++ " " ++ d ++ "@" ++ l ++ ")"
    };
  switch (pinned(c, h)) {
  | Some((n, _, Some(v), Some(l))) when v == l => n ++ " " ++ v ++ " (the latest)"
  | Some((n, d, Some(v), Some(l))) => behind(d, l, n ++ " " ++ v)
  | Some((n, d, None, Some(l))) => behind(d, l, n ++ " at " ++ Hash.short(h) ++ ", not a release")
  | Some((n, _, None, None)) => n ++ " at " ++ Hash.short(h) ++ ", not a release"
  | Some((n, _, Some(v), None)) => n ++ " " ++ v
  | None => Hash.short(h)
  };
};

/* p36: a term in a line: its full path, its type, a declared type's
   constructors (what `status` on a dependency or a directory lists) */
let term_line = (c: co, full: list(string)) => {
  /* a type is named by its shortest path */
  let names =
    List.map(((p, h)) => (h, String.concat("/", p)), Translate.flatten(c.p.st, Translate.at(c.p.st, Store.L_wired, c.wt.head)))
    |> List.stable_sort(((_, a), (_, b)) => compare(String.length(a), String.length(b)));
  let ty =
    switch (Option.bind(Translate.term_at(c.p.st, Translate.at(c.p.st, Store.L_typed, c.wt.head), full), Store.get(c.p.st))) {
    | Some(Store.Typed(_, t)) => "  : " ++ Ty.with_names(h => List.assoc_opt(h, names), () => Ty.show(t))
    | _ => ""
    };
  let ctors =
    switch (Option.bind(Translate.term_at(c.p.st, Translate.at(c.p.st, Store.L_wired, c.wt.head), full), Store.get(c.p.st))) {
    | Some(Store.Linked(Linked.Decl(_, cs))) =>
      " = "
      ++ String.concat(
           " | ",
           List.map(
             ((k, fs)) =>
               String.concat(" ", [k, ...List.map(f => Ty.with_names(h => List.assoc_opt(h, names), () => Ty.show_atom(["a", "b", "c"], f)), fs)]),
             cs,
           ),
         )
    /* p37, after phase 10: an alias's body (workers opened a dependency
       to read one record alias) */
    | Some(Store.Linked(Linked.Alias(n, body))) =>
      let ps = List.filteri((i, _) => i < n, ["a", "b", "c", "d", "e"]);
      (ps == [] ? "" : " " ++ String.concat(" ", ps))
      ++ " = "
      ++ Ty.with_names(h => List.assoc_opt(h, names), () => Ty.show_in(List.rev(ps), body))
    | _ => ""
    };
  "\n    " ++ String.concat("/", full) ++ ty ++ ctors;
};

/* which of this checkout's terms use what is under `p` */
let used_by = (c: co, p: string) => {
  let us = List.sort_uniq(compare, List.map(((dt, k, _, _, _)) => String.concat("/", dt @ [k]), Refactor.uses(c.wt.draft, path(p))));
  us == [] ? "\n  used by none of your terms" : "\n  used by " ++ string_of_int(List.length(us)) ++ " of your terms: " ++ String.concat(", ", us);
};

/* after phase 7: the package a checkout works on: its own name, or for a
   contributor's clone (agent-on-pkg, agent-on-pkg.TASK) the pkg */
let index_sub = (s, sub) => {
  let (n, m) = (String.length(s), String.length(sub));
  let rec go = i => i + m > n ? None : String.sub(s, i, m) == sub ? Some(i) : go(i + 1);
  go(0);
};

let package_of_name = (n: string) =>
  switch (index_sub(n, "-on-")) {
  | Some(i) =>
    let rest = String.sub(n, i + 4, String.length(n) - i - 4);
    switch (String.index_opt(rest, '.')) {
    | Some(j) => String.sub(rest, 0, j)
    | None => rest
    };
  | None => n
  };

/* after phase 7: proposals on the board to this checkout's package that are
   not merged yet, with the terms each would add (the balance passes said
   "greenhouse does not exist yet" while greenhouse waited in a batch) */
let open_proposals = (c: co): list(string) =>
  switch (Sys.getenv_opt("ARBOR_BOARD")) {
  | Some(b) when b != "" && Sys.file_exists(b) =>
    let pkg = package_of_name(c.wt.name);
    let ours = Moves.entries(c.p.st, c.wt.head);
    List.filter_map(
      (t: Board.task) =>
        switch (t.proposal, t.done_) {
        | (Some(pr), None) =>
          switch (Disk.words(pr)) {
          /* a proposal already merged here is not open (phase 8: merged
             proposals stayed listed until their batch closed) */
          | [_, h, ..._] when Hash.equal(h, c.wt.head) || Dag.is_ancestor(c.p.st, h, c.wt.head) == Dag.Yes => None
          | [co, h, ..._] when co != c.root && package_of_name(Filename.basename(co)) == pkg =>
            switch (Disk.load_state(co)) {
            | Some(_) =>
              let (st, _) = Disk.load_store(co);
              let adds = List.filter_map(((p, _)) => List.mem_assoc(p, ours) ? None : Some(p), Moves.entries(st, h));
              let n = List.length(adds);
              Some(t.id ++ (adds == [] ? " (adds no new term)" : " adds " ++ String.concat(", ", List.filteri((i, _) => i < 4, adds)) ++ (n > 4 ? " …" : "")));
            | None => None
            }
          | _ => None
          }
        | _ => None
        },
      Board.all(b),
    );
  | _ => []
  };

let status = (c: co, rest) => {
  let json = List.mem("--json", rest);
  let only = drop_flags(rest);
  /* a path that is not a term: say what it is (found by the solo baseline:
     `p37 status deps/host` said "failed: not built") */
  let (only, others) =
    List.partition(
      p =>
        switch (Working.item_at(c.wt.draft, path(p))) {
        | Some(Working.Text(_)) => true
        | _ => false
        },
      only,
    );
  List.iter(
    p =>
      print_endline(
        p
        ++ "  "
        ++ (
          switch (Working.item_at(c.wt.draft, path(p))) {
          | Some(Working.Sealed(Namespace.Graft(h))) =>
            /* p36: what a sealed dependency offers, by full path (found by the
               tiny run: its terms were undiscoverable without opening it),
               which version it is, and who uses it (phase 3) */
            "a dependency: " ++ pin_line(c, p, h) ++ "; kept sealed, `p37 open " ++ p ++ "` unfolds it"
            ++ used_by(c, p)
            ++ "\n  it offers:"
            ++ String.concat("", List.map(((tp, _)) => term_line(c, path(p) @ tp), Translate.flatten(c.p.st, h)))
          | Some(Working.Sealed(_)) => "an entry kept by hash (a conflict, or not held here)"
          /* p36: a directory lists its terms with their types (phase 3:
             `status deps/ui` on an opened dependency said only that it was
             a directory) */
          | Some(Working.Dir(d)) =>
            (d.graft ? "an opened dependency: " ++ Option.fold(~none="", ~some=h => pin_line(c, p, h), d.from) ++ used_by(c, p) ++ "\n  it offers:" : "a directory; its terms:")
            ++ String.concat("", List.map(((dt, k, _)) => term_line(c, path(p) @ dt @ [k]), Refactor.terms(d.items)))
          | _ => "no such term"
          }
        ),
      ),
    others,
  );
  let reports =
    only == [] && others == []
      ? Report.tree(c.p.st, c.wt.draft, c.wt.head)
      : List.map(p => Report.term(c.p.st, c.wt.draft, c.wt.head, path(p)), only);
  let tests = Testing.results(c.p.st, c.wt.head);
  /* p37, after phase 11: your own terms; a dependency's only with --deps
     (or when asked for by path), the rest as a count */
  let deps_too = List.mem("--deps", rest) || only != [];
  let (shown, hidden) = List.partition((r: Report.t) => deps_too || !Report.is_dep(r.path), reports);
  /* gnome-dig: why a term is not complete, in three kinds. Out of fuel is
     not wrong, only not known (the budget ran out: P37_FUEL, --fuel); a term
     that only waits on such terms is not wrong either; the rest are. */
  let out_of_fuel = (r: Report.t) => {
    let says = s => {
      let k = "out of fuel";
      let n = String.length(s) and m = String.length(k);
      let rec at = i => i + m <= n && (String.sub(s, i, m) == k || at(i + 1));
      at(0);
    };
    (r.status == Report.Failed || r.status == Report.Indeterminate)
    && (Option.fold(~none=false, ~some=says, r.failure) || Option.fold(~none=false, ~some=says, r.value));
  };
  let unknown = Hashtbl.create(64);
  List.iter((r: Report.t) => if (out_of_fuel(r)) { Hashtbl.replace(unknown, r.path, ()) }, reports);
  /* waiting: relies only on terms not run to the end, or on terms that wait */
  let rec settle = () => {
    let grew =
      List.fold_left(
        (g, r: Report.t) =>
          r.status == Report.Relies && !Hashtbl.mem(unknown, r.path) && r.relies_on != [] && List.for_all(p => Hashtbl.mem(unknown, p), r.relies_on)
            ? {
              Hashtbl.replace(unknown, r.path, ());
              true;
            }
            : g,
        false,
        reports,
      );
    if (grew) {
      settle();
    };
  };
  settle();
  let kind = (r: Report.t) => r.status == Report.Complete ? `Complete : out_of_fuel(r) ? `Fuel : Hashtbl.mem(unknown, r.path) ? `Waits : `Wrong;
  let all = List.mem("--all", rest);
  if (json) {
    print_endline("[" ++ String.concat(",\n ", List.map(Report.to_json, reports)) ++ "]");
  } else {
    /* gnome-dig: the terms that need a look; every term with --all (or by path) */
    let listed = all || only != [] ? shown : List.filter((r: Report.t) => kind(r) == `Wrong, shown);
    List.iter(r => print_endline(Report.to_line(r)), listed);
    let n_of = k => List.length(List.filter(r => kind(r) == k, shown));
    if (!all && only == []) {
      Printf.printf(
        "your terms: %d, %d complete%s%s%s%s\n",
        List.length(shown),
        n_of(`Complete),
        n_of(`Wrong) > 0 ? Printf.sprintf(", %d with something to fix (above)", n_of(`Wrong)) : "",
        n_of(`Fuel) > 0 ? Printf.sprintf(", %d not run to the end (out of fuel: a budget of %d step%s, P37_FUEL)", n_of(`Fuel), Pipeline.fuel_limit^, Pipeline.fuel_limit^ == 1 ? "" : "s") : "",
        n_of(`Waits) > 0 ? Printf.sprintf(", %d waiting on those", n_of(`Waits)) : "",
        n_of(`Complete) < List.length(shown) ? " (p37 status --all lists every term)" : "",
      );
    };
    if (hidden != []) {
      let bad = List.length(List.filter((r: Report.t) => r.status != Report.Complete, hidden));
      Printf.printf(
        "dependencies' terms: %d (%s; p37 status --deps lists them)\n",
        List.length(hidden),
        bad == 0 ? "all complete" : string_of_int(bad) ++ " not complete",
      );
    };
    /* p36: every dependency's version, on every full status, so a stale
       pin is seen (phase 3); and whether this head is released (phase 5) */
    if (only == [] && others == []) {
      switch (released_as(c.root, c.wt.head), releases(c.root)) {
      | ([_, ..._] as rs, _) => print_endline("release: the head is " ++ String.concat(", ", rs))
      | ([], []) => ()
      | ([], rs) => print_endline("release: the head is not released (the latest is " ++ List.nth(rs, List.length(rs) - 1) ++ ")")
      };
      List.iter(
        ((at, h, _)) => {
          let at = String.concat("/", at);
          print_endline("dependency " ++ at ++ ": " ++ pin_line(c, at, h));
        },
        graft_slots(c.wt.draft),
      );
    };
    if (only == [] && others == []) {
      switch (open_proposals(c)) {
      | [] => ()
      | ps =>
        print_endline("open proposals to " ++ package_of_name(c.wt.name) ++ ", not merged yet (a change to every term of a kind should cover these too):");
        List.iter(p => print_endline("  " ++ p), ps);
      };
    };
    let (own_t, dep_t) = List.partition((t: Testing.test) => !Report.is_dep(Testing.path_str(t.path)), tests);
    print_endline(
      "tests: "
      ++ Testing.show_counts(Testing.rollup(own_t, []))
      ++ (dep_t == [] ? "" : "   dependencies' tests: " ++ Testing.show_counts(Testing.rollup(dep_t, []))),
    );
  };
  let incomplete = List.length(List.filter((r: Report.t) => r.status != Report.Complete, reports));
  let ok = incomplete == 0 && Testing.gate(tests);
  /* the result in words too: a worker may not be able to read the exit code.
     gnome-dig: what is wrong, apart from what is only not known (out of
     fuel, or waiting on that), and which tests do not pass and why */
  if (!json) {
    let count = k => List.length(List.filter(r => kind(r) == k, reports));
    let failing = List.filter((t: Testing.test) => t.result.outcome != Testres.Pass, tests);
    let fuel_test = (t: Testing.test) => Option.fold(~none=false, ~some=n => n == "out of fuel", t.result.note);
    let (cut, failing) = List.partition(fuel_test, failing);
    List.iteri(
      (i, t: Testing.test) =>
        if (i < 5) {
          print_endline(
            "test "
            ++ Testing.path_str(t.path)
            ++ ": "
            ++ Testres.outcome_name(t.result.outcome)
            ++ Option.fold(~none="", ~some=n => " (" ++ n ++ ")", t.result.note),
          );
        },
      failing @ cut,
    );
    let parts =
      List.filter_map(
        x => x,
        [
          count(`Wrong) > 0 ? Some(Printf.sprintf("%d term(s) with something to fix", count(`Wrong))) : None,
          count(`Fuel) > 0 ? Some(Printf.sprintf("%d not run to the end (out of fuel)", count(`Fuel))) : None,
          count(`Waits) > 0 ? Some(Printf.sprintf("%d waiting on those", count(`Waits))) : None,
          failing != [] ? Some(Printf.sprintf("%d test(s) not passing", List.length(failing))) : None,
          cut != [] ? Some(Printf.sprintf("%d test(s) not run to the end (out of fuel)", List.length(cut))) : None,
        ],
      );
    print_endline(
      ok
        ? "result: done: every term complete, every test passing (exit 0)"
        : "result: not yet: " ++ String.concat(", ", parts) ++ " (exit 1)",
    );
  };
  ok ? 0 : 1;
};

let test = (c: co, rest) => {
  let json = List.mem("--json", rest);
  let only = List.map(path, drop_flags(rest));
  let deps_too = List.mem("--deps", rest);
  let tests =
    List.filter(
      (t: Testing.test) =>
        only == []
          ? deps_too || !Report.is_dep(Testing.path_str(t.path)) : List.exists(p => Testing.is_prefix(p, t.path), only),
      Testing.results(c.p.st, c.wt.head),
    );
  if (json) {
    print_endline("[" ++ String.concat(",\n ", List.map(Report.test_json, tests)) ++ "]");
  } else {
    List.iter(t => print_endline(Report.test_line(t)), tests);
    print_endline(string_of_int(List.length(tests)) ++ " tests: " ++ Testing.show_counts(Testing.rollup(tests, [])));
  };
  /* p36: a term in a test/ directory that does not build is not a test at
     all (no type), so it would vanish: report it (phase 1) */
  let unbuilt =
    List.filter_map(
      ((dir, k, _)) => {
        let p = dir @ [k];
        if (List.mem("test", dir) && !List.exists((t: Testing.test) => t.path == p, tests)) {
          let r = Report.term(c.p.st, c.wt.draft, c.wt.head, p);
          r.status == Report.Failed ? Some((String.concat("/", p), Option.value(r.failure, ~default="?"))) : None;
        } else {
          None;
        };
      },
      Refactor.terms(c.wt.draft),
    );
  if (!json) {
    List.iter(((p, why)) => print_endline("⚠ " ++ p ++ "  does not build, so it is not a test: " ++ why), unbuilt);
    print_endline(
      Testing.gate(tests) && unbuilt == [] ? "result: every test passes (exit 0)" : "result: not every test passes (exit 1)",
    );
  };
  Testing.gate(tests) && unbuilt == [] ? 0 : 1;
};

let contains_sub = (s, sub) => {
  let (n, k) = (String.length(s), String.length(sub));
  let rec go = i => i + k <= n && (String.sub(s, i, k) == sub || go(i + 1));
  go(0);
};

/* ---- p37, after phase 12: the play page, and real use of it ------------------ */

/* this checkout's stored objects as a script, `window.PARTY = {name, head,
   objects}`, for the play page: only what the head reaches (its tree and its
   grafts' trees, not the history behind them); the page verifies and builds
   each object. The number of objects written. */
let write_party = (~history=false, c: co, file) => {
  let seen = Hashtbl.create(1024);
  let rec reach = h =>
    if (!Hashtbl.mem(seen, h)) {
      Hashtbl.add(seen, h, ());
      List.iter(((label, k)) => label == "parent" && !history ? () : reach(k), Store.children(c.p.st, h));
    };
  reach(c.wt.head);
  let objs =
    Hashtbl.fold(
      (h, (), acc) =>
        switch (Store.get(c.p.st, h)) {
        | Some(o) when Store.is_text_level(o) =>
          switch (Disk.encode(o)) {
          | Some(e) => [js(h) ++ ": " ++ js(e), ...acc]
          | None => acc
          }
        | _ => acc
        },
      seen,
      [],
    );
  Disk.write_file(
    file,
    "window.PARTY = {\"name\": " ++ js(c.wt.name) ++ ", \"head\": " ++ js(c.wt.head) ++ ", \"objects\": {"
    ++ String.concat(",\n", objs) ++ "}};\n",
  );
  List.length(objs);
};

/* where the prototype is (its built player, public/ and scripts/): P37_HOME,
   else three directories above this executable (_build/default/bin) */
let p37_home = () =>
  switch (Sys.getenv_opt("P37_HOME")) {
  | Some(h) when h != "" => h
  | _ =>
    let exe = try(Unix.realpath(Sys.executable_name)) { | _ => Sys.executable_name };
    Filename.dirname(Filename.dirname(Filename.dirname(Filename.dirname(exe))));
  };

/* `p37 use --browser`, `p37 qa --browser`: the gestures go through the play
   page in headless Chrome (scripts/use-browser.mjs), with real mouse and key
   events. Screenshots land in .p37-shots/TIME-PID/ in the checkout (p37 ignores it). */
let browser_run = (~live=false, c: co, mode, runs: list((string, string, list(string)))) => {
  let home = p37_home();
  let player = Filename.concat(home, "_build/default/webplay/main.bc.js");
  let page = Filename.concat(home, "public/play.html");
  let driver = Filename.concat(home, "scripts/use-browser.mjs");
  if (!Sys.file_exists(player)) {
    fail("the play page is not built: run `dune build webplay/main.bc.js` in " ++ home);
  };
  let dir = Filename.temp_dir("p37-play-", "");
  Disk.write_file(Filename.concat(dir, "play.js"), Disk.read_file(player));
  Disk.write_file(Filename.concat(dir, "play.html"), Disk.read_file(page));
  ignore(write_party(c, Filename.concat(dir, "party.js")));
  let spec =
    "{\"mode\": " ++ js(mode) ++ ", \"live\": " ++ (live ? "true" : "false") ++ ", \"runs\": ["
    ++ String.concat(
         ", ",
         List.map(
           ((name, app, steps)) =>
             "{\"name\": " ++ js(name) ++ ", \"app\": " ++ js(app) ++ ", \"steps\": ["
             ++ String.concat(", ", List.map(js, steps)) ++ "]}",
           runs,
         ),
       )
    ++ "]}";
  let spec_file = Filename.concat(dir, "spec.json");
  Disk.write_file(spec_file, spec);
  /* one folder per run: an agent may run two at once */
  let shots = Filename.concat(Filename.concat(c.root, ".p37-shots"), Printf.sprintf("%s-%d", Unix.(let t = localtime(time()); Printf.sprintf("%02d%02d%02d", t.tm_hour, t.tm_min, t.tm_sec)), Unix.getpid()));
  flush(stdout);
  let code =
    Sys.command(String.concat(" ", List.map(Filename.quote, ["node", driver, dir, spec_file, shots])));
  ignore(Sys.command("rm -rf " ++ Filename.quote(dir)));
  code;
};

/* a small JSON reader, for a person's report (p37 board report): objects,
   arrays, strings, and numbers, true, false and null read as their text */
type json =
  | JStr(string)
  | JArr(list(json))
  | JObj(list((string, json)));

let parse_json = (s: string): json => {
  let n = String.length(s);
  let i = ref(0);
  let rec ws = () =>
    if (i^ < n && (s.[i^] == ' ' || s.[i^] == '\n' || s.[i^] == '\r' || s.[i^] == '\t')) {
      incr(i);
      ws();
    };
  let expect = ch => {
    ws();
    if (i^ >= n || s.[i^] != ch) {
      fail(Printf.sprintf("the report is not JSON: expected %c at %d", ch, i^));
    };
    incr(i);
  };
  let utf8 = (b, cp) =>
    if (cp < 0x80) {
      Buffer.add_char(b, Char.chr(cp));
    } else if (cp < 0x800) {
      Buffer.add_char(b, Char.chr(0xC0 lor (cp lsr 6)));
      Buffer.add_char(b, Char.chr(0x80 lor (cp land 0x3F)));
    } else {
      Buffer.add_char(b, Char.chr(0xE0 lor (cp lsr 12)));
      Buffer.add_char(b, Char.chr(0x80 lor ((cp lsr 6) land 0x3F)));
      Buffer.add_char(b, Char.chr(0x80 lor (cp land 0x3F)));
    };
  let str = () => {
    expect('"');
    let b = Buffer.create(16);
    let rec go = () =>
      if (i^ >= n) {
        fail("the report is not JSON: a string does not end");
      } else {
        let ch = s.[i^];
        incr(i);
        if (ch == '"') {
          ();
        } else if (ch == '\\' && i^ < n) {
          let e = s.[i^];
          incr(i);
          switch (e) {
          | 'n' => Buffer.add_char(b, '\n')
          | 't' => Buffer.add_char(b, '\t')
          | 'r' => Buffer.add_char(b, '\r')
          | 'b' => Buffer.add_char(b, '\b')
          | 'f' => Buffer.add_char(b, '\012')
          | 'u' when i^ + 4 <= n =>
            utf8(b, int_of_string("0x" ++ String.sub(s, i^, 4)));
            i := i^ + 4;
          | c => Buffer.add_char(b, c)
          };
          go();
        } else {
          Buffer.add_char(b, ch);
          go();
        };
      };
    go();
    Buffer.contents(b);
  };
  let rec value = () => {
    ws();
    if (i^ >= n) {
      fail("the report is not JSON: it ends early");
    };
    switch (s.[i^]) {
    | '"' => JStr(str())
    | '[' =>
      incr(i);
      ws();
      if (i^ < n && s.[i^] == ']') {
        incr(i);
        JArr([]);
      } else {
        let rec items = acc => {
          let v = value();
          ws();
          if (i^ < n && s.[i^] == ',') {
            incr(i);
            items([v, ...acc]);
          } else {
            expect(']');
            List.rev([v, ...acc]);
          };
        };
        JArr(items([]));
      };
    | '{' =>
      incr(i);
      ws();
      if (i^ < n && s.[i^] == '}') {
        incr(i);
        JObj([]);
      } else {
        let rec fields = acc => {
          let k = str();
          expect(':');
          let v = value();
          ws();
          if (i^ < n && s.[i^] == ',') {
            incr(i);
            fields([(k, v), ...acc]);
          } else {
            expect('}');
            List.rev([(k, v), ...acc]);
          };
        };
        JObj(fields([]));
      };
    | _ =>
      let j = ref(i^);
      while (j^ < n && !List.mem(s.[j^], [',', ']', '}', ' ', '\n', '\r', '\t'])) {
        incr(j);
      };
      let t = String.sub(s, i^, j^ - i^);
      i := j^;
      JStr(t);
    };
  };
  value();
};

/* a text literal in the language, quoted, with backslash, quote, newline and tab escaped */
let literal = t => {
  let b = Buffer.create(String.length(t) + 2);
  Buffer.add_char(b, '"');
  String.iter(
    fun
    | '"' => Buffer.add_string(b, "\\\"")
    | '\\' => Buffer.add_string(b, "\\\\")
    | '\n' => Buffer.add_string(b, "\\n")
    | '\t' => Buffer.add_string(b, "\\t")
    | ch => Buffer.add_char(b, ch),
    t,
  );
  Buffer.add_char(b, '"');
  Buffer.contents(b);
};

/* a task on the board for a bug; its id */
let file_bug = (~pkg, ~title, ~body, ~by) => {
  let b = board();
  let rec fresh = n => {
    let id = "BUG-" ++ string_of_int(n);
    switch (Sys.mkdir(Filename.concat(b, id), 0o755)) {
    | () => id
    | exception (Sys_error(_)) => fresh(n + 1)
    };
  };
  let id = fresh(1);
  Board.add(b, ~id, ~title=pkg ++ ": " ++ title, ~body, ~role="contributor");
  Disk.write_file(Filename.concat(Filename.concat(b, id), "package"), pkg);
  Disk.write_file(Filename.concat(Filename.concat(b, id), "filed-by"), by);
  id;
};

/* the package that owns an app at PATH in a checkout named NAME, and the
   app's path in that package's own checkout: the innermost deps/X, else this
   checkout's package (a clone "agent-on-pkg.TASK" is pkg's) */
let owner_of = (name, app) => {
  let segs = path(app);
  let rec last_dep = (segs, found) =>
    switch (segs) {
    | ["deps", x, ...rest] => last_dep(rest, Some((x, rest)))
    | [_, ...rest] => last_dep(rest, found)
    | [] => found
    };
  switch (last_dep(segs, None)) {
  | Some((x, rest)) => (x, String.concat("/", rest))
  | None =>
    let base =
      switch (String.index_opt(name, '.')) {
      | Some(k) => String.sub(name, 0, k)
      | None => name
      };
    let pkg =
      switch (Str.search_forward(Str.regexp_string("-on-"), base, 0)) {
      | k => String.sub(base, k + 4, String.length(base) - k - 4)
      | exception Not_found => base
      };
    (pkg, app);
  };
};

/* p37, after phase 12: a person's report from the play page (its "report a
   problem"): their note and the gestures since the app started, filed as a
   bug whose usage check is the replay. Reads nothing from a checkout: during
   a run the page's checkout is a maintainer's, mid-edit. */
let board_report = file => {
        let r = parse_json(Disk.read_file(file));
        let field = k =>
          switch (r) {
          | JObj(fs) => List.assoc_opt(k, fs)
          | _ => None
          };
        let text = k => switch (field(k)) { | Some(JStr(t)) => t | _ => "" };
        let steps =
          switch (field("steps")) {
          | Some(JArr(xs)) => List.filter_map(fun | JStr(t) => Some(t) | _ => None, xs)
          | _ => []
          };
        let (app, note, party, head) = (text("app"), String.trim(text("note")), text("party"), text("head"));
        if (app == "" || note == "" || party == "") {
          fail("a report needs an app, a party and a note");
        };
        let (pkg, rel) = owner_of(party, app);
        /* the title: the note's first sentence */
        let first = List.hd(String.split_on_char('\n', note));
        let first =
          switch (Str.search_forward(Str.regexp("[.!?]\\( \\|$\\)"), first, 0)) {
          | k => String.sub(first, 0, k)
          | exception Not_found => first
          };
        let title = String.length(first) > 70 ? String.sub(first, 0, 67) ++ "…" : first;
        let slug =
          "reported"
          ++ String.concat(
               "",
               List.map(
                 w => String.capitalize_ascii(String.lowercase_ascii(w)),
                 List.filteri((i, _) => i < 4, List.filter(w => w != "", Str.split(Str.regexp("[^A-Za-z0-9]+"), first))),
               ),
             );
        let check = "{app = " ++ literal(rel) ++ ", steps = [" ++ String.concat(", ", List.map(literal, steps @ ["expect …"])) ++ "]}";
        let body =
          note
          ++ "\n\nReported by a person using " ++ app ++ " in " ++ party ++ "'s play page"
          ++ (head == "" ? "" : " (at #" ++ String.sub(head, 0, min(8, String.length(head))) ++ ")")
          ++ ", after these gestures from the app's start"
          ++ (steps == [] ? " (none: the problem is in what it shows at the start)" : "") ++ ":\n\n"
          ++ String.concat("\n", List.map(g => "  " ++ literal(g), steps))
          ++ "\n\nSee it as they did: add this usage check as qa/" ++ slug ++ ".p37, replacing the last step with an "
          ++ "expect for what the person expected, and run p37 qa --browser qa/" ++ slug
          ++ " (the play page in a browser, with real clicks and keys; without --browser you see the app's logic alone):\n\n  "
          ++ check
          ++ "\n\nFix it in " ++ pkg ++ " (your clone of it): make that check pass with p37 qa --browser, keep every test passing, and propose it.";
        let id = file_bug(~pkg, ~title, ~body, ~by="a person (play page)");
        print_endline("filed " ++ id ++ ": " ++ pkg ++ ": " ++ title);
};

let run_app = (c: co, rest) => {
  let views = List.mem("--views", rest);
  switch (drop_flags(rest)) {
  | [] => fail("usage: p37 run APP [SCRIPT] [--views]")
  | [app, ...script] =>
    let st = c.p.st;
    let at = (level, p) => Translate.term_at(st, Translate.at(st, level, c.wt.head), path(p));
    switch (Option.map(Host.load(st), at(Store.L_typed, app))) {
    | None => fail("no term " ++ app)
    | Some(Error(why)) => fail(app ++ ": " ++ why)
    | Some(Ok(a)) =>
      let msgs =
        switch (script) {
        | [] => []
        | [sp, ..._] =>
          switch (Option.bind(at(Store.L_value, sp), Store.get(st))) {
          | Some(Store.Value(Value.List(ms))) => ms
          | _ => fail(sp ++ " is not a list of messages")
          }
        };
      let show = m => Host.render_text(~indent="    ", Host.node(Host.view_value(st, a, m)));
      let trace = Host.run(st, a, msgs);
      List.iteri(
        (i, (msg, model)) => {
          print_endline(Printf.sprintf("%d. %s  →  %s", i, Option.fold(~none="init", ~some=Value.show, msg), Value.show(model)));
          if (views) {
            print_endline(show(model));
          };
        },
        trace,
      );
      if (!views) {
        print_endline("view:\n" ++ show(snd(List.nth(trace, List.length(trace) - 1))));
      };
      0;
    };
  };
};


/* gnome-dig: time an app frame by frame. The script's messages are sent in
   turn, cycling, N in all; after each, the view is computed and read (as the
   play page does every frame). Prints the median and p90 of each part. */
let bench_app = (c: co, rest) => {
  let n = Option.fold(~none=600, ~some=int_of_string, flag("--n", rest));
  switch (drop_flags(rest)) {
  | [app, sp, ..._] =>
    let st = c.p.st;
    let at = (level, p) => Translate.term_at(st, Translate.at(st, level, c.wt.head), path(p));
    switch (Option.map(Host.load(st), at(Store.L_typed, app))) {
    | None => fail("no term " ++ app)
    | Some(Error(why)) => fail(app ++ ": " ++ why)
    | Some(Ok(a)) =>
      let msgs =
        switch (Option.bind(at(Store.L_value, sp), Store.get(st))) {
        | Some(Store.Value(Value.List(ms))) when ms != [] => Array.of_list(ms)
        | _ => fail(sp ++ " is not a non-empty list of messages")
        };
      let now = Unix.gettimeofday;
      let up = Array.make(n, 0.) and vw = Array.make(n, 0.) and nd = Array.make(n, 0.);
      let model = ref(a.Host.init);
      for (i in 0 to n - 1) {
        let t0 = now();
        model := Host.step(st, a, model^, msgs[i mod Array.length(msgs)]);
        let t1 = now();
        let v = Host.view_value(st, a, model^);
        let t2 = now();
        ignore(Host.node(v));
        let t3 = now();
        up[i] = 1000. *. (t1 -. t0);
        vw[i] = 1000. *. (t2 -. t1);
        nd[i] = 1000. *. (t3 -. t2);
      };
      let stats = (name, xs) => {
        let s = Array.copy(xs);
        Array.sort(compare, s);
        let mean = Array.fold_left((+.), 0., s) /. float_of_int(n);
        let over = Array.fold_left((k, x) => x > 5. ? k + 1 : k, 0, s);
        print_endline(
          Printf.sprintf("%-8s median %7.3f ms  p90 %7.3f  p99 %7.3f  max %7.3f  mean %7.3f  over 5 ms: %d", name, s[n / 2], s[n * 9 / 10], s[n * 99 / 100], s[n - 1], mean, over),
        );
      };
      stats("update", up);
      stats("view", vw);
      stats("node", nd);
      print_endline(Printf.sprintf("model: %s", String.sub(Value.show(model^), 0, min(300, String.length(Value.show(model^))))));
      0;
    };
  | _ => fail("usage: p37 bench APP SCRIPT [--n N]")
  };
};

let log = (c: co) => {
  List.iteri(
    (i, (h, msg, change)) => {
      let k = Testing.rollup(Testing.results(c.p.st, h), []);
      print_endline(
        Printf.sprintf(
          "%s%s%s %s  %s  [%s]",
          i == 0 ? "@ " : "  ",
          Hash.short(h),
          /* phase 5: the log did not show releases */
          (switch (released_as(c.root, h)) { | [] => "" | rs => " (" ++ String.concat(", ", rs) ++ ")" }),
          Option.value(change, ~default="-"),
          msg == "" ? "(no description)" : msg,
          Testing.show_counts(k),
        ),
      );
    },
    Change.log_view(c.p, c.wt),
  );
  0;
};

let diff = (c: co) => {
  let changes = Translate.diff_between(c.p.st, Store.L_text, c.wt.base, c.wt.head);
  List.iter(
    ch =>
      print_endline(
        switch (ch) {
        | Translate.Added(p, _) => "+ " ++ p
        | Translate.Removed(p, _) => "- " ++ p
        | Translate.Changed(p, _, _) => "~ " ++ p
        | Translate.History_only(p, _, _) => "⟲ " ++ p
        | Translate.Regrafted(p, _, _) => "⇢ " ++ p
        },
      ),
    changes,
  );
  if (changes == []) {
    print_endline("nothing in this change");
  };
  0;
};

/* p36: what each side did since they parted, printed by merge and rebase
   (phase 2: a clean merge of "every widget gets a tooltip" missed a widget
   the other side added meanwhile; only reading the result found it) */
let sides = (c: co, ~ours, ~theirs, ~src): list((string, string)) =>
  switch (Dag.merge_base(c.p.st, ours, theirs)) {
  | None => []
  | Some(base) =>
    let did = h =>
      List.filter_map(
        fun
        | Translate.Added(p, _) => Some(("+", p))
        | Translate.Removed(p, _) => Some(("-", p))
        | Translate.Changed(p, _, _) => Some(("~", p))
        | Translate.Regrafted(p, _, _) => Some(("⇢", p))
        | Translate.History_only(_) => None,
        Translate.diff_between(c.p.st, Store.L_text, base, h),
      );
    let (here, there) = (did(ours), did(theirs));
    let show = xs => xs == [] ? "nothing" : String.concat("  ", List.map(((k, p)) => k ++ p, xs));
    print_endline("since the two sides parted (" ++ Hash.short(base) ++ "):");
    print_endline("  here:     " ++ show(here));
    print_endline("  " ++ src ++ ": " ++ show(there));
    let unseen = (xs, ys) => List.filter_map(((k, p)) => k == "+" && !List.exists(((_, q)) => q == p, ys) ? Some(p) : None, xs);
    switch (unseen(here, there), there) {
    | ([], _) | (_, []) => ()
    | (ps, _) =>
      print_endline(
        "  " ++ src ++ "'s work never saw " ++ String.concat(", ", ps)
        ++ " (added here meanwhile): if its change was meant for every term of a kind, check these too",
      )
    };
    switch (unseen(there, here), here) {
    | ([], _) | (_, []) => ()
    | (ps, _) =>
      print_endline(
        "  your work never saw " ++ String.concat(", ", ps) ++ " (added in " ++ src
        ++ "): if your change was meant for every term of a kind, check these too",
      )
    };
    /* for the event: the observatory's merge view shows them */
    let jl = xs => Report.json_list(((k, p)) => Report.json_string(k ++ p), xs);
    [
      ("here", jl(here)),
      ("there", jl(there)),
      ("unseen_there", Report.json_list(Report.json_string, there == [] ? [] : unseen(here, there))),
      ("unseen_here", Report.json_list(Report.json_string, here == [] ? [] : unseen(there, here))),
    ];
  };

/* p36: who depends on this checkout. Every checkout beside it that grafts
   one of its commits, at which release, and which of its terms use `sub`
   (phase 2: core changed its Dict and had no way to ask who uses it) */
let dependents = (c: co, sub: list(string)): list(string) => {
  let rels = List.map(r => (String.trim(Disk.read_file(Filename.concat(Filename.concat(Disk.arbor(c.root), "releases"), r))), r), releases(c.root));
  let version = h =>
    /* every name this commit was released under, versions first */
    switch (List.filter_map(((h', r)) => h' == h ? Some(r) : None, rels)) {
    | [_, ..._] as rs =>
      let (vs, others) = List.partition(r => String.length(r) > 1 && r.[0] == 'v', rs);
      Some(String.concat(" = ", vs @ others));
    | [] =>
      if (Store.get(c.p.st, h) != None && (Hash.equal(h, c.wt.head) || Dag.is_ancestor(c.p.st, h, c.wt.head) == Dag.Yes)) {
        Some(Hash.short(h) ++ " (not a release)");
      } else {
        /* a commit this party made that is no longer in its history (an
           amended change, a moved release) */
        switch (Store.change_of(c.p.st, h)) {
        | Some(ch) when String.starts_with(~prefix=c.wt.name ++ "-", ch) =>
          Some(Hash.short(h) ++ " (an old version of change " ++ ch ++ ", no longer in " ++ c.wt.name ++ "'s history)")
        | _ => None
        };
      }
    };
  let grafts = graft_slots(~at=[]);
  let parent = Filename.dirname(c.root);
  List.concat_map(
    f => {
      let dir = Filename.concat(parent, f);
      switch (Sys.is_directory(dir) && dir != c.root ? Disk.load_state(dir) : None) {
      | None => []
      | Some(s) =>
        let (st, _) = Disk.load_store(dir);
        let d = Working.draft_of(~base=Some(s.head), st, s.head);
        /* grafts of grafts too: a dependency's own dependencies, which the
           checkout can use through it (deps/engine/deps/core/…) */
        let rec all_grafts = (~depth, ~at, d) =>
          List.concat_map(
            ((p, h, opened)) =>
              [
                (at @ p, h, opened),
                ...version(h) == None && depth < 4
                     ? all_grafts(~depth=depth + 1, ~at=at @ p, Working.draft_of(~base=Some(h), st, h)) : [],
              ],
            grafts(d),
          );
        List.concat_map(
          ((at, h, opened)) =>
            switch (version(h)) {
            | None => []
            | Some(v) =>
              let mount = String.concat("/", at);
              let uses = List.sort_uniq(compare, List.map(((dt, k, y, _, _)) => String.concat("/", dt @ [k]) ++ " (" ++ y ++ ")", Refactor.uses(d, at @ sub)));
              [
                s.name ++ ": " ++ mount ++ " at " ++ v ++ (opened ? ", opened (it may patch it)" : "")
                ++ (
                  sub == [] ? "" :
                  uses == []
                    ? "\n    uses nothing under " ++ String.concat("/", sub)
                    : "\n    uses " ++ String.concat("/", sub) ++ " in: " ++ String.concat(", ", uses)
                ),
              ];
            },
          all_grafts(~depth=0, ~at=[], d),
        );
      };
    },
    List.sort(compare, Array.to_list(Sys.readdir(parent))),
  );
};

let usage = {|usage: p37 [-C DIR] COMMAND
  status [--json] [--all] [--deps] [PATH…]  your terms needing a look (--all: every term; --deps: dependencies' too), the tests; a result line
  test [--json] [--deps] [PATH…]    your tests and their checks (--deps: dependencies' too)
  run APP [SCRIPT] [--views]   an app's models on a script, and its view
  log | diff | head            changes so far; what this change did; the head's hash
  describe MESSAGE | new | undo   (MESSAGE: quoted, or -F FILE, here and for the board)
  rm PATH                      remove a term or a directory (files cannot be deleted otherwise)
  resolve --ours|--theirs [PATH…]   keep one side of each conflict (or of those named) as it is
  qa [PATH…]                       run the usage checks: terms under qa/ whose value is {app = "path/app", steps = ["click …", "expect …"]}
  board bug PKG TITLE TEXT|-F FILE  file a bug against PKG (the steps that show it, what you expected, what you got)
  use APP GESTURE…                 use an app as a person does: show, click LABEL, type N|TITLE TEXT, key K, tick, model (-F FILE: one a line)
  rewrite FIELD TEMPLATE [PATH…]    every record field FIELD = e becomes FIELD = TEMPLATE (_ is e); says what it fixed and broke
  rewrite type OLD NEW [PATH…]      every type written as OLD (record fields in any order) becomes NEW
  rewrite add-field TYPE F E [PATH…]  every record with exactly TYPE's other fields gains F = E
  rename FROM TO               rename a term or directory, rewriting its callers
  fetch SRC | rebase SRC
  merge SRC [MESSAGE]          merge another checkout's head in (with a message: always a merge commit)
  graft PATH SRC[@RELEASE]     depend on another checkout (at a release)
  open PATH                    unfold a dependency, to patch it
  release [VERSION | --next]   tag the head as v1, v2, … for others to graft (never overwritten)
  graft                        list the checkouts beside this one, and their releases
  dependents [PATH]            the checkouts that graft this one, at which release, and which of their terms use PATH
  board [show|claim|comment|propose|done] …   the task board
  board done ID [--no-change] EVIDENCE        finish a task (--no-change: nothing needed doing)
  friction TEXT                report something arbor made harder
  hash TERM…                   each term's linked hash (it and everything it uses)
  db migrate                   move an older checkout's .arbor/objects, state and oplog into .arbor/arbor.db
  cache clear                  forget what earlier runs computed (.arbor/cache.db; P37_NOCACHE=1: use none)|};

/* ---- main ----------------------------------------------------------------------------------- */

let () = {
  /* P37_FUEL: each term's budget of VM steps (default 10,000,000). A low one
     makes `status` quick where only the compiled module matters (the checks
     that run in wasm): terms past it fail as out of fuel, and say so */
  switch (Option.bind(Sys.getenv_opt("P37_FUEL"), int_of_string_opt)) {
  | Some(n) when n > 0 => Pipeline.fuel_limit := n
  | _ => ()
  };
  /* gnome-dig: a checkout keeps its history in .arbor/arbor.db (P37_db) */
  Disk.backend := Some(P37_db.Arbordb.backend);
  let argv = Array.to_list(Sys.argv) |> List.tl;
  let (root, argv) =
    switch (argv) {
    | ["-C", dir, ...rest] => (dir, rest)
    | rest => (Sys.getcwd(), rest)
    };
  Option.iter(n => Pipeline.fuel_limit := int_of_string(n), flag("--fuel", argv));
  switch (argv) {
  /* gnome-dig: what purity costs the water, natively: a step's batched
     writes to a 896 x 208 world of Floats (Parr), as the pure water makes
     them: a batch a row in each pass (two rows' tiles in the pass down, one in
     the pass across), every tile of a wet row written. No arbor code runs. */
  /* gnome-dig: move an older checkout's files into .arbor/arbor.db */
  | ["db", "migrate"] =>
    switch (P37_db.Arbordb.migrate(root)) {
    | Ok((n, refused)) =>
      Printf.printf(
        "moved %d objects, the state and the oplog into %s%s; the files .arbor/objects, .arbor/state and .arbor/oplog are no longer read (remove them)\n",
        n,
        P37_db.Arbordb.history_path(root),
        refused > 0 ? Printf.sprintf(" (%d object files did not match their hash and were left out)", refused) : "",
      )
    | Error(m) => fail(root ++ ": " ++ m)
    }
  | ["cache", "clear"] =>
    let p = P37_db.Arbordb.cache_path(root);
    List.iter(f => if (Sys.file_exists(f)) { Sys.remove(f) }, [p, p ++ "-wal", p ++ "-shm"]);
    print_endline("cleared " ++ p);
  | ["parr-bench", ...rest] =>
    let ww = 896 and wh = 208;
    let from = 83;
    let steps = Option.fold(~none=100, ~some=int_of_string, List.nth_opt(rest, 0));
    let a = ref(Parr.make(ww * wh, 0.5));
    let t0 = Unix.gettimeofday();
    for (s in 1 to steps) {
      for (r in wh - 2 downto from) {
        let ws = List.init(2 * ww, k => k < ww ? (r * ww + k, float_of_int(s)) : ((r + 1) * ww + k - ww, 0.25));
        a := Option.get(Parr.set_many(a^, ws));
      };
      for (r in from to wh - 2) {
        let ws = List.init(ww, k => (r * ww + k, float_of_int(s)));
        a := Option.get(Parr.set_many(a^, ws));
      };
    };
    let dt = (Unix.gettimeofday() -. t0) *. 1000. /. float_of_int(steps);
    print_endline(Printf.sprintf("a step's writes (every wet tile, %d rows, both passes): %.3f ms natively (chunks of %d)", wh - 2 - from, dt, Parr.csize));
  /* gnome-dig: compile a term (and every term it reaches) to WebAssembly:
     p37 wasm PATH OUT.wasm. The module exports the term as `main`. */
  /* gnome-dig: each term's identity with everything it uses (its linked
     hash: references there are hashes), for a script to key what it computed
     from the term (world/draw-all.sh keeps each part's result by it) */
  | ["hash", ...terms] =>
    let c = open_co(root);
    let st = c.p.st;
    let linked = Translate.at(st, Store.L_linked, c.wt.head);
    List.iter(
      t =>
        switch (Translate.term_at(st, linked, path(t))) {
        | Some(h) => print_endline(h ++ " " ++ t)
        | None => print_endline("- " ++ t)
        },
      terms,
    );
  | ["wasm", term, out, ..._] =>
    let c = open_co(root);
    let st = c.p.st;
    switch (Translate.term_at(st, Translate.at(st, Store.L_wired, c.wt.head), path(term))) {
    | None => fail("no term " ++ term)
    | Some(h) =>
      List.iter(((p, x)) => Hashtbl.replace(Towasm.paths, x, String.concat("/", p)), Translate.flatten(st, Translate.at(st, Store.L_wired, c.wt.head)));
      /* fragments kept under the checkout, by term hash: a term compiled before is loaded */
      Towasm.cache_dir := Some(Filename.concat(Filename.concat(root, ".arbor"), "wasm"));
      switch (Towasm.link(st, h)) {
      | bytes =>
        Disk.write_file(out, bytes);
        print_endline(
          Printf.sprintf("wrote %s (%d bytes; %d fragments compiled, %d loaded)", out, String.length(bytes), Towasm.cache_misses^, Towasm.cache_hits^),
        );
      | exception (Towasm.Unsupported(why)) => fail(term ++ ": not compiled: " ++ why)
      };
    };
  | ["init", ...rest] =>
    if (Disk.load_state(root) != None) {
      fail("already a checkout");
    };
    let name =
      switch (rest) {
      | [n, ..._] => n
      | [] => Filename.basename(root)
      };
    let p = Remote.party(name);
    let wt = Working.create(p.st, ~id=name, ~name);
    let c = {root, p, wt};
    save(c);
    let snapped = snapshot(c);
    save(c);
    write_files(c);
    event(c, ~cmd="init", ~args=rest, ~before=wt.head, ~snapshotted=snapped);
    print_endline("checkout " ++ name ++ " at " ++ Hash.short(c.wt.head));
  | ["clone", src, dest, ..._] =>
    let (o, head) = other(~settled=true, src);
    let name = Filename.basename(dest);
    Disk.mkdirs(dest);
    let p = Remote.party(name);
    ignore(Remote.fetch(~into=p, ~from=[o], ~limits=Remote.full, head));
    let wt = Change.on(p, ~id=name, ~name, head);
    let c = {root: dest, p, wt};
    save(c);
    write_files(c);
    event(c, ~cmd="clone", ~args=[src], ~before=head, ~snapshotted=false);
    print_endline("cloned " ++ src ++ " into " ++ dest ++ " at " ++ Hash.short(head));
  /* p36: for the observatory, read only (no snapshot, no event): the
     grafts each commit holds, and grafts of grafts, with their change ids */
  /* p36, after phase 5: read only. The apps at the head (what play.html
     offers), with their model types */
  | ["apps", ..._] =>
    let c = open_co(root);
    let t0 = Sys.time();
    let all = Translate.flatten(c.p.st, Translate.at(c.p.st, Store.L_typed, c.wt.head));
    let apps = List.filter(((_, th)) => Host.is_app(c.p.st, th), all);
    List.iter(((p, _)) => print_endline(String.concat("/", p)), apps);
    Printf.printf("%d app(s) among %d terms (%.1fs)\n", List.length(apps), List.length(all), Sys.time() -. t0);
  /* p36, after phase 5: read only. This checkout's stored objects as a
     script, `window.PARTY = {name, head, objects}`, for the play page
     (public/play.html), which runs its apps in a browser from disk */
  | ["board", "report", file, ..._] => board_report(file)
  | ["export", file, ...rest] =>
    let c = open_co(root);
    /* gnome-dig: --history takes the commits before the head too (the workbench shows them) */
    let n = write_party(~history=List.mem("--history", rest), c, file);
    print_endline("exported " ++ string_of_int(n) ++ " objects of " ++ c.wt.name ++ " to " ++ file);
  /* p36, after phase 5: read only. Would merging SRC (at HASH, or its head)
     change anything here? Exit 0 "contained" when the merge would leave every
     entry as it is (list additions already here count, via Listmerge); exit 1
     with what is new otherwise. The orchestrator closes a proposal that is
     contained instead of making a merge task (phase 5: M-K10..M-K26 each
     merged nothing, at about $0.31 apiece). */
  | ["contains", src, ...rest] =>
    let c = open_co(root);
    let (o, head) = other(src);
    let h = switch (List.filter(x => x != "--json", rest)) { | [h, ..._] => h | [] => head };
    ignore(Remote.fetch(~into=c.p, ~from=[o], ~limits=Remote.full, h));
    let m = Merge.merge(c.p.st, c.wt.head, h);
    let (_, ch) = Moves.changes(c.p.st, c.wt.head, c.p.st, m.result);
    if (m.conflicts == [] && Moves.entries(c.p.st, m.result) == Moves.entries(c.p.st, c.wt.head)) {
      print_endline("contained: merging it would change nothing here");
      exit(0);
    } else {
      print_endline("new: " ++ String.concat(" ", List.map(Moves.show, ch) @ List.map(x => "conflict:" ++ x, m.conflicts)));
      exit(1);
    };
  /* p36: for the observatory, read only: how many entries each given
     commit differs by from each of this checkout's releases */
  | ["distance", ...hs] =>
    let c = open_co(root);
    let rels = List.map(r => (r, String.trim(Disk.read_file(Filename.concat(Filename.concat(Disk.arbor(root), "releases"), r)))), releases(root));
    let hs = List.sort_uniq(compare, List.filter(h => h != "--json" && Store.get(c.p.st, h) != None, hs));
    print_endline(
      Report.json_obj(
        List.map(
          h =>
            (
              h,
              Report.json_obj(List.map(((r, rh)) => (r, string_of_int(List.length(snd(content_diff(c.p.st, h, c.p.st, rh))))), rels)),
            ),
          hs,
        ),
      ),
    );
  | ["deps", ...hs] =>
    let c = open_co(root);
    let hs = List.filter(h => h != "--json", hs);
    let hs = hs == [] ? [c.wt.head] : hs;
    let one = h => {
      let rec walk = (~depth, ~via, d) =>
        List.concat_map(
          ((p, g, opened)) => {
            let path = String.concat("/", p);
            let here =
              Report.json_obj([
                ("path", js(via == "" ? path : via ++ "/" ++ path)),
                ("hash", js(g)),
                ("change", Report.json_opt(Store.change_of(c.p.st, g))),
                ("opened", opened ? "true" : "false"),
                ("via", js(via)),
              ]);
            [
              here,
              ...depth < 3
                   ? walk(~depth=depth + 1, ~via=via == "" ? path : via ++ "/" ++ path, Working.draft_of(~base=Some(g), c.p.st, g))
                   : [],
            ];
          },
          graft_slots(~at=[], d),
        );
      Report.json_obj([
        ("commit", js(h)),
        ("change", Report.json_opt(Store.change_of(c.p.st, h))),
        ("grafts", "[" ++ String.concat(", ", walk(~depth=0, ~via="", Working.draft_of(~base=Some(h), c.p.st, h))) ++ "]"),
      ]);
    };
    print_endline("[" ++ String.concat(",\n", List.map(one, hs)) ++ "]");
  | [cmd, ...rest] =>
    let c = open_co(root);
    let before = c.wt.head;
    let snapped = snapshot(c);
    in_command := true;
    let code =
      try(
      switch (cmd, drop_flags(rest)) {
      | ("status", _) => status(c, rest)
      | ("test", _) => test(c, rest)
      | ("run", _) => run_app(c, rest)
      | ("bench", _) => bench_app(c, rest)
      /* p37, after phase 11: run the usage checks (terms under qa/ whose
         value is {app, steps}: gestures with expects) */
      | ("qa", paths) =>
        let st = c.p.st;
        let under = (p: list(string)) =>
          List.mem("qa", p) && !(List.length(p) > 0 && List.hd(p) == "deps")
          && (paths == [] || List.exists(q => Refactor.is_prefix(path(q), p), paths));
        let checks = List.filter(((dt, k, _)) => under(dt @ [k]), Refactor.terms(c.wt.draft));
        let failed = ref(0);
        let ran = ref(0);
        let browser = List.mem("--browser", rest);
        let in_browser = ref([]);
        List.iter(
          ((dt, k, _)) => {
            let p = String.concat("/", dt @ [k]);
            switch (
              Option.bind(Translate.term_at(st, Translate.at(st, Store.L_value, c.wt.head), dt @ [k]), Store.get(st))
            ) {
            | Some(Store.Value(v)) =>
              switch (Use.check_of(v)) {
              | Some((app, steps)) =>
                incr(ran);
                switch (Option.map(Host.load(st), Translate.term_at(st, Translate.at(st, Store.L_typed, c.wt.head), path(app)))) {
                | Some(Ok(_)) when browser => in_browser := in_browser^ @ [(p, app, steps)]
                | Some(Ok(a)) =>
                  let o = Use.run(st, a, steps);
                  if (o.failed == 0) {
                    print_endline(p ++ "  ✓ (" ++ string_of_int(List.length(steps)) ++ " steps on " ++ app ++ ")");
                  } else {
                    incr(failed);
                    print_endline(p ++ "  ✗ on " ++ app);
                    List.iter(
                      l => print_endline("    " ++ String.concat(" ⏎ ", String.split_on_char('\n', l))),
                      List.filter(l => contains_sub(l, "✗"), o.said),
                    );
                  };
                | _ =>
                  incr(failed);
                  print_endline(p ++ "  ✗ no app " ++ app);
                };
              | None => ()
              }
            | _ => ()
            };
          },
          checks,
        );
        if (browser) {
          let code = in_browser^ == [] ? 0 : browser_run(~live=List.mem("--live", rest), c, "qa", in_browser^);
          if (failed^ > 0) {
            Printf.printf("and %d check(s) could not run (above)\n", failed^);
          };
          failed^ == 0 && code == 0 ? 0 : 1;
        } else {
          Printf.printf("usage checks: %d run, %d failing\n", ran^, failed^);
          failed^ == 0 ? 0 : 1;
        };
      /* p37, after phase 11: a QA agent files a bug as a task on the board */
      /* p37, after phase 12: a person's report from the play page (its
         "report a problem"): their note and the gestures since the app
         started, filed as a bug whose usage check is the replay */
      | ("board", ["bug", pkg, title, ...words]) =>
        let body =
          text_of(c.root, words)
          ++ "\n\nFiled by " ++ c.wt.name ++ ". Fix it in " ++ pkg ++ " (your clone of it): see it first with p37 use, make the "
          ++ "usage check the report names pass (p37 qa), keep every test passing, and propose it.";
        let id = file_bug(~pkg, ~title, ~body, ~by=c.wt.name);
        extra := [("bug", js(id))];
        print_endline("filed " ++ id ++ ": " ++ pkg ++ ": " ++ title);
        0;
      /* p37, after phase 11: use an app as a person does (Use) */
      | ("use", [app, ...gestures]) =>
        let st = c.p.st;
        let gestures =
          switch (gestures) {
          | ["-F", f, ..._] => List.filter(l => String.trim(l) != "" && !String.starts_with(~prefix="--", String.trim(l)), String.split_on_char('\n', Disk.read_file(f)))
          | gs => gs
          };
        switch (Option.map(Host.load(st), Translate.term_at(st, Translate.at(st, Store.L_typed, c.wt.head), path(app)))) {
        | None => fail("no term " ++ app)
        | Some(Error(why)) => fail(app ++ ": " ++ why)
        | Some(Ok(_)) when List.mem("--browser", rest) => browser_run(~live=List.mem("--live", rest), c, "use", [("", app, gestures)])
        | Some(Ok(a)) =>
          let o = Use.run(st, a, gestures);
          List.iter(print_endline, o.said);
          if (!List.exists(g => String.trim(g) == "show", gestures)) {
            print_endline("> show (the view at the end)");
            print_endline(Use.show(Host.node(Host.view_value(st, a, o.model))));
          };
          o.failed == 0 ? 0 : 1;
        };
      | ("log", _) => log(c)
      | ("diff", _) => diff(c)
      | ("head", _) =>
        print_endline(c.wt.head);
        0;
      | ("describe", words) =>
        let msg = text_of(c.root, words);
        /* p36: say so when a description is replaced (phase 1: a session that
           never ran p37 new had its change's description overwritten) */
        if (c.wt.msg != "" && c.wt.msg != msg) {
          print_endline(
            "note: this replaces the current change's description (\"" ++ c.wt.msg
            ++ "\"). If this is different work, run p37 new first, then describe it.",
          );
        };
        c.wt = Change.describe(c.p, c.wt, msg);
        print_endline("described " ++ Option.value(c.wt.change, ~default="(no change yet: describe after an edit)"));
        0;
      | ("new", _) =>
        c.wt = Change.new_change(c.p, c.wt);
        print_endline("new change on " ++ Hash.short(c.wt.base));
        0;
      | ("undo", _) =>
        c.wt = Change.undo(c.p, c.wt);
        print_endline("head " ++ Hash.short(c.wt.head));
        0;
      | ("fetch", [src, ..._]) =>
        let (head, f) = fetch(c, src);
        print_endline(Printf.sprintf("fetched %d object(s); %s's head is %s", List.length(f.copied), src, Hash.short(head)));
        0;
      | ("merge", [src, ...words]) =>
        let proposal = proposed_head(src);
        let (head, _) = fetch(~at=?Option.map(snd, proposal), c, src);
        Option.iter(((id, h)) => print_endline("merging " ++ src ++ "'s proposal " ++ id ++ " (#" ++ Hash.short(h) ++ "), not its current head"), proposal);
        let before_conflicts = conflicted(c.p.st, c.wt.head);
        let before_health = health(c);
        let msg = words == [] ? None : Some(text_of(c.root, words));
        let sd = sides(c, ~ours=c.wt.head, ~theirs=head, ~src);
        let had = c.wt.head;
        let (wt, m) = Change.merge_into(~msg?, c.p, c.wt, head);
        c.wt = Change.autowire(c.p, wt);
        /* conflicts the other side had not resolved come in as terms, not as
           new conflicts: count them too (phase 5: three merges said "0
           conflicts" and brought in unresolved ones) */
        let carried = List.filter(p => !List.mem(p, before_conflicts) && !List.mem(p, m.conflicts), conflicted(c.p.st, c.wt.head));
        let m = {...m, conflicts: m.conflicts @ carried};
        record_sides(c, ~before=had, ~other=head, ~what="merging " ++ src, m.conflicts);
        let (bt, btests) = broken_by(~before=before_health, ~after=health(c), ~except=m.conflicts);
        List.iter(x => print_endline("broken by the merge: " ++ x), bt);
        List.iter(x => print_endline("a test the merge broke: " ++ x), btests);
        let broke = bt != [] || btests != [];
        List.iter(x => print_endline("conflict: " ++ x ++ (List.mem(x, carried) ? " (unresolved in " ++ src ++ ", carried in)" : "") ++ " (its sides are in " ++ x ++ ".conflict; write " ++ x ++ ".p37 to resolve it)"), m.conflicts);
        extra := [("merged", js(src)), ("conflicts", Report.json_list(js, m.conflicts)), ("broke", Report.json_list(js, bt @ btests)), ...sd]
                 @ Option.fold(~none=[], ~some=((id, _)) => [("proposal", js(id))], proposal);
        print_endline(Printf.sprintf("merged %s: %d conflict(s); head %s", src, List.length(m.conflicts), Hash.short(c.wt.head)));
        if (Hash.equal(had, head) || Dag.is_ancestor(c.p.st, head, had) == Dag.Yes) {
          print_endline("(nothing to merge: this checkout already has " ++ src ++ "'s head)");
        } else if (msg == None && Hash.equal(c.wt.head, head)) {
          print_endline("(a fast-forward: to record why, merge with a message, p37 merge " ++ src ++ " 'MESSAGE')");
        };
        m.conflicts == [] && !broke ? 0 : 1;
      | ("rebase", [src, ..._]) =>
        let (head, _) = fetch(~settled=true, c, src);
        extra := sides(c, ~ours=c.wt.head, ~theirs=head, ~src);
        let was = c.wt.head;
        let (wt, r) = Change.rebase_onto(c.p, c.wt, ~onto=head);
        c.wt = wt;
        record_sides(c, ~before=was, ~other=head, ~what="rebasing onto " ++ src, r.conflicts);
        List.iter(x => print_endline("conflict: " ++ x ++ " (its sides are in " ++ x ++ ".conflict; write " ++ x ++ ".p37 to resolve it)"), r.conflicts);
        print_endline(Printf.sprintf("rebased onto %s: head %s", src, Hash.short(c.wt.head)));
        r.conflicts == [] ? 0 : 1;
      | ("graft", [at, src, ...commit]) =>
        let (head, _) = fetch(c, src);
        let target =
          switch (commit) {
          | [h, ..._] => h
          | [] => head
          };
        c.wt = Change.edit(c.p, c.wt, d => Working.graft(d, path(at), target));
        c.wt = Change.autowire(c.p, c.wt);
        print_endline("grafted " ++ Hash.short(target) ++ " at " ++ at);
        0;
      | ("open", [at, ..._]) =>
        switch (Change.open_(c.p, c.wt, path(at))) {
        | Ok(wt) =>
          c.wt = wt;
          print_endline("opened " ++ at);
          0;
        | Error(h) => fail("cannot open " ++ at ++ " (" ++ Hash.short(h) ++ " is not here: fetch it)")
        }
      /* p36: the board */
      | ("board", []) | ("board", ["ls"]) =>
        let b = board();
        let party = c.wt.name;
        let ts = Board.all(b);
        let mine = List.filter(t => Board.mine(t, party) && Board.state(t) != "done", ts);
        let open_ =
          List.filter((t: Board.task) => Board.state(t) == "open" && (t.role == "any" || List.mem(t.role, [party, ...roles()])), ts);
        print_endline("yours:");
        List.iter(t => print_endline("  " ++ Board.show(t)), mine);
        print_endline("open, that you may take:");
        List.iter(t => print_endline("  " ++ Board.show(t)), open_);
        0;
      | ("board", ["show", id]) =>
        switch (Board.load(board(), id)) {
        | Some(t) =>
          print_endline(Board.show(t) ++ "\n\n" ++ t.body);
          List.iter(l => print_endline("  " ++ l), t.comments);
          Option.iter(p => print_endline("proposal: " ++ p), t.proposal);
          Option.iter(e => print_endline("done: " ++ e), t.done_);
          0;
        | None => fail("no task " ++ id)
        }
      | ("board", ["claim", id]) =>
        switch (Board.claim(board(), ~party=c.wt.name, ~roles=roles(), id)) {
        | Ok () =>
          extra := [("claimed", js(id))];
          print_endline("claimed " ++ id);
          0;
        | Error(why) =>
          print_endline(why);
          1;
        }
      | ("board", ["comment" | "done" | "propose", id, ..._]) when Board.load(board(), id) == None =>
        /* phase 7's dry run: `board done` on a task that does not exist made
           a task directory, and the orchestrator crashed on it */
        fail("no task " ++ id ++ " on the board (p37 board lists them)")
      | ("board", ["comment", id, ...words]) =>
        Board.comment(board(), ~party=c.wt.name, id, text_of(c.root, words));
        print_endline("commented on " ++ id);
        0;
      | ("board", ["propose", id]) =>
        /* p36, phase 5: a proposal with unresolved conflicts spreads them */
        switch (conflicted(c.p.st, c.wt.head)) {
        | [] => ()
        | ps => fail("resolve these first (write NAME.p37 beside each NAME.conflict): " ++ String.concat(", ", ps))
        };
        Board.propose(board(), id, ~checkout=c.root, ~head=c.wt.head);
        extra := [("proposed", js(id))];
        print_endline("proposed " ++ id ++ ": " ++ Hash.short(c.wt.head) ++ " in " ++ c.root ++ " (its maintainer merges it)");
        0;
      | ("board", ["done", id, ...words]) =>
        /* p36: a task's required dependencies must be grafted here (phase 1:
           lanterns finished G1 without the engine its task named) */
        let req = Filename.concat(Filename.concat(board(), id), "requires");
        let missing =
          Sys.file_exists(req)
            ? List.filter(
                r =>
                  r != ""
                  && (
                    switch (Working.item_at(c.wt.draft, path(r))) {
                    | Some(Working.Sealed(Namespace.Graft(_)))
                    | Some(Working.Dir({graft: true, _})) => false
                    | _ => true
                    }
                  ),
                String.split_on_char('\n', Disk.read_file(req)),
              )
            : [];
        if (missing != []) {
          fail(
            id ++ " requires " ++ String.concat(", ", missing)
            ++ ", not grafted here. Graft what the task names (p37 graft lists the checkouts beside this one), or comment on the task (p37 board comment "
            ++ id ++ " …) and leave it unfinished.",
          );
        };
        /* p36: --no-change closes a task that needed nothing (phase 2: D3's
           "comment that nothing changed" had no way to finish, and its retry
           proposed an empty change) */
        let no_change = List.mem("--no-change", rest);
        let evidence = text_of(c.root, words);
        Board.finish(board(), id, no_change ? "no change needed: " ++ evidence : evidence);
        /* phase 7: a task's work is finished when it is done, so its change
           closes here (clones take the last closed change; the orchestrator
           closed it only after the worker exited, and three clones taken in
           between got an empty package) */
        if (!Hash.equal(c.wt.head, c.wt.base)) {
          c.wt = Change.new_change(c.p, c.wt);
        };
        extra := [("done", js(id)), ...no_change ? [("no_change", "true")] : []];
        print_endline("done " ++ id ++ (no_change ? " (no change needed)" : ""));
        /* a proposal and the task to merge it are closed together (phase 2:
           two merge tasks were left open after their proposals were done) */
        let pair =
          String.length(id) > 2 && String.sub(id, 0, 2) == "M-"
            ? String.sub(id, 2, String.length(id) - 2) : "M-" ++ id;
        switch (Board.load(board(), pair)) {
        | Some(t) when Board.state(t) != "done" && (Board.mine(t, c.wt.name) || Board.state(t) == "proposed") =>
          print_endline("note: " ++ pair ++ " is still open; close it too: p37 board done " ++ pair ++ " …")
        | _ => ()
        };
        0;
      | ("friction", words) =>
        Board.friction(board(), ~party=c.wt.name, text_of(c.root, words));
        print_endline("thanks: recorded");
        0;
      /* p36: a release is a version, never overwritten (phase 1: names like
         "engine" were used and silently moved) */
      | ("release", args) =>
        /* phase 5: `release --help` made a release */
        switch (List.filter(a => String.length(a) > 1 && a.[0] == '-' && a != "--force" && a != "--next", rest)) {
        | [] => ()
        | bad => fail("release: unknown option " ++ String.concat(" ", bad) ++ " (release [VERSION | --next] [--force])")
        };
        let force = List.mem("--force", rest);
        let mine = releases(c.root);
        let is_v = n => String.length(n) > 1 && n.[0] == 'v' && String.for_all(ch => ch >= '0' && ch <= '9', String.sub(n, 1, String.length(n) - 1));
        let next = () => {
          let k = List.fold_left((m, n) => is_v(n) ? max(m, int_of_string(String.sub(n, 1, String.length(n) - 1))) : m, 0, mine);
          "v" ++ string_of_int(k + 1);
        };
        let version =
          switch (args, List.mem("--next", rest)) {
          | (_, true)
          | ([], _) => next()
          | ([v, ..._], _) => v
          };
        /* phase 5: an unchanged head got a new version (ui v14 = v13) */
        let already = released_as(c.root, c.wt.head);
        if (already != [] && !force) {
          print_endline("the head is already released as " ++ String.concat(", ", already) ++ ": nothing new since (--force to tag it again)");
          extra := [("released_already", js(String.concat(",", already)))];
          0;
        } else if (List.mem(version, mine) && !force) {
          print_endline("release " ++ version ++ " exists (releases: " ++ String.concat(" ", mine) ++ "); the next is " ++ next() ++ " (p37 release " ++ next() ++ "), or --force to move it");
          1;
        } else {
          Disk.write_file(Filename.concat(Filename.concat(Disk.arbor(c.root), "releases"), version), c.wt.head);
          extra := [("released", js(version))];
          print_endline(
            "released " ++ c.wt.name ++ " " ++ version ++ " = " ++ Hash.short(c.wt.head)
            ++ (is_v(version) ? "" : "  (note: versions are usually v1, v2, …; this is not the package's name)")
            ++ "\nothers graft it with: p37 graft deps/" ++ c.wt.name ++ " " ++ c.root ++ "@" ++ version,
          );
          /* p36: who this release is news for */
          switch (dependents(c, [])) {
          | [] => print_endline("no checkout beside this one depends on " ++ c.wt.name ++ " yet")
          | ds =>
            print_endline("depending on " ++ c.wt.name ++ " now (p37 dependents PATH: which of their terms use PATH):");
            List.iter(d => print_endline("  " ++ d), ds);
          };
          0;
        };
      | ("dependents", args) =>
        let sub =
          switch (args) {
          | [p, ..._] => List.filter(x => x != "", path(p))
          | [] => []
          };
        switch (dependents(c, sub)) {
        | [] => print_endline("no checkout beside this one grafts " ++ c.wt.name)
        | ds => List.iter(print_endline, ds)
        };
        0;
      | ("graft", []) =>
        print_endline("checkouts beside this one:\n  " ++ String.concat("\n  ", siblings(c.root)));
        0;
      | ("rename", [from, to_]) =>
        /* p36: a full destination path in the same directory is its last part
           (the second tiny run: `rename core/maybe/withDefault core/maybe/orElse`) */
        let to_ =
          switch (List.rev(path(to_)), List.rev(path(from))) {
          | ([leaf, ...rdir], [_, ...rdir']) when rdir == rdir' && rdir != [] => leaf
          | _ => to_
          };
        let (d', notes) = Refactor.rename(~mode=Refactor.Rewrite, c.wt.draft, path(from), to_);
        if (d' == c.wt.draft) {
          List.iter(prerr_endline, notes);
          1;
        } else {
          let was = c.wt.head;
          c.wt = Change.edit(c.p, c.wt, _ => d');
          List.iter(print_endline, ["renamed " ++ from ++ " to " ++ to_, ...notes]);
          /* p36: what the rename changed at each level. Names are text: from
             linked on, a term refers by hash, so a rename should change
             nothing there (and no test reruns) */
          let changed = l => {
            let ch = Translate.diff_between(c.p.st, l, was, c.wt.head);
            let gone = List.filter_map(fun | Translate.Removed(_, h) => Some(h) | _ => None, ch);
            List.length(
              List.filter(
                fun
                | Translate.Changed(_) => true
                | Translate.Added(_, h) => !List.mem(h, gone)
                | _ => false,
                ch,
              ),
            );
          };
          let levels = [("text", Store.L_text), ("syntax tree", Store.L_stree), ("named", Store.L_named),
                        ("linked", Store.L_linked), ("typed", Store.L_typed), ("value", Store.L_value)];
          let counts = List.map(((n, l)) => (n, changed(l)), levels);
          print_endline(
            "terms changed per level: "
            ++ String.concat(" · ", List.map(((n, k)) => n ++ " " ++ string_of_int(k), counts))
            ++ " (a term only moved is not counted)",
          );
          extra := [("levels", Report.json_obj(List.map(((n, k)) => (n, string_of_int(k)), counts)))];
          0;
        };
      /* after phase 7: rewrite a record field everywhere (Rewrite), and say
         through the checker what that fixed and what it broke */
      /* p37, after phase 10: `rewrite type OLD NEW`: a type wherever it is
         written (Rewrite.types), reported the same way */
      | ("rewrite", [field, template, ...paths]) =>
        let (field, template, paths, by_type) =
          field == "type"
            ? switch ([template, ...paths]) {
              | [old, neu, ...rest] => (old, neu, rest, true)
              | _ => (field, template, paths, false)
              }
            : (field, template, paths, false);
        /* p37, after phase 11: `rewrite add-field TYPE FIELD DEFAULT`: the
           record type's labels, from its text or from the alias at a path */
        let add =
          switch (field, template, paths) {
          | ("add-field", ty, [fld, dflt, ..._]) =>
            let labels =
              String.length(ty) > 0 && ty.[0] == '{'
                ? switch (Rewrite.parse_type(ty)) {
                  | Some(Cst.Node("trecord", items)) =>
                    List.filter_map(fun | Cst.N(Cst.Node("tfield", [Cst.C(x), ..._])) => Some(x.text) | _ => None, items)
                  | _ => []
                  }
                : switch (Option.bind(Translate.term_at(c.p.st, Translate.at(c.p.st, Store.L_wired, c.wt.head), path(ty)), Store.get(c.p.st))) {
                  | Some(Store.Linked(Linked.Alias(_, Ty.Record(fs)))) => List.map(fst, fs)
                  | _ => []
                  };
            if (labels == []) {
              fail("add-field: " ++ ty ++ " is not a record type (write it, {a: Int, …}, or the path of a record alias)");
            };
            Some((List.filter(l => l != fld, labels), fld, dflt));
          | _ => None
          };
        let paths =
          switch (add, paths) {
          | (Some(_), [_, _, ...rest]) => rest
          | _ => paths
          };
        let grafts = List.map(((p, _, _)) => p, graft_slots(c.wt.draft));
        let under = (p: list(string)) =>
          !List.exists(g => Refactor.is_prefix(g, p), grafts)
          && (paths == [] || List.exists(q => Refactor.is_prefix(path(q), p), paths));
        let before = health(c);
        let changed = ref([]);
        let total = ref(0);
        let d =
          List.fold_left(
            (d, (dt, k, s)) =>
              if (!under(dt @ [k])) {
                d;
              } else {
                /* a type rewritten to a name: never inside that name's own
                   definition, and written as seen from the term (names
                   look down: `Model` from app/, `app/Model` elsewhere) */
                let segs = String.split_on_char('/', template);
                let is_name = by_type && List.for_all(x => x != "" && !String.contains(x, ' ') && !String.contains(x, '{') && !String.contains(x, '['), segs);
                let own_def = is_name && dt @ [k] == segs;
                let local =
                  is_name && Refactor.is_prefix(dt, segs) && List.length(segs) > List.length(dt)
                    ? String.concat("/", List.filteri((i, _) => i >= List.length(dt), segs)) : template;
                switch (
                  switch (add) {
                  | Some((labels, fld, dflt)) => Rewrite.add_field(~labels, ~field=fld, ~default=dflt, s)
                  | None => own_def ? None : by_type ? Rewrite.types(~from=field, ~to_=local, s) : Rewrite.text(~field, ~template, s)
                  }
                ) {
                | Some((s', n)) =>
                  total := total^ + n;
                  changed := [String.concat("/", dt @ [k]), ...changed^];
                  Working.set_text(d, dt @ [k], s');
                | None => d
                };
              },
            c.wt.draft,
            Refactor.terms(c.wt.draft),
          );
        if (changed^ == []) {
          print_endline(
            (add != None ? "no record with exactly the other fields of " ++ template : by_type ? "no type `" ++ field ++ "` written" : "no record field `" ++ field ++ " = …` found")
            ++ (paths == [] ? "" : " under " ++ String.concat(", ", paths)),
          );
          1;
        } else {
          /* wired as any edit is: a rewrite may bring in a name (an alias) */
          c.wt = Change.autowire(c.p, Change.edit(c.p, c.wt, _ => d));
          let after = health(c);
          Printf.printf("rewrote %d %s in %d term(s): %s\n", total^, add != None ? "record(s)" : by_type ? "type(s)" : "field(s)", List.length(changed^), String.concat(", ", List.rev(changed^)));
          /* what it fixed: was not complete, is now */
          let fixed =
            List.filter_map(
              ((p, r: Report.t)) =>
                r.status == Report.Complete
                && (switch (List.assoc_opt(p, fst(before))) { | Some((r0: Report.t)) => r0.status != Report.Complete | None => false })
                  ? Some(p) : None,
              fst(after),
            );
          if (fixed != []) {
            Printf.printf("fixed by the rewrite: %d term(s): %s\n", List.length(fixed), String.concat(", ", fixed));
          };
          let (bt, btests) = broken_by(~before, ~after, ~except=[]);
          List.iter(x => print_endline("broken by the rewrite: " ++ x), bt);
          List.iter(x => print_endline("a test the rewrite broke: " ++ x), btests);
          extra := [("rewrote", Report.json_list(js, List.rev(changed^))), ("fixed", string_of_int(List.length(fixed)))];
          bt == [] && btests == [] ? 0 : 1;
        };
      /* after phase 5: keep one side of a conflict as it is (phase 5: "I
         expected a take-ours-for-this-term command, like git checkout --ours") */
      | ("resolve", args) when List.mem("--ours", rest) || List.mem("--theirs", rest) =>
        let ours = List.mem("--ours", rest);
        let sides = load_sides(c.root);
        let all = Report.conflicts(c.p.st, c.wt.draft);
        let want = args == [] ? all : List.filter(p => List.mem(String.concat("/", p), args), all);
        if (want == []) {
          print_endline("no conflicts" ++ (args == [] ? "" : " at " ++ String.concat(", ", args)));
          1;
        } else {
          let failed = ref(0);
          List.iter(
            p => {
              let name = String.concat("/", p);
              switch (Option.bind(Translate.term_at(c.p.st, c.wt.head, p), h => List.assoc_opt(h, sides))) {
              | Some(sd) =>
                switch (ours ? sd.yours : sd.theirs) {
                | Some(t) =>
                  switch (Store.get(c.p.st, t)) {
                  | Some(Store.Text(text)) =>
                    c.wt = Change.edit(c.p, c.wt, d => Working.set_text(d, p, text));
                    print_endline("resolved " ++ name ++ ": kept " ++ (ours ? "yours" : "theirs"));
                  | _ =>
                    incr(failed);
                    print_endline(name ++ ": that side's text is not held here; write " ++ name ++ ".p37");
                  }
                | None =>
                  c.wt = Change.edit(c.p, c.wt, d => Working.remove(d, p));
                  print_endline("resolved " ++ name ++ ": removed (" ++ (ours ? "yours" : "theirs") ++ " had no such term)");
                }
              | None =>
                incr(failed);
                print_endline(name ++ ": which side was whose is not recorded; write " ++ name ++ ".p37 with the text you want");
              };
            },
            want,
          );
          failed^ == 0 ? 0 : 1;
        };
      /* p36: removing, which a worker's file tools cannot do (found by the tiny run) */
      | ("rm", [at, ..._]) =>
        switch (Working.item_at(c.wt.draft, path(at))) {
        | None =>
          print_endline("no " ++ at);
          1;
        | Some(_) =>
          c.wt = Change.edit(c.p, c.wt, d => Working.remove(d, path(at)));
          print_endline("removed " ++ at);
          0;
        }
      | _ =>
        prerr_endline("p37: not a command, or the wrong arguments: " ++ String.concat(" ", argv) ++ "\n" ++ usage);
        2;
      }
      ) {
      | Failed(m) =>
        prerr_endline(m);
        extra := [("error", js(m))];
        2;
      };
    save(c);
    write_files(c);
    event(~code, c, ~cmd, ~args=rest, ~before, ~snapshotted=snapped);
    exit(code);
  | [] =>
    prerr_endline(usage);
    exit(2);
  };
};
