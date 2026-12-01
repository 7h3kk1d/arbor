/* Types — the linked form, as the checker reads them.
 *
 * De Bruijn throughout, so α-equivalent types hash the same. Two binders:
 *
 *   Forall(body)      binds Var(0) in body.
 *   Sig(comps)        binds its k opaque components at once: inside every
 *                     payload, Var(i) for i < k is the opaque of *rank* i,
 *                     ranks taken in label order (p17's rank rule). Vars of
 *                     enclosing binders are shifted by k. Components are kept
 *                     sorted by label, so a sig's hash ignores the order it
 *                     was written in, as a record's does.
 *
 * Manifest components bind nothing: a name that refers to one is inlined at
 * link time; the component stays in the sig because it is part of what the
 * sig promises.
 *
 * A *path* `M.t` is an abstract type named by where it comes from:
 *
 *   HRef(h)    the module stored at hash h (p31: no mint — terms are pure, so
 *              "the t of the module at h" is one well-defined type)
 *   HOpen(j)   the j-th enclosing `open e as M in …`, innermost 0
 *   HFree(x)   a module name not yet wired (an open name)
 *   HSelf      transient: the module being matched against a sig
 *
 * `Bad(why)` is a type expression that did not resolve (an unknown type
 * name); the checker marks it and reads it as `Unknown`. */

type head =
  | HFree(string)
  | HRef(Hash.t)
  | HOpen(int)
  | HSelf
  | HRec; /* p33: inside a type declaration, the type being declared */

type t =
  | Nat /* the integers, written `Int` (p31; the name is from when they were naturals) */
  | Float /* after phase 8: IEEE doubles, the same on every platform (Flt) */
  | Floats /* gnome-dig: persistent arrays of single-precision floats (Parr) */
  | Ints /* gnome-dig: persistent arrays of 32-bit ints (Parr) */
  | Bool
  | Text
  | Test /* p32: what `expect` makes; a test is a closed term of type Test or [Test] */
  | Unknown
  | Arrow(t, t)
  | List(t)
  | Record(list((string, t))) /* sorted by label */
  | Variant(list((string, t))) /* sorted by tag */
  | Var(int)
  | Forall(t)
  | Sig(list((string, comp))) /* sorted by label */
  | Path(head, string)
  | Bad(string)
  /* p31 inference: a metavariable, only while a term is being checked
     (never stored), and an annotation the checker filled in itself, which
     erases back to what was written (nothing) */
  | Meta(int)
  | Inferred(t)
  /* p33: a declared (possibly recursive) type applied to its arguments:
     `Tree Int` is Data(HRef(h), [Int]) with h the declaration's hash, and
     the declaration refers to itself as Data(HRec, its parameters). A
     declaration entry's own type is Kind(n): a type of n parameters. */
  | Data(head, list(t))
  | Kind(int)
  /* p37: an abstract type constructor applied, `map k v`: the head is a
     sig's rank variable (Var) inside the sig, or a path (`M.map`) outside.
     Built with `ap`, which also beta-reduces a type function in head
     position. */
  | Ap(t, list(t))
  /* p37: a type function of n parameters, bound innermost: in Fun(n, body)
     the last parameter is Var(0) and the first Var(n-1), the vars of
     enclosing binders shifted by n. Only a parametric manifest
     (`type map k v = Tree k v`) holds one; `ap` instantiates it. */
  | Fun(int, t)
  /* p37: a functor's type, a dependent arrow: Pi(param, result), where the
     parameter is a module (a sig) and the result may name its abstract
     types as Path(HOpen(0), l); enclosing opens are HOpen(j + 1) inside the
     result. Applying it to the module stored at h replaces HOpen(0) by
     HRef(h). */
  | Pi(t, t)
and comp =
  | Opaque(int) /* p37: the number of parameters */
  | Manifest(t) /* a Fun(n, _) when it takes n > 0 parameters */
  | Val(t);

let sort_fields = fs => List.stable_sort(((a, _), (b, _)) => String.compare(a, b), fs);

/* labels of the opaque components, in rank order */
let opaques = (comps: list((string, comp))): list(string) =>
  List.filter_map(
    ((l, c)) =>
      switch (c) {
      | Opaque(_) => Some(l)
      | _ => None
      },
    comps,
  );

let rank = (comps, l): option(int) => {
  let rec go = (i, ls) =>
    switch (ls) {
    | [] => None
    | [x, ..._] when x == l => Some(i)
    | [_, ...rest] => go(i + 1, rest)
    };
  go(0, opaques(comps));
};

/* ---- traversal ---------------------------------------------------------- */

/* map over Var leaves, with the number of binders crossed */
/* p37: application, filled in once substitution exists (below) */
let beta: ref((t, list(t)) => t) = ref((h, args) => Ap(h, args));

let rec map_vars = (f: (int, int) => t, depth: int, t: t): t => {
  let go = map_vars(f, depth);
  switch (t) {
  | Var(i) => f(depth, i)
  | Nat
  | Float
  | Floats
  | Ints
  | Bool
  | Text
  | Test
  | Unknown
  | Path(_)
  | Meta(_)
  | Bad(_) => t
  | Inferred(a) => Inferred(go(a))
  | Data(h, args) => Data(h, List.map(go, args))
  | Kind(_) => t
  | Arrow(a, b) => Arrow(go(a), go(b))
  | List(a) => List(go(a))
  | Record(fs) => Record(List.map(((l, a)) => (l, go(a)), fs))
  | Variant(fs) => Variant(List.map(((l, a)) => (l, go(a)), fs))
  | Forall(b) => Forall(map_vars(f, depth + 1, b))
  | Ap(h, args) => beta^(go(h), List.map(go, args))
  | Fun(n, b) => Fun(n, map_vars(f, depth + n, b))
  | Pi(a, b) => Pi(go(a), go(b))
  | Sig(cs) =>
    let k = List.length(opaques(cs));
    Sig(List.map(((l, c)) => (l, map_comp(f, depth + k, c)), cs));
  };
}
and map_comp = (f, depth, c) =>
  switch (c) {
  | Opaque(n) => Opaque(n)
  | Manifest(t) => Manifest(map_vars(f, depth, t))
  | Val(t) => Val(map_vars(f, depth, t))
  };

let rec map_heads = (f: head => t, t: t): t => {
  let go = map_heads(f);
  switch (t) {
  | Path(h, l) =>
    switch (f(h)) {
    | Path(h', _) => Path(h', l)
    | other => other
    }
  /* p33: a declared type's head is filled like a module path's */
  | Data(HRec, args) => Data(HRec, List.map(go, args))
  | Data(h, args) =>
    switch (f(h)) {
    | Path(h', _) => Data(h', List.map(go, args))
    | other => other
    }
  | Kind(_) => t
  | Nat
  | Float
  | Floats
  | Ints
  | Bool
  | Text
  | Test
  | Unknown
  | Var(_)
  | Meta(_)
  | Bad(_) => t
  | Inferred(a) => Inferred(go(a))
  | Arrow(a, b) => Arrow(go(a), go(b))
  | List(a) => List(go(a))
  | Record(fs) => Record(List.map(((l, a)) => (l, go(a)), fs))
  | Variant(fs) => Variant(List.map(((l, a)) => (l, go(a)), fs))
  | Forall(b) => Forall(go(b))
  | Ap(h, args) => beta^(go(h), List.map(go, args))
  | Fun(n, b) => Fun(n, go(b))
  | Pi(a, b) => Pi(go(a), go(b))
  | Sig(cs) =>
    Sig(
      List.map(
        ((l, c)) =>
          (
            l,
            switch (c) {
            | Opaque(n) => Opaque(n)
            | Manifest(t) => Manifest(go(t))
            | Val(t) => Val(go(t))
            },
          ),
        cs,
      ),
    )
  };
};

let rec fold = (f: ('a, t) => 'a, acc: 'a, t: t): 'a => {
  let acc = f(acc, t);
  switch (t) {
  | Arrow(a, b) => fold(f, fold(f, acc, a), b)
  | Data(_, args) => List.fold_left(fold(f), acc, args)
  | Ap(h, args) => List.fold_left(fold(f), fold(f, acc, h), args)
  | Fun(_, a) => fold(f, acc, a)
  | Pi(a, b) => fold(f, fold(f, acc, a), b)
  | List(a)
  | Inferred(a)
  | Forall(a) => fold(f, acc, a)
  | Record(fs)
  | Variant(fs) => List.fold_left((acc, (_, a)) => fold(f, acc, a), acc, fs)
  | Sig(cs) =>
    List.fold_left(
      (acc, (_, c)) =>
        switch (c) {
        | Opaque(_) => acc
        | Manifest(a)
        | Val(a) => fold(f, acc, a)
        },
      acc,
      cs,
    )
  | _ => acc
  };
};

let heads = (t: t): list(head) =>
  List.rev(
    fold(
      (acc, t) =>
        switch (t) {
        | Path(h, _) when !List.mem(h, acc) => [h, ...acc]
        | Data(h, _) when h != HRec && !List.mem(h, acc) => [h, ...acc]
        | _ => acc
        },
      [],
      t,
    ),
  );

let bads = (t: t): list(string) =>
  List.rev(
    fold(
      (acc, t) =>
        switch (t) {
        | Bad(x) => [x, ...acc]
        | _ => acc
        },
      [],
      t,
    ),
  );

/* ---- de Bruijn ------------------------------------------------------------ */

/* shift free vars (index >= cutoff) by d */
let shift = (~cutoff=0, d: int, t: t): t =>
  d == 0
    ? t : map_vars((depth, i) => i >= depth + cutoff ? Var(i + d) : Var(i), 0, t);

/* substitute s for Var(0), lowering the others: instantiating a Forall */
let subst0 = (body: t, s: t): t =>
  map_vars(
    (depth, i) =>
      if (i == depth) {
        shift(depth, s);
      } else if (i > depth) {
        Var(i - 1);
      } else {
        Var(i);
      },
    0,
    body,
  );

/* substitute the k vars a sig binds (Var(i), i < k, by `by[i]`), lowering
   the vars above them: reading a payload once its opaques are known */
let subst_ranks = (t: t, by: list(t)): t => {
  let k = List.length(by);
  k == 0
    ? t
    : map_vars(
        (depth, i) =>
          if (i < depth) {
            Var(i);
          } else if (i - depth < k) {
            shift(depth, List.nth(by, i - depth));
          } else {
            Var(i - k);
          },
        0,
        t,
      );
};

/* p37: application. A type function in head position is instantiated (its
   parameters are its innermost vars: the last argument is Var(0)); an
   application of an application gathers the arguments; anything else (a
   rank var, a path) stays an application. */
let () =
  beta :=
    (
      (h, args) =>
        switch (h) {
        | _ when args == [] => h
        | Fun(n, b) when n == List.length(args) => subst_ranks(b, List.rev(args))
        | Ap(h', args') => Ap(h', args' @ args)
        | _ => Ap(h, args)
        }
    );

let ap = (h: t, args: list(t)): t => beta^(h, args);

/* p37: how many parameters a manifest's type takes */
let arity =
  fun
  | Fun(n, _) => n
  | _ => 0;

/* does a free var below `k` (relative to the top) occur? */
let mentions_vars_below = (k: int, t: t): bool => {
  let found = ref(false);
  ignore(
    map_vars(
      (depth, i) => {
        if (i >= depth && i - depth < k) {
          found := true;
        };
        Var(i);
      },
      0,
      t,
    ),
  );
  found^;
};

/* p37: map the open heads, knowing how many Pi binders (each binds
   HOpen(0) in its result) an occurrence is under */
let rec map_opens = (f: (int, int) => head, depth: int, t: t): t => {
  let go = map_opens(f, depth);
  let h =
    fun
    | HOpen(j) => f(depth, j)
    | h => h;
  switch (t) {
  | Path(hd, l) => Path(h(hd), l)
  | Data(hd, args) => Data(h(hd), List.map(go, args))
  | Pi(a, b) => Pi(go(a), map_opens(f, depth + 1, b))
  | Ap(hd, args) => Ap(go(hd), List.map(go, args))
  | Fun(n, b) => Fun(n, go(b))
  | Inferred(a) => Inferred(go(a))
  | Arrow(a, b) => Arrow(go(a), go(b))
  | List(a) => List(go(a))
  | Record(fs) => Record(List.map(((l, a)) => (l, go(a)), fs))
  | Variant(fs) => Variant(List.map(((l, a)) => (l, go(a)), fs))
  | Forall(b) => Forall(go(b))
  | Sig(cs) =>
    Sig(
      List.map(
        ((l, c)) =>
          (
            l,
            switch (c) {
            | Opaque(n) => Opaque(n)
            | Manifest(a) => Manifest(go(a))
            | Val(a) => Val(go(a))
            },
          ),
        cs,
      ),
    )
  | Nat
  | Float
  | Floats
  | Ints
  | Bool
  | Text
  | Test
  | Unknown
  | Var(_)
  | Meta(_)
  | Bad(_)
  | Kind(_) => t
  };
};

let shift_opens = (~cutoff=0, d: int, t: t): t =>
  d == 0 ? t : map_opens((depth, j) => j >= depth + cutoff ? HOpen(j + d) : HOpen(j), 0, t);

/* p37: applying a Pi: its parameter (HOpen(0) in the result) becomes the
   module `target`, the opens above it drop by one */
let subst_open0 = (t: t, target: head): t =>
  map_opens((depth, j) => j == depth ? (switch (target) { | HOpen(k) => HOpen(k + depth) | h => h }) : j > depth ? HOpen(j - 1) : HOpen(j), 0, t);

let mentions_head = (h: head, t: t): bool => List.mem(h, heads(t));

/* p37: does a lambda with this (linked) annotation bind a module? A
   written sig, or a bare named type, which may turn out to be an alias of
   a sig only once its name is wired (after linking). The pipeline and the
   checker both decide with this, on the same linked annotation, so they
   agree on how many opens a body is under; a named type that is not a sig
   gets an empty open. */
let module_binder =
  fun
  | Sig(_)
  | Data(HRef(_) | HFree(_), []) => true
  | _ => false;


/* p37: applying a Pi to a module that is not a hash: each of the
   parameter's types `HOpen(0).l` becomes what the argument says l is
   (`by(l)`, shifted under the binders it lands under); the opens above
   drop by one. A path `by` has no answer for stays (the caller marks it). */
let subst_paths0 = (t: t, by: string => option(t)): t => {
  let rec go = (td, depth, t) => {
    let h =
      fun
      | HOpen(j) when j > depth => HOpen(j - 1)
      | h => h;
    let go' = go(td, depth);
    switch (t) {
    | Path(HOpen(j), l) when j == depth =>
      switch (by(l)) {
      | Some(a) => shift_opens(depth, shift(td, a))
      | None => t
      }
    | Path(hd, l) => Path(h(hd), l)
    | Data(hd, args) => Data(h(hd), List.map(go', args))
    | Pi(a, b) => Pi(go'(a), go(td, depth + 1, b))
    | Ap(hd, args) => ap(go'(hd), List.map(go', args))
    | Fun(n, b) => Fun(n, go(td + n, depth, b))
    | Inferred(a) => Inferred(go'(a))
    | Arrow(a, b) => Arrow(go'(a), go'(b))
    | List(a) => List(go'(a))
    | Record(fs) => Record(List.map(((l, a)) => (l, go'(a)), fs))
    | Variant(fs) => Variant(List.map(((l, a)) => (l, go'(a)), fs))
    | Forall(b) => Forall(go(td + 1, depth, b))
    | Sig(cs) =>
      let n = List.length(opaques(cs));
      Sig(
        List.map(
          ((l, c)) =>
            (
              l,
              switch (c) {
              | Opaque(k) => Opaque(k)
              | Manifest(a) => Manifest(go(td + n, depth, a))
              | Val(a) => Val(go(td + n, depth, a))
              },
            ),
          cs,
        ),
      );
    | _ => t
    };
  };
  go(0, 0, t);
};


/* ---- hashing ------------------------------------------------------------ */

let put_head = (p: Hash.token => unit, h: head) =>
  switch (h) {
  | HFree(x) =>
    p(Tag(0));
    p(Text(x));
  | HRef(r) =>
    p(Tag(1));
    p(Hashed(r));
  | HOpen(j) =>
    p(Tag(2));
    p(Nat(j));
  | HSelf => p(Tag(3))
  | HRec => p(Tag(4))
  };

let rec put = (p: Hash.token => unit, t: t): unit => {
  let fields = fs => {
    p(Nat(List.length(fs)));
    List.iter(
      ((l, a)) => {
        p(Text(l));
        put(p, a);
      },
      fs,
    );
  };
  switch (t) {
  | Nat => p(Tag(0))
  | Float => p(Tag(21))
  | Floats => p(Tag(40))
  | Ints => p(Tag(41))
  | Bool => p(Tag(1))
  | Text => p(Tag(2))
  | Test => p(Tag(20))
  | Unknown => p(Tag(3))
  | Arrow(a, b) =>
    p(Tag(4));
    put(p, a);
    put(p, b);
  | List(a) =>
    p(Tag(5));
    put(p, a);
  | Record(fs) =>
    p(Tag(6));
    fields(fs);
  | Variant(fs) =>
    p(Tag(7));
    fields(fs);
  | Var(i) =>
    p(Tag(8));
    p(Nat(i));
  | Forall(b) =>
    p(Tag(9));
    put(p, b);
  | Sig(cs) =>
    p(Tag(10));
    p(Nat(List.length(cs)));
    List.iter(
      ((l, c)) => {
        p(Text(l));
        switch (c) {
        /* an opaque of no parameters hashes as before p37 */
        | Opaque(0) => p(Tag(0))
        | Opaque(n) =>
          p(Tag(3));
          p(Nat(n));
        | Manifest(a) =>
          p(Tag(1));
          put(p, a);
        | Val(a) =>
          p(Tag(2));
          put(p, a);
        };
      },
      cs,
    );
  | Path(h, l) =>
    p(Tag(11));
    put_head(p, h);
    p(Text(l));
  | Ap(h, args) =>
    p(Tag(22));
    put(p, h);
    p(Nat(List.length(args)));
    List.iter(put(p), args);
  | Fun(n, b) =>
    p(Tag(23));
    p(Nat(n));
    put(p, b);
  | Pi(a, b) =>
    p(Tag(24));
    put(p, a);
    put(p, b);
  | Bad(x) =>
    p(Tag(12));
    p(Text(x));
  | Meta(m) =>
    p(Tag(13));
    p(Nat(m));
  | Inferred(a) =>
    p(Tag(14));
    put(p, a);
  | Data(h, args) =>
    p(Tag(15));
    put_head(p, h);
    p(Nat(List.length(args)));
    List.iter(put(p), args);
  | Kind(n) =>
    p(Tag(16));
    p(Nat(n));
  };
};

/* ---- printing ----------------------------------------------------------- */

let var_name = i =>
  if (i < 26) {
    String.make(1, Char.chr(Char.code('a') + i));
  } else {
    "t" ++ string_of_int(i);
  };

/* p31: while printing for someone (the editor, an agent's query), a module
   reached by hash is shown by the name it has there; `with_names` sets that
   for the duration of a printing function */
let namer: ref(Hash.t => option(string)) = ref(_ => None);
let with_names = (f: Hash.t => option(string), k: unit => 'a): 'a => {
  let before = namer^;
  namer := f;
  switch (k()) {
  | r =>
    namer := before;
    r;
  | exception e =>
    namer := before;
    raise(e);
  };
};

let show_head =
  fun
  | HFree(x) => x
  | HRef(h) =>
    switch (namer^(h)) {
    | Some(n) => n
    | None => "@" ++ String.sub(h, 0, min(6, String.length(h)))
    }
  | HOpen(j) => "%open" ++ string_of_int(j)
  | HSelf => "%self"
  | HRec => "%rec";

/* names: the binder names in scope, innermost first (for printing only) */
let rec show_in = (names: list(string), t: t): string =>
  switch (t) {
  | Arrow(a, b) => show_atom(names, a) ++ " -> " ++ show_in(names, b)
  | Data(h, [_, ..._] as args) => show_head(h) ++ " " ++ String.concat(" ", List.map(show_atom(names), args))
  | Ap(h, args) => show_atom(names, h) ++ " " ++ String.concat(" ", List.map(show_atom(names), args))
  | Fun(n, b) =>
    let ps = List.init(n, i => var_name(List.length(names) + i));
    "\\" ++ String.concat(" ", ps) ++ ". " ++ show_in(List.rev(ps) @ names, b);
  | Forall(b) =>
    let n = var_name(List.length(names));
    "forall " ++ n ++ ". " ++ show_in([n, ...names], b);
  /* the result's own parameter prints as %param (nested Pis are rare) */
  | Pi(a, b) => "(%param: " ++ show_in(names, a) ++ ") -> " ++ show_in(names, subst_open0(b, HFree("%param")))
  | _ => show_atom(names, t)
  }
and show_atom = (names, t) =>
  switch (t) {
  | Nat => "Int"
  | Float => "Float"
  | Floats => "Floats"
  | Ints => "Ints"
  | Bool => "Bool"
  | Text => "Text"
  | Test => "Test"
  | Unknown => "?"
  | Var(i) =>
    switch (List.nth_opt(names, i)) {
    | Some(n) => n
    | None => "'" ++ string_of_int(i)
    }
  | List(a) => "[" ++ show_in(names, a) ++ "]"
  | Record([]) => "{}"
  | Record(fs) =>
    "{" ++ String.concat(", ", List.map(((l, a)) => l ++ ": " ++ show_in(names, a), fs)) ++ "}"
  | Variant(fs) =>
    "<" ++ String.concat(" | ", List.map(((l, a)) => l ++ ": " ++ show_in(names, a), fs)) ++ ">"
  | Sig(cs) =>
    /* opaques bind by rank: name them by their labels */
    let names' = opaques(cs) @ names;
    "sig { "
    ++ String.concat(
         ", ",
         List.map(
           ((l, c)) =>
             switch (c) {
             | Opaque(0) => "type " ++ l
             | Opaque(n) => "type " ++ l ++ " " ++ String.concat(" ", List.init(n, i => var_name(i)))
             | Manifest(a) => "type " ++ l ++ " = " ++ show_in(names', a)
             | Val(a) => l ++ ": " ++ show_in(names', a)
             },
           cs,
         ),
       )
    ++ " }";
  | Path(h, l) => show_head(h) ++ "." ++ l
  | Bad(x) => "!" ++ x
  | Meta(m) => "?" ++ string_of_int(m)
  | Inferred(a) => show_atom(names, a)
  | Data(h, []) => show_head(h)
  | Kind(0) => "type"
  | Kind(n) => "type of " ++ string_of_int(n) ++ (n == 1 ? " parameter" : " parameters")
  | Arrow(_)
  | Data(_)
  | Ap(_)
  | Fun(_)
  | Pi(_)
  | Forall(_) => "(" ++ show_in(names, t) ++ ")"
  };

let show = t => show_in([], t);

/* ---- p31 inference -------------------------------------------------------- */

/* the type as written: inferred annotations dropped to what they stand in
   for (used on result types, which should not carry the wrapper) */
let rec strip_inferred = (t: t): t =>
  switch (t) {
  | Inferred(a) => strip_inferred(a)
  | _ =>
    let rec go = t =>
      switch (t) {
      | Inferred(a) => go(a)
      | Data(h, args) => Data(h, List.map(go, args))
      | Ap(h, args) => ap(go(h), List.map(go, args))
      | Fun(n, b) => Fun(n, go(b))
      | Pi(a, b) => Pi(go(a), go(b))
      | Arrow(a, b) => Arrow(go(a), go(b))
      | List(a) => List(go(a))
      | Record(fs) => Record(List.map(((l, a)) => (l, go(a)), fs))
      | Variant(fs) => Variant(List.map(((l, a)) => (l, go(a)), fs))
      | Forall(b) => Forall(go(b))
      | Sig(cs) =>
        Sig(
          List.map(
            ((l, c)) =>
              (
                l,
                switch (c) {
                | Opaque(n) => Opaque(n)
                | Manifest(a) => Manifest(go(a))
                | Val(a) => Val(go(a))
                },
              ),
            cs,
          ),
        )
      | t => t
      };
    go(t);
  };

let metas = (t: t): list(int) =>
  List.sort_uniq(compare, fold((acc, t) => switch (t) { | Meta(m) => [m, ...acc] | _ => acc }, [], t));

/* replace metavariables */
let rec map_metas = (f: int => t, t: t): t => {
  let go = map_metas(f);
  switch (t) {
  | Meta(m) => f(m)
  | Inferred(a) => Inferred(go(a))
  | Data(h, args) => Data(h, List.map(go, args))
  /* p37 (phase 10: a let-bound `map ?0` was never resolved, so it was
     generalized) */
  | Ap(h, args) => ap(go(h), List.map(go, args))
  | Fun(n, b) => Fun(n, go(b))
  | Pi(a, b) => Pi(go(a), go(b))
  | Arrow(a, b) => Arrow(go(a), go(b))
  | List(a) => List(go(a))
  | Record(fs) => Record(List.map(((l, a)) => (l, go(a)), fs))
  | Variant(fs) => Variant(List.map(((l, a)) => (l, go(a)), fs))
  | Forall(b) => Forall(go(b))
  | Sig(cs) =>
    Sig(
      List.map(
        ((l, c)) =>
          (
            l,
            switch (c) {
            | Opaque(n) => Opaque(n)
            | Manifest(a) => Manifest(go(a))
            | Val(a) => Val(go(a))
            },
          ),
        cs,
      ),
    )
  | t => t
  };
};

/* replace variables and metavariables, knowing how many binders (Forall,
   sig opaques) each occurrence is under */
let rec map_vm = (fv: (int, int) => t, fm: (int, int) => t, depth: int, t: t): t => {
  let go = map_vm(fv, fm, depth);
  switch (t) {
  | Var(i) => fv(depth, i)
  | Meta(m) => fm(depth, m)
  | Inferred(a) => Inferred(go(a))
  | Data(h, args) => Data(h, List.map(go, args))
  | Kind(_) => t
  | Arrow(a, b) => Arrow(go(a), go(b))
  | List(a) => List(go(a))
  | Record(fs) => Record(List.map(((l, a)) => (l, go(a)), fs))
  | Variant(fs) => Variant(List.map(((l, a)) => (l, go(a)), fs))
  | Forall(b) => Forall(map_vm(fv, fm, depth + 1, b))
  | Ap(h, args) => ap(go(h), List.map(go, args))
  | Fun(n, b) => Fun(n, map_vm(fv, fm, depth + n, b))
  | Pi(a, b) => Pi(go(a), go(b))
  | Sig(cs) =>
    let k = List.length(opaques(cs));
    let inner = map_vm(fv, fm, depth + k);
    Sig(
      List.map(
        ((l, c)) =>
          (
            l,
            switch (c) {
            | Opaque(n) => Opaque(n)
            | Manifest(a) => Manifest(inner(a))
            | Val(a) => Val(inner(a))
            },
          ),
        cs,
      ),
    );
  | Nat
  | Float
  | Floats
  | Ints
  | Bool
  | Text
  | Test
  | Unknown
  | Path(_)
  | Bad(_) => t
  };
};

let rec foralls = (k, t) => k <= 0 ? t : Forall(foralls(k - 1, t));
