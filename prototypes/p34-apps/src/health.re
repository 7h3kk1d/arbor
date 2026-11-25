/* p31: is a term complete, and is everything it uses?
 *
 * Totality means every term that parses and links has a type and a value,
 * so "it ran" no longer means "it is done". A term's *own* gaps are what its
 * typed form still holds:
 *
 *   marks     type errors (`Mark`)
 *   holes     an empty hole `?`, a merge conflict, a wiring clash, a name
 *             bound to a term that failed
 *   unknowns  types the checker could not know: its type mentions `?`, or a
 *             parameter (or let rec, or type argument) stayed `?` after
 *             inference
 *
 * A term *relies* on gaps when a term it uses — directly or through others
 * (refs, including the modules its types name) — has gaps of its own. `via`
 * lists those terms, the sources, not the chain to them. Complete = no own
 * gaps and nothing relied on.
 *
 * Content-addressed, so cached per typed hash. */

type own = {
  marks: list(string),
  holes: list(string),
  unknowns: list(string),
};

type t = {
  own,
  via: list(Hash.t) /* wired hashes of the terms with own gaps that this one uses */
};

let has_gaps = (o: own) => o.marks != [] || o.holes != [] || o.unknowns != [];
let complete = (h: t) => !has_gaps(h.own) && h.via == [];

let mentions_unknown = (ty: Ty.t) =>
  Ty.fold((acc, t) => acc || t == Ty.Unknown, false, Ty.strip_inferred(ty));

let own_of = (m: Linked.t, ty: Ty.t): own => {
  let left =
    Linked.fold(
      (n, t) =>
        switch (t) {
        | Linked.Lam(None, _) => n + 1
        /* an inserted type argument nothing constrains is not a gap: the
           result cannot depend on it (parametricity) */
        | Linked.Lam(Some(Ty.Inferred(a)), _)
        | Linked.LetRec(Ty.Inferred(a), _, _) when mentions_unknown(a) => n + 1
        | Linked.LetRec(Ty.Unknown, _, _) => n + 1
        | _ => n
        },
      0,
      m,
    );
  /* a binder already marked "cannot infer" is not counted again */
  let unfillable =
    List.length(List.filter(k => switch (k) { | Linked.MUnfillable(_) => true | _ => false }, Linked.marks(m)));
  let left = max(0, left - unfillable);
  {
    marks: List.map(Linked.show_mark, Linked.marks(m)),
    holes:
      List.map(
        fun
        | Linked.HEmpty => "an empty hole (?)"
        | h => Linked.show_hole(h),
        Linked.holes(m),
      ),
    unknowns:
      (mentions_unknown(ty) ? ["its type is not fully known: " ++ Ty.show(ty)] : [])
      @ (
        left == 0
          ? []
          : [
            string_of_int(left)
            ++ (left == 1 ? " binder has" : " binders have")
            ++ " no known type: annotate it (a record or variant is not inferred from field access or case)",
          ]
      ),
  };
};

let typed = (st, h): option((Linked.t, Ty.t)) =>
  switch (Store.get(st, Pipeline.typecheck(st, h).output)) {
  | Some(Store.Typed(m, ty)) => Some((m, ty))
  | _ => None
  };

let cache: Hashtbl.t(Hash.t, t) = Hashtbl.create(64);

/* the health of the wired term `h` */
let rec of_wired = (st: Store.t, h: Hash.t): t =>
  switch (Hashtbl.find_opt(cache, h)) {
  | Some(r) => r
  | None =>
    let r =
      switch (typed(st, h)) {
      | None => {own: {marks: [], holes: [], unknowns: ["not typed"]}, via: []}
      | Some((m, ty)) =>
        let via =
          List.fold_left(
            (acc, d) =>
              if (d == h) {
                acc;
              } else {
                let dh = of_wired(st, d);
                let acc = has_gaps(dh.own) && !List.mem(d, acc) ? acc @ [d] : acc;
                List.fold_left((acc, x) => List.mem(x, acc) || x == h ? acc : acc @ [x], acc, dh.via);
              },
            [],
            Linked.refs(m),
          );
        {own: own_of(m, ty), via};
      };
    Hashtbl.replace(cache, h, r);
    r;
  };
