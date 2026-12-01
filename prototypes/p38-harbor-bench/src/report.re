/* p31: a term's status as data, for agents (and the command line).
 *
 * The same states the editor shows, in the same order of precedence:
 *
 *   failed         a parse, resolve or link failure, or a value that could
 *                  not be computed (out of fuel, a cycle)
 *   open           names nothing wires (listed, with "did you mean")
 *   marked         type errors, each with the subterm it is on
 *   indeterminate  its value reached a hole or a mark
 *   partial        holes or unknown types of its own
 *   relies         gaps only in terms it uses (named)
 *   complete       it and everything it uses
 *
 * plus its type, value, and every name it takes from outside its directory:
 * what it reaches, where it is wired, and whether the text's name is an
 * alias (a wire points it somewhere its spelling does not say). Types name
 * modules by their path in the tree, not their hash. */

type status =
  | Failed
  | Open
  | Marked
  | Indeterminate
  | Partial
  | Relies
  | Complete;

let status_name =
  fun
  | Failed => "failed"
  | Open => "open"
  | Marked => "marked"
  | Indeterminate => "indeterminate"
  | Partial => "partial"
  | Relies => "relies"
  | Complete => "complete";

type mark = {
  message: string,
  at: string /* the subterm it is on, as written (names restored) */
};

type name = {
  name: string,
  reaches: option(string), /* the path it means, if any */
  wired_in: option(string), /* the directory whose wire decides it ("/" for the root) */
  alias: bool /* the spelling is not the path it reaches */
};

type t = {
  path: string,
  text: string,
  status,
  ty: option(string),
  value: option(string),
  failure: option(string),
  marks: list(mark),
  gaps: list(string),
  relies_on: list(string),
  open_names: list(string),
  names: list(name),
  test: option(string), /* p32: if this term is a test, its result */
  tested_by: list((string, string)) /* p32: the tests that use it: path, outcome */
};

/* ---- marks, located -------------------------------------------------------- */

let named_kids = (n: Named.t): list(Named.t) =>
  switch (n) {
  | Named.Var(_)
  | Nat(_)
  | Bool(_)
  | Text(_)
  | Prim(_)
  | Nil
  | Hole
  | Decl(_)
  | Alias(_)
  | Builtin(_) => []
  | Update(e, fs) => [e, ...List.map(snd, fs)]
  | Lam(_, _, b)
  | TLam(_, b)
  | TApp(b, _)
  | Asc(b, _)
  | Seal(b, _)
  | Proj(b, _)
  | Inj(_, b)
  | Expect(_, b) => [b]
  | App(a, b)
  | Cons(a, b)
  | Let(_, a, b)
  | LetRec(_, _, a, b)
  | Open(a, _, b) => [a, b]
  | If(a, b, c) => [a, b, c]
  | ListCase(a, b, (_, _, c)) => [a, b, c]
  | Record(fs) => List.map(snd, fs)
  | Case(s, arms) => [s, ...List.map(((_, _, e)) => e, arms)]
  | Struct(ms) =>
    List.filter_map(
      fun
      | Named.MVal(_, e) => Some(e)
      | Named.MType(_) => None,
      ms,
    )
  };

/* Walk the named term (from the text) beside the typed term: they have the
   same shape but for what the checker inserted (marks, inferred type
   applications, generalizations), which is skipped. */
let locate = (n: Named.t, m: Linked.t): list(mark) => {
  let out = ref([]);
  let rec go = (n: Named.t, m: Linked.t) =>
    switch (m) {
    | Linked.Mark(k, e) =>
      /* a binder inference could not fill is named by the binder alone */
      let at =
        switch (k, n) {
        | (Linked.MUnfillable(_), Named.Lam(x, _, _)) => "\\" ++ x
        | (Linked.MUnfillable(_), Named.LetRec(f, _, _, _)) => "let rec " ++ f
        | _ => Named.show(n)
        };
      out := [{message: Linked.show_mark(k), at}, ...out^];
      go(n, e);
    | Linked.Gen(_, e) => go(n, e)
    | Linked.TApp(e, Ty.Inferred(_)) => go(n, e)
    | Linked.Let(Linked.Gen(_, x), b) when Linked.is_rec_gen(x) =>
      switch (n, Linked.drop_marks(x)) {
      | (Named.LetRec(_, _, ne, nb), Linked.LetRec(_, e, _)) =>
        go(ne, e);
        go(nb, b);
      | _ => ()
      }
    | _ =>
      let nk = named_kids(n);
      let mk = Linked.kids(m);
      if (List.length(nk) == List.length(mk)) {
        List.iter2(go, nk, mk);
      };
    };
  go(n, m);
  List.rev(out^);
};

/* ---- names ----------------------------------------------------------------- */

let names_of = (d: Working.draft, path: list(string), text: string): list(name) => {
  let dt = Refactor.drop_last(path);
  List.filter_map(
    y =>
      if (Refactor.exists(d, dt @ Refactor.segs(y))) {
        None;
      } else {
        let first = Refactor.first_wire(d, dt, y);
        let reaches = Option.map(((full, _)) => full, Refactor.means(d, dt, y));
        Some({
          name: y,
          reaches: Option.map(Refactor.path_str, reaches),
          wired_in:
            Option.map((h: Refactor.hop) => h.a == [] ? "/" : Refactor.path_str(h.a) ++ "/", first),
          alias:
            switch (first, reaches) {
            | (Some(h), Some(full)) => full != h.a @ Refactor.segs(y)
            | _ => false
            },
        });
      },
    List.sort_uniq(compare, Refactor.free_names(text)),
  );
};

/* ---- one term ---------------------------------------------------------------- */

/* the term at `path` of the working tree whose snapshot is `wh`, with its
   draft `d` (for names and wiring) */
let term = (~coverage=?, st: Store.t, d: Working.draft, wh: Hash.t, path: list(string)): t => {
  let coverage = switch (coverage) { | Some(c) => c | None => Testing.tested_by(st, wh) };
  let tested_by =
    List.map(
      ((p, o)) => (Refactor.path_str(p), Testres.outcome_name(o)),
      Option.value(List.assoc_opt(path, coverage), ~default=[]),
    );
  let test = Option.map((t: Testing.test) => Testres.show(t.result), Testing.at_path(st, wh, path));
  let at = level => Translate.term_at(st, Translate.at(st, level, wh), path);
  let failure_at = level =>
    switch (Option.bind(at(level), Store.get(st))) {
    | Some(Store.Failure(_, msg)) => Some(msg)
    | _ => None
    };
  let text =
    switch (Refactor.items_at(d, Refactor.drop_last(path))) {
    | Some(items) =>
      switch (List.assoc_opt(Refactor.last(path), items)) {
      | Some(Working.Text(s)) => s
      | _ => ""
      }
    | None => ""
    };
  let names = names_of(d, path, text);
  let wired_names = {
    /* a type is named by its shortest path (phase 3: the host's Node came
       out as deps/lanterns/deps/engine/deps/host/Node) */
    let all =
      List.map(((p, h)) => (h, Refactor.path_str(p)), Translate.flatten(st, Translate.at(st, Store.L_wired, wh)))
      |> List.stable_sort(((_, a), (_, b)) => compare(String.length(a), String.length(b)));
    h => List.assoc_opt(h, all);
  };
  let base = {
    path: Refactor.path_str(path),
    text,
    status: Failed,
    ty: None,
    value: None,
    failure: None,
    marks: [],
    gaps: [],
    relies_on: [],
    open_names: [],
    names,
    test,
    tested_by,
  };
  let first_failure =
    List.fold_left(
      (acc, (level, prefix)) =>
        switch (acc) {
        | Some(_) => acc
        | None => Option.map(m => prefix ++ m, failure_at(level))
        },
      None,
      [(Store.L_named, "parse: "), (Store.L_resolved, "resolve: "), (Store.L_linked, "link: ")],
    );
  switch (first_failure, at(Store.L_wired)) {
  | (Some(msg), _) => {...base, failure: Some(msg)}
  | (None, None) => {...base, failure: Some("not built")}
  | (None, Some(l)) =>
    switch (Store.free_closure(st, l)) {
    | [_, ..._] as frees =>
      let dir = Refactor.drop_last(path);
      let say = x =>
        /* p36: a one-letter lowercase open name is usually a type variable
           with no /\a. to bind it (found by the tiny run); a "did you mean"
           for it would be noise (every letter is one edit from another) */
        if (String.length(x) == 1 && x.[0] >= 'a' && x.[0] <= 'z') {
          x ++ " (a type variable? bind it first: /\\" ++ x ++ ". …)";
        } else {
          /* p36: a name a dependency's new version moved or removed (phase
             4: four packages met `append` as an open name after core renamed
             it to `concat`, and found that by hand) */
          let segs = String.split_on_char('/', x);
          let moved =
            List.find_map(
              full =>
                switch (Moves.renamed(st, wh, full)) {
                | Some(Moves.To(q)) =>
                  let n = List.length(full) - List.length(segs);
                  let rel = Refactor.drop(n, q);
                  Some(x ++ " (renamed in the dependency's new version: now " ++ String.concat("/", rel == [] ? q : rel) ++ ")")
                | Some(Moves.Removed) => Some(x ++ " (removed in the dependency's new version)")
                | None => None
                },
              List.sort_uniq(compare, [dir @ segs, segs]),
            );
          switch (moved, Refactor.suggest(d, dir, x)) {
          | (Some(m), _) => m
          | (None, Some(c)) => x ++ " (did you mean " ++ c ++ "?)"
          | (None, None) => x
          };
        };
      {...base, status: Open, open_names: List.map(say, frees)};
    | [] =>
      Ty.with_names(wired_names, () => {
        let typed =
          switch (Option.bind(at(Store.L_typed), Store.get(st))) {
          | Some(Store.Typed(m, ty)) => Some((m, ty))
          | _ => None
          };
        let marks =
          switch (typed, Option.bind(at(Store.L_named), Store.get(st))) {
          | (Some((m, _)), Some(Store.Named(n))) => locate(n, m)
          | (Some((m, _)), _) => List.map(k => {message: Linked.show_mark(k), at: ""}, Linked.marks(m))
          | _ => []
          };
        let health = Health.of_wired(st, l);
        let gaps = health.own.holes @ health.own.unknowns;
        let relies_on = List.map(h => Option.value(wired_names(h), ~default="#" ++ Hash.short(h)), health.via);
        let v = at(Store.L_value);
        let value = Option.map(h => switch (Store.get(st, h)) {
          | Some(Store.Value(v)) => Value.show(v)
          | Some(o) => Store.show_obj(o)
          | None => "?"
          }, v);
        let vfail = Option.bind(v, h => switch (Store.get(st, h)) {
          | Some(Store.Failure(_, m)) => Some(m)
          | _ => None
          });
        let indet = Option.bind(v, Store.undetermined(st));
        let status =
          switch (vfail, marks, indet, gaps, relies_on) {
          | (Some(_), _, _, _, _) => Failed
          | (_, [_, ..._], _, _, _) => Marked
          | (_, [], Some(_), _, _) => Indeterminate
          | (_, [], None, [_, ..._], _) => Partial
          | (_, [], None, [], [_, ..._]) => Relies
          | _ => Complete
          };
        {
          ...base,
          status,
          ty: Option.map(((_, ty)) => Ty.show(ty), typed),
          value,
          failure: vfail == None ? indet : vfail,
          marks,
          gaps,
          relies_on,
        };
      })
    }
  };
};

/* p36: the terms a merge could not decide (kept by the hash of a Conflict) */
let rec conflicts = (st, ~dir=[], d: Working.draft): list(list(string)) =>
  List.concat_map(
    ((k, i)) =>
      switch (i) {
      | Working.Sealed(Namespace.Term(h)) =>
        switch (Store.get(st, h)) {
        | Some(Store.Conflict(_)) => [dir @ [k]]
        | _ => []
        }
      | Working.Dir(sub) => conflicts(st, ~dir=dir @ [k], sub.items)
      | _ => []
      },
    d,
  );

/* every authored term of the working tree, and every conflicted one */
let tree = (st, d, wh): list(t) => {
  let coverage = Testing.tested_by(st, wh);
  List.map(((dir, k, _)) => term(~coverage, st, d, wh, dir @ [k]), Refactor.terms(d))
  @ List.map(
      path => {
        let p = Refactor.path_str(path);
        {
          ...term(~coverage, st, d, wh, path),
          status: Failed,
          failure:
            Some("conflict: a merge could not decide it; its sides are in " ++ p ++ ".conflict, and writing " ++ p ++ ".p38 resolves it"),
        };
      },
      conflicts(st, d),
    );
};

/* ---- JSON ---------------------------------------------------------------------- */

let json_string = s => {
  let b = Buffer.create(String.length(s) + 2);
  Buffer.add_char(b, '"');
  String.iter(
    c =>
      switch (c) {
      | '"' => Buffer.add_string(b, "\\\"")
      | '\\' => Buffer.add_string(b, "\\\\")
      | '\n' => Buffer.add_string(b, "\\n")
      | '\t' => Buffer.add_string(b, "\\t")
      | c when Char.code(c) < 0x20 => Buffer.add_string(b, Printf.sprintf("\\u%04x", Char.code(c)))
      | c => Buffer.add_char(b, c)
      },
    s,
  );
  Buffer.add_char(b, '"');
  Buffer.contents(b);
};

let json_opt = o => Option.fold(~none="null", ~some=json_string, o);
let json_list = (f, xs) => "[" ++ String.concat(", ", List.map(f, xs)) ++ "]";
let json_obj = fields =>
  "{" ++ String.concat(", ", List.map(((k, v)) => json_string(k) ++ ": " ++ v, fields)) ++ "}";

let to_json = (r: t): string =>
  json_obj([
    ("path", json_string(r.path)),
    ("status", json_string(status_name(r.status))),
    ("complete", r.status == Complete ? "true" : "false"),
    ("type", json_opt(r.ty)),
    ("value", json_opt(r.value)),
    ("failure", json_opt(r.failure)),
    ("marks", json_list(m => json_obj([("message", json_string(m.message)), ("at", json_string(m.at))]), r.marks)),
    ("gaps", json_list(json_string, r.gaps)),
    ("relies_on", json_list(json_string, r.relies_on)),
    ("open_names", json_list(json_string, r.open_names)),
    (
      "names",
      json_list(
        n =>
          json_obj([
            ("name", json_string(n.name)),
            ("reaches", json_opt(n.reaches)),
            ("wired_in", json_opt(n.wired_in)),
            ("alias", n.alias ? "true" : "false"),
          ]),
        r.names,
      ),
    ),
    ("test", json_opt(r.test)),
    (
      "tested_by",
      json_list(((p, o)) => json_obj([("test", json_string(p)), ("outcome", json_string(o))]), r.tested_by),
    ),
    ("text", json_string(r.text)),
  ]);

let glyph_of_name =
  fun
  | "pass" => "✓"
  | "fail" => "✗"
  | "indeterminate" => "?"
  | _ => "⚠";

/* one line per term, for people */
/* p37, after phase 11: status ran to 100-500KB (whole models printed as
   values, every dependency's test listed under each term) */
let clip = (n, s) => String.length(s) <= n ? s : String.sub(s, 0, n) ++ " …";

let is_dep = p => String.length(p) >= 5 && String.sub(p, 0, 5) == "deps/";

let to_line = (r: t): string =>
  r.path
  ++ "  "
  ++ status_name(r.status)
  ++ Option.fold(~none="", ~some=t => "  : " ++ t, r.ty)
  ++ Option.fold(~none="", ~some=v => "  = " ++ clip(100, v), r.value)
  ++ String.concat("", List.map(m => "\n    ⚠ " ++ m.message ++ (m.at == "" ? "" : "  at  " ++ m.at), r.marks))
  ++ String.concat("", List.map(g => "\n    ◐ " ++ g, r.gaps))
  ++ (r.relies_on == [] ? "" : "\n    ◌ uses incomplete " ++ String.concat(", ", r.relies_on))
  ++ (r.open_names == [] ? "" : "\n    ◌ open: " ++ String.concat(", ", r.open_names))
  ++ String.concat(
       "",
       List.map(
         n =>
           n.alias
             ? "\n    ↪ "
               ++ n.name
               ++ " means "
               ++ Option.value(n.reaches, ~default="?")
               ++ " (wired in "
               ++ Option.value(n.wired_in, ~default="?")
               ++ ")"
             : "",
         r.names,
       ),
     )
  ++ (r.status == Failed ? Option.fold(~none="", ~some=f => "\n    ✗ " ++ f, r.failure) : "")
  ++ Option.fold(~none="", ~some=t => "\n    ⊙ test: " ++ t, r.test)
  ++ (
    {
      /* its own tests (a dependency's term: all), the first three */
      let own = is_dep(r.path) ? r.tested_by : List.filter(((p, _)) => !is_dep(p), r.tested_by);
      let n = List.length(own);
      own == []
        ? ""
        : "\n    ⊙ tested by "
          ++ String.concat(", ", List.map(((p, o)) => p ++ " " ++ glyph_of_name(o), List.filteri((i, _) => i < 3, own)))
          ++ (n > 3 ? Printf.sprintf(" and %d more", n - 3) : "");
    }
  );

/* ---- p32: test reports ------------------------------------------------------------ */

let check_json = (c: Testing.check) =>
  json_obj([
    ("check", json_string(c.label)),
    ("ok", switch (c.ok) { | Some(true) => "true" | Some(false) => "false" | None => "null" }),
    ("actual", json_string(c.actual)),
    ("expected", json_opt(c.expected)),
    ("why", json_opt(c.why)),
    ("in", json_opt(c.in_)),
  ]);

let test_json = (t: Testing.test) =>
  json_obj([
    ("path", json_string(Testing.path_str(t.path))),
    ("outcome", json_string(Testres.outcome_name(t.result.outcome))),
    ("note", json_opt(t.result.note)),
    ("checks", json_list(check_json, t.checks)),
  ]);

let check_line = (c: Testing.check) =>
  "    "
  ++ (switch (c.ok) { | Some(true) => "✓" | Some(false) => "✗" | None => "?" })
  ++ " "
  ++ c.label
  ++ Option.fold(~none="", ~some=p => "   (in " ++ p ++ ")", c.in_)
  ++ (
    switch (c.ok, c.expected) {
    | (Some(false), Some(e)) => "\n        got " ++ c.actual ++ ", expected " ++ e
    | (Some(false), None) => "\n        was false"
    | (None, _) => "\n        undecided: " ++ Option.value(c.why, ~default="?")
    | _ => ""
    }
  );

let test_line = (t: Testing.test) =>
  Testres.glyph(t.result.outcome)
  ++ " "
  ++ Testing.path_str(t.path)
  ++ "  "
  ++ Testres.show(t.result)
  ++ String.concat("", List.map(c => "\n" ++ check_line(c), t.checks));
