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
  | TCon(string, list(ty)) /* p33: a declared type applied, `Tree Int` */
  | TPath(string, string)
  | TPathCon(string, string, list(ty)) /* p37: an abstract type constructor applied, `M.map k v` */
  | TUnknown
  | TArrow(ty, ty)
  | TList(ty)
  | TRecord(list((string, ty)))
  | TVariant(list((string, ty)))
  | TForall(string, ty)
  | TSig(list((string, scomp)))
and scomp =
  | SOpaque(list(string)) /* p37: its parameters */
  | SManifest(list(string), ty)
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
  /* p33: a type declaration (a whole entry): its own name (bound in its
     fields, for recursion), its parameters, its constructors and their
     fields. `type Tree a = Leaf | Node (Tree a) a (Tree a)` */
  | Decl(string, list(string), list((string, list(ty))))
  /* p36: `type alias Dict v = [{key: Int, value: v}]`: its name (bound in the
     body only to be refused: an alias cannot refer to itself), parameters, body */
  | Alias(string, list(string), ty)
  | Update(t, list((string, t))) /* p33: { e with l = e, … } */
  | Builtin(string) /* p33: #length, #slice, #showInt, #compareText */
and member =
  | MType(string, list(string), ty) /* p37: its parameters */
  | MVal(string, t);

exception Desugar(string);

/* ---- desugaring ------------------------------------------------------- */

let unquote = (s: string): string => {
  let b = Buffer.create(String.length(s));
  let n = String.length(s);
  let i = ref(1);
  while (i^ < n - 1) {
    switch (s.[i^]) {
    /* phase 9: \r \b \f \0 \xHH (any byte); before, every escape but \n and
       \t became its bare letter, so "\r" was "r" and a CSV printer and its
       tests agreed on the wrong value */
    | '\\' when i^ + 3 < n - 1 && s.[i^ + 1] == 'x' && int_of_string_opt("0x" ++ String.sub(s, i^ + 2, 2)) != None =>
      Buffer.add_char(b, Char.chr(int_of_string("0x" ++ String.sub(s, i^ + 2, 2))));
      i := i^ + 4;
    | '\\' when i^ + 1 < n - 1 =>
      Buffer.add_char(
        b,
        switch (s.[i^ + 1]) {
        | 'n' => '\n'
        | 't' => '\t'
        | 'r' => '\r'
        | 'b' => '\b'
        | 'f' => '\012'
        | '0' => '\000'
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
  | Stree.Node("tcon", [Stree.Node("tname", [h]), ...args]) => TCon(atom(h), List.map(ty_of, args))
  | Stree.Node("tcon", [Stree.Node("tpath", [m, l]), ...args]) => TPathCon(atom(m), atom(l), List.map(ty_of, args))
  | Stree.Node("tcon", _) => raise(Desugar("only a declared type's name can be applied to types"))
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
        | Stree.Node("sopaque", [x]) => (atom(x), SOpaque([]))
        | Stree.Node("sopaque", [x, Stree.Node("tparams", ps)]) => (atom(x), SOpaque(List.map(atom, ps)))
        | Stree.Node("smanifest", [x, a]) => (atom(x), SManifest([], ty_of(a)))
        | Stree.Node("smanifest", [x, Stree.Node("tparams", ps), a]) => (atom(x), SManifest(List.map(atom, ps), ty_of(a)))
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
  /* after phase 8: a float literal is the built-in that reads it, so no
     level below the text needs a float node */
  | Stree.Node("float", [f]) => App(Builtin("floatLit"), Text(atom(f)))
  | Stree.Node("text", [s]) =>
    let raw = atom(s);
    Text(Datafile.is_data(raw) ? Datafile.bytes(raw) : unquote(raw));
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
          [Prim.Add, Prim.Sub, Prim.Mul, Prim.Div, Prim.Mod, Prim.Eq, Prim.Lt, Prim.Concat, Prim.FAdd, Prim.FSub, Prim.FMul, Prim.FDiv, Prim.FLt],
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
  /* after phase 8: sugar over if, < and == */
  | Stree.Node("infix", [a, o, b]) when List.mem(atom(o), ["&&", "||", ">", ">=", "<=", "!=", ">.", ">=.", "<=."]) =>
    let (a, b) = (of_stree(a), of_stree(b));
    let lt = (p, x, y) => App(App(Prim(p), x), y);
    let not_ = c => If(c, Bool(false), Bool(true));
    switch (atom(o)) {
    | "&&" => If(a, b, Bool(false))
    | "||" => If(a, Bool(true), b)
    | ">" => lt(Prim.Lt, b, a)
    | ">=" => not_(lt(Prim.Lt, a, b))
    | "<=" => not_(lt(Prim.Lt, b, a))
    | "!=" => not_(lt(Prim.Eq, a, b))
    | ">." => lt(Prim.FLt, b, a)
    | ">=." => not_(lt(Prim.FLt, a, b))
    | _ => not_(lt(Prim.FLt, b, a)) /* <=. */
    };
  /* after phase 8: let rec f1 = e1 and … fn = en in body. With no rec group
     below the syntax tree, the textbook encoding: for i from n down to 2,
     %and_fi = \f1 … f(i-1). let rec fi = ei in fi, where ei sees each later
     fj as %and_fj applied to the ones before it; then let rec f1 = e1, and
     the body, see f2 … fn the same way. Each fi stays monomorphic inside the
     group, as in ML. */
  | Stree.Node("letrecs", kids) =>
    let rec split = (acc, l) =>
      switch (l) {
      | [body] => (List.rev(acc), body)
      | [b, ...rest] => split([b, ...acc], rest)
      | [] => raise(Desugar("an empty let rec"))
      };
    let (bindings, body) = split([], kids);
    let bs =
      List.map(
        fun
        | Stree.Node("binding", [f, Stree.Node("params", ps), ann, e]) => {
            let ty =
              switch (ann) {
              | Stree.Node("ann", [a]) => ty_of(a)
              | _ => TUnknown
              };
            (atom(f), ty, lams(List.map(binder, ps), of_stree(e)));
          }
        | x => raise(Desugar("bad binding " ++ Stree.show(x))),
        bindings,
      );
    let names = List.map(((f, _, _)) => f, bs);
    let hidden = f => "%and_" ++ f;
    let n = List.length(bs);
    /* inside binding i (1-based) or the body (i = 1, after f1): bind each
       later fj, j > i, to %and_fj f1 … f(j-1) */
    let later = (i, e) =>
      List.fold_right(
        ((j, f), acc) =>
          j > i
            ? Let(f, List.fold_left((g, k) => App(g, Var(k)), Var(hidden(f)), List.filteri((k, _) => k < j - 1, names)), acc)
            : acc,
        List.mapi((k, f) => (k + 1, f), names),
        e,
      );
    /* under the lambdas of a binding, so the later functions are built per call */
    let rec under = (e, k) =>
      switch (e) {
      | Lam(x, t, b) => Lam(x, t, under(b, k))
      | TLam(a, b) => TLam(a, under(b, k))
      | e => k(e)
      };
    let (f1, t1, e1) = List.hd(bs);
    let core = LetRec(f1, t1, under(e1, later(1)), later(1, of_stree(body)));
    List.fold_left(
      (acc, (i, (f, t, e))) =>
        i < 2
          ? acc
          : Let(
              hidden(f),
              List.fold_right(
                (k, b) => Lam(k, None, b),
                List.filteri((k, _) => k < i - 1, names),
                LetRec(f, t, under(e, later(i)), Var(f)),
              ),
              acc,
            ),
      core,
      List.mapi((k, b) => (k + 1, b), bs),
    )
    |> (x => {
          ignore(n);
          x;
        });
  | Stree.Node("infix", [a, o, b]) =>
    let sym = atom(o);
    let p =
      List.find(
        p => Prim.symbol(p) == sym,
        [Prim.Add, Prim.Sub, Prim.Mul, Prim.Div, Prim.Mod, Prim.Eq, Prim.Lt, Prim.Concat, Prim.Cons, Prim.FAdd, Prim.FSub, Prim.FMul, Prim.FDiv, Prim.FLt],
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
    let tagged =
      List.exists(
        fun
        | Stree.Node("arm_tag" | "arm_ctor", _) => true
        | _ => false,
        arms,
      )
      || arms != []
      && List.for_all(
           fun
           | Stree.Node("arm_any", _) => true
           | _ => false,
           arms,
         );
    switch (arms) {
    | _ when tagged =>
      Case(
        s,
        List.map(
          fun
          | Stree.Node("arm_tag", [t, x, body]) => (tag(t), atom(x), of_stree(body))
          /* p36: the default arm, label "_", binds the whole scrutinee under
             a name that cannot be written */
          | Stree.Node("arm_any", [body]) => ("_", "%_", of_stree(body))
          /* p33: `Node l x r -> b` is the tag arm `Node p -> let l = p._0
             in …`; the payload's name cannot be written, so nothing
             captures it. A qualifier (`Tree.Node`) is dropped: the
             scrutinee's type says which declaration it is. */
          | Stree.Node("arm_ctor", [c, ...rest]) => {
            let c =
              switch (c) {
              | Stree.Node("qctor", [_, k]) => atom(k)
              | c => atom(c)
              };
            switch (List.rev(rest)) {
            | [body, ...rxs] =>
              let xs = List.rev_map(atom, rxs);
              let p = "%" ++ c;
              let body =
                List.fold_right(
                  ((i, x), acc) => Let(x, Proj(Var(p), "_" ++ string_of_int(i)), acc),
                  List.mapi((i, x) => (i, x), xs),
                  of_stree(body),
                );
              (c, p, body);
            | [] => raise(Desugar("an arm with no body"))
            };
          }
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
        | Stree.Node("mtype", [x, a]) => MType(atom(x), [], ty_of(a))
        | Stree.Node("mtype", [x, Stree.Node("tparams", ps), a]) => MType(atom(x), List.map(atom, ps), ty_of(a))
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
  | Stree.Node("alias", [name, Stree.Node("tparams", ps), body]) => Alias(atom(name), List.map(atom, ps), ty_of(body))
  | Stree.Node("decl", [name, Stree.Node("tparams", ps), ...ctors]) =>
    Decl(
      atom(name),
      List.map(atom, ps),
      List.map(
        fun
        | Stree.Node("ctor", [c, ...fields]) => (atom(c), List.map(ty_of, fields))
        | x => raise(Desugar("bad constructor " ++ Stree.show(x))),
        ctors,
      ),
    )
  | Stree.Node("update", [e, ...fs]) =>
    Update(
      of_stree(e),
      List.map(
        fun
        | Stree.Node("field", [l, e]) => (atom(l), of_stree(e))
        | x => raise(Desugar("bad field " ++ Stree.show(x))),
        fs,
      ),
    )
  | Stree.Node("builtin", [b]) =>
    let b = atom(b);
    Builtin(String.length(b) > 0 && b.[0] == '#' ? String.sub(b, 1, String.length(b) - 1) : b)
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
   type path counts: `Counter.t` uses `Counter`. p33: so does a declared
   type's name (`Tree` in `Tree Int`), unless it is a type variable, a
   type member in scope, a declaration's own name or parameter, or built in.
   `tb` is the type names in scope. */
let builtin_types = ["Int", "Float", "Bool", "Text", "Test"];

let sig_type_names = cs =>
  List.filter_map(
    ((l, c)) =>
      switch (c) {
      | SOpaque(_)
      | SManifest(_) => Some(l)
      | SVal(_) => None
      },
    cs,
  );

let fold_free = (f: (string, 'a) => 'a, init: 'a, t: t): 'a => {
  let acc = ref(init);
  let use = (bound, x) =>
    if (!List.mem(x, bound)) {
      acc := f(x, acc^);
    };
  let use_ty = (bound, tb, x) =>
    if (!List.mem(x, tb) && !List.mem(x, builtin_types)) {
      use(bound, x);
    };
  let rec ty = (bound, tb, a) =>
    switch (a) {
    | TPath(m, _) => use(bound, m)
    | TPathCon(m, _, args) =>
      use(bound, m);
      List.iter(ty(bound, tb), args);
    | TName(x) => use_ty(bound, tb, x)
    | TCon(x, args) =>
      use_ty(bound, tb, x);
      List.iter(ty(bound, tb), args);
    | TUnknown => ()
    | TArrow(a, b) =>
      ty(bound, tb, a);
      ty(bound, tb, b);
    | TList(a) => ty(bound, tb, a)
    | TForall(v, a) => ty(bound, [v, ...tb], a)
    | TRecord(fs)
    | TVariant(fs) => List.iter(((_, a)) => ty(bound, tb, a), fs)
    | TSig(cs) =>
      let tb = sig_type_names(cs) @ tb;
      List.iter(
        ((_, c)) =>
          switch (c) {
          | SOpaque(_) => ()
          | SManifest(ps, a) => ty(bound, ps @ tb, a)
          | SVal(a) => ty(bound, tb, a)
          },
        cs,
      );
    };
  let rec go = (bound, tb, t) =>
    switch (t) {
    | Var(x) => use(bound, x)
    | Lam(x, a, b) =>
      Option.iter(ty(bound, tb), a);
      go([x, ...bound], tb, b);
    | App(a, b)
    | Cons(a, b) =>
      go(bound, tb, a);
      go(bound, tb, b);
    | TLam(v, b) => go(bound, [v, ...tb], b)
    | TApp(e, a)
    | Asc(e, a)
    | Seal(e, a) =>
      go(bound, tb, e);
      ty(bound, tb, a);
    | Nat(_)
    | Bool(_)
    | Text(_)
    | Prim(_)
    | Nil
    | Hole
    | Builtin(_) => ()
    | If(c, a, b) =>
      go(bound, tb, c);
      go(bound, tb, a);
      go(bound, tb, b);
    | Let(x, e, b) =>
      go(bound, tb, e);
      go([x, ...bound], tb, b);
    | LetRec(x, a, e, b) =>
      ty(bound, tb, a);
      go([x, ...bound], tb, e);
      go([x, ...bound], tb, b);
    | Record(fs) => List.iter(((_, e)) => go(bound, tb, e), fs)
    | Update(e, fs) =>
      go(bound, tb, e);
      List.iter(((_, e)) => go(bound, tb, e), fs);
    | Proj(e, _)
    | Inj(_, e)
    | Expect(_, e) => go(bound, tb, e)
    | Case(s, arms) =>
      go(bound, tb, s);
      List.iter(((_, x, b)) => go([x, ...bound], tb, b), arms);
    | ListCase(s, n, (x, xs, c)) =>
      go(bound, tb, s);
      go(bound, tb, n);
      go([xs, x, ...bound], tb, c);
    | Struct(ms) =>
      ignore(
        List.fold_left(
          ((bound, tb), m) =>
            switch (m) {
            | MType(x, ps, a) =>
              ty(bound, ps @ tb, a);
              (bound, [x, ...tb]);
            | MVal(x, e) =>
              go(bound, tb, e);
              ([x, ...bound], tb);
            },
          (bound, tb),
          ms,
        ),
      )
    | Open(e, m, b) =>
      go(bound, tb, e);
      go([m, ...bound], tb, b);
    | Decl(self, params, ctors) =>
      let tb = [self, ...params] @ tb;
      List.iter(((_, fs)) => List.iter(ty(bound, tb), fs), ctors);
    | Alias(self, params, body) => ty(bound, [self, ...params] @ tb, body)
    };
  go([], [], t);
  acc^;
};

let free_names = (t: t): list(string) =>
  List.rev(fold_free((x, acc) => List.mem(x, acc) ? acc : [x, ...acc], [], t));

/* Rename the free variables (binders shadow, as in free_names). */
let rename_free = (f: string => string, t: t): t => {
  let name_ty = (bound, tb, x) =>
    List.mem(x, tb) || List.mem(x, builtin_types) || List.mem(x, bound) ? x : f(x);
  let rec ty = (bound, tb, a) =>
    switch (a) {
    | TPath(m, l) => List.mem(m, bound) ? a : TPath(f(m), l)
    | TPathCon(m, l, args) => TPathCon(List.mem(m, bound) ? m : f(m), l, List.map(ty(bound, tb), args))
    | TName(x) => TName(name_ty(bound, tb, x))
    | TCon(x, args) => TCon(name_ty(bound, tb, x), List.map(ty(bound, tb), args))
    | TUnknown => a
    | TArrow(a, b) => TArrow(ty(bound, tb, a), ty(bound, tb, b))
    | TList(a) => TList(ty(bound, tb, a))
    | TForall(v, a) => TForall(v, ty(bound, [v, ...tb], a))
    | TRecord(fs) => TRecord(List.map(((l, a)) => (l, ty(bound, tb, a)), fs))
    | TVariant(fs) => TVariant(List.map(((l, a)) => (l, ty(bound, tb, a)), fs))
    | TSig(cs) =>
      let tb = sig_type_names(cs) @ tb;
      TSig(
        List.map(
          ((l, c)) =>
            (
              l,
              switch (c) {
              | SOpaque(ps) => SOpaque(ps)
              | SManifest(ps, a) => SManifest(ps, ty(bound, ps @ tb, a))
              | SVal(a) => SVal(ty(bound, tb, a))
              },
            ),
          cs,
        ),
      );
    };
  let rec go = (bound, tb, t) =>
    switch (t) {
    | Var(x) => List.mem(x, bound) ? t : Var(f(x))
    | Lam(x, a, b) => Lam(x, Option.map(ty(bound, tb), a), go([x, ...bound], tb, b))
    | App(a, b) => App(go(bound, tb, a), go(bound, tb, b))
    | Cons(a, b) => Cons(go(bound, tb, a), go(bound, tb, b))
    | TLam(v, b) => TLam(v, go(bound, [v, ...tb], b))
    | TApp(e, a) => TApp(go(bound, tb, e), ty(bound, tb, a))
    | Asc(e, a) => Asc(go(bound, tb, e), ty(bound, tb, a))
    | Seal(e, a) => Seal(go(bound, tb, e), ty(bound, tb, a))
    | Nat(_)
    | Bool(_)
    | Text(_)
    | Prim(_)
    | Nil
    | Hole
    | Builtin(_) => t
    | If(c, a, b) => If(go(bound, tb, c), go(bound, tb, a), go(bound, tb, b))
    | Let(x, e, b) => Let(x, go(bound, tb, e), go([x, ...bound], tb, b))
    | LetRec(x, a, e, b) => LetRec(x, ty(bound, tb, a), go([x, ...bound], tb, e), go([x, ...bound], tb, b))
    | Record(fs) => Record(List.map(((l, e)) => (l, go(bound, tb, e)), fs))
    | Update(e, fs) => Update(go(bound, tb, e), List.map(((l, e)) => (l, go(bound, tb, e)), fs))
    | Proj(e, l) => Proj(go(bound, tb, e), l)
    | Inj(l, e) => Inj(l, go(bound, tb, e))
    | Expect(k, e) => Expect(k, go(bound, tb, e))
    | Case(s, arms) =>
      Case(go(bound, tb, s), List.map(((l, x, b)) => (l, x, go([x, ...bound], tb, b)), arms))
    | ListCase(s, n, (x, xs, c)) =>
      ListCase(go(bound, tb, s), go(bound, tb, n), (x, xs, go([xs, x, ...bound], tb, c)))
    | Struct(ms) =>
      let (_, _, ms) =
        List.fold_left(
          ((bound, tb, acc), m) =>
            switch (m) {
            | MType(x, ps, a) => (bound, [x, ...tb], [MType(x, ps, ty(bound, ps @ tb, a)), ...acc])
            | MVal(x, e) => ([x, ...bound], tb, [MVal(x, go(bound, tb, e)), ...acc])
            },
          (bound, tb, []),
          ms,
        );
      Struct(List.rev(ms));
    | Open(e, m, b) => Open(go(bound, tb, e), m, go([m, ...bound], tb, b))
    | Decl(self, params, ctors) =>
      let tb' = [self, ...params] @ tb;
      Decl(self, params, List.map(((c, fs)) => (c, List.map(ty(bound, tb'), fs)), ctors));
    | Alias(self, params, body) => Alias(self, params, ty(bound, [self, ...params] @ tb, body))
    };
  go([], [], t);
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
  | TCon(x, args) =>
    p(Tag(9));
    p(Text(x));
    p(Nat(List.length(args)));
    List.iter(put_ty(p), args);
  | TPath(m, l) =>
    p(Tag(1));
    p(Text(m));
    p(Text(l));
  | TPathCon(m, l, args) =>
    p(Tag(10));
    p(Text(m));
    p(Text(l));
    p(Nat(List.length(args)));
    List.iter(put_ty(p), args);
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
        /* p37: parameters hash only when there are some, so a
           parameterless member hashes as before */
        let params = ps =>
          if (ps != []) {
            p(Tag(9));
            p(Nat(List.length(ps)));
            List.iter(x => p(Text(x)), ps);
          };
        switch (c) {
        | SOpaque(ps) =>
          p(Tag(0));
          params(ps);
        | SManifest(ps, a) =>
          p(Tag(1));
          params(ps);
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
      | MType(x, ps, a) => {
          tag(0);
          txt(x);
          if (ps != []) {
            tag(9);
            p(Nat(List.length(ps)));
            List.iter(txt, ps);
          };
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
  | Decl(self, params, ctors) =>
    tag(25);
    txt(self);
    p(Nat(List.length(params)));
    List.iter(txt, params);
    p(Nat(List.length(ctors)));
    List.iter(
      ((c, fs)) => {
        txt(c);
        p(Nat(List.length(fs)));
        List.iter(put_ty(p), fs);
      },
      ctors,
    );
  | Alias(self, params, body) =>
    tag(28);
    txt(self);
    p(Nat(List.length(params)));
    List.iter(txt, params);
    put_ty(p, body);
  | Update(e, fs) =>
    tag(26);
    put(p, e);
    p(Nat(List.length(fs)));
    List.iter(
      ((l, e)) => {
        txt(l);
        put(p, e);
      },
      fs,
    );
  | Builtin(b) =>
    tag(27);
    txt(b);
  };
};

/* ---- printing -------------------------------------------------------------

   Printed in prefix form on purpose: the point of this level is that the
   operators are gone, so the printout should not put them back. */

let rec show_ty = (a: ty): string =>
  switch (a) {
  | TArrow(a, b) => show_ty_atom(a) ++ " -> " ++ show_ty(b)
  | TForall(v, b) => "forall " ++ v ++ ". " ++ show_ty(b)
  | TCon(x, args) => x ++ " " ++ String.concat(" ", List.map(show_ty_atom, args))
  | _ => show_ty_atom(a)
  }
and show_ty_atom = a =>
  switch (a) {
  | TName(x) => x
  | TPath(m, l) => m ++ "." ++ l
  | TPathCon(m, l, args) => m ++ "." ++ l ++ " " ++ String.concat(" ", List.map(show_ty, args))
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
             | SOpaque(ps) => "type " ++ String.concat(" ", [l, ...ps])
             | SManifest(ps, a) => "type " ++ String.concat(" ", [l, ...ps]) ++ " = " ++ show_ty(a)
             | SVal(a) => l ++ ": " ++ show_ty(a)
             },
           cs,
         ),
       )
    ++ " }"
  | TArrow(_)
  | TCon(_)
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
  | Alias(self, ps, body) => "type alias " ++ String.concat(" ", [self, ...ps]) ++ " = " ++ show_ty(body)
  | Decl(self, ps, ctors) =>
    "type "
    ++ String.concat(" ", [self, ...ps])
    ++ " = "
    ++ String.concat(" | ", List.map(((c, fs)) => String.concat(" ", [c, ...List.map(show_ty_atom, fs)]), ctors))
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
  | Builtin(b) => "#" ++ b
  | Update(e, fs) =>
    "{" ++ show(e) ++ " with " ++ String.concat(", ", List.map(((l, e)) => l ++ " = " ++ show(e), fs)) ++ "}"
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
           | MType(x, ps, a) => "type " ++ String.concat(" ", [x, ...ps]) ++ " = " ++ show_ty(a)
           | MVal(x, e) => x ++ " = " ++ show(e),
           ms,
         ),
       )
    ++ " }"
  | _ => "(" ++ show(t) ++ ")"
  };
