/* Translate — the pipeline's arrows lifted from terms to namespaces and
 * causals.
 *
 * Only text is authored. A namespace at any other level is the image of a
 * text namespace under these arrows, cached in the store like every other
 * translation and recorded as an edge:
 *
 *   ns@text --ns:named--> ns@named --ns:link--> ns@linked --ns:eval--> ns@value
 *   causal@text --causal:named--> causal@named --causal:link--> ... causal@value
 *
 * A causal maps commit by commit (`Init ↦ Init`, `Commit(v, msg, p) ↦
 * Commit(f v, msg, f p)`), so a translated history has the same length and
 * the same messages; only the values change. A child slot is translated by
 * whatever it points at, so one function serves every shape: a tree's child
 * is translated as a tree, a causal child as a causal.
 *
 * Scope is the namespace a term sits in and everything below it. `inc` is a
 * sibling; `lib/inc` is the entry `inc` of child `lib` (for a causal child,
 * of its head). Nothing is looked up in an enclosing namespace. A name that
 * does not resolve stays `Free` and the term is open; whoever links to an
 * open term later fills its free names from its own scope (p23's
 * `Pipeline.instantiate`). So every subtree translates on its own, and its
 * translation is the same object wherever it sits.
 *
 * p29: a graft is translated exactly like a child (its kind is kept), a
 * causal maps every parent, and an object the store does not hold is passed
 * through as its own hash — a known-hash stub. A name whose path crosses a
 * stub is *unavailable*, not free: it fails the term rather than being left
 * for an enclosing scope to fill (which would silently bind a dependency's
 * name to the app's version of it). */

type level = Store.level;

/* What an arrow does to the terms of one namespace, given the namespace and
   its already-translated children. Returns the new hash for each term. */
type arrow = {
  name: string,
  out: level,
  terms:
    (Store.t, Namespace.t, list((string, Hash.t))) => list((string, Hash.t)),
};

let rec obj_map = (st: Store.t, a: arrow, h: Hash.t): Hash.t =>
  switch (Store.get(st, h)) {
  | Some(Store.Ns(_)) => ns_map(st, a, h)
  | Some(Store.Causal(_)) => causal_map(st, a, h)
  | _ => h /* a failure, a stray object or a stub: carried through */
  }

and ns_map = (st: Store.t, a: arrow, h: Hash.t): Hash.t =>
  Pipeline.run(st, ~proc="ns:" ++ a.name, ~input=h, () =>
    switch (Store.get(st, h)) {
    | Some(Store.Ns(_, ns)) =>
      let slots =
        List.map(
          ((n, e)) =>
            (n, Namespace.with_hash(e, obj_map(st, a, Namespace.hash_of(e)))),
          Namespace.slots(ns),
        );
      let kids = List.map(((n, e)) => (n, Namespace.hash_of(e)), slots);
      let terms = a.terms(st, ns, kids);
      let entries =
        List.map(((n, t)) => (n, Namespace.Term(t)), terms) @ slots;
      Store.put(st, Store.Ns(a.out, Namespace.make(ns.sort, entries)));
    | _ => Pipeline.fail(st, a.out, "ns:" ++ a.name ++ ": not a namespace")
    }
  ).
    output

and causal_map = (st: Store.t, a: arrow, h: Hash.t): Hash.t =>
  Pipeline.run(st, ~proc="causal:" ++ a.name, ~input=h, () =>
    switch (Store.get(st, h)) {
    | Some(Store.Causal(_, Causal.Init)) =>
      Store.put(st, Store.Causal(a.out, Causal.Init))
    | Some(Store.Causal(_, Causal.Commit({value, msg, change, parents}))) =>
      let value = obj_map(st, a, value);
      let parents = List.map(obj_map(st, a), parents);
      Store.put(st, Store.Causal(a.out, Causal.Commit({value, msg, change, parents})));
    | _ => Pipeline.fail(st, a.out, "causal:" ++ a.name ++ ": not a causal")
    }
  ).
    output;

/* ---- the three arrows ------------------------------------------------- */

let pointwise = (f: (Store.t, Hash.t) => Hash.t) =>
  (st, ns, _kids) => List.map(((n, h)) => (n, f(st, h)), Namespace.terms(ns));

/* One pipeline step per level. A failure is carried up unchanged, so a
   parse error sits in the cst namespace and in every level above it. */
let step = (f: (Store.t, Hash.t) => Pipeline.step, st, h) =>
  Store.is_failure(st, h) ? h : f(st, h).output;

let to_value = (st: Store.t, lh: Hash.t): Hash.t =>
  Store.is_failure(st, lh) ? lh : Pipeline.eval(st, lh).output;

let cst = {name: "parse", out: Store.L_cst, terms: pointwise(step(Pipeline.parse))};
let stree = {name: "strip", out: Store.L_stree, terms: pointwise(step(Pipeline.strip))};
let named = {
  name: "desugar",
  out: Store.L_named,
  terms: pointwise(step(Pipeline.desugar)),
};
let value = {name: "eval", out: Store.L_value, terms: pointwise(to_value)};

/* The namespace a child slot stands for: a tree is itself; a causal is its
   head, or nothing yet. */
let view = (st: Store.t, h: Hash.t): option(Namespace.t) =>
  switch (Store.get(st, h)) {
  | Some(Store.Ns(_, ns)) => Some(ns)
  | Some(Store.Causal(_, Causal.Commit({value, _}))) => Store.get_ns(st, value)
  | _ => None
  };

/* Every term below the given (already linked) children, by qualified name:
   `lib/inc`, `lib/util/sq`, ... */
let rec qualified =
        (st: Store.t, kids: list((string, Hash.t))): list((string, Hash.t)) =>
  List.concat_map(
    ((k, c)) =>
      switch (view(st, c)) {
      | None => []
      | Some(ns) =>
        List.map(((n, h)) => (k ++ "/" ++ n, h), Namespace.terms(ns))
        @ List.map(
            ((n, h)) => (k ++ "/" ++ n, h),
            qualified(st, Namespace.children(ns)),
          )
      },
    kids,
  );

exception Cycle(list(string));
exception Unavailable(string, Hash.t);

/* Does the path of a qualified name cross a slot whose object (or head
   namespace) this store does not hold? Returns the missing hash. */
let blocked = (st: Store.t, kids: list((string, Hash.t)), x: string): option(Hash.t) => {
  let rec go = (kids, segs) =>
    switch (segs) {
    | []
    | [_] => None
    | [k, ...rest] =>
      switch (List.assoc_opt(k, kids)) {
      | None => None
      | Some(c) =>
        switch (Store.get(st, c)) {
        | None => Some(c)
        | Some(Store.Causal(_, Causal.Commit({value, _})))
            when !Store.mem(st, value) =>
          Some(value)
        | _ =>
          switch (view(st, c)) {
          | Some(ns) => go(Namespace.children(ns), rest)
          | None => None
          }
        }
      }
    };
  go(kids, String.split_on_char('/', x));
};

let free_of_named = (st, nh) =>
  switch (Store.get(st, nh)) {
  | Some(Store.Named(n)) => Named.free_names(n)
  | _ => []
  };

/* Link every term of one namespace. Siblings resolve to each other's linked
   terms, recursively; qualified names to the children's linked terms. Each
   term is linked against exactly the entries it needs, transitively (the
   names its open dependencies need are filled from here too). A cycle among
   siblings fails the terms on it and no others. */
let link_terms = (st: Store.t, ns: Namespace.t, kids) => {
  let named = Namespace.terms(ns);
  let below = qualified(st, kids);
  let done_: Hashtbl.t(string, Hash.t) = Hashtbl.create(8);
  let rec resolve = (stack: list(string), name: string): Hash.t =>
    switch (Hashtbl.find_opt(done_, name)) {
    | Some(h) => h
    | None =>
      if (List.mem(name, stack)) {
        raise(Cycle(List.rev([name, ...stack])));
      };
      let nh = List.assoc(name, named);
      let out =
        if (Store.is_failure(st, nh)) {
          nh;
        } else {
          let stack = [name, ...stack];
          /* the names this term needs, closed over what the entries they
             resolve to need in turn */
          let rec need = (acc, todo) =>
            switch (todo) {
            | [] => List.rev(acc)
            | [x, ...rest] when List.mem_assoc(x, acc) => need(acc, rest)
            | [x, ...rest] =>
              let tgt =
                if (List.mem_assoc(x, named)) {
                  Some(resolve(stack, x));
                } else {
                  List.assoc_opt(x, below);
                };
              switch (tgt) {
              | None =>
                switch (blocked(st, kids, x)) {
                | Some(h) => raise(Unavailable(x, h))
                | None => need(acc, rest) /* stays free */
                }
              | Some(h) =>
                need([(x, h), ...acc], rest @ Store.free_closure(st, h))
              };
            };
          let ctx =
            Context.of_list(
              List.map(
                ((x, h)) => (x, Context.Term(h)),
                need([], free_of_named(st, nh)),
              ),
            );
          fst(Pipeline.link(st, ctx, nh)).output;
        };
      Hashtbl.replace(done_, name, out);
      out;
    };
  List.map(
    ((n, _)) =>
      (
        n,
        switch (resolve([], n)) {
        | h => h
        | exception (Cycle(path)) =>
          let h =
            Pipeline.fail(
              st,
              Store.L_linked,
              "cyclic: " ++ String.concat(" → ", path),
            );
          Hashtbl.replace(done_, n, h);
          h;
        | exception (Unavailable(x, missing)) =>
          let h =
            Pipeline.fail(
              st,
              Store.L_linked,
              "unavailable: " ++ x ++ " (" ++ Hash.short(missing) ++ " not fetched)",
            );
          Hashtbl.replace(done_, n, h);
          h;
        },
      ),
    named,
  );
};

let link = {name: "link", out: Store.L_linked, terms: link_terms};

/* ---- whole stacks ----------------------------------------------------- */

/* The image of a text namespace or causal at `level`. */
let rec at = (st: Store.t, level: level, h: Hash.t): Hash.t =>
  switch (level) {
  | Store.L_text => h
  | Store.L_cst => obj_map(st, cst, h)
  | Store.L_stree => obj_map(st, stree, at(st, Store.L_cst, h))
  | Store.L_named => obj_map(st, named, at(st, Store.L_stree, h))
  | Store.L_linked => obj_map(st, link, at(st, Store.L_named, h))
  | Store.L_value => obj_map(st, value, at(st, Store.L_linked, h))
  | _ => h
  };

/* the levels a namespace or causal can be read at, in pipeline order */
let levels = [
  Store.L_text,
  Store.L_cst,
  Store.L_stree,
  Store.L_named,
  Store.L_linked,
  Store.L_value,
];

/* ---- walking history -------------------------------------------------- */

/* Oldest first along first parents: (causal hash, its value, its
   message). Stops at Init or at a commit this store does not hold. */
let history = (st: Store.t, h: Hash.t): list((Hash.t, Hash.t, string)) => {
  let rec go = (acc, h) =>
    switch (Store.get_causal(st, h)) {
    | Some(Causal.Commit({value, msg, parents: [p, ..._], _})) =>
      go([(h, value, msg), ...acc], p)
    | Some(Causal.Commit({value, msg, parents: [], _})) => [(h, value, msg), ...acc]
    | _ => acc
    };
  go([], h);
};

/* Follow a path of child names down from a namespace or causal. A causal is
   entered at its head. Returns the object the path names (namespace or
   causal), or None. */
let rec descend = (st, h: Hash.t, path: list(string)): option(Hash.t) =>
  switch (path) {
  | [] => Some(h)
  | [k, ...rest] =>
    switch (view(st, h)) {
    | Some(ns) =>
      switch (Namespace.find(ns, k)) {
      | Some(Namespace.Child(c))
      | Some(Namespace.Graft(c)) => descend(st, c, rest)
      | _ => None
      }
    | None => None
    }
  };

/* One column of a path's history: the causal commit (`id`) and the
   namespace it holds. */
type column = {
  id: Hash.t,
  ns: option(Hash.t),
  msg: string,
};

let ns_of = (st, h) =>
  switch (Store.get(st, h)) {
  | Some(Store.Ns(_)) => Some(h)
  | Some(Store.Causal(_, Causal.Commit({value, _}))) => Some(value)
  | _ => None
  };

/* A path's history at a level, oldest first: the first-parent chain of the
   causal the path names (every directory has its own, in a nested tree). */
let history_at =
    (st: Store.t, level: level, root: Hash.t, path: list(string))
    : list(column) => {
  let root = at(st, level, root);
  switch (descend(st, root, path)) {
  | None => []
  | Some(h) =>
    switch (Store.get(st, h)) {
    | Some(Store.Causal(_)) =>
      List.map(((id, v, msg)) => {id, ns: Some(v), msg}, history(st, h))
    | Some(Store.Ns(_)) => [{id: h, ns: Some(h), msg: "snapshot"}]
    | _ => []
    }
  };
};

/* ---- diff -------------------------------------------------------------- */

/* What changed between two namespaces (at one level). Paths are slash
   joined from the namespaces compared. A directory whose hash is equal is
   skipped in one comparison; one whose hash differs is entered. For a causal
   child, `History_only` is the case where the causal moved but its head
   namespace did not: a commit that changed history and nothing else. */
type change =
  | Added(string, Hash.t)
  | Removed(string, Hash.t)
  | Changed(string, Hash.t, Hash.t)
  | History_only(string, Hash.t, Hash.t)
  /* a graft slot now holds another causal: a different version, or a
     patch on top of the same one. Not entered: what changed inside is
     someone else's history (diff_between the two causals to see it). */
  | Regrafted(string, Hash.t, Hash.t);

let change_path =
  fun
  | Added(p, _)
  | Removed(p, _)
  | Changed(p, _, _)
  | History_only(p, _, _)
  | Regrafted(p, _, _) => p;

let rec diff =
        (st: Store.t, a: option(Hash.t), b: option(Hash.t), ~prefix="", ())
        : list(change) => {
  let entries = h =>
    switch (Option.bind(h, Store.get_ns(st))) {
    | Some(ns) => ns.Namespace.entries
    | None => []
    };
  let ea = entries(a);
  let eb = entries(b);
  let names =
    List.sort_uniq(String.compare, List.map(fst, ea) @ List.map(fst, eb));
  List.concat_map(
    n => {
      let p = prefix ++ n;
      switch (List.assoc_opt(n, ea), List.assoc_opt(n, eb)) {
      | (None, None) => []
      | (Some(Namespace.Graft(x)), Some(Namespace.Graft(y))) =>
        x == y ? [] : [Regrafted(p ++ "/", x, y)]
      | (None, Some(Namespace.Graft(h))) => [Added(p ++ "/", h)]
      | (Some(Namespace.Graft(h)), None) => [Removed(p ++ "/", h)]
      | (Some(Namespace.Graft(x)), Some(y)) => [Removed(p ++ "/", x), Added((Namespace.is_slot(y) ? p ++ "/" : p), Namespace.hash_of(y))]
      | (Some(x), Some(Namespace.Graft(y))) => [Removed((Namespace.is_slot(x) ? p ++ "/" : p), Namespace.hash_of(x)), Added(p ++ "/", y)]
      | (None, Some(Namespace.Term(h))) => [Added(p, h)]
      | (None, Some(Namespace.Child(h))) => [Added(p ++ "/", h)]
      | (Some(Namespace.Term(h)), None) => [Removed(p, h)]
      | (Some(Namespace.Child(h)), None) => [Removed(p ++ "/", h)]
      | (Some(Namespace.Term(x)), Some(Namespace.Term(y))) =>
        x == y ? [] : [Changed(p, x, y)]
      | (Some(Namespace.Child(x)), Some(Namespace.Child(y))) =>
        if (x == y) {
          [];
        } else {
          let nx = ns_of(st, x);
          let ny = ns_of(st, y);
          if (nx == ny && nx != None) {
            [History_only(p ++ "/", x, y)];
          } else {
            diff(st, nx, ny, ~prefix=p ++ "/", ());
          };
        }
      | (Some(Namespace.Term(x)), Some(Namespace.Child(y))) => [
          Removed(p, x),
          Added(p ++ "/", y),
        ]
      | (Some(Namespace.Child(x)), Some(Namespace.Term(y))) => [
          Removed(p ++ "/", x),
          Added(p, y),
        ]
      };
    },
    names,
  );
};

/* The diff a commit introduced at a level: its namespace against its
   parent's (or against nothing, for the first commit). `c` is a text
   causal. */
let commit_diff = (st: Store.t, level: level, c: Hash.t): list(change) => {
  let c = at(st, level, c);
  switch (Store.get_causal(st, c)) {
  | Some(Causal.Commit({value, parents: [parent, ..._], _})) =>
    diff(st, ns_of(st, parent), Some(value), ())
  | Some(Causal.Commit({value, parents: [], _})) =>
    diff(st, None, Some(value), ())
  | _ => []
  };
};

/* ---- lookups the interface needs --------------------------------------- */

/* The term at a path of names (the last is the term), below a namespace or
   the head of a causal. */
let term_at = (st: Store.t, h: Hash.t, path: list(string)): option(Hash.t) =>
  switch (List.rev(path)) {
  | [] => None
  | [name, ...rdir] =>
    switch (Option.bind(descend(st, h, List.rev(rdir)), view(st))) {
    | Some(ns) =>
      switch (Namespace.find(ns, name)) {
      | Some(Namespace.Term(t)) => Some(t)
      | _ => None
      }
    | None => None
    }
  };

/* Every term below a namespace or causal head, by path. */
let rec flatten = (st: Store.t, h: Hash.t): list((list(string), Hash.t)) =>
  switch (view(st, h)) {
  | None => []
  | Some(ns) =>
    List.concat_map(
      ((n, e)) =>
        switch (e) {
        | Namespace.Term(t) => [([n], t)]
        | Namespace.Child(c)
        | Namespace.Graft(c) =>
          List.map(((p, t)) => ([n, ...p], t), flatten(st, c))
        },
      ns.entries,
    )
  };

/* The changes from one root (text causal or namespace) to another, at a
   level: any two commits, not only a commit and its parent. */
let diff_between = (st: Store.t, level: level, a: Hash.t, b: Hash.t): list(change) =>
  diff(st, ns_of(st, at(st, level, a)), ns_of(st, at(st, level, b)), ());
