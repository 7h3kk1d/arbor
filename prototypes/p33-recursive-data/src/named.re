/* Named AST — the name-preserving core. Syntax tree -> Named is `desugar`.
 *
 * All sugar is gone: parentheses, multi-parameter lambdas, `let f x = …`,
 * infix, operator sections and list literals each have exactly one core
 * form. Binder names and free-variable names are kept, so α-variants are
 * still distinct here; they converge at linked (de Bruijn). This is the level
 * the resolver and linker read, because they need the free names.
 *
 *   \x y. e             ~> Lam(x, _, Lam(y, _, e))
 *   let f x : T = e in b ~> Let(f, Asc(Lam(x, _, e), T), b)
 *   a + b, (+) a b      ~> App(App(Prim(Add), a), b)
 *   a :: b, [a, b]      ~> Cons(a, b), Cons(a, Cons(b, Nil))
 *   `Tag e              ~> Inj(Tag, e)
 *   (e)                 ~> e
 *
 * Types keep their names too. A type name is resolved at link time: a type
 * variable, a struct's or sig's own type member, or a builtin. `M.t` names
 * a type member of the module `M`, and `M` is an ordinary term name: free
 * (a namespace name, resolved and wired like any other) or bound by an
 * enclosing `open … as M`. So a term's free names include the module names
 * its types mention. */

type ty =
  | TName(string)
  | TPath(string, string)
  | TUnknown
  | TArrow(ty, ty)
  | TList(ty)
  | TRecord(list((string, ty)))
  | TVariant(list((string, ty)))
  | TForall(string, ty)
  | TSig(list((string, scomp)))
and scomp =
  | SOpaque
  | SManifest(ty)
  | SVal(ty);

type t =
  | Var(string)
  | Lam(string, option(ty), t)
  | App(t, t)
  | TLam(string, t)
  | TApp(t, ty)
  | Nat(int)
  | Bool(bool)
  | Text(string)
  | Prim(Prim.t)
  | Nil
  | Cons(t, t)
  | If(t, t, t)
  | Let(string, t, t)
  | LetRec(string, ty, t, t)
  | Asc(t, ty)
  | Record(list((string, t)))
  | Proj(t, string)
  | Inj(string, t)
  | Case(t, list((string, string, t)))
  | ListCase(t, t, (string, string, t))
  | Struct(list(member))
  | Seal(t, ty)
  | Open(t, string, t)
  | Hole
  /* p32: a check. `expect a == b` is Expect(k, (==) a b), `expect e` is
     Expect(k, e); k numbers the term's checks in source order */
  | Expect(int, t)
and member =
  | MType(string, ty)
  | MVal(string, t);

exception Desugar(string);

/* ---- desugaring ------------------------------------------------------- */

let unquote = (s: string): string => {
  let b = Buffer.create(String.length(s));
  let n = String.length(s);
  let i = ref(1);
  while (i^ < n - 1) {
    switch (s.[i^]) {
    | '\\' when i^ + 1 < n - 1 =>
      Buffer.add_char(
        b,
        switch (s.[i^ + 1]) {
        | 'n' => '\n'
        | 't' => '\t'
        | c => c
        },
      );
      i := i^ + 2;
    | c =>
      Buffer.add_char(b, c);
      incr(i);
    };
  };
  Buffer.contents(b);
};

let atom =
  fun
  | Stree.Atom(s) => s
  | t => raise(Desugar("expected a name, found " ++ Stree.show(t)));

/* a tag as written: `Some */
let tag = t => {
  let s = atom(t);
  String.length(s) > 0 && s.[0] == '`' ? String.sub(s, 1, String.length(s) - 1) : s;
};

let rec ty_of = (t: Stree.t): ty =>
  switch (t) {
  | Stree.Node("tname", [a]) => TName(atom(a))
  | Stree.Node("tpath", [m, l]) => TPath(atom(m), atom(l))
  | Stree.Node("tunknown", []) => TUnknown
  | Stree.Node("tarrow", [a, b]) => TArrow(ty_of(a), ty_of(b))
  | Stree.Node("tlist", [a]) => TList(ty_of(a))
  | Stree.Node("tparen", [a]) => ty_of(a)
  | Stree.Node("trecord", fs) =>
    TRecord(
      List.map(
        fun
        | Stree.Node("tfield", [l, a]) => (atom(l), ty_of(a))
        | x => raise(Desugar("bad field " ++ Stree.show(x))),
        fs,
      ),
    )
  | Stree.Node("tvariant", ts) =>
    TVariant(
      List.map(
        fun
        | Stree.Node("ttag", [l, a]) => (atom(l), ty_of(a))
        | x => raise(Desugar("bad tag " ++ Stree.show(x))),
        ts,
      ),
    )
  | Stree.Node("tforall", kids) =>
    switch (List.rev(kids)) {
    | [body, ...vs] =>
      List.fold_left((acc, v) => TForall(atom(v), acc), ty_of(body), vs)
    | [] => raise(Desugar("empty forall"))
    }
  | Stree.Node("tsig", cs) =>
    TSig(
      List.map(
        fun
        | Stree.Node("sopaque", [x]) => (atom(x), SOpaque)
        | Stree.Node("smanifest", [x, a]) => (atom(x), SManifest(ty_of(a)))
        | Stree.Node("sval", [x, a]) => (atom(x), SVal(ty_of(a)))
        | x => raise(Desugar("bad sig component " ++ Stree.show(x))),
        cs,
      ),
    )
  | _ => raise(Desugar("not a type: " ++ Stree.show(t)))
  };

let binder =
  fun
  | Stree.Node("bind", [x]) => (atom(x), None)
  | Stree.Node("bind", [x, a]) => (atom(x), Some(ty_of(a)))
  | t => raise(Desugar("bad binder " ++ Stree.show(t)));

let lams = (bs, body) =>
  List.fold_right(((x, a), acc) => Lam(x, a, acc), bs, body);

let binop = (o, a, b) =>
  o == Prim.Cons ? Cons(a, b) : App(App(Prim(o), a), b);

let rec of_stree = (t: Stree.t): t =>
  switch (t) {
  | Stree.Node("var", [x]) => Var(atom(x))
  | Stree.Node("nat", [n]) => Nat(int_of_string(atom(n)))
  | Stree.Node("text", [s]) => Text(unquote(atom(s)))
  | Stree.Node("bool", [b]) => Bool(atom(b) == "true")
  | Stree.Node("hole", []) => Hole
  | Stree.Node("inj", [t]) => Lam("x", None, Inj(tag(t), Var("x")))
  | Stree.Node("op", [o]) =>
    switch (atom(o)) {
    | "::" => Lam("x", None, Lam("xs", None, Cons(Var("x"), Var("xs"))))
    | sym =>
      switch (
        List.find_opt(
          p => Prim.symbol(p) == sym,
          [Prim.Add, Prim.Sub, Prim.Mul, Prim.Eq, Prim.Lt, Prim.Concat],
        )
      ) {
      | Some(p) => Prim(p)
      | None => raise(Desugar("unknown operator " ++ sym))
      }
    }
  | Stree.Node("paren", [e]) => of_stree(e)
  | Stree.Node("asc", [e, a]) => Asc(of_stree(e), ty_of(a))
  | Stree.Node("lam", kids) =>
    switch (List.rev(kids)) {
    | [body, ...bs] => lams(List.rev_map(binder, bs), of_stree(body))
    | [] => raise(Desugar("empty lambda"))
    }
  | Stree.Node("tlam", kids) =>
    switch (List.rev(kids)) {
    | [body, ...vs] => List.fold_left((acc, v) => TLam(atom(v), acc), of_stree(body), vs)
    | [] => raise(Desugar("empty type abstraction"))
    }
  /* `Tag e applies the constructor directly */
  | Stree.Node("app", [Stree.Node("inj", [t]), a]) => Inj(tag(t), of_stree(a))
  | Stree.Node("app", [f, a]) => App(of_stree(f), of_stree(a))
  | Stree.Node("tapp", [f, a]) => TApp(of_stree(f), ty_of(a))
  | Stree.Node("infix", [a, o, b]) =>
    let sym = atom(o);
    let p =
      List.find(
        p => Prim.symbol(p) == sym,
        [Prim.Add, Prim.Sub, Prim.Mul, Prim.Eq, Prim.Lt, Prim.Concat, Prim.Cons],
      );
    binop(p, of_stree(a), of_stree(b));
  | Stree.Node(("let" | "letrec") as kind, [f, Stree.Node("params", ps), ann, e, b]) =>
    let f = atom(f);
    let rhs = lams(List.map(binder, ps), of_stree(e));
    switch (kind, ann) {
    | ("let", Stree.Node("noann", [])) => Let(f, rhs, of_stree(b))
    | ("let", Stree.Node("ann", [a])) => Let(f, Asc(rhs, ty_of(a)), of_stree(b))
    | (_, Stree.Node("ann", [a])) => LetRec(f, ty_of(a), rhs, of_stree(b))
    | _ => LetRec(f, TUnknown, rhs, of_stree(b))
    };
  | Stree.Node("if", [c, a, b]) => If(of_stree(c), of_stree(a), of_stree(b))
  | Stree.Node("list", es) => List.fold_right((e, acc) => Cons(of_stree(e), acc), es, Nil)
  | Stree.Node("record", fs) =>
    Record(
      List.map(
        fun
        | Stree.Node("field", [l, e]) => (atom(l), of_stree(e))
        | x => raise(Desugar("bad field " ++ Stree.show(x))),
        fs,
      ),
    )
  | Stree.Node("proj", [e, l]) => Proj(of_stree(e), atom(l))
  | Stree.Node("case", [s, ...arms]) =>
    let s = of_stree(s);
    switch (arms) {
    | [Stree.Node("arm_tag", _), ..._] =>
      Case(
        s,
        List.map(
          fun
          | Stree.Node("arm_tag", [t, x, body]) => (tag(t), atom(x), of_stree(body))
          | _ => raise(Desugar("a case mixes `tag arms with list arms")),
          arms,
        ),
      )
    | _ =>
      let nil = ref(None);
      let cons = ref(None);
      List.iter(
        fun
        | Stree.Node("arm_nil", [body]) => nil := Some(of_stree(body))
        | Stree.Node("arm_cons", [x, xs, body]) => cons := Some((atom(x), atom(xs), of_stree(body)))
        | _ => raise(Desugar("a case mixes `tag arms with list arms")),
        arms,
      );
      switch (nil^, cons^) {
      | (Some(n), Some(c)) => ListCase(s, n, c)
      | _ => raise(Desugar("a list case needs one [] arm and one x :: xs arm"))
      };
    };
  | Stree.Node("struct", ms) =>
    Struct(
      List.map(
        fun
        | Stree.Node("mtype", [x, a]) => MType(atom(x), ty_of(a))
        | Stree.Node("mval", [x, Stree.Node("noann", []), e]) => MVal(atom(x), of_stree(e))
        | Stree.Node("mval", [x, Stree.Node("ann", [a]), e]) =>
          MVal(atom(x), Asc(of_stree(e), ty_of(a)))
        | x => raise(Desugar("bad member " ++ Stree.show(x))),
        ms,
      ),
    )
  | Stree.Node("seal", [e, a]) => Seal(of_stree(e), ty_of(a))
  | Stree.Node("open", [e, m, b]) => Open(of_stree(e), atom(m), of_stree(b))
  | Stree.Node("expect", [k, e]) => Expect(int_of_string(atom(k)), of_stree(e))
  | _ => raise(Desugar("cannot desugar " ++ Stree.show(t)))
  };

/* p32: number the checks in source order, on the syntax tree (whose
   preorder is the CST's, so a check's number finds its `expect` in the
   text). Desugaring may reorder (a list case's arms), so this runs first. */
let number_expects = (t: Stree.t): Stree.t => {
  let n = ref(0);
  let rec go = (t: Stree.t): Stree.t =>
    switch (t) {
    | Stree.Atom(_) => t
    | Stree.Node("expect", [e]) =>
      let k = n^;
      incr(n);
      Stree.Node("expect", [Stree.Atom(string_of_int(k)), go(e)]);
    | Stree.Node(kind, kids) => Stree.Node(kind, seq(kids))
    }
  and seq = l =>
    switch (l) {
    | [] => []
    | [x, ...r] =>
      let x = go(x);
      [x, ...seq(r)];
    };
  go(t);
};

let of_stree = t => of_stree(number_expects(t));

/* ---- free names --------------------------------------------------------- */

/* Free names in order of first occurrence, left to right. A module name in a
   type path counts: `Counter.t` uses `Counter`. */
let fold_free = (f: (string, 'a) => 'a, init: 'a, t: t): 'a => {
  let acc = ref(init);
  let use = (bound, x) =>
    if (!List.mem(x, bound)) {
      acc := f(x, acc^);
    };
  let rec ty = (bound, a) =>
    switch (a) {
    | TPath(m, _) => use(bound, m)
    | TName(_)
    | TUnknown => ()
    | TArrow(a, b) =>
      ty(bound, a);
      ty(bound, b);
    | TList(a)
    | TForall(_, a) => ty(bound, a)
    | TRecord(fs)
    | TVariant(fs) => List.iter(((_, a)) => ty(bound, a), fs)
    | TSig(cs) =>
      List.iter(
        ((_, c)) =>
          switch (c) {
          | SOpaque => ()
          | SManifest(a)
          | SVal(a) => ty(bound, a)
          },
        cs,
      )
    };
  let rec go = (bound, t) =>
    switch (t) {
    | Var(x) => use(bound, x)
    | Lam(x, a, b) =>
      Option.iter(ty(bound), a);
      go([x, ...bound], b);
    | App(a, b)
    | Cons(a, b) =>
      go(bound, a);
      go(bound, b);
    | TLam(_, b) => go(bound, b)
    | TApp(e, a)
    | Asc(e, a)
    | Seal(e, a) =>
      go(bound, e);
      ty(bound, a);
    | Nat(_)
    | Bool(_)
    | Text(_)
    | Prim(_)
    | Nil
    | Hole => ()
    | If(c, a, b) =>
      go(bound, c);
      go(bound, a);
      go(bound, b);
    | Let(x, e, b) =>
      go(bound, e);
      go([x, ...bound], b);
    | LetRec(x, a, e, b) =>
      ty(bound, a);
      go([x, ...bound], e);
      go([x, ...bound], b);
    | Record(fs) => List.iter(((_, e)) => go(bound, e), fs)
    | Proj(e, _)
    | Inj(_, e)
    | Expect(_, e) => go(bound, e)
    | Case(s, arms) =>
      go(bound, s);
      List.iter(((_, x, b)) => go([x, ...bound], b), arms);
    | ListCase(s, n, (x, xs, c)) =>
      go(bound, s);
      go(bound, n);
      go([xs, x, ...bound], c);
    | Struct(ms) =>
      ignore(
        List.fold_left(
          (bound, m) =>
            switch (m) {
            | MType(_, a) =>
              ty(bound, a);
              bound;
            | MVal(x, e) =>
              go(bound, e);
              [x, ...bound];
            },
          bound,
          ms,
        ),
      )
    | Open(e, m, b) =>
      go(bound, e);
      go([m, ...bound], b);
    };
  go([], t);
  acc^;
};

let free_names = (t: t): list(string) =>
  List.rev(fold_free((x, acc) => List.mem(x, acc) ? acc : [x, ...acc], [], t));

/* Rename the free variables (binders shadow, as in free_names). */
let rename_free = (f: string => string, t: t): t => {
  let rec ty = (bound, a) =>
    switch (a) {
    | TPath(m, l) => List.mem(m, bound) ? a : TPath(f(m), l)
    | TName(_)
    | TUnknown => a
    | TArrow(a, b) => TArrow(ty(bound, a), ty(bound, b))
    | TList(a) => TList(ty(bound, a))
    | TForall(v, a) => TForall(v, ty(bound, a))
    | TRecord(fs) => TRecord(List.map(((l, a)) => (l, ty(bound, a)), fs))
    | TVariant(fs) => TVariant(List.map(((l, a)) => (l, ty(bound, a)), fs))
    | TSig(cs) =>
      TSig(
        List.map(
          ((l, c)) =>
            (
              l,
              switch (c) {
              | SOpaque => SOpaque
              | SManifest(a) => SManifest(ty(bound, a))
              | SVal(a) => SVal(ty(bound, a))
              },
            ),
          cs,
        ),
      )
    };
  let rec go = (bound, t) =>
    switch (t) {
    | Var(x) => List.mem(x, bound) ? t : Var(f(x))
    | Lam(x, a, b) => Lam(x, Option.map(ty(bound), a), go([x, ...bound], b))
    | App(a, b) => App(go(bound, a), go(bound, b))
    | Cons(a, b) => Cons(go(bound, a), go(bound, b))
    | TLam(v, b) => TLam(v, go(bound, b))
    | TApp(e, a) => TApp(go(bound, e), ty(bound, a))
    | Asc(e, a) => Asc(go(bound, e), ty(bound, a))
    | Seal(e, a) => Seal(go(bound, e), ty(bound, a))
    | Nat(_)
    | Bool(_)
    | Text(_)
    | Prim(_)
    | Nil
    | Hole => t
    | If(c, a, b) => If(go(bound, c), go(bound, a), go(bound, b))
    | Let(x, e, b) => Let(x, go(bound, e), go([x, ...bound], b))
    | LetRec(x, a, e, b) => LetRec(x, ty(bound, a), go([x, ...bound], e), go([x, ...bound], b))
    | Record(fs) => Record(List.map(((l, e)) => (l, go(bound, e)), fs))
    | Proj(e, l) => Proj(go(bound, e), l)
    | Inj(l, e) => Inj(l, go(bound, e))
    | Expect(k, e) => Expect(k, go(bound, e))
    | Case(s, arms) =>
      Case(go(bound, s), List.map(((l, x, b)) => (l, x, go([x, ...bound], b)), arms))
    | ListCase(s, n, (x, xs, c)) =>
      ListCase(go(bound, s), go(bound, n), (x, xs, go([xs, x, ...bound], c)))
    | Struct(ms) =>
      let (_, ms) =
        List.fold_left(
          ((bound, acc), m) =>
            switch (m) {
            | MType(x, a) => (bound, [MType(x, ty(bound, a)), ...acc])
            | MVal(x, e) => ([x, ...bound], [MVal(x, go(bound, e)), ...acc])
            },
          (bound, []),
          ms,
        );
      Struct(List.rev(ms));
    | Open(e, m, b) => Open(go(bound, e), m, go([m, ...bound], b))
    };
  go([], t);
};

/* ---- hashing ------------------------------------------------------------ */

let rec put_ty = (p: Hash.token => unit, a: ty): unit => {
  let fields = fs => {
    p(Nat(List.length(fs)));
    List.iter(
      ((l, a)) => {
        p(Text(l));
        put_ty(p, a);
      },
      fs,
    );
  };
  switch (a) {
  | TName(x) =>
    p(Tag(0));
    p(Text(x));
  | TPath(m, l) =>
    p(Tag(1));
    p(Text(m));
    p(Text(l));
  | TUnknown => p(Tag(2))
  | TArrow(a, b) =>
    p(Tag(3));
    put_ty(p, a);
    put_ty(p, b);
  | TList(a) =>
    p(Tag(4));
    put_ty(p, a);
  | TRecord(fs) =>
    p(Tag(5));
    fields(fs);
  | TVariant(fs) =>
    p(Tag(6));
    fields(fs);
  | TForall(v, a) =>
    p(Tag(7));
    p(Text(v));
    put_ty(p, a);
  | TSig(cs) =>
    p(Tag(8));
    p(Nat(List.length(cs)));
    List.iter(
      ((l, c)) => {
        p(Text(l));
        switch (c) {
        | SOpaque => p(Tag(0))
        | SManifest(a) =>
          p(Tag(1));
          put_ty(p, a);
        | SVal(a) =>
          p(Tag(2));
          put_ty(p, a);
        };
      },
      cs,
    );
  };
};

let rec put = (p: Hash.token => unit, t: t): unit => {
  let tag = i => p(Tag(i));
  let txt = s => p(Text(s));
  switch (t) {
  | Var(x) =>
    tag(0);
    txt(x);
  | Lam(x, a, b) =>
    tag(1);
    txt(x);
    switch (a) {
    | None => tag(0)
    | Some(a) =>
      tag(1);
      put_ty(p, a);
    };
    put(p, b);
  | App(f, a) =>
    tag(2);
    put(p, f);
    put(p, a);
  | Nat(n) =>
    tag(3);
    p(Nat(n));
  | Prim(o) =>
    tag(4);
    p(Tag(Prim.tag(o)));
  | If(c, a, b) =>
    tag(5);
    put(p, c);
    put(p, a);
    put(p, b);
  | TLam(v, b) =>
    tag(6);
    txt(v);
    put(p, b);
  | TApp(e, a) =>
    tag(7);
    put(p, e);
    put_ty(p, a);
  | Bool(b) =>
    tag(8);
    tag(b ? 1 : 0);
  | Text(s) =>
    tag(9);
    txt(s);
  | Nil => tag(10)
  | Cons(a, b) =>
    tag(11);
    put(p, a);
    put(p, b);
  | Let(x, e, b) =>
    tag(12);
    txt(x);
    put(p, e);
    put(p, b);
  | LetRec(x, a, e, b) =>
    tag(13);
    txt(x);
    put_ty(p, a);
    put(p, e);
    put(p, b);
  | Asc(e, a) =>
    tag(14);
    put(p, e);
    put_ty(p, a);
  | Record(fs) =>
    tag(15);
    p(Nat(List.length(fs)));
    List.iter(
      ((l, e)) => {
        txt(l);
        put(p, e);
      },
      fs,
    );
  | Proj(e, l) =>
    tag(16);
    put(p, e);
    txt(l);
  | Inj(l, e) =>
    tag(17);
    txt(l);
    put(p, e);
  | Case(s, arms) =>
    tag(18);
    put(p, s);
    p(Nat(List.length(arms)));
    List.iter(
      ((l, x, b)) => {
        txt(l);
        txt(x);
        put(p, b);
      },
      arms,
    );
  | ListCase(s, n, (x, xs, c)) =>
    tag(19);
    put(p, s);
    put(p, n);
    txt(x);
    txt(xs);
    put(p, c);
  | Struct(ms) =>
    tag(20);
    p(Nat(List.length(ms)));
    List.iter(
      fun
      | MType(x, a) => {
          tag(0);
          txt(x);
          put_ty(p, a);
        }
      | MVal(x, e) => {
          tag(1);
          txt(x);
          put(p, e);
        },
      ms,
    );
  | Seal(e, a) =>
    tag(21);
    put(p, e);
    put_ty(p, a);
  | Open(e, m, b) =>
    tag(22);
    put(p, e);
    txt(m);
    put(p, b);
  | Hole => tag(23)
  | Expect(k, e) =>
    tag(24);
    p(Nat(k));
    put(p, e);
  };
};

/* ---- printing -------------------------------------------------------------

   Printed in prefix form on purpose: the point of this level is that the
   operators are gone, so the printout should not put them back. */

let rec show_ty = (a: ty): string =>
  switch (a) {
  | TArrow(a, b) => show_ty_atom(a) ++ " -> " ++ show_ty(b)
  | TForall(v, b) => "forall " ++ v ++ ". " ++ show_ty(b)
  | _ => show_ty_atom(a)
  }
and show_ty_atom = a =>
  switch (a) {
  | TName(x) => x
  | TPath(m, l) => m ++ "." ++ l
  | TUnknown => "?"
  | TList(a) => "[" ++ show_ty(a) ++ "]"
  | TRecord(fs) =>
    "{" ++ String.concat(", ", List.map(((l, a)) => l ++ ": " ++ show_ty(a), fs)) ++ "}"
  | TVariant(fs) =>
    "<" ++ String.concat(" | ", List.map(((l, a)) => l ++ ": " ++ show_ty(a), fs)) ++ ">"
  | TSig(cs) =>
    "sig { "
    ++ String.concat(
         ", ",
         List.map(
           ((l, c)) =>
             switch (c) {
             | SOpaque => "type " ++ l
             | SManifest(a) => "type " ++ l ++ " = " ++ show_ty(a)
             | SVal(a) => l ++ ": " ++ show_ty(a)
             },
           cs,
         ),
       )
    ++ " }"
  | TArrow(_)
  | TForall(_) => "(" ++ show_ty(a) ++ ")"
  };

let rec show = (t: t): string =>
  switch (t) {
  | Lam(x, None, b) => "\\" ++ x ++ ". " ++ show(b)
  | Lam(x, Some(a), b) => "\\" ++ x ++ ": " ++ show_ty(a) ++ ". " ++ show(b)
  | TLam(v, b) => "/\\" ++ v ++ ". " ++ show(b)
  | If(c, a, b) => "if " ++ show(c) ++ " then " ++ show(a) ++ " else " ++ show(b)
  | Let(x, e, b) => "let " ++ x ++ " = " ++ show(e) ++ " in " ++ show(b)
  | LetRec(x, a, e, b) =>
    "let rec " ++ x ++ " : " ++ show_ty(a) ++ " = " ++ show(e) ++ " in " ++ show(b)
  | Case(s, arms) =>
    "case "
    ++ show(s)
    ++ " of { "
    ++ String.concat(" | ", List.map(((l, x, b)) => "`" ++ l ++ " " ++ x ++ " -> " ++ show(b), arms))
    ++ " }"
  | ListCase(s, n, (x, xs, c)) =>
    "case " ++ show(s) ++ " of { [] -> " ++ show(n) ++ " | " ++ x ++ " :: " ++ xs ++ " -> " ++ show(c) ++ " }"
  | Open(e, m, b) => "open " ++ show(e) ++ " as " ++ m ++ " in " ++ show(b)
  | Expect(_, e) => "expect " ++ show(e)
  | Seal(e, a) => show_app(e) ++ " :> " ++ show_ty(a)
  | App(_)
  | TApp(_)
  | Cons(_)
  | Inj(_) => show_app(t)
  | _ => show_atom(t)
  }
and show_app = t =>
  switch (t) {
  | App(f, a) => show_app(f) ++ " " ++ show_atom(a)
  | TApp(f, a) => show_app(f) ++ " @" ++ show_ty_atom(a)
  | Cons(a, b) => "cons " ++ show_atom(a) ++ " " ++ show_atom(b)
  | Inj(l, e) => "`" ++ l ++ " " ++ show_atom(e)
  | _ => show_atom(t)
  }
and show_atom = t =>
  switch (t) {
  | Var(x) => x
  | Nat(n) => string_of_int(n)
  | Bool(b) => b ? "true" : "false"
  | Text(s) => "\"" ++ String.escaped(s) ++ "\""
  | Nil => "[]"
  | Hole => "?"
  | Prim(o) => "(" ++ Prim.symbol(o) ++ ")"
  | Asc(e, a) => "(" ++ show(e) ++ " : " ++ show_ty(a) ++ ")"
  | Record(fs) =>
    "{" ++ String.concat(", ", List.map(((l, e)) => l ++ " = " ++ show(e), fs)) ++ "}"
  | Proj(e, l) => show_atom(e) ++ "." ++ l
  | Struct(ms) =>
    "struct { "
    ++ String.concat(
         ", ",
         List.map(
           fun
           | MType(x, a) => "type " ++ x ++ " = " ++ show_ty(a)
           | MVal(x, e) => x ++ " = " ++ show(e),
           ms,
         ),
       )
    ++ " }"
  | _ => "(" ++ show(t) ++ ")"
  };
