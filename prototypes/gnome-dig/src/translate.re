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
 * Scope (p30, below "scope"): a name is looked up from the term's own
 * directory upward to its package root and rewritten to an absolute path
 * (the resolved level); the absolute level roots those paths at the app;
 * linking runs per package. Text, cst, syntax tree and named still translate
 * every subtree on its own; from resolved up, a directory of your own code
 * means what its position gives it, while a grafted package is one object
 * wherever it is grafted.
 *
 * p30: a graft is translated exactly like a child (its kind is kept), a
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

/* gnome-dig: the memo's name for a lifted arrow. Running (and testing, which
   runs) depends on the fuel as the term-level arrows do ("run/<fuel>"), so the
   lifted ones carry it too: once the memo outlived a run (the command line's
   cache.db), a namespace run under one budget was being reused under another */
let proc_name = (a: arrow) =>
  a.name == "run" || a.name == "test" ? a.name ++ "/" ++ string_of_int(Pipeline.fuel_limit^) : a.name;

let rec obj_map = (st: Store.t, a: arrow, h: Hash.t): Hash.t =>
  switch (Store.get(st, h)) {
  | Some(Store.Ns(_)) => ns_map(st, a, h)
  | Some(Store.Causal(_)) => causal_map(st, a, h)
  | _ => h /* a failure, a stray object or a stub: carried through */
  }

and ns_map = (st: Store.t, a: arrow, h: Hash.t): Hash.t =>
  Pipeline.run(st, ~proc="ns:" ++ proc_name(a), ~input=h, () =>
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
      Store.put(st, Store.Ns(a.out, Namespace.make(~wires=ns.wires, ns.sort, entries)));
    | _ => Pipeline.fail(st, a.out, "ns:" ++ a.name ++ ": not a namespace")
    }
  ).
    output

and causal_map = (st: Store.t, a: arrow, h: Hash.t): Hash.t =>
  Pipeline.run(st, ~proc="causal:" ++ proc_name(a), ~input=h, () =>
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


let cst = {name: "parse", out: Store.L_cst, terms: pointwise(step(Pipeline.parse))};
let stree = {name: "strip", out: Store.L_stree, terms: pointwise(step(Pipeline.strip))};
let named = {
  name: "desugar",
  out: Store.L_named,
  terms: pointwise(step(Pipeline.desugar)),
};
let typed = {name: "type", out: Store.L_typed, terms: pointwise(step(Pipeline.typecheck))};
let code = {name: "compile", out: Store.L_code, terms: pointwise(step(Pipeline.compile))};
let value = {name: "run", out: Store.L_value, terms: pointwise(step(Pipeline.exec))};

/* p32: the test level keeps only the tests (terms whose type is Test or
   [Test]), each mapped to its result; directories stay, so the test tree
   has the shape of the code tree. A term that failed before typing is not
   a test here: whether it was meant as one is not known (the status of
   every term still reports it). */
let is_test = (st, th) =>
  switch (Store.get(st, th)) {
  | Some(Store.Typed(_, ty)) => Pipeline.is_test_type(ty)
  | _ => false
  };
let test = {
  name: "test",
  out: Store.L_test,
  terms: (st, ns, _kids) =>
    List.filter_map(
      ((n, h)) => is_test(st, h) ? Some((n, Pipeline.test(st, h).output)) : None,
      Namespace.terms(ns),
    ),
};

/* The namespace a child slot stands for: a tree is itself; a causal is its
   head, or nothing yet. */
let view = (st: Store.t, h: Hash.t): option(Namespace.t) =>
  switch (Store.get(st, h)) {
  | Some(Store.Ns(_, ns)) => Some(ns)
  | Some(Store.Causal(_, Causal.Commit({value, _}))) => Store.get_ns(st, value)
  | _ => None
  };

/* ---- scope (p30): a subtree means what it contains ------------------------

   Resolution (named -> resolved). A free name `x` in a term at directory D
   is looked up *down* from D only: a term D/x, or a path D/a/b/x. If it
   names a term it is rewritten "./x" (relative to D, so the same wherever
   D is); otherwise it stays as written and is one of D's *open names*. A
   path crossing an unfetched slot makes the term unavailable. Nothing above
   D is ever read: a directory resolves the same wherever it is mounted,
   plain or grafted, and its history resolves commit by commit.

   Linking (resolved -> linked), per namespace on its own. A local name
   binds to the term at that path *as this namespace sees it*: one of its
   own terms, linked here; or, inside a child, the child's term instantiated
   by this namespace's wiring for that child (a wired open name gets its
   target, read here; an unwired one passes up as itself). What is left free
   are this namespace's open names. A child slot holds the child's own linked
   form, so a subtree's linked form is the same wherever it is mounted.

   Wired (linked -> wired), from a root: every term as the root sees it, its
   open names filled through each container's wiring on the way down. This
   is what evaluates. The root's own open names stay open and fail to
   evaluate, visibly: nothing is filled from outside. */

exception Cycle(list(string));

type found =
  | F_term(Hash.t)
  | F_slot
  | F_none
  | F_missing(Hash.t);

/* What a path names, looking down from a namespace. */
let lookup_in = (st: Store.t, ns: Namespace.t, segs: list(string)): found => {
  let rec go = (ns: Namespace.t, segs) =>
    switch (segs) {
    | [] => F_slot
    | [n] =>
      /* a term first: `json/parse` is the term when there is one */
      switch (Namespace.find_term(ns, n), Namespace.find_slot(ns, n)) {
      | (Some(Namespace.Term(t)), _) => F_term(t)
      | (_, Some(_)) => F_slot
      | _ => F_none
      }
    | [k, ...rest] =>
      switch (Namespace.find_slot(ns, k)) {
      | Some(Namespace.Child(c))
      | Some(Namespace.Graft(c)) =>
        switch (view(st, c)) {
        | Some(sub) => go(sub, rest)
        | None => Store.mem(st, c) ? F_none : F_missing(c)
        }
      | _ => F_none
      }
    };
  go(ns, segs);
};

let segs_of = x => String.split_on_char('/', x);
let is_local = x => String.length(x) > 2 && String.sub(x, 0, 2) == "./";
let local_segs = x => segs_of(String.sub(x, 2, String.length(x) - 2));

/* named -> resolved, for one term of namespace `ns` */
let rec resolve_term = (st: Store.t, ns: Namespace.t, nh: Hash.t): Hash.t =>
  switch (Store.get(st, nh)) {
  | Some(Store.Named(n)) =>
    let missing = ref(None);
    let names =
      List.map(
        x =>
          (
            x,
            switch (lookup_in(st, ns, segs_of(x))) {
            | F_term(_) => "./" ++ x
            | F_missing(h) =>
              if (missing^ == None) {
                missing := Some((x, h));
              };
              x;
            | F_slot
            | F_none => x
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
    Pipeline.lift(st, ~level=Store.L_resolved, resolve_term(st, ns), c)
  | _ => nh /* a failure, carried up */
  };

/* an ordinary arrow: each namespace resolves its own terms against itself */
let resolve = {
  name: "resolve",
  out: Store.L_resolved,
  terms: (st, ns, _kids) =>
    List.map(((n, h)) => (n, resolve_term(st, ns, h)), Namespace.terms(ns)),
};

/* the namespace object a slot stands for at its head (a causal's value) */
let head_ns = (st, h) =>
  switch (Store.get(st, h)) {
  | Some(Store.Ns(_)) => Some(h)
  | Some(Store.Causal(_, Causal.Commit({value, _}))) => Some(value)
  | _ => None
  };

let fail_link = (st, m) => Pipeline.fail(st, Store.L_linked, m);

/* ---- linking: each namespace on its own ---------------------------------- */

/* The linked term at a path down from the resolved namespace `nh`, as that
   namespace sees it. Raises Cycle (a term needing itself) and
   Pipeline.Link_error (a target that failed). */
let rec seen = (st, stack, nh: Hash.t, segs): option(Hash.t) =>
  switch (Store.get_ns(st, nh), segs) {
  | (Some(_), [n]) => Some(own(st, stack, nh, n))
  | (Some(ns), [k, ...rest]) =>
    switch (Namespace.find_slot(ns, k)) {
    | Some(Namespace.Child(c))
    | Some(Namespace.Graft(c)) =>
      switch (head_ns(st, c)) {
      | Some(ch) =>
        Option.map(t => wire_child(st, stack, nh, ns, k, t), seen(st, stack, ch, rest))
      | None => None
      }
    | _ => None
    }
  | _ => None
  }

/* one of this namespace's own terms, linked here */
and own = (st, stack, nh, n): Hash.t => {
  let key = nh ++ "/" ++ n;
  if (List.mem(key, stack)) {
    raise(Cycle(List.rev_map(k => List.nth(String.split_on_char('/', k), 1), [key, ...stack])));
  };
  let rh =
    switch (Option.bind(Store.get_ns(st, nh), ns => Namespace.find_term(ns, n))) {
    | Some(Namespace.Term(t)) => t
    | _ => raise(Pipeline.Link_error("no term " ++ n))
    };
  Pipeline.run(st, ~proc="link:own", ~input=nh, ~key=n, () =>
    if (Store.is_failure(st, rh)) {
      rh;
    } else {
      /* one resolved term (or side of a conflict), linked here */
      let link_one = rh =>
        switch (Store.get(st, rh)) {
        | Some(Store.Resolved(r)) =>
          let ctx =
            Context.of_list(
              List.filter_map(
                x =>
                  is_local(x)
                    ? Option.map(h => (x, Context.Term(h)), seen(st, [key, ...stack], nh, local_segs(x)))
                    : None,
                Named.free_names(r),
              ),
            );
          fst(Pipeline.link(st, ctx, rh)).output;
        | _ => rh
        };
      switch (Store.get(st, rh)) {
      /* p31: a term the merge left undecided is a typed hole holding every
         side, each linked; the rest of the tree links and runs around it */
      | Some(Store.Conflict(_, {adds, _})) =>
        let side =
          fun
          | None => None
          | Some(h) => {
              let lh = link_one(h);
              Some(
                switch (Store.get(st, lh)) {
                | Some(Store.Linked(_)) => Linked.Ref(lh)
                | Some(Store.Failure(_, m)) => Linked.Hole(Linked.HBroken("a side", m))
                | _ => Linked.Hole(Linked.HBroken("a side", "not resolved"))
                },
              );
            };
        Store.put(st, Store.Linked(Linked.Hole(Linked.HConflict(List.map(side, adds)))));
      | Some(Store.Resolved(_)) => link_one(rh)
      | _ => rh
      };
    }
  ).
    output;
}

and wire_child = (st, stack, nh, ns, k, t) =>
  switch (wiring(st, stack, nh, ns, k, ~only=Store.free_closure(st, t))) {
  | [] => t
  | ctx => Pipeline.instantiate(st, ctx, ~stack=[], t)
  }

/* this namespace's wiring for child `k`, for the names `only`, as a
   context: a target naming a term here binds to it as seen here; any other
   target is one of this namespace's open names (a rename on the way up). A
   wire whose target needs, through this wiring, the same wire is a cycle. */
and wiring = (st, stack, nh, ns, k, ~only): Context.t =>
  Context.of_list(
    List.filter_map(
      ((y, w)) =>
        if (!List.mem(y, only)) {
          None;
        } else {
          switch (w) {
          | Namespace.Clash(_) => Some((y, Context.Term(clash(st, y, w))))
          | Namespace.To(z) =>
            switch (lookup_in(st, ns, segs_of(z))) {
            | F_term(_) =>
              let key = nh ++ "/" ++ k ++ ":" ++ y;
              if (List.mem(key, stack)) {
                raise(Cycle([k ++ "/" ++ y, z]));
              };
              Option.map(h => (y, Context.Term(h)), seen(st, [key, ...stack], nh, segs_of(z)));
            | _ => y == z ? None : Some((y, Context.Var(z)))
            }
          };
        },
      Namespace.wires_of(ns, k),
    ),
  )

/* what a name wired to a clash gets (p31): a typed hole naming the choices */
and clash = (st, y, w) =>
  Store.put(st, Store.Linked(Linked.Hole(Linked.HClash(y, Namespace.show_wire(w)))));

/* a term of `nh`, linked, its failures caught */
let own_top = (st, nh, n) =>
  switch (own(st, [], nh, n)) {
  | h => h
  | exception (Cycle(p)) => fail_link(st, "cyclic: " ++ String.concat(" → ", p))
  | exception (Pipeline.Link_error(m)) => fail_link(st, m)
  };

/* resolved -> linked: every namespace on its own; a child slot holds the
   child's own linked form */
let rec link_obj = (st: Store.t, h: Hash.t): Hash.t =>
  switch (Store.get(st, h)) {
  | Some(Store.Ns(_, ns)) =>
    Pipeline.run(st, ~proc="ns:link", ~input=h, () => {
      let entries =
        List.map(
          ((n, e)) =>
            (
              n,
              switch (e) {
              | Namespace.Term(_) => Namespace.Term(own_top(st, h, n))
              | Namespace.Child(c) => Namespace.Child(link_obj(st, c))
              | Namespace.Graft(c) => Namespace.Graft(link_obj(st, c))
              },
            ),
          ns.entries,
        );
      Store.put(st, Store.Ns(Store.L_linked, Namespace.make(~wires=ns.wires, ns.sort, entries)));
    }).
      output
  | Some(Store.Causal(_, Causal.Init)) => Store.put(st, Store.Causal(Store.L_linked, Causal.Init))
  | Some(Store.Causal(_, Causal.Commit({value, msg, change, parents}))) =>
    Pipeline.run(st, ~proc="causal:link", ~input=h, () =>
      Store.put(
        st,
        Store.Causal(
          Store.L_linked,
          Causal.Commit({value: link_obj(st, value), msg, change, parents: List.map(link_obj(st), parents)}),
        ),
      )
    ).
      output
  | _ => h
  };

/* ---- wired: a tree as its root sees it ----------------------------------- */

let instantiate_top = (st, ctx, t) =>
  switch (ctx) {
  | [] => t
  | _ =>
    switch (Pipeline.instantiate(st, ctx, ~stack=[], t)) {
    | h => h
    | exception (Pipeline.Link_error(m)) => fail_link(st, m)
    }
  };

/* `h` is resolved; `ctx` fills its open names (from the containers above).
   Each term: its own linked form, filled by ctx. Each child: wired with
   this namespace's wiring for it on top of ctx (unwired names pass up). */
let rec wired_obj = (st: Store.t, ctx: Context.t, h: Hash.t): Hash.t => {
  let key = ctx == [] ? "" : Pipeline.context_hash(st, ctx);
  switch (Store.get(st, h)) {
  | Some(Store.Ns(_, ns)) =>
    Pipeline.run(st, ~proc="ns:wire", ~input=h, ~key, () => {
      let entries =
        List.map(
          ((n, e)) =>
            (
              n,
              switch (e) {
              | Namespace.Term(_) => Namespace.Term(instantiate_top(st, ctx, own_top(st, h, n)))
              | Namespace.Child(c) => Namespace.Child(wired_obj(st, child_ctx(st, ctx, h, ns, n), c))
              | Namespace.Graft(c) => Namespace.Graft(wired_obj(st, child_ctx(st, ctx, h, ns, n), c))
              },
            ),
          ns.entries,
        );
      Store.put(st, Store.Ns(Store.L_wired, Namespace.make(~wires=ns.wires, ns.sort, entries)));
    }).
      output
  | Some(Store.Causal(_, Causal.Init)) => Store.put(st, Store.Causal(Store.L_wired, Causal.Init))
  | Some(Store.Causal(_, Causal.Commit({value, msg, change, parents}))) =>
    Pipeline.run(st, ~proc="causal:wire", ~input=h, ~key, () =>
      Store.put(
        st,
        Store.Causal(
          Store.L_wired,
          Causal.Commit({
            value: wired_obj(st, ctx, value),
            msg,
            change,
            parents: List.map(wired_obj(st, ctx), parents),
          }),
        ),
      )
    ).
      output
  | _ => h
  };
}

/* what child `k`'s open names mean: this namespace's wiring, each target
   filled by ctx; unwired names pass through to ctx */
and child_ctx = (st, ctx, nh, ns, k): Context.t => {
  let wired =
    List.filter_map(
      ((y, w)) =>
        switch (w) {
        | Namespace.Clash(_) => Some((y, Context.Term(clash(st, y, w))))
        | Namespace.To(z) =>
        switch (lookup_in(st, ns, segs_of(z))) {
        | F_term(_) =>
          switch (seen(st, [], nh, segs_of(z))) {
          | Some(t) => Some((y, Context.Term(instantiate_top(st, ctx, t))))
          | None => None
          | exception (Cycle(_) | Pipeline.Link_error(_)) => None
          }
        | _ =>
          switch (Context.find(ctx, z)) {
          | Some(tgt) => Some((y, tgt))
          | None => y == z ? None : Some((y, Context.Var(z)))
          }
        }
        },
      Namespace.wires_of(ns, k),
    );
  Context.of_list(ctx @ wired);
};

/* ---- open names ------------------------------------------------------------

   A resolved namespace's open names: its terms' names that name nothing
   below it, and its children's, after its wiring (a name wired to a term
   here is closed; one wired to another name is open as that name). */
let rec open_names = (st: Store.t, h: Hash.t): list(string) =>
  switch (Option.bind(head_ns(st, h), Store.get_ns(st))) {
  | None => []
  | Some(ns) =>
    let own =
      List.concat_map(
        ((_, t)) =>
          switch (Store.get(st, t)) {
          | Some(Store.Resolved(r)) => List.filter(x => !is_local(x), Named.free_names(r))
          | _ => []
          },
        Namespace.terms(ns),
      );
    let kids =
      List.concat_map(
        ((k, c)) =>
          List.filter_map(
            y =>
              switch (List.assoc_opt(y, Namespace.wires_of(ns, k))) {
              | Some(Namespace.Clash(_)) => None /* conflicted, not open */
              | w =>
                let z =
                  switch (w) {
                  | Some(Namespace.To(z)) => z
                  | _ => y
                  };
                switch (lookup_in(st, ns, segs_of(z))) {
                | F_term(_) => None
                | _ => Some(z)
                };
              },
            open_names(st, c),
          ),
        Namespace.children(ns),
      );
    List.sort_uniq(String.compare, own @ kids);
  };

/* ---- whole stacks ----------------------------------------------------- */

/* The image of a text namespace or causal at `level`. */
let rec at = (st: Store.t, level: level, h: Hash.t): Hash.t =>
  switch (level) {
  | Store.L_text => h
  | Store.L_cst => obj_map(st, cst, h)
  | Store.L_stree => obj_map(st, stree, at(st, Store.L_cst, h))
  | Store.L_named => obj_map(st, named, at(st, Store.L_stree, h))
  | Store.L_resolved => obj_map(st, resolve, at(st, Store.L_named, h))
  | Store.L_linked => link_obj(st, at(st, Store.L_resolved, h))
  | Store.L_wired => wired_obj(st, [], at(st, Store.L_resolved, h))
  | Store.L_typed => obj_map(st, typed, at(st, Store.L_wired, h))
  | Store.L_code => obj_map(st, code, at(st, Store.L_typed, h))
  | Store.L_value => obj_map(st, value, at(st, Store.L_code, h))
  | Store.L_test => obj_map(st, test, at(st, Store.L_typed, h))
  | _ => h
  };

/* The levels a namespace or causal can be read at, in pipeline order. */
let levels = [
  Store.L_text,
  Store.L_cst,
  Store.L_stree,
  Store.L_named,
  Store.L_resolved,
  Store.L_linked,
  Store.L_wired,
  Store.L_typed,
  Store.L_code,
  Store.L_value,
  Store.L_test,
];

/* the level each level is translated from */
let derived_from =
  fun
  | Store.L_cst => Some(Store.L_text)
  | Store.L_stree => Some(Store.L_cst)
  | Store.L_named => Some(Store.L_stree)
  | Store.L_resolved => Some(Store.L_named)
  | Store.L_linked => Some(Store.L_resolved)
  | Store.L_wired => Some(Store.L_linked)
  | Store.L_typed => Some(Store.L_wired)
  | Store.L_code => Some(Store.L_typed)
  | Store.L_value => Some(Store.L_code)
  | Store.L_test => Some(Store.L_value) /* computed from typed: it needs the marks too */
  | _ => None;

/* no level is off the main line any more (p29's absolute was) */
let is_branch = (_: level) => false;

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
      switch (Namespace.find_slot(ns, k)) {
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
  /* by (name, kind): a term and a directory under one name are apart */
  let keys = List.sort_uniq(compare, List.map(Namespace.key, ea @ eb));
  let get = (k, es) => List.find_map(x => Namespace.key(x) == k ? Some(snd(x)) : None, es);
  List.concat_map(
    ((n, _) as k) => {
      let p = prefix ++ n;
      switch (get(k, ea), get(k, eb)) {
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
    keys,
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
      switch (Namespace.find_term(ns, name)) {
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
