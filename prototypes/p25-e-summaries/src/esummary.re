/* E-summaries (Maziarz et al., §4) — the open-term representation.
 *
 *   e-summary = (structure, varmap)
 *
 * The structure is the term with every variable anonymous and every binder
 * holding the position tree of its occurrences. The varmap sends each free
 * name to the position tree of its occurrences. Together they lose nothing
 * but the names of bound variables: `rebuild` gives back a term α-equivalent
 * to the original, so two e-summaries are equal iff their terms are
 * α-equivalent.
 *
 * This is the paper's Step 1 (§4.6), the O(n²) algorithm Fig. 1 draws. The
 * smaller-subtree trick (§4.8) and XOR-hashed maps (§5.2) are not used: at a
 * few hundred nodes they buy nothing, and the PTJoin tags of §4.8 make the
 * position trees unreadable, which would defeat the diagrams.
 *
 * Shadowing needs no preprocessing. A binder removes its name from the map of
 * its body, so in `\x. \x. x` the inner λ takes the occurrence and the outer
 * one gets None. The paper assumes unique binder names; this falls out of
 * summarising bottom-up. */

type t = {
  structure: Structure.t,
  vars: Varmap.t(string),
};

/* A term with the e-summary of every subterm: the stepper behind the Fig. 1
   view. Children are in structure order (λ: 1, App: 2, If: 3). */
type node = {
  term: Named.t,
  summary: t,
  kids: list(node),
};

let leaf = (term, structure, vars) => {
  term,
  summary: {
    structure,
    vars,
  },
  kids: [],
};

let rec annotate = (n: Named.t): node =>
  switch (n) {
  | Named.Var(x) => leaf(n, Structure.SVar, Varmap.singleton(x))
  | Named.Nat(k) => leaf(n, Structure.SNat(k), Varmap.empty)
  | Named.Prim(o) => leaf(n, Structure.SPrim(o), Varmap.empty)
  | Named.Lam(x, b) =>
    let kb = annotate(b);
    let (vars, pt) = Varmap.remove(x, kb.summary.vars);
    {
      term: n,
      summary: {
        structure: Structure.SLam(pt, kb.summary.structure),
        vars,
      },
      kids: [kb],
    };
  | Named.App(f, a) =>
    let kf = annotate(f);
    let ka = annotate(a);
    {
      term: n,
      summary: {
        structure: Structure.SApp(kf.summary.structure, ka.summary.structure),
        vars: Varmap.merge([kf.summary.vars, ka.summary.vars]),
      },
      kids: [kf, ka],
    };
  | Named.If(c, a, b) =>
    let kc = annotate(c);
    let ka = annotate(a);
    let kb = annotate(b);
    {
      term: n,
      summary: {
        structure:
          Structure.SIf(
            kc.summary.structure,
            ka.summary.structure,
            kb.summary.structure,
          ),
        vars:
          Varmap.merge([kc.summary.vars, ka.summary.vars, kb.summary.vars]),
      },
      kids: [kc, ka, kb],
    };
  };

let summarise = (n: Named.t): t => annotate(n).summary;

let free_names = (e: t): list(string) => Varmap.keys(e.vars);

/* ---- rebuild (§4.7) ------------------------------------------------------ */

exception Malformed(string);

/* Fresh binder names start with `%`, which no source name can, so they never
   capture a free name. */
let rebuild = (e: t): Named.t => {
  let counter = ref(0);
  let rec go = (s: Structure.t, m: Varmap.t(string)): Named.t =>
    switch (s) {
    | Structure.SVar =>
      switch (m) {
      | [(x, Postree.Here)] => Named.Var(x)
      | _ =>
        raise(Malformed("variable leaf with map " ++ Varmap.show(x => x, m)))
      }
    | Structure.SNat(k) => Named.Nat(k)
    | Structure.SPrim(o) => Named.Prim(o)
    | Structure.SLam(pt, b) =>
      incr(counter);
      let x = "%" ++ string_of_int(counter^);
      let m =
        switch (pt) {
        | Some(q) => Varmap.add(x, q, m)
        | None => m
        };
      Named.Lam(x, go(b, m));
    | Structure.SApp(f, a) =>
      Named.App(go(f, Varmap.split(m, 0)), go(a, Varmap.split(m, 1)))
    | Structure.SIf(c, a, b) =>
      Named.If(
        go(c, Varmap.split(m, 0)),
        go(a, Varmap.split(m, 1)),
        go(b, Varmap.split(m, 2)),
      )
    };
  go(e.structure, e.vars);
};

/* α-equivalence on named terms, by comparing de Bruijn forms. Used to state
   rebuild's correctness; nothing in the pipeline needs it. */
type db =
  | DBound(int)
  | DFree(string)
  | DLam(db)
  | DApp(db, db)
  | DNat(int)
  | DPrim(Prim.t)
  | DIf(db, db, db);

let to_db = (n: Named.t): db => {
  let rec index = (x, bound, i) =>
    switch (bound) {
    | [] => None
    | [y, ...rest] => y == x ? Some(i) : index(x, rest, i + 1)
    };
  let rec go = (bound, n: Named.t) =>
    switch (n) {
    | Named.Var(x) =>
      switch (index(x, bound, 0)) {
      | Some(i) => DBound(i)
      | None => DFree(x)
      }
    | Named.Lam(x, b) => DLam(go([x, ...bound], b))
    | Named.App(f, a) => DApp(go(bound, f), go(bound, a))
    | Named.Nat(k) => DNat(k)
    | Named.Prim(o) => DPrim(o)
    | Named.If(c, a, b) => DIf(go(bound, c), go(bound, a), go(bound, b))
    };
  go([], n);
};

let alpha_equal = (a: Named.t, b: Named.t): bool => to_db(a) == to_db(b);

/* ---- hashing ------------------------------------------------------------- */

let put = (p: Hash.token => unit, e: t): unit => {
  Structure.put(p, e.structure);
  Varmap.put(p, x => p(Text(x)), e.vars);
};

let show = (e: t): string =>
  Structure.show(e.structure) ++ "  " ++ Varmap.show(x => x, e.vars);
