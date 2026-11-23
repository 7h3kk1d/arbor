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
 * Scope (p29, below "scope"): a name is looked up from the term's own
 * directory upward to its package root and rewritten to an absolute path
 * (the resolved level); the absolute level roots those paths at the app;
 * linking runs per package. Text, cst, syntax tree and named still translate
 * every subtree on its own; from resolved up, a directory of your own code
 * means what its position gives it, while a grafted package is one object
 * wherever it is grafted.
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

/* ---- scope: names to absolute paths ---------------------------------------

   p29 replaces p26's "own namespace and below" rule.

   Resolution (named -> resolved). A free name `x` in a term at directory D
   of a package is looked up lexically: D/x, then D's parent/x, ... up to the
   package root. The first that names a term wins, and the name is rewritten
   to the absolute path from the package root, "/a/b/x". A package is the
   tree a graft holds, or the app's own tree: lookup never goes above it, so
   a package can see nothing of whoever grafts it (packages are closed). A
   name found nowhere stays as written and the term is open; a path crossing
   an unfetched slot makes the term unavailable.

   What a name means depends on where the term sits, so resolution takes the
   package's snapshot as its environment: each root commit resolves against
   its own snapshot, and a directory's history is resolved against the
   snapshot of the root commit that holds it (its own subtree read from the
   historical commit, everything else from the root's). A grafted package is
   resolved on its own, so it is one object wherever it is grafted.

   Absolute (resolved -> absolute). A package's paths are rooted at the
   package; the app sees them rooted at the app by prefixing each package's
   paths with where it is grafted: blog's "/deps/base/slugify", grafted at
   deps/blog, is "/deps/blog/deps/base/slugify". One namespace for the whole
   monorepo; a translation, per graft site.

   Linking (resolved -> linked) runs per package on package-rooted paths:
   prefixing does not change what a path binds to, so a package is linked
   once and shared wherever it is grafted. */

exception Cycle(list(string));

/* overlays: historical directory snapshots that replace the root's own
   version of that subtree while resolving inside them (outermost first) */
type env = {
  root: Hash.t, /* the package root's snapshot namespace, at this level */
  over: list((list(string), Hash.t)),
};

let env_key = (env: env, dir) =>
  env.root
  ++ String.concat(
       "",
       List.map(((p, h)) => "|" ++ String.concat("/", p) ++ "=" ++ h, env.over),
     )
  ++ "@"
  ++ String.concat("/", dir);

type found =
  | F_term(Hash.t)
  | F_slot
  | F_none
  | F_missing(Hash.t);

/* What an absolute path (segments from the package root) names. */
let lookup = (st: Store.t, env: env, segs: list(string)): found => {
  let at_path = (here, h) =>
    switch (List.assoc_opt(here, env.over)) {
    | Some(o) => o
    | None => h
    };
  let rec go = (here, h, segs) => {
    let h = at_path(here, h);
    switch (view(st, h)) {
    | None => F_missing(h)
    | Some(ns) =>
      switch (segs) {
      | [] => F_slot
      | [n] =>
        switch (Namespace.find(ns, n)) {
        | Some(Namespace.Term(t)) => F_term(t)
        | Some(_) => F_slot
        | None => F_none
        }
      | [k, ...rest] =>
        switch (Namespace.find(ns, k)) {
        | Some(Namespace.Child(c))
        | Some(Namespace.Graft(c)) =>
          Store.mem(st, c) ? go(here @ [k], c, rest) : F_missing(c)
        | _ => F_none
        }
      }
    };
  };
  go([], env.root, segs);
};

/* Resolve one free name written at `dir`: Ok(Some(absolute)), Ok(None) when
   nothing up to the package root names it, Error(h) when the walk reached
   an unfetched object. */
let resolve_name = (st, env, dir, x): result(option(string), Hash.t) => {
  let segs = String.split_on_char('/', x);
  let rec up = d => {
    let r = lookup(st, env, d @ segs);
    switch (r) {
    | F_term(_) => Ok(Some("/" ++ String.concat("/", d @ segs)))
    | F_missing(h) => Error(h)
    | F_slot
    | F_none =>
      switch (List.rev(d)) {
      | [] => Ok(None)
      | [_, ...rd] => up(List.rev(rd))
      }
    };
  };
  up(dir);
};

let is_abs = x => String.length(x) > 0 && x.[0] == '/';

/* named -> resolved, for one term */
let rec resolve_term = (st: Store.t, env, dir, nh: Hash.t): Hash.t =>
  switch (Store.get(st, nh)) {
  | Some(Store.Named(n)) =>
    let missing = ref(None);
    let names =
      List.map(
        x =>
          (
            x,
            switch (resolve_name(st, env, dir, x)) {
            | Ok(Some(a)) => a
            | Ok(None) => x
            | Error(h) =>
              if (missing^ == None) {
                missing := Some((x, h));
              };
              x;
            },
          ),
        Named.free_names(n),
      );
    switch (missing^) {
    | Some((x, h)) =>
      Pipeline.fail(
        st,
        Store.L_resolved,
        switch (Store.get(st, h)) {
        /* a dependency slot holding a version conflict: present, undecided */
        | Some(Store.Conflict(_)) =>
          "unavailable: " ++ x ++ " (a version conflict at " ++ Hash.short(h) ++ ": take a side)"
        | _ => "unavailable: " ++ x ++ " (" ++ Hash.short(h) ++ " not fetched)"
        },
      )
    | None =>
      Store.put(st, Store.Resolved(Named.rename_free(x => List.assoc(x, names), n)))
    };
  | Some(Store.Conflict(_, c)) =>
    Pipeline.lift(st, ~level=Store.L_resolved, resolve_term(st, env, dir), c)
  | _ => nh /* a failure, carried up */
  };

/* a namespace (of this package) at `dir` */
let rec resolve_ns = (st, env, dir, h: Hash.t): Hash.t =>
  Pipeline.run(st, ~proc="ns:resolve", ~input=h, ~key=env_key(env, dir), () =>
    switch (Store.get(st, h)) {
    | Some(Store.Ns(_, ns)) =>
      let entries =
        List.map(
          ((n, e)) =>
            (
              n,
              switch (e) {
              | Namespace.Term(t) => Namespace.Term(resolve_term(st, env, dir, t))
              | Namespace.Child(c) => Namespace.Child(resolve_causal(st, env, dir @ [n], c))
              | Namespace.Graft(g) => Namespace.Graft(resolve_pkg(st, g))
              },
            ),
          ns.entries,
        );
      Store.put(st, Store.Ns(Store.L_resolved, Namespace.make(ns.sort, entries)));
    | _ => h
    }
  ).
    output

/* a directory's history, under the environment of the root commit that holds
   it: each commit resolves its own subtree from itself */
and resolve_causal = (st, env, dir, c: Hash.t): Hash.t =>
  Pipeline.run(st, ~proc="causal:resolve", ~input=c, ~key=env_key(env, dir), () =>
    switch (Store.get(st, c)) {
    | Some(Store.Causal(_, Causal.Init)) =>
      Store.put(st, Store.Causal(Store.L_resolved, Causal.Init))
    | Some(Store.Causal(_, Causal.Commit({value, msg, change, parents}))) =>
      let env' = {...env, over: env.over @ [(dir, value)]};
      Store.put(
        st,
        Store.Causal(
          Store.L_resolved,
          Causal.Commit({
            value: resolve_ns(st, env', dir, value),
            msg,
            change,
            parents: List.map(resolve_causal(st, env, dir), parents),
          }),
        ),
      );
    | _ => c
    }
  ).
    output

/* a package root (the app, or a graft): each root commit is its own
   environment */
and resolve_pkg = (st, h: Hash.t): Hash.t =>
  switch (Store.get(st, h)) {
  | Some(Store.Ns(_)) => resolve_ns(st, {root: h, over: []}, [], h)
  | Some(Store.Causal(_)) =>
    Pipeline.run(st, ~proc="pkg:resolve", ~input=h, () =>
      switch (Store.get(st, h)) {
      | Some(Store.Causal(_, Causal.Init)) =>
        Store.put(st, Store.Causal(Store.L_resolved, Causal.Init))
      | Some(Store.Causal(_, Causal.Commit({value, msg, change, parents}))) =>
        Store.put(
          st,
          Store.Causal(
            Store.L_resolved,
            Causal.Commit({
              value: resolve_ns(st, {root: value, over: []}, [], value),
              msg,
              change,
              parents: List.map(resolve_pkg(st), parents),
            }),
          ),
        )
      | _ => h
      }
    ).
      output
  | _ => h
  };

/* ---- absolute: a package's paths, rooted at the app ----------------------- */

let rec absolutize = (st: Store.t, ~prefix: string, ~dir: list(string), h: Hash.t): Hash.t =>
  Pipeline.run(st, ~proc="absolute", ~input=h, ~key=prefix ++ "@" ++ String.concat("/", dir), () =>
    switch (Store.get(st, h)) {
    | Some(Store.Ns(_, ns)) =>
      let entries =
        List.map(
          ((n, e)) =>
            (
              n,
              switch (e) {
              | Namespace.Term(t) => Namespace.Term(abs_term(st, ~prefix, t))
              | Namespace.Child(c) => Namespace.Child(absolutize(st, ~prefix, ~dir=dir @ [n], c))
              | Namespace.Graft(g) =>
                Namespace.Graft(
                  absolutize(st, ~prefix=prefix ++ "/" ++ String.concat("/", dir @ [n]), ~dir=[], g),
                )
              },
            ),
          ns.entries,
        );
      Store.put(st, Store.Ns(Store.L_absolute, Namespace.make(ns.sort, entries)));
    | Some(Store.Causal(_, Causal.Init)) =>
      Store.put(st, Store.Causal(Store.L_absolute, Causal.Init))
    | Some(Store.Causal(_, Causal.Commit({value, msg, change, parents}))) =>
      Store.put(
        st,
        Store.Causal(
          Store.L_absolute,
          Causal.Commit({
            value: absolutize(st, ~prefix, ~dir, value),
            msg,
            change,
            parents: List.map(absolutize(st, ~prefix, ~dir), parents),
          }),
        ),
      )
    | _ => h
    }
  ).
    output

and abs_term = (st, ~prefix, h) =>
  switch (Store.get(st, h)) {
  | Some(Store.Resolved(n)) =>
    Store.put(st, Store.Absolute(Named.rename_free(x => is_abs(x) ? prefix ++ x : x, n)))
  | Some(Store.Conflict(_, c)) => Pipeline.lift(st, ~level=Store.L_absolute, abs_term(st, ~prefix), c)
  | _ => h
  };

/* ---- linking, per package, on package-rooted paths ----------------------- */

/* Link every term of one package snapshot (environment). Each absolute name
   binds to the linked term at that path: in this package, linked on demand
   (a cycle fails the terms on it and no others); inside a graft, the
   grafted package's own linked term. */
let rec link_env = (st: Store.t, env: env) => {
  let done_: Hashtbl.t(string, Hash.t) = Hashtbl.create(16);
  let rec link_path = (stack, path: string): option(Hash.t) =>
    switch (Hashtbl.find_opt(done_, path)) {
    | Some(h) => Some(h)
    | None =>
      let segs = List.tl(String.split_on_char('/', path));
      /* inside a graft? its package is linked on its own */
      let rec graft_split = (here, h, segs) =>
        switch (view(st, h), segs) {
        | (Some(ns), [k, ...rest]) when rest != [] =>
          switch (Namespace.find(ns, k)) {
          | Some(Namespace.Graft(g)) => Some((g, rest))
          | Some(Namespace.Child(c)) => graft_split(here @ [k], c, rest)
          | _ => None
          }
        | _ => None
        };
      switch (graft_split([], env.root, segs)) {
      | Some((g, rest)) =>
        term_at_seg(st, link_pkg(st, g), rest)
      | None =>
        switch (lookup(st, env, segs)) {
        | F_term(rh) =>
          if (List.mem(path, stack)) {
            raise(Cycle(List.rev([path, ...stack])));
          };
          let out = link_one(stack, path, rh);
          Hashtbl.replace(done_, path, out);
          Some(out);
        | _ => None
        }
      };
    }
  and link_one = (stack, path, rh) =>
    if (Store.is_failure(st, rh)) {
      rh;
    } else {
      switch (Store.get(st, rh)) {
      | Some(Store.Conflict(l, {adds, _})) when List.mem(None, adds) =>
        Pipeline.fail(
          st,
          Store.L_linked,
          "conflict: removed on one side, changed on the other (still at " ++ Store.level_name(l) ++ ")",
        )
      | Some(Store.Conflict(l, {adds, _})) =>
        Pipeline.fail(
          st,
          Store.L_linked,
          Printf.sprintf("conflict: %d sides still differ at %s", List.length(adds), Store.level_name(l)),
        )
      | Some(Store.Resolved(n)) =>
        let ctx =
          Context.of_list(
            List.filter_map(
              x =>
                if (is_abs(x)) {
                  switch (link_path([path, ...stack], x)) {
                  | Some(h) => Some((x, Context.Term(h)))
                  | None => None
                  };
                } else {
                  None;
                },
              Named.free_names(n),
            ),
          );
        fst(Pipeline.link(st, ctx, rh)).output;
      | _ => rh
      };
    };
  let link_term = (path, rh) =>
    switch (link_path([], path)) {
    | Some(h) => h
    | None => rh
    | exception (Cycle(p)) =>
      let h = Pipeline.fail(st, Store.L_linked, "cyclic: " ++ String.concat(" → ", p));
      Hashtbl.replace(done_, path, h);
      h;
    };
  link_term;
}

and term_at_seg = (st, h, segs) =>
  switch (List.rev(segs)) {
  | [] => None
  | [name, ...rdir] =>
    let rec down = (h, d) =>
      switch (d) {
      | [] => Some(h)
      | [k, ...rest] =>
        switch (Option.bind(view(st, h), ns => Namespace.find(ns, k))) {
        | Some(Namespace.Child(c))
        | Some(Namespace.Graft(c)) => down(c, rest)
        | _ => None
        }
      };
    switch (Option.bind(down(h, List.rev(rdir)), view(st))) {
    | Some(ns) =>
      switch (Namespace.find(ns, name)) {
      | Some(Namespace.Term(t)) => Some(t)
      | _ => None
      }
    | None => None
    };
  }

/* a resolved namespace of a package, at `dir`, under `env` */
and link_ns = (st, env, link_term, dir, h: Hash.t): Hash.t =>
  Pipeline.run(st, ~proc="ns:link", ~input=h, ~key=env_key(env, dir), () =>
    switch (Store.get(st, h)) {
    | Some(Store.Ns(_, ns)) =>
      let entries =
        List.map(
          ((n, e)) =>
            (
              n,
              switch (e) {
              | Namespace.Term(t) =>
                Namespace.Term(link_term("/" ++ String.concat("/", dir @ [n]), t))
              | Namespace.Child(c) => Namespace.Child(link_causal(st, env, link_term, dir @ [n], c))
              | Namespace.Graft(g) => Namespace.Graft(link_pkg(st, g))
              },
            ),
          ns.entries,
        );
      Store.put(st, Store.Ns(Store.L_linked, Namespace.make(ns.sort, entries)));
    | _ => h
    }
  ).
    output

and link_causal = (st, env, link_term, dir, c: Hash.t): Hash.t =>
  Pipeline.run(st, ~proc="causal:link", ~input=c, ~key=env_key(env, dir), () =>
    switch (Store.get(st, c)) {
    | Some(Store.Causal(_, Causal.Init)) => Store.put(st, Store.Causal(Store.L_linked, Causal.Init))
    | Some(Store.Causal(_, Causal.Commit({value, msg, change, parents}))) =>
      /* the head commit is the root's own view of this directory; older
         commits link their own subtree against the rest of the root */
      let head = lookup(st, env, dir) == F_slot && Some(value) == head_of(st, env, dir);
      let (env', lt) =
        if (head) {
          (env, link_term);
        } else {
          let env' = {...env, over: env.over @ [(dir, value)]};
          (env', link_env(st, env'));
        };
      Store.put(
        st,
        Store.Causal(
          Store.L_linked,
          Causal.Commit({
            value: link_ns(st, env', lt, dir, value),
            msg,
            change,
            parents: List.map(link_causal(st, env, link_term, dir), parents),
          }),
        ),
      );
    | _ => c
    }
  ).
    output

/* the namespace the environment holds at `dir` (its head there) */
and head_of = (st, env, dir) => {
  let rec go = (here, h, d) => {
    let h =
      switch (List.assoc_opt(here, env.over)) {
      | Some(o) => o
      | None => h
      };
    switch (d) {
    | [] =>
      switch (Store.get(st, h)) {
      | Some(Store.Ns(_)) => Some(h)
      | Some(Store.Causal(_, Causal.Commit({value, _}))) => Some(value)
      | _ => None
      }
    | [k, ...rest] =>
      switch (Option.bind(view(st, h), ns => Namespace.find(ns, k))) {
      | Some(Namespace.Child(c))
      | Some(Namespace.Graft(c)) => go(here @ [k], c, rest)
      | _ => None
      }
    };
  };
  go([], env.root, dir);
}

/* a resolved package root: each root commit linked as its own environment */
and link_pkg = (st, h: Hash.t): Hash.t =>
  switch (Store.get(st, h)) {
  | Some(Store.Ns(_)) =>
    let env = {root: h, over: []};
    link_ns(st, env, link_env(st, env), [], h);
  | Some(Store.Causal(_)) =>
    Pipeline.run(st, ~proc="pkg:link", ~input=h, () =>
      switch (Store.get(st, h)) {
      | Some(Store.Causal(_, Causal.Init)) => Store.put(st, Store.Causal(Store.L_linked, Causal.Init))
      | Some(Store.Causal(_, Causal.Commit({value, msg, change, parents}))) =>
        let env = {root: value, over: []};
        Store.put(
          st,
          Store.Causal(
            Store.L_linked,
            Causal.Commit({
              value: link_ns(st, env, link_env(st, env), [], value),
              msg,
              change,
              parents: List.map(link_pkg(st), parents),
            }),
          ),
        );
      | _ => h
      }
    ).
      output
  | _ => h
  };

/* ---- a second linker, over the app's one absolute namespace -------------

   Linking runs per package, on package-rooted paths, and never reads the
   absolute level. That is sound only if linking commutes with absolutizing:
   prefixing a package's paths must not change what any of them binds to.
   This linker checks it from the other side: it knows nothing of packages
   or prefixes, only the app's absolute namespace (`root` is the app's
   snapshot at the absolute level), and links an app-rooted path by looking
   every name up in that one table. The tests compare it with `at(linked)`. */
let link_absolute = (st: Store.t, root: Hash.t): (string => option(Hash.t)) => {
  let done_: Hashtbl.t(string, Hash.t) = Hashtbl.create(32);
  let env = {root, over: []};
  let rec go = (stack, path) =>
    switch (Hashtbl.find_opt(done_, path)) {
    | Some(h) => Some(h)
    | None =>
      switch (lookup(st, env, List.tl(String.split_on_char('/', path)))) {
      | F_term(ah) =>
        if (List.mem(path, stack)) {
          raise(Cycle(List.rev([path, ...stack])));
        };
        let out =
          switch (Store.get(st, ah)) {
          | Some(Store.Absolute(n)) =>
            let ctx =
              Context.of_list(
                List.filter_map(
                  x =>
                    is_abs(x)
                      ? Option.map(h => (x, Context.Term(h)), go([path, ...stack], x)) : None,
                  Named.free_names(n),
                ),
              );
            fst(Pipeline.link(st, ctx, ah)).output;
          | _ => ah /* a failure or a conflict: not linked */
          };
        Hashtbl.replace(done_, path, out);
        Some(out);
      | _ => None
      }
    };
  path =>
    switch (go([], path)) {
    | r => r
    | exception (Cycle(_)) => Some(Pipeline.fail(st, Store.L_linked, "cyclic"))
    };
};

/* ---- whole stacks ----------------------------------------------------- */

/* The image of a text namespace or causal at `level`. */
let rec at = (st: Store.t, level: level, h: Hash.t): Hash.t =>
  switch (level) {
  | Store.L_text => h
  | Store.L_cst => obj_map(st, cst, h)
  | Store.L_stree => obj_map(st, stree, at(st, Store.L_cst, h))
  | Store.L_named => obj_map(st, named, at(st, Store.L_stree, h))
  | Store.L_resolved => resolve_pkg(st, at(st, Store.L_named, h))
  | Store.L_absolute => absolutize(st, ~prefix="", ~dir=[], at(st, Store.L_resolved, h))
  | Store.L_linked => link_pkg(st, at(st, Store.L_resolved, h))
  | Store.L_value => obj_map(st, value, at(st, Store.L_linked, h))
  | _ => h
  };

/* The levels a namespace or causal can be read at: the main line in order
   (each built from the one before), then absolute, a branch off resolved
   that nothing is built from. Not a linear pass: see `derived_from`. */
let levels = [
  Store.L_text,
  Store.L_cst,
  Store.L_stree,
  Store.L_named,
  Store.L_resolved,
  Store.L_linked,
  Store.L_value,
  Store.L_absolute,
];

/* the level each level is translated from */
let derived_from =
  fun
  | Store.L_cst => Some(Store.L_text)
  | Store.L_stree => Some(Store.L_cst)
  | Store.L_named => Some(Store.L_stree)
  | Store.L_resolved => Some(Store.L_named)
  | Store.L_linked => Some(Store.L_resolved)
  | Store.L_value => Some(Store.L_linked)
  | Store.L_absolute => Some(Store.L_resolved)
  | Store.L_erased => Some(Store.L_named)
  | _ => None;

/* a level off the main line: a view, not a step */
let is_branch = l => l == Store.L_absolute;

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
