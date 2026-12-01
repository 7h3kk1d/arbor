/* p32: tests as a first-class part of a tree.
 *
 * A test is any closed term of type `Test` or `[Test]` (no directory or
 * naming rule: `test/` is a convention). Its result lives at the test level
 * (`Translate.at(L_test)`), one object per typed hash, so everything here is
 * a query over levels the store already has:
 *
 *   results     every test of a tree with its result
 *   checks      each check quoted from the text it was written in
 *   tested_by   which tests use a term, directly or through others (refs):
 *               derived, nothing is declared
 *   rollup      counts per outcome below a directory
 *   history     a test's result at every commit, and where it last broke
 *   rerun       whether a test's result was computed for this tree or reused
 *               from another (its typed hash is the same)
 *
 * Results belong to the *wired* term: the same test, mounted in two trees
 * that wire its open names differently, is two typed terms with two
 * results. */

type check = {
  label: string, /* the `expect` as written */
  in_: option(string), /* the term it is written in, when not the test itself */
  ok: option(bool),
  actual: string,
  expected: option(string),
  why: option(string),
};

type test = {
  path: list(string),
  hash: Hash.t, /* the result object */
  result: Testres.t,
  checks: list(check),
};

let path_str = String.concat("/");

/* ---- quoting a check --------------------------------------------------------- */

/* the k-th `expect` node of a CST, in preorder (the order checks are
   numbered in), printed as written */
let nth_expect = (c: Cst.root, k: int): option(string) => {
  let seen = ref(0);
  let found = ref(None);
  let rec go = (Cst.Node(kind, items) as n) =>
    if (found^ == None) {
      if (kind == "expect") {
        if (seen^ == k) {
          let b = Buffer.create(32);
          Cst.print_into(b, n);
          found := Some(String.trim(Buffer.contents(b)));
        };
        incr(seen);
      };
      List.iter(
        fun
        | Cst.N(n) => go(n)
        | _ => (),
        items,
      );
    };
  go(c.body);
  found^;
};

/* code hash -> the path of a term whose code it is */
let code_paths = (st, root): list((Hash.t, list(string))) =>
  List.map(((p, h)) => (h, p), Translate.flatten(st, Translate.at(st, Store.L_code, root)));

let quote = (st, root, ~codes, ~self: list(string), c: Value.check): check => {
  let label =
    if (c.site < 0) {
      "element " ++ string_of_int(- c.site);
    } else {
      switch (List.assoc_opt(c.code, codes)) {
      | Some(p) =>
        switch (Option.bind(Translate.term_at(st, Translate.at(st, Store.L_cst, root), p), Store.get(st))) {
        | Some(Store.Cst(cst)) => Option.value(nth_expect(cst, c.site), ~default="check #" ++ string_of_int(c.site))
        | _ => "check #" ++ string_of_int(c.site)
        }
      | None => "check #" ++ string_of_int(c.site)
      };
    };
  let in_ =
    switch (List.assoc_opt(c.code, codes)) {
    | Some(p) when p != self => Some(path_str(p))
    | _ => None
    };
  {
    label,
    in_,
    ok: c.ok,
    actual: Value.show(c.actual),
    expected: Option.map(Value.show, c.expected),
    why: c.why,
  };
};

/* ---- results ------------------------------------------------------------------ */

let result_of = (st, h): option(Testres.t) =>
  switch (Store.get(st, h)) {
  | Some(Store.Result(r)) => Some(r)
  | _ => None
  };

/* every test of the tree at `root` (a text namespace or causal), by path */
let results = (st: Store.t, root: Hash.t): list(test) => {
  let codes = code_paths(st, root);
  List.filter_map(
    ((path, h)) =>
      Option.map(
        (r: Testres.t) =>
          {path, hash: h, result: r, checks: List.map(quote(st, root, ~codes, ~self=path), r.checks)},
        result_of(st, h),
      ),
    Translate.flatten(st, Translate.at(st, Store.L_test, root)),
  );
};

/* the test at a path, if that term is a test */
let at_path = (st, root, path): option(test) =>
  switch (Translate.term_at(st, Translate.at(st, Store.L_test, root), path)) {
  | Some(h) =>
    Option.map(
      (r: Testres.t) => {
        let codes = code_paths(st, root);
        {path, hash: h, result: r, checks: List.map(quote(st, root, ~codes, ~self=path), r.checks)};
      },
      result_of(st, h),
    )
  | None => None
  };

/* ---- coverage: what each test uses ------------------------------------------- */

/* the wired terms a wired term reaches through refs (not itself) */
let reach = (st: Store.t, h: Hash.t): list(Hash.t) => {
  let seen = Hashtbl.create(16);
  let rec go = h =>
    switch (Store.get(st, h)) {
    | Some(Store.Linked(l)) =>
      List.iter(
        r =>
          if (!Hashtbl.mem(seen, r)) {
            Hashtbl.replace(seen, r, ());
            go(r);
          },
        Linked.refs(l),
      )
    | _ => ()
    };
  go(h);
  Hashtbl.remove(seen, h);
  Hashtbl.fold((k, (), acc) => [k, ...acc], seen, []);
};

/* For every term of the tree, the tests that use it (path, outcome). A test
   does not cover itself. */
let tested_by = (st: Store.t, root: Hash.t): list((list(string), list((list(string), Testres.outcome)))) => {
  let wired = Translate.flatten(st, Translate.at(st, Store.L_wired, root));
  let tests = results(st, root);
  let uses =
    List.map(
      (t: test) =>
        (t, switch (List.assoc_opt(t.path, wired)) {
          | Some(w) => reach(st, w)
          | None => []
          }),
      tests,
    );
  List.map(
    ((p, w)) =>
      (
        p,
        List.filter_map(
          (((t: test), r)) => t.path != p && List.mem(w, r) ? Some((t.path, t.result.outcome)) : None,
          uses,
        ),
      ),
    wired,
  );
};

/* ---- roll-ups ------------------------------------------------------------------- */

type counts = {
  pass: int,
  fail: int,
  indeterminate: int,
  broken: int,
};

let zero = {pass: 0, fail: 0, indeterminate: 0, broken: 0};

let add = (c, (o: Testres.outcome)) =>
  switch (o) {
  | Pass => {...c, pass: c.pass + 1}
  | Fail => {...c, fail: c.fail + 1}
  | Indeterminate => {...c, indeterminate: c.indeterminate + 1}
  | Broken => {...c, broken: c.broken + 1}
  };

let total = c => c.pass + c.fail + c.indeterminate + c.broken;
let all_pass = c => c.pass == total(c);

let rec is_prefix = (p, l) =>
  switch (p, l) {
  | ([], _) => true
  | ([x, ...p], [y, ...l]) => x == y && is_prefix(p, l)
  | _ => false
  };

/* counts for the tests below a directory ([] is the whole tree) */
let rollup = (tests: list(test), dir: list(string)): counts =>
  List.fold_left((c, t) => is_prefix(dir, t.path) ? add(c, t.result.outcome) : c, zero, tests);

let show_counts = c =>
  total(c) == 0
    ? "no tests"
    : String.concat(
        " ",
        List.filter_map(
          ((n, g)) => n == 0 ? None : Some(string_of_int(n) ++ g),
          [(c.pass, "✓"), (c.fail, "✗"), (c.indeterminate, "?"), (c.broken, "⚠")],
        ),
      );

/* ---- history ------------------------------------------------------------------- */

type moment = {
  commit: Hash.t, /* the text causal */
  msg: string,
  outcome: option(Testres.outcome) /* None: no test at this path then */
};

/* A test's result at every commit of a causal, oldest first. */
let history = (st: Store.t, causal: Hash.t, path: list(string)): list(moment) =>
  List.map(
    ((c, value, msg)) =>
      {
        commit: c,
        msg,
        outcome:
          Option.map(
            (r: Testres.t) => r.outcome,
            Option.bind(
              Translate.term_at(st, Translate.at(st, Store.L_test, value), path),
              result_of(st),
            ),
          ),
      },
    Translate.history(st, causal),
  );

/* Where a failing test last broke: the oldest commit of the run of
   non-passing results that ends at the newest commit. None if it passes
   now (or has no history). */
let broke_at = (ms: list(moment)): option(moment) => {
  let rec go = (acc, rev) =>
    switch (rev) {
    | [] => acc
    | [m, ...rest] =>
      switch (m.outcome) {
      | Some(Testres.Pass) => acc
      | None => acc
      | Some(_) => go(Some(m), rest)
      }
    };
  switch (List.rev(ms)) {
  | [{outcome: Some(Testres.Pass), _}, ..._]
  | [] => None
  | rev => go(None, rev)
  };
};

/* ---- reuse ---------------------------------------------------------------------- */

/* Was this test's result computed for `root`, or is it the one `base` had
   (same typed hash, so the same result object, never run again)? */
type reuse =
  | New /* no such test in base */
  | Reused
  | Rerun;

let reuse = (st: Store.t, ~base: Hash.t, root: Hash.t, path: list(string)): reuse => {
  let typed = r => Translate.term_at(st, Translate.at(st, Store.L_typed, r), path);
  switch (typed(base), typed(root)) {
  | (None, _) => New
  | (Some(a), Some(b)) when a == b => Reused
  | _ => Rerun
  };
};

/* ---- the release gate ---------------------------------------------------------- */

/* every test passes (and there is at least one, if `need_one`) */
let gate = (~need_one=false, tests: list(test)) => {
  let c = List.fold_left((c, t) => add(c, t.result.outcome), zero, tests);
  all_pass(c) && (!need_one || total(c) > 0);
};
