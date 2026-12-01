/* Linked term — Named x Context -> Linked is `link`.
 *
 * Bound variables are de Bruijn indices. A free variable the context filled
 * is `Ref(h)`, the hash of another linked term; one the context did not fill
 * stays `Free(name)`. Type annotations are `Ty.t`: type variables de Bruijn,
 * a module path's head filled the same way (`HFree(x)` → `HRef(h)`).
 *
 * Refs are Merkle edges, so a linked term's hash covers everything it can
 * reach. A ref may point at an *open* linked term; its free names then count
 * as free in the referrer too (see `Pipeline.instantiate`).
 *
 * p31: disagreement is a typed hole, not a failed term.
 *   HEmpty            `?`, written by the author
 *   HConflict(sides)  a merge that left a term undecided: every side, linked
 *                     (an absent side is `None`)
 *   HClash(x, w)      a name whose wiring is a clash
 *   HBroken(x, why)   a name bound to a term that failed (did not parse, …)
 * A hole has type `?` (a conflict whose sides agree has their type), and
 * evaluates to an indeterminate value only if it is reached.
 *
 * The same type carries the checker's output: a typed term is a linked term
 * with `Mark(m, e)` wrapped around each subterm that is wrong (the marked
 * lambda calculus: every term gets a meaning). Erasing the marks gives back
 * the linked term (`unmark`). */

type t =
  | Bound(int)
  | Free(string)
  | Ref(Hash.t)
  | Lam(option(Ty.t), t)
  | App(t, t)
  | TLam(t)
  | TApp(t, Ty.t)
  /* p31 generalization: k type abstractions the checker inserted (erased
     back to nothing); while checking, k is an id into the solver's table */
  | Gen(int, t)
  | Nat(int)
  | Bool(bool)
  | Text(string)
  | Prim(Prim.t)
  | Nil
  | Cons(t, t)
  | If(t, t, t)
  | Let(t, t) /* body binds 0 */
  | LetRec(Ty.t, t, t) /* both bind the function at 0 */
  | Asc(t, Ty.t)
  | Record(list((string, t))) /* as written */
  | Proj(t, string)
  | Inj(string, t)
  | Case(t, list((string, t))) /* each arm binds its payload */
  | ListCase(t, t, t) /* the cons arm binds head (1) and tail (0) */
  | Struct(list(member))
  | Seal(t, Ty.t)
  | Open(t, t) /* body binds the module (a term var) and one open level */
  | Hole(hole)
  | Mark(mark, t)
  | Expect(int, t) /* p32: the k-th check of its term; the body is a Bool */
  /* p33: a type declaration: its parameters' count and its constructors,
     sorted by name, each with its fields (parameters are Var(n-1)..Var(0),
     in order; the type itself is Data(HRec, …)) */
  | Decl(int, list((string, list(Ty.t))))
  | Alias(int, Ty.t) /* p36: parameters Var(n-1)..Var(0); transparent */
  | Update(t, list((string, t))) /* p33: { e with l = e, … } */
  | Builtin(string) /* p33 */
and member =
  | MType(string, Ty.t)
  | MVal(string, t) /* binds the value for the members after it */
and hole =
  | HEmpty
  | HConflict(list(option(t)))
  | HClash(string, string)
  | HBroken(string, string)
and mark =
  | MUnbound(string)
  | MInconsistent(Ty.t, Ty.t) /* expected, found */
  | MNotFunction(Ty.t)
  | MNotForall(Ty.t)
  | MNotRecord(Ty.t)
  | MNoField(string)
  | MNotVariant(Ty.t)
  | MNoTag(string)
  | MNotList(Ty.t)
  | MNotSig(Ty.t)
  | MBranches(list(Ty.t)) /* the arms of an if/case disagree */
  | MSides(list(Ty.t)) /* the sides of a conflict disagree */
  | MMissing(list(string)) /* a case does not cover these tags */
  | MArity(string, int, int) /* p37: a constructor pattern names fewer fields than it has */
  | MDuplicate(string)
  | MEscapes(string) /* an abstract type would leave its scope */
  | MSeal(string) /* a module does not match the sig it is sealed with */
  | MBadType(list(string)) /* an annotation names an unknown type */
  | MNeedsAnnotation(string)
  | MAnonAbstract(string, list(string)) /* e.l where l's type uses an abstract type of an unnamed module */
  | MUnfillable(string, list(Ty.t)) /* inference: what (a parameter, a type argument), and the types it was asked to be */
  | MNotComparable(Ty.t) /* (==) at a type with functions in it */;

/* ---- hashing ------------------------------------------------------------ */

let put_opt_ty = (p, a) =>
  switch (a) {
  | None => p(Hash.Tag(0))
  | Some(a) =>
    p(Hash.Tag(1));
    Ty.put(p, a);
  };

let put_mark = (p: Hash.token => unit, m: mark) => {
  let tys = ts => {
    p(Nat(List.length(ts)));
    List.iter(Ty.put(p), ts);
  };
  let strs = xs => {
    p(Nat(List.length(xs)));
    List.iter(x => p(Text(x)), xs);
  };
  switch (m) {
  | MUnbound(x) =>
    p(Tag(0));
    p(Text(x));
  | MInconsistent(a, b) =>
    p(Tag(1));
    Ty.put(p, a);
    Ty.put(p, b);
  | MNotFunction(a) =>
    p(Tag(2));
    Ty.put(p, a);
  | MNotForall(a) =>
    p(Tag(3));
    Ty.put(p, a);
  | MNotRecord(a) =>
    p(Tag(4));
    Ty.put(p, a);
  | MNoField(l) =>
    p(Tag(5));
    p(Text(l));
  | MNotVariant(a) =>
    p(Tag(6));
    Ty.put(p, a);
  | MNoTag(l) =>
    p(Tag(7));
    p(Text(l));
  | MNotList(a) =>
    p(Tag(8));
    Ty.put(p, a);
  | MNotSig(a) =>
    p(Tag(9));
    Ty.put(p, a);
  | MBranches(ts) =>
    p(Tag(10));
    tys(ts);
  | MSides(ts) =>
    p(Tag(11));
    tys(ts);
  | MMissing(ls) =>
    p(Tag(12));
    strs(ls);
  | MDuplicate(l) =>
    p(Tag(13));
    p(Text(l));
  | MEscapes(l) =>
    p(Tag(14));
    p(Text(l));
  | MSeal(why) =>
    p(Tag(15));
    p(Text(why));
  | MBadType(xs) =>
    p(Tag(16));
    strs(xs);
  | MNeedsAnnotation(why) =>
    p(Tag(17));
    p(Text(why));
  | MAnonAbstract(l, ts) =>
    p(Tag(18));
    p(Text(l));
    strs(ts);
  | MUnfillable(what, ts) =>
    p(Tag(19));
    p(Text(what));
    tys(ts);
  | MNotComparable(a) =>
    p(Tag(20));
    Ty.put(p, a);
  | MArity(c, has, named) =>
    p(Tag(21));
    p(Text(c));
    p(Nat(has));
    p(Nat(named));
  };
};

let rec put = (p: Hash.token => unit, t: t): unit => {
  let tag = i => p(Tag(i));
  let txt = s => p(Text(s));
  switch (t) {
  | Bound(i) =>
    tag(0);
    p(Nat(i));
  | Free(x) =>
    tag(1);
    txt(x);
  | Ref(h) =>
    tag(2);
    p(Hashed(h));
  | Lam(a, b) =>
    tag(3);
    put_opt_ty(p, a);
    put(p, b);
  | App(f, a) =>
    tag(4);
    put(p, f);
    put(p, a);
  | Nat(n) =>
    tag(5);
    p(Nat(n));
  | Prim(o) =>
    tag(6);
    p(Tag(Prim.tag(o)));
  | If(c, a, b) =>
    tag(7);
    put(p, c);
    put(p, a);
    put(p, b);
  | TLam(b) =>
    tag(8);
    put(p, b);
  | Gen(k, b) =>
    tag(27);
    p(Nat(k));
    put(p, b);
  | TApp(e, a) =>
    tag(9);
    put(p, e);
    Ty.put(p, a);
  | Bool(b) =>
    tag(10);
    tag(b ? 1 : 0);
  | Text(s) =>
    tag(11);
    txt(s);
  | Nil => tag(12)
  | Cons(a, b) =>
    tag(13);
    put(p, a);
    put(p, b);
  | Let(e, b) =>
    tag(14);
    put(p, e);
    put(p, b);
  | LetRec(a, e, b) =>
    tag(15);
    Ty.put(p, a);
    put(p, e);
    put(p, b);
  | Asc(e, a) =>
    tag(16);
    put(p, e);
    Ty.put(p, a);
  | Record(fs) =>
    tag(17);
    p(Nat(List.length(fs)));
    List.iter(
      ((l, e)) => {
        txt(l);
        put(p, e);
      },
      fs,
    );
  | Proj(e, l) =>
    tag(18);
    put(p, e);
    txt(l);
  | Inj(l, e) =>
    tag(19);
    txt(l);
    put(p, e);
  | Case(s, arms) =>
    tag(20);
    put(p, s);
    p(Nat(List.length(arms)));
    List.iter(
      ((l, b)) => {
        txt(l);
        put(p, b);
      },
      arms,
    );
  | ListCase(s, n, c) =>
    tag(21);
    put(p, s);
    put(p, n);
    put(p, c);
  | Struct(ms) =>
    tag(22);
    p(Nat(List.length(ms)));
    List.iter(
      fun
      | MType(x, a) => {
          tag(0);
          txt(x);
          Ty.put(p, a);
        }
      | MVal(x, e) => {
          tag(1);
          txt(x);
          put(p, e);
        },
      ms,
    );
  | Seal(e, a) =>
    tag(23);
    put(p, e);
    Ty.put(p, a);
  | Open(e, b) =>
    tag(24);
    put(p, e);
    put(p, b);
  | Hole(h) =>
    tag(25);
    switch (h) {
    | HEmpty => tag(0)
    | HConflict(sides) =>
      tag(1);
      p(Nat(List.length(sides)));
      List.iter(
        fun
        | None => tag(0)
        | Some(s) => {
            tag(1);
            put(p, s);
          },
        sides,
      );
    | HClash(x, w) =>
      tag(2);
      txt(x);
      txt(w);
    | HBroken(x, why) =>
      tag(3);
      txt(x);
      txt(why);
    };
  | Mark(m, e) =>
    tag(26);
    put_mark(p, m);
    put(p, e);
  | Expect(k, e) =>
    tag(27);
    p(Nat(k));
    put(p, e);
  | Alias(n, body) =>
    tag(31);
    p(Nat(n));
    Ty.put(p, body);
  | Decl(n, ctors) =>
    tag(28);
    p(Nat(n));
    p(Nat(List.length(ctors)));
    List.iter(
      ((c, fs)) => {
        p(Text(c));
        p(Nat(List.length(fs)));
        List.iter(Ty.put(p), fs);
      },
      ctors,
    );
  | Update(e, fs) =>
    tag(29);
    put(p, e);
    p(Nat(List.length(fs)));
    List.iter(
      ((l, e)) => {
        p(Text(l));
        put(p, e);
      },
      fs,
    );
  | Builtin(b) =>
    tag(30);
    p(Text(b));
  };
};

/* ---- traversal ------------------------------------------------------------ */

/* immediate subterms */
let kids = (t: t): list(t) =>
  switch (t) {
  | Bound(_)
  | Free(_)
  | Ref(_)
  | Nat(_)
  | Bool(_)
  | Text(_)
  | Prim(_)
  | Nil
  | Decl(_)
  | Alias(_)
  | Builtin(_)
  | Hole(HEmpty | HClash(_) | HBroken(_)) => []
  | Update(e, fs) => [e, ...List.map(snd, fs)]
  | Lam(_, b)
  | TLam(b)
  | Gen(_, b)
  | TApp(b, _)
  | Asc(b, _)
  | Seal(b, _)
  | Proj(b, _)
  | Inj(_, b)
  | Expect(_, b)
  | Mark(_, b) => [b]
  | App(a, b)
  | Cons(a, b)
  | Let(a, b)
  | LetRec(_, a, b)
  | Open(a, b) => [a, b]
  | If(a, b, c)
  | ListCase(a, b, c) => [a, b, c]
  | Record(fs) => List.map(snd, fs)
  | Case(s, arms) => [s, ...List.map(snd, arms)]
  | Struct(ms) =>
    List.filter_map(
      fun
      | MVal(_, e) => Some(e)
      | MType(_) => None,
      ms,
    )
  | Hole(HConflict(sides)) => List.filter_map(x => x, sides)
  };

/* types written in this node (not below it) */
let types_here = (t: t): list(Ty.t) =>
  switch (t) {
  | Lam(Some(a), _)
  | TApp(_, a)
  | Asc(_, a)
  | Seal(_, a)
  | LetRec(a, _, _) => [a]
  | Decl(_, ctors) => List.concat_map(snd, ctors)
  | Alias(_, body) => [body]
  | Struct(ms) =>
    List.filter_map(
      fun
      | MType(_, a) => Some(a)
      | MVal(_) => None,
      ms,
    )
  | _ => []
  };

let rec fold = (f: ('a, t) => 'a, acc: 'a, t: t): 'a =>
  List.fold_left(fold(f), f(acc, t), kids(t));

let add_unique = (x, xs) => List.mem(x, xs) ? xs : [x, ...xs];

/* Free names written directly in this term, not through refs: free term
   variables and the heads of module paths in its types. */
let local_free = (t: t): list(string) =>
  List.rev(
    fold(
      (acc, t) => {
        let acc =
          switch (t) {
          | Free(x) => add_unique(x, acc)
          | _ => acc
          };
        List.fold_left(
          (acc, a) =>
            List.fold_left(
              (acc, h) =>
                switch (h) {
                | Ty.HFree(x) => add_unique(x, acc)
                | _ => acc
                },
              acc,
              Ty.heads(a),
            ),
          acc,
          types_here(t),
        );
      },
      [],
      t,
    ),
  );

let refs = (t: t): list(Hash.t) =>
  List.rev(
    fold(
      (acc, t) => {
        let acc =
          switch (t) {
          | Ref(h) => add_unique(h, acc)
          | _ => acc
          };
        List.fold_left(
          (acc, a) =>
            List.fold_left(
              (acc, h) =>
                switch (h) {
                | Ty.HRef(r) => add_unique(r, acc)
                | _ => acc
                },
              acc,
              Ty.heads(a),
            ),
          acc,
          types_here(t),
        );
      },
      [],
      t,
    ),
  );

/* Rebuild with every subterm mapped by `f` and every written type by `g`
   (one level: `f` is applied to the children, not recursively). */
let map_kids = (f: t => t, g: Ty.t => Ty.t, t: t): t =>
  switch (t) {
  | Bound(_)
  | Free(_)
  | Ref(_)
  | Nat(_)
  | Bool(_)
  | Text(_)
  | Prim(_)
  | Nil
  | Builtin(_)
  | Hole(HEmpty | HClash(_) | HBroken(_)) => t
  | Decl(n, ctors) => Decl(n, List.map(((c, fs)) => (c, List.map(g, fs)), ctors))
  | Alias(n, body) => Alias(n, g(body))
  | Update(e, fs) => Update(f(e), List.map(((l, e)) => (l, f(e)), fs))
  | Lam(a, b) => Lam(Option.map(g, a), f(b))
  | TLam(b) => TLam(f(b))
  | Gen(k, b) => Gen(k, f(b))
  | TApp(b, a) => TApp(f(b), g(a))
  | Asc(b, a) => Asc(f(b), g(a))
  | Seal(b, a) => Seal(f(b), g(a))
  | Proj(b, l) => Proj(f(b), l)
  | Inj(l, b) => Inj(l, f(b))
  | Mark(m, b) => Mark(m, f(b))
  | Expect(k, b) => Expect(k, f(b))
  | App(a, b) => App(f(a), f(b))
  | Cons(a, b) => Cons(f(a), f(b))
  | Let(a, b) => Let(f(a), f(b))
  | LetRec(ty, a, b) => LetRec(g(ty), f(a), f(b))
  | Open(a, b) => Open(f(a), f(b))
  | If(a, b, c) => If(f(a), f(b), f(c))
  | ListCase(a, b, c) => ListCase(f(a), f(b), f(c))
  | Record(fs) => Record(List.map(((l, e)) => (l, f(e)), fs))
  | Case(s, arms) => Case(f(s), List.map(((l, e)) => (l, f(e)), arms))
  | Struct(ms) =>
    Struct(
      List.map(
        fun
        | MVal(x, e) => MVal(x, f(e))
        | MType(x, a) => MType(x, g(a)),
        ms,
      ),
    )
  | Hole(HConflict(sides)) => Hole(HConflict(List.map(Option.map(f), sides)))
  };

let rec drop_marks = t =>
  switch (t) {
  | Mark(_, e) => drop_marks(e)
  | t => t
  };
let is_rec_gen = x =>
  switch (drop_marks(x)) {
  | LetRec(Ty.Inferred(_) | Ty.Unknown, _, Bound(0)) => true
  | _ => false
  };

/* erase what the checker added: its marks, and the annotations and type
   applications it inferred (p31) — giving back the linked input */
let rec unmark = (t: t): t =>
  switch (t) {
  | Mark(_, e) => unmark(e)
  /* `let rec f = e in b`, generalized: `let f = /\'..(let rec f = e in f) in b`
     (its own type inferred, or marked as not inferable). Unambiguous: had
     the user written `let f = (let rec f = e in f) in b`, the inner let rec
     would have been generalized itself, under the same conditions. */
  | Let(Gen(_, x), b) when is_rec_gen(x) =>
    switch (drop_marks(x)) {
    | LetRec(_, e, _) => LetRec(Ty.Unknown, unmark(e), unmark(b))
    | _ => assert(false)
    }
  | Gen(_, b) => unmark(b)
  | Lam(Some(Ty.Inferred(_)), b) => Lam(None, unmark(b))
  | LetRec(Ty.Inferred(_), e, b) => LetRec(Ty.Unknown, unmark(e), unmark(b))
  | TApp(e, Ty.Inferred(_)) => unmark(e)
  | _ => map_kids(unmark, a => a, t)
  };

/* p31: inference's "cannot infer" marks say a binder stayed `?`, not that
   the term is wrong: what runs is the term inside them */
let rec runnable = (t: t): t =>
  switch (t) {
  | Mark(MUnfillable(_), e) => runnable(e)
  | _ => map_kids(runnable, a => a, t)
  };

/* ---- printing ----------------------------------------------------------- */

/* the first abstract type (a path through a module) inside a type */
let abstract_in = (t: Ty.t): option(Ty.t) =>
  Ty.fold(
    (acc, x) =>
      switch (acc, x) {
      | (Some(_), _) => acc
      | (None, Ty.Path(Ty.HRef(_), _) as p) => Some(p)
      | _ => None
      },
    None,
    t,
  );

/* two paths with one label through different modules, one in each type */
let skew = (e: Ty.t, f: Ty.t): option((Ty.t, Ty.t)) => {
  let paths = t =>
    Ty.fold(
      (acc, x) =>
        switch (x) {
        | Ty.Path(Ty.HRef(h), l) => [(h, l), ...acc]
        | _ => acc
        },
      [],
      t,
    );
  let (pe, pf) = (paths(e), paths(f));
  List.find_map(
    ((h1, l1)) =>
      List.find_map(((h2, l2)) => l1 == l2 && h1 != h2 ? Some((Ty.Path(Ty.HRef(h1), l1), Ty.Path(Ty.HRef(h2), l2))) : None, pf),
    pe,
  );
};

let show_mark =
  fun
  | MUnbound(x) => x ++ " is not bound (an open name nobody wired)"
  | MInconsistent(e, f) =>
    "expected " ++ Ty.show(e) ++ ", found " ++ Ty.show(f)
    /* p37, after phase 11: one abstract type through two modules (two
       releases of one dependency, one of them bundled in another) */
    ++ (
      switch (skew(e, f)) {
      | Some((a, b)) =>
        " (" ++ Ty.show(a) ++ " and " ++ Ty.show(b)
        ++ " come from two copies of one module, perhaps two releases of a dependency: graft one release of it wherever both are used)"
      | None => ""
      }
    )
  | MNotFunction(a) => "applied a " ++ Ty.show(a) ++ ", not a function"
  | MNotForall(a) => "type-applied a " ++ Ty.show(a) ++ ", not a forall"
  | MNotRecord(a) => "projected from a " ++ Ty.show(a) ++ ", not a record or module"
  | MNoField(l) => "no field or component " ++ l
  | MNotVariant(a) => "case on a " ++ Ty.show(a) ++ ", not a variant"
  | MNoTag(l) => "no tag " ++ l ++ " in the expected variant"
  | MNotList(a) => "list case on a " ++ Ty.show(a)
  | MNotSig(a) => "expected a module, found " ++ Ty.show(a)
  | MBranches(ts) => "branches disagree: " ++ String.concat(" vs ", List.map(Ty.show, ts))
  | MSides(ts) => "conflict sides disagree: " ++ String.concat(" vs ", List.map(Ty.show, ts))
  | MMissing(ls) => "case misses " ++ String.concat(", ", List.map(l => "`" ++ l, ls))
  | MArity(c, has, named) =>
    Printf.sprintf("%s has %d field(s), the pattern names %d: name each (`_` for one you do not use)", c, has, named)
  | MDuplicate(l) => "duplicate label " ++ l
  | MEscapes(l) => "abstract type " ++ l ++ " would escape its scope"
  | MSeal(why) => "does not match the sig: " ++ why
  | MBadType(xs) => "unknown type " ++ String.concat(", ", xs)
  | MNeedsAnnotation(why) => why
  | MNotComparable(Ty.Var(_)) =>
    "(==) on a type variable, which might be a function: take the comparison as an argument (a -> a -> Bool)"
  | MNotComparable(Ty.Path(_) as a) =>
    "(==) on abstract type " ++ Ty.show(a) ++ ", which might hide a function: compare with an operation the module provides"
  | MNotComparable(Ty.Ap(Ty.Path(_), _) as a) =>
    "(==) on abstract type " ++ Ty.show(a) ++ ", which might hide a function: compare with an operation the module provides (or its toList)"
  /* p37, after phase 11: a record holding a sealed map */
  | MNotComparable(a) when abstract_in(a) != None =>
    "(==) on " ++ Ty.show(a) ++ ", which holds abstract type " ++ Ty.show(Option.get(abstract_in(a)))
    ++ ": compare its other parts, and that one with an operation its module provides (or its toList)"
  | MNotComparable(a) => "(==) compares values without functions in them, not " ++ Ty.show(a)
  | MUnfillable(what, ts) =>
    "cannot infer " ++ what ++ ": it is used as " ++ String.concat(" and as ", List.map(Ty.show, ts))
    ++ "; annotate it to say which"
  | MAnonAbstract(l, ts) =>
    l ++ "'s type uses abstract type " ++ String.concat(", ", ts)
    ++ " of a module with no name: bind the module to a name, or open it with open … as M in …";

let show_hole =
  fun
  | HEmpty => "?"
  | HConflict(sides) when List.mem(None, sides) =>
    "conflict: removed on one side, changed on the other"
  | HConflict(sides) => Printf.sprintf("conflict: %d sides differ", List.length(sides))
  | HClash(x, w) => "wiring conflict for " ++ x ++ ": " ++ w ++ "; wire it to choose"
  | HBroken(x, why) => x ++ " fails: " ++ why;

let rec show = (t: t): string =>
  switch (t) {
  | Lam(None, b) => "\\. " ++ show(b)
  | Lam(Some(a), b) => "\\: " ++ Ty.show(a) ++ ". " ++ show(b)
  | TLam(b) => "/\\. " ++ show(b)
  | Gen(k, b) => "/\\" ++ String.make(k, '\'') ++ "(inferred). " ++ show(b)
  | If(c, a, b) => "if " ++ show(c) ++ " then " ++ show(a) ++ " else " ++ show(b)
  | Let(e, b) => "let " ++ show(e) ++ " in " ++ show(b)
  | LetRec(a, e, b) => "let rec : " ++ Ty.show(a) ++ " = " ++ show(e) ++ " in " ++ show(b)
  | Case(s, arms) =>
    "case "
    ++ show(s)
    ++ " of { "
    ++ String.concat(" | ", List.map(((l, b)) => "`" ++ l ++ " -> " ++ show(b), arms))
    ++ " }"
  | ListCase(s, n, c) => "case " ++ show(s) ++ " of { [] -> " ++ show(n) ++ " | :: -> " ++ show(c) ++ " }"
  | Open(e, b) => "open " ++ show(e) ++ " in " ++ show(b)
  | Expect(_, e) => "expect " ++ show(e)
  | Alias(n, body) => "alias/" ++ string_of_int(n) ++ " = " ++ Ty.show(body)
  | Decl(n, ctors) =>
    "type/" ++ string_of_int(n) ++ " = "
    ++ String.concat(" | ", List.map(((c, fs)) => String.concat(" ", [c, ...List.map(Ty.show_atom([]), fs)]), ctors))
  | Seal(e, a) => show_app(e) ++ " :> " ++ Ty.show(a)
  | App(_)
  | TApp(_)
  | Inj(_) => show_app(t)
  | Cons(a, b) => show_app(a) ++ " :: " ++ show(b)
  | _ => show_atom(t)
  }
and show_app = t =>
  switch (t) {
  | App(f, a) => show_app(f) ++ " " ++ show_atom(a)
  | TApp(f, a) => show_app(f) ++ " @" ++ Ty.show_atom([], a)
  | Inj(l, e) => "`" ++ l ++ " " ++ show_atom(e)
  | _ => show_atom(t)
  }
and show_atom = t =>
  switch (t) {
  | Bound(i) => "$" ++ string_of_int(i)
  | Free(x) => "?" ++ x
  | Ref(h) => "@" ++ String.sub(h, 0, min(6, String.length(h)))
  | Nat(n) => string_of_int(n)
  | Bool(b) => b ? "true" : "false"
  | Text(s) => "\"" ++ String.escaped(s) ++ "\""
  | Nil => "[]"
  | Prim(o) => "(" ++ Prim.symbol(o) ++ ")"
  | Builtin(b) => "#" ++ b
  | Update(e, fs) =>
    "{" ++ show(e) ++ " with " ++ String.concat(", ", List.map(((l, e)) => l ++ " = " ++ show(e), fs)) ++ "}"
  | Asc(e, a) => "(" ++ show(e) ++ " : " ++ Ty.show(a) ++ ")"
  | Record(fs) =>
    "{" ++ String.concat(", ", List.map(((l, e)) => l ++ " = " ++ show(e), fs)) ++ "}"
  | Proj(e, l) => show_atom(e) ++ "." ++ l
  | Struct(ms) =>
    "struct { "
    ++ String.concat(
         ", ",
         List.map(
           fun
           | MType(x, a) => "type " ++ x ++ " = " ++ Ty.show(a)
           | MVal(x, e) => x ++ " = " ++ show(e),
           ms,
         ),
       )
    ++ " }"
  | Hole(HEmpty) => "?"
  | Hole(h) => "?(" ++ show_hole(h) ++ ")"
  | Mark(m, e) => "⟦" ++ show(e) ++ " ⚠ " ++ show_mark(m) ++ "⟧"
  | _ => "(" ++ show(t) ++ ")"
  };

/* every mark in a typed term, outermost first */
let marks = (t: t): list(mark) =>
  List.rev(
    fold(
      (acc, t) =>
        switch (t) {
        | Mark(m, _) => [m, ...acc]
        | _ => acc
        },
      [],
      t,
    ),
  );

/* every hole in a term */
let holes = (t: t): list(hole) =>
  List.rev(
    fold(
      (acc, t) =>
        switch (t) {
        | Hole(h) => [h, ...acc]
        | _ => acc
        },
      [],
      t,
    ),
  );
