/* Linked e-summary — an e-summary whose free-variable map has had its keys
 * rewritten by a context.
 *
 *   linked = (structure, links : varmap(key))     key = Ref(h) | Free(x)
 *
 * The structure is untouched by linking: it is the same object as the
 * e-summary's. Only the map changes. A name the context fills becomes
 * `Ref(h)`, a linked e-summary's hash; a name it leaves free stays `Free(x)`,
 * possibly renamed. Two names that link to one target merge into one entry
 * whose position tree is the union of theirs, so filled names leave no trace
 * — `twice double 3` and `twice d 3` with `d ↦ double` link to one object.
 *
 * This is p22's link, written positionally: p22 kept `Slot(i)` in the open
 * term and a target vector indexed by slot; here the open term has no slots,
 * and the link says where each target goes. */

type key =
  | Ref(Hash.t)
  | Free(string);

type t = {
  structure: Structure.t,
  links: Varmap.t(key),
};

let put_key = (p: Hash.token => unit, k: key): unit =>
  switch (k) {
  | Ref(h) =>
    p(Tag(0));
    p(Hashed(h));
  | Free(x) =>
    p(Tag(1));
    p(Text(x));
  };

let put = (p: Hash.token => unit, l: t): unit => {
  Structure.put(p, l.structure);
  Varmap.put(p, put_key(p), l.links);
};

let refs = (l: t): list(Hash.t) =>
  List.filter_map(
    ((k, _)) =>
      switch (k) {
      | Ref(h) => Some(h)
      | Free(_) => None
      },
    l.links,
  );

/* Residual free names, written in this term, not through refs. */
let local_free = (l: t): list(string) =>
  List.filter_map(
    ((k, _)) =>
      switch (k) {
      | Free(x) => Some(x)
      | Ref(_) => None
      },
    l.links,
  );

let show_key =
  fun
  | Ref(h) => "@" ++ String.sub(h, 0, 6)
  | Free(x) => "?" ++ x;

/* ---- execution form ------------------------------------------------------ */

exception Malformed(string);

type source =
  | Binder(int) /* de Bruijn level of the λ whose position tree reached here */
  | Link(key);

/* Fill the structure: every anonymous variable is reached by exactly one
   position tree, either a binder's or a link's. */
let to_term = (l: t): Term.t => {
  let rec go = (s: Structure.t, m: Varmap.t(source), depth: int): Term.t =>
    switch (s) {
    | Structure.SVar =>
      switch (m) {
      | [(Binder(lv), Postree.Here)] => Term.Bound(depth - 1 - lv)
      | [(Link(Ref(h)), Postree.Here)] => Term.Ref(h)
      | [(Link(Free(x)), Postree.Here)] => Term.Free(x)
      | _ => raise(Malformed("a variable reached by " ++ string_of_int(List.length(m)) ++ " entries"))
      }
    | Structure.SNat(k) => Term.Nat(k)
    | Structure.SPrim(o) => Term.Prim(o)
    | Structure.SLam(pt, b) =>
      let m =
        switch (pt) {
        | Some(q) => Varmap.add(Binder(depth), q, m)
        | None => m
        };
      Term.Lam(go(b, m, depth + 1));
    | Structure.SApp(f, a) =>
      Term.App(go(f, Varmap.split(m, 0), depth), go(a, Varmap.split(m, 1), depth))
    | Structure.SIf(c, a, b) =>
      Term.If(
        go(c, Varmap.split(m, 0), depth),
        go(a, Varmap.split(m, 1), depth),
        go(b, Varmap.split(m, 2), depth),
      )
    };
  go(l.structure, Varmap.map_keys(k => Link(k), l.links), 0);
};

let show = (l: t): string => Term.show(to_term(l));

let show_summary = (l: t): string =>
  Structure.show(l.structure) ++ "  " ++ Varmap.show(show_key, l.links);
