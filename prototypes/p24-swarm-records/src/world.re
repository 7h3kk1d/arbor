/* World — actors' logs over one store, and views that read them.
 *
 * Nothing here is overwritten. Each actor appends records to its own log,
 * and a log has exactly one writer, so the only mutable pointer per actor is
 * its log's end and it never contends. Every other fact is computed:
 *
 *   heads(key)   the records for `key` in a record set that no record in that
 *                set supersedes. One head is a value, none is unbound, several
 *                is divergent.
 *   view         a namespace plus the logs it reads. Which records count for a
 *                key depends on the key:
 *                  binding (namespace, path)   the view's logs
 *                  place, point (definition)      the view's logs and the owner's
 *                  publish (definition)           the owner's log only
 *
 * A view is a function of a record *set*: delivery order is irrelevant, and
 * merging two actors' work is set union. A `horizon` limits how much of each
 * log is visible, which is how a reader that has not yet seen another actor's
 * latest records is modelled. */

open Record;

type meta = {
  author: actor,
  time: int,
  rationale: option(string),
};

type log = {
  mutable entries: list(Hash.t), /* newest first */
  mutable length: int,
  members: Hashtbl.t(Hash.t, unit),
};

type t = {
  st: Store.t,
  logs: Hashtbl.t(actor, log),
  meta: Hashtbl.t(Hash.t, list(meta)),
  mutable clock: int,
};

let create = (): t => {
  st: Store.create(),
  logs: Hashtbl.create(8),
  meta: Hashtbl.create(64),
  clock: 0,
};

let log_of = (w, a) =>
  switch (Hashtbl.find_opt(w.logs, a)) {
  | Some(l) => l
  | None =>
    let l = {entries: [], length: 0, members: Hashtbl.create(16)};
    Hashtbl.replace(w.logs, a, l);
    l;
  };

let actors = w =>
  Hashtbl.fold((a, _, acc) => [a, ...acc], w.logs, []) |> List.sort(compare);

let record = (w, h): option(Record.t) =>
  switch (Store.get(w.st, h)) {
  | Some(Store.Record(r)) => Some(r)
  | _ => None
  };

let get_record = (w, h) =>
  switch (record(w, h)) {
  | Some(r) => r
  | None => failwith("not a record: " ++ Hash.short(h))
  };

let authors = (w, h) =>
  switch (Hashtbl.find_opt(w.meta, h)) {
  | Some(ms) => List.sort_uniq(compare, List.map(m => m.author, ms))
  | None => []
  };

exception Bad_record(string);

/* The one write. A record may only supersede records for the same key: a
   supersedes list is the record's claim about which earlier decisions it
   replaces, and replacing a different key's decision has no meaning. */
let append =
    (w: t, ~actor: actor, ~supersedes: list(Hash.t), ~rationale=?, d: decl)
    : Hash.t => {
  let k = key_of(d);
  List.iter(
    s =>
      switch (record(w, s)) {
      | Some(r) when key_of(r.decl) == k => ()
      | Some(_) =>
        raise(Bad_record("supersedes a record for another key: " ++ Hash.short(s)))
      | None => raise(Bad_record("supersedes a non-record: " ++ Hash.short(s)))
      },
    supersedes,
  );
  let h = Store.put(w.st, Store.Record(Record.make(d, supersedes)));
  let l = log_of(w, actor);
  if (!Hashtbl.mem(l.members, h)) {
    Hashtbl.replace(l.members, h, ());
    l.entries = [h, ...l.entries];
    l.length = l.length + 1;
  };
  w.clock = w.clock + 1;
  let m = {author: actor, time: w.clock, rationale};
  Hashtbl.replace(
    w.meta,
    h,
    [m, ...Option.value(~default=[], Hashtbl.find_opt(w.meta, h))],
  );
  h;
};

/* ---- record sets and heads ------------------------------------------- */

/* How much of each log a reader has seen. Absent actor: all of it. */
type horizon = list((actor, int));

let rec drop = (n, xs) =>
  switch (xs) {
  | [_, ...rest] when n > 0 => drop(n - 1, rest)
  | _ => xs
  };

/* An index over a record set: the records per key, and which logs each
   record is in (within the horizon). */
type index = {
  by_key: Hashtbl.t(key, list(Hash.t)),
  in_logs: Hashtbl.t(Hash.t, list(actor)),
  recs: Hashtbl.t(Hash.t, Record.t),
};

let index = (~horizon: horizon=[], w: t): index => {
  let idx = {
    by_key: Hashtbl.create(64),
    in_logs: Hashtbl.create(64),
    recs: Hashtbl.create(64),
  };
  Hashtbl.iter(
    (a, l) => {
      let visible =
        switch (List.assoc_opt(a, horizon)) {
        | Some(n) => drop(l.length - min(n, l.length), l.entries)
        | None => l.entries
        };
      List.iter(
        h => {
          let r = get_record(w, h);
          switch (Hashtbl.find_opt(idx.in_logs, h)) {
          | Some(xs) => Hashtbl.replace(idx.in_logs, h, [a, ...xs])
          | None =>
            Hashtbl.replace(idx.in_logs, h, [a]);
            Hashtbl.replace(idx.recs, h, r);
            let k = key_of(r.decl);
            Hashtbl.replace(
              idx.by_key,
              k,
              [h, ...Option.value(~default=[], Hashtbl.find_opt(idx.by_key, k))],
            );
          };
        },
        visible,
      );
    },
    w.logs,
  );
  idx;
};

/* Heads of `key` among the records that some actor in `from` has in its log.
   Sorted by hash, so the result is a function of the record set. */
let heads = (idx: index, ~from: list(actor), k: key): list(Hash.t) => {
  let r =
    Option.value(~default=[], Hashtbl.find_opt(idx.by_key, k))
    |> List.filter(h =>
         List.exists(
           a => List.mem(a, from),
           Option.value(~default=[], Hashtbl.find_opt(idx.in_logs, h)),
         )
       );
  let superseded =
    List.concat_map(h => (Hashtbl.find(idx.recs, h): Record.t).supersedes, r);
  List.filter(h => !List.mem(h, superseded), r) |> List.sort(Hash.compare);
};

/* ---- views ------------------------------------------------------------ */

type view = {
  namespace,
  logs: list(actor),
};

let readers = (v: view, k: key): list(actor) =>
  switch (k) {
  | K_binding(_) => v.logs
  | K_home(c)
  | K_point(c) => [c.owner, ...v.logs]
  | K_publish(c) => [c.owner]
  };

let heads_in = (idx, v, k) => heads(idx, ~from=readers(v, k), k);

/* Write `d` superseding whatever the actor currently sees as the heads of its
   key. Concurrency is modelled by what the actor has seen: two actors that
   both saw the same heads and decided differently produce two heads. */
let write = (w, ~actor, ~sees: index, ~view: view, ~rationale=?, d: decl) =>
  append(w, ~actor, ~supersedes=heads_in(sees, view, key_of(d)), ~rationale?, d);

let decl_of = (idx, h) => (Hashtbl.find(idx.recs, h): Record.t).decl;

/* the namespace a definition is homed in, as seen through a view */
let namespace_of = (idx, v, c): option(namespace) =>
  switch (heads_in(idx, v, K_home(c))) {
  | [h] =>
    switch (decl_of(idx, h)) {
    | Home(_, k) => Some(k)
    | _ => None
    }
  | _ => None
  };

/* the definitions homed in the view's namespace, sorted */
let definitions = (idx: index, v: view): list(definition) => {
  let cs =
    Hashtbl.fold(
      (k, _, acc) =>
        switch (k) {
        | K_home(c) => [c, ...acc]
        | _ => acc
        },
      idx.by_key,
      [],
    );
  List.filter(c => namespace_of(idx, v, c) == Some(v.namespace), cs)
  |> List.sort_uniq(compare);
};

/* ---- resolution ------------------------------------------------------- */

/* A requirement: a free name reached along `path`, free in a term whose
   scope is `scope` (the namespace it was linked in). */
type how =
  | By_name /* looked up by its last segment */
  | Exact /* a binding for exactly this path */
  | Wired(string) /* a wire to this namespace's own name */
  | Collided; /* same name, several scopes: left open under its path */

type requirement = {
  path,
  scope: string,
  how,
  filled: option(Context.target),
};

type chain = {
  definition,
  namespace,
  text: option(Hash.t),
  named: option(Pipeline.step),
  erased: option(Pipeline.step),
  link: option((Pipeline.step, option(Pipeline.link_info))),
  value: option(Pipeline.step),
  requirements: list(requirement),
  collisions: list((string, list(requirement))),
  divergent: list((path, list(Hash.t))),
  problems: list(string),
};

let linked_of = (ch: chain): option(Hash.t) =>
  switch (ch.link) {
  | Some((s, _)) when !s.failed => Some(s.output)
  | _ => None
  };

/* A forced head, for speculation: read `key` as if its only head were this
   record. */
type force = list((key, Hash.t));

type session = {
  w: t,
  idx: index,
  force,
  cache: Hashtbl.t((definition, list(actor)), chain),
};

let session = (~force=[], w, idx) => {w, idx, force, cache: Hashtbl.create(16)};

let binding_heads = (s, v: view, path) => {
  let k = K_binding(v.namespace, path);
  switch (List.assoc_opt(k, s.force)) {
  | Some(h) => [h]
  | None => heads_in(s.idx, v, k)
  };
};

/* What an entry resolves to, with the scope of the term if it is one. */
type resolution =
  | R_term(Hash.t, string)
  | R_var(string)
  | R_unbound
  | R_problem(string);

let same_resolution = (a, b) =>
  switch (a, b) {
  | (R_term(h, _), R_term(h', _)) => Hash.equal(h, h')
  | (R_var(x), R_var(y)) => String.equal(x, y)
  | (R_unbound, R_unbound) => true
  | _ => false
  };

let rec run_definition = (s: session, ~stack: list(definition), v: view, c: definition): chain => {
  let ck = (c, List.sort_uniq(compare, v.logs));
  switch (Hashtbl.find_opt(s.cache, ck)) {
  | Some(ch) => ch
  | None =>
    let ch = compute(s, ~stack, v, c);
    Hashtbl.replace(s.cache, ck, ch);
    ch;
  };
}
and compute = (s, ~stack, v, c) => {
  let st = s.w.st;
  let blank = {
    definition: c,
    namespace: v.namespace,
    text: None,
    named: None,
    erased: None,
    link: None,
    value: None,
    requirements: [],
    collisions: [],
    divergent: [],
    problems: [],
  };
  let texts =
    heads_in(s.idx, v, K_point(c))
    |> List.filter_map(h =>
         switch (decl_of(s.idx, h)) {
         | Point(_, th) => Some(th)
         | _ => None
         }
       )
    |> List.sort_uniq(Hash.compare);
  switch (texts) {
  | [] => {...blank, problems: ["no text"]}
  | [_, _, ..._] => {
      ...blank,
      problems: [string_of_int(List.length(texts)) ++ " texts: divergent point"],
    }
  | [th] =>
    let cst = Pipeline.parse(st, th);
    if (cst.failed) {
      {...blank, text: Some(th)};
    } else {
      let stree = Pipeline.strip(st, cst.output);
      let named = Pipeline.desugar(st, stree.output);
      let erased = Pipeline.erase(st, stree.output);
      let base = {
        ...blank,
        text: Some(th),
        named: Some(named),
        erased: Some(erased),
      };
      link_definition(s, ~stack=[c, ...stack], v, base, named.output);
    };
  };
}
/* Resolve one entry, from the binding record `rh`. */
and resolve_entry = (s, ~stack, v, rh, e: entry): resolution =>
  switch (e) {
  | Pinned(h) => R_term(h, "pin " ++ Hash.short(rh))
  | Rename(y) => R_var(y)
  | Live(c') =>
    if (List.mem(c', stack)) {
      R_problem("cyclic: " ++ show_definition(c') ++ " needs itself");
    } else {
      let v' = {
        namespace: Option.value(~default="?", namespace_of(s.idx, v, c')),
        logs: List.sort_uniq(compare, [c'.owner, ...v.logs]),
      };
      let ch = run_definition(s, ~stack, v', c');
      switch (linked_of(ch)) {
      | Some(h) => R_term(h, v'.namespace)
      | None => R_problem(show_definition(c') ++ " has no linked term")
      };
    }
  | Published(c') =>
    let pv = {namespace: "", logs: [c'.owner]};
    let scope = Option.value(~default="?", namespace_of(s.idx, pv, c'));
    switch (
      heads_in(s.idx, pv, K_publish(c'))
      |> List.filter_map(h =>
           switch (decl_of(s.idx, h)) {
           | Publish(_, lh, _) => Some(lh)
           | _ => None
           }
         )
      |> List.sort_uniq(Hash.compare)
    ) {
    | [] => R_problem(show_definition(c') ++ " has published nothing")
    | [lh] => R_term(lh, scope)
    | _ => R_problem(show_definition(c') ++ " has divergent publishes")
    };
  }
and link_definition = (s, ~stack, v, base: chain, nh: Hash.t): chain => {
  let st = s.w.st;
  /* A binding key's resolution: unbound, one resolution, a wire, or
     divergent heads that resolve differently. */
  let binding = path => {
    let hs = binding_heads(s, v, path);
    let res =
      List.map(
        h =>
          switch (decl_of(s.idx, h)) {
          | Bind(_, _, e) => `Res(resolve_entry(s, ~stack, v, h, e))
          | Wire(_, _, n) => `Wire(n)
          | _ => `Res(R_unbound)
          },
        hs,
      );
    switch (res) {
    | [] => `None
    | [`Wire(n)] => `Wire(n)
    | [`Res(r)] => `One(r)
    | [`Res(r), ...rest]
        when
          List.for_all(
            fun
            | `Res(r') => same_resolution(r, r')
            | `Wire(_) => false,
            rest,
          ) =>
      `One(r)
    | [`Wire(n), ...rest]
        when
          List.for_all(
            fun
            | `Wire(n') => String.equal(n, n')
            | `Res(_) => false,
            rest,
          ) =>
      `Wire(n)
    | _ => `Divergent(hs)
    };
  };
  /* Expand every requirement reachable from the definition's own free names.
     `collided` names are left open instead of looked up. */
  let expand = (~collided: list(string)) => {
    let reqs = ref([]);
    let ctx = ref([]);
    let problems = ref([]);
    let divergent = ref([]);
    let rec go = (~above: list(Hash.t), path, scope) => {
      let x = last(path);
      let own = List.length(path) == 1;
      let (how, b) =
        if (own) {
          List.mem(x, collided) ? (Collided, `None) : (By_name, binding(path));
        } else {
          switch (binding(path)) {
          | `None when List.mem(x, collided) => (Collided, `None)
          | `None => (By_name, binding([x]))
          | `Wire(n) => (Wired(n), binding([n]))
          | other => (Exact, other)
          };
        };
      let ps = path_to_string(path);
      let filled =
        switch (how, b) {
        | (Collided, _) when !own => Some(Context.Var(ps))
        | (_, `One(R_term(h, sc))) =>
          if (List.mem(h, above)) {
            problems := ["cyclic: " ++ ps ++ " needs " ++ Hash.short(h) ++ " again"] @ problems^;
            None;
          } else {
            List.iter(
              y => go(~above=[h, ...above], path @ [y], sc),
              Store.free_closure(st, h),
            );
            Some(Context.Term(h));
          }
        | (_, `One(R_var(y))) => Some(Context.Var(y))
        | (_, `One(R_problem(m))) =>
          problems := [ps ++ ": " ++ m] @ problems^;
          None;
        | (_, `Divergent(hs)) =>
          divergent := [(path, hs)] @ divergent^;
          None;
        | (_, `Wire(n)) =>
          problems := [ps ++ ": wire to " ++ n ++ " leads to another wire"] @ problems^;
          None;
        | (_, `One(R_unbound))
        | (_, `None) => None
        };
      switch (filled) {
      | Some(t) => ctx := [(ps, t), ...ctx^]
      | None => ()
      };
      reqs := [{path, scope, how, filled}, ...reqs^];
    };
    List.iter(x => go(~above=[], [x], v.namespace), Pipeline.free_names_of_named(st, nh));
    (List.rev(reqs^), ctx^, List.rev(problems^), List.rev(divergent^));
  };
  let (reqs1, _, _, _) = expand(~collided=[]);
  /* Collisions: requirements looked up by name, grouped by name, with more
     than one scope. */
  let by_name = List.filter(r => r.how == By_name, reqs1);
  let names = List.sort_uniq(compare, List.map(r => last(r.path), by_name));
  let collisions =
    List.filter_map(
      x => {
        let group = List.filter(r => String.equal(last(r.path), x), by_name);
        let scopes = List.sort_uniq(compare, List.map(r => r.scope, group));
        List.length(scopes) > 1 ? Some((x, group)) : None;
      },
      names,
    );
  let (reqs, ctx, problems, divergent) =
    switch (collisions) {
    | [] => expand(~collided=[])
    | _ => expand(~collided=List.map(fst, collisions))
    };
  let base = {...base, requirements: reqs, collisions, divergent, problems};
  switch (divergent) {
  | [] =>
    let (ls, li) = Pipeline.link(st, Context.of_list(ctx), nh);
    let value = ls.failed ? None : Some(Pipeline.eval(st, ls.output));
    {...base, link: Some((ls, Some(li))), value};
  | _ =>
    let reason =
      "divergent: "
      ++ String.concat(
           ", ",
           List.map(
             ((p, hs)) =>
               path_to_string(p) ++ " has " ++ string_of_int(List.length(hs))
               ++ " heads in " ++ v.namespace,
             divergent,
           ),
         );
    {...base, link: Some((Pipeline.refuse(st, nh, reason), None))};
  };
};

let run = (~force=[], w, idx, v: view, c) =>
  run_definition(session(~force, w, idx), ~stack=[], v, c);

/* Link the definition once per head of a divergent binding. Memoised like any
   link, so it costs one link per head, shared with anyone who asks. */
let speculate = (w, idx, v: view, c, path): list((Hash.t, chain)) => {
  let k = K_binding(v.namespace, path);
  List.map(h => (h, run(~force=[(k, h)], w, idx, v, c)), heads_in(idx, v, k));
};

/* ---- conveniences for actors ----------------------------------------- */

let mint = (owner, name) => {owner, name};

/* Ingest text (always: there is no commit gate) and point the definition at it. */
let point = (w, ~actor, ~sees, ~view, c, src) => {
  let th = Pipeline.text(w.st, src);
  write(w, ~actor, ~sees, ~view, Point(c, th));
};

/* Publish what the definition links to now, as the owner sees it through `view`.
   Returns None if it does not link. */
let publish = (w, ~sees, ~view, c) => {
  let ch = run(w, sees, view, c);
  switch (linked_of(ch), ch.text) {
  | (Some(lh), Some(th)) =>
    Some(write(w, ~actor=c.owner, ~sees, ~view, Publish(c, lh, th)))
  | _ => None
  };
};

let show_value = (w, ch: chain) =>
  switch (ch.value) {
  | Some(s) =>
    switch (Store.get(w.st, s.output)) {
    | Some(o) => Store.show_obj(o)
    | None => "?"
    }
  | None =>
    switch (ch.link) {
    | Some((s, _)) =>
      switch (Store.get(w.st, s.output)) {
      | Some(o) => Store.show_obj(o)
      | None => "?"
      }
    | None => String.concat("; ", ch.problems)
    }
  };

/* Every definition in a view, linked. */
let run_view = (w, idx, v) => {
  let s = session(w, idx);
  List.map(c => run_definition(s, ~stack=[], v, c), definitions(idx, v));
};
