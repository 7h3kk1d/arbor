/* Code — the compiled level. Typed term -> Code is `compile`.
 *
 * A limited compiler, for a stack machine (`Vm`):
 *
 *   - types are erased: type abstraction and application, ascription and
 *     sealing compile to their body; a struct to a record of its values;
 *     `open` to `let`;
 *   - a marked subterm, a hole, and an unbound name compile to `Hole(why)`,
 *     which yields an indeterminate value only if it is reached;
 *   - closures are converted: each λ becomes a function of the code object
 *     with an explicit capture list, and its body reads its argument and
 *     lets as locals (de Bruijn, so the indices carry over) and everything
 *     else from its captured environment;
 *   - control is structured (`If`, `Case`, `ListCase` hold their branches
 *     as blocks) rather than jumps;
 *   - a ref to another term is `Global(h)` with h the *code hash* of that
 *     term, so code is content-addressed per term: two terms that compile
 *     the same share one code object, and a caller's code changes only when
 *     a callee's code does.
 *
 * One code object per term: `fns` are its functions, `main` its body. */

type src =
  | SLocal(int)
  | SEnv(int)
  | SSelf;

type instr =
  | Local(int)
  | Env(int)
  | Self
  | Global(Hash.t)
  | Nat(int)
  | Bool(bool)
  | Text(string)
  | Nil
  | Closure(int, list(src), bool) /* function index, captures, recursive */
  | Apply
  | Bind /* pop into a new local */
  | Unbind(int)
  | Prim(Prim.t)
  | Cons
  | If(list(instr), list(instr))
  | ListCase(list(instr), list(instr)) /* the cons block has head (1) and tail (0) */
  | Record(list(string)) /* pop one value per label, pushed in this order */
  | Field(string)
  | Inj(string)
  | Case(list((string, list(instr)))) /* each block has the payload as local 0 */
  | Hole(string)
  /* p32: a check, numbered as in its term: pop two values and compare them,
     or pop one Bool */
  | ExpectEq(int)
  | ExpectBool(int)
  /* p33 */
  | Builtin(string, int) /* pop that many arguments, apply the built-in */
  | Update(list(string)) /* pop one value per label, then the record */
  | TypeV;

type t = {
  fns: list(list(instr)),
  main: list(instr),
};

/* ---- free de Bruijn indices -------------------------------------------------- */

module IS = Set.Make(Int);

let rec fv = (t: Linked.t): IS.t => {
  let under = (n, s) => IS.filter_map(i => i >= n ? Some(i - n) : None, s);
  let u = List.fold_left(IS.union, IS.empty);
  switch (t) {
  | Linked.Bound(i) => IS.singleton(i)
  | Linked.Lam(_, b) => under(1, fv(b))
  | Linked.Let(e, b)
  | Linked.Open(e, b) => IS.union(fv(e), under(1, fv(b)))
  | Linked.LetRec(_, e, b) => under(1, IS.union(fv(e), fv(b)))
  | Linked.Case(s, arms) => u([fv(s), ...List.map(((_, b)) => under(1, fv(b)), arms)])
  | Linked.ListCase(s, n, c) => u([fv(s), fv(n), under(2, fv(c))])
  | Linked.Struct(ms) =>
    let (_, acc) =
      List.fold_left(
        ((k, acc), m) =>
          switch (m) {
          | Linked.MVal(_, e) => (k + 1, IS.union(acc, under(k, fv(e))))
          | Linked.MType(_) => (k, acc)
          },
        (0, IS.empty),
        ms,
      );
    acc;
  | Linked.Mark(_) => IS.empty /* compiles to a hole */
  | _ => u(List.map(fv, Linked.kids(t)))
  };
};

/* ---- compilation ------------------------------------------------------------ */

let why_mark = m => Linked.show_mark(m);

/* strip what erases, to see whether a let rec binds a function */
let rec erased_head = (t: Linked.t): Linked.t =>
  switch (t) {
  | Linked.TLam(b)
  | Linked.Gen(_, b)
  | Linked.TApp(b, _)
  | Linked.Asc(b, _)
  | Linked.Seal(b, _) => erased_head(b)
  | _ => t
  };

/* p34: a primitive under erasable wrappers (an inferred type application) */
let prim_of = (t: Linked.t): option(Prim.t) =>
  switch (erased_head(t)) {
  | Linked.Prim(o) => Some(o)
  | _ => None
  };

/* p33: `#b x y`, applied to exactly its arity: Some((b, [x, y])) */
let builtin_spine = (t: Linked.t): option((string, list(Linked.t))) => {
  let rec go = (t, args) =>
    switch (t) {
    | Linked.App(g, a) => go(g, [a, ...args])
    | Linked.Builtin(b) when Builtins.arity(b) == Some(List.length(args)) => Some((b, args))
    | _ => None
    };
  go(t, []);
};

/* `outer(j)`: how this function reaches the j-th variable outside it */
type frame = {
  nlocals: int,
  outer: int => instr,
};

let compile = (~global: Hash.t => Hash.t, ~ctor: (Hash.t, string) => option(int)=(_, _) => None, t: Linked.t): t => {
  let t = Linked.runnable(t);
  let fns = ref([]); /* reversed */
  let add_fn = body => {
    fns := [body, ...fns^];
    List.length(fns^) - 1;
  };
  let bump = (f, n) => {...f, nlocals: f.nlocals + n};
  let src_of = (f, j) =>
    if (j < f.nlocals) {
      SLocal(j);
    } else {
      switch (f.outer(j - f.nlocals)) {
      | Env(p) => SEnv(p)
      | Self => SSelf
      | _ => failwith("capture of a non-variable")
      };
    };
  /* a closure over body `b` (b's index 0 is the parameter); `self_at`: the
     index (in the enclosing scope of the λ) that means the closure itself */
  let rec closure = (f, ~self_at=?, b) => {
    let free = IS.elements(fv(Linked.Lam(None, b)));
    let captured = List.filter(j => Some(j) != self_at, free);
    let pos = j => {
      let rec go = (i, xs) =>
        switch (xs) {
        | [] => failwith("not captured")
        | [x, ..._] when x == j => i
        | [_, ...rest] => go(i + 1, rest)
        };
      go(0, captured);
    };
    let inner = {
      nlocals: 1,
      outer: j => Some(j) == self_at ? Self : Env(pos(j)),
    };
    let body = go(inner, b);
    let fn = add_fn(body);
    (fn, List.map(src_of(f), captured));
  }
  and go = (f: frame, t: Linked.t): list(instr) =>
    switch (t) {
    | Linked.Bound(i) => i < f.nlocals ? [Local(i)] : [f.outer(i - f.nlocals)]
    | Linked.Free(x) => [Hole("unbound " ++ x)]
    | Linked.Ref(h) => [Global(global(h))]
    | Linked.Nat(n) => [Nat(n)]
    | Linked.Bool(b) => [Bool(b)]
    | Linked.Text(s) => [Text(s)]
    | Linked.Nil => [Nil]
    | Linked.Prim(o) =>
      go(
        f,
        Linked.Lam(
          None,
          Linked.Lam(None, Linked.App(Linked.App(Linked.Prim(o), Linked.Bound(1)), Linked.Bound(0))),
        ),
      )
    | Linked.App(Linked.App(Linked.Prim(o), a), b) => go(f, a) @ go(f, b) @ [Prim(o)]
    /* p34: (==) applied at an inferred type (TApp(Prim(Eq), …)) is still
       the primitive, not two closure calls */
    | Linked.App(Linked.App(p, a), b) when prim_of(p) != None =>
      go(f, a) @ go(f, b) @ [Prim(Option.get(prim_of(p)))]
    /* p32: `expect a == b` keeps both sides for the report */
    | Linked.Expect(k, Linked.App(Linked.App(eq, a), b)) when erased_head(eq) == Linked.Prim(Prim.Eq) =>
      go(f, a) @ go(f, b) @ [ExpectEq(k)]
    | Linked.Expect(k, e) => go(f, e) @ [ExpectBool(k)]
    /* p33: a constructor is a function of its fields building the tag */
    | Linked.Proj(Linked.Ref(h), l) when ctor(h, l) != None =>
      let n = Option.get(ctor(h, l));
      let body =
        Linked.Inj(l, Linked.Record(List.init(n, i => ("_" ++ string_of_int(i), Linked.Bound(n - 1 - i)))));
      go(f, List.fold_left((acc, _) => Linked.Lam(None, acc), body, List.init(n, Fun.id)));
    | Linked.Decl(_)
    | Linked.Alias(_) => [TypeV]
    | Linked.Update(e, fs) => go(f, e) @ List.concat_map(((_, x)) => go(f, x), fs) @ [Update(List.map(fst, fs))]
    | Linked.Builtin(b) =>
      /* not applied to all its arguments: eta-expand to the applied form */
      switch (Builtins.arity(b)) {
      | Some(0) => [Builtin(b, 0)]
      | Some(n) =>
        let applied = List.fold_left((acc, i) => Linked.App(acc, Linked.Bound(n - 1 - i)), Linked.Builtin(b), List.init(n, Fun.id));
        go(f, List.fold_left((acc, _) => Linked.Lam(None, acc), applied, List.init(n, Fun.id)));
      | None => [Hole("no built-in #" ++ b)]
      }
    | Linked.App(_) when builtin_spine(t) != None =>
      let (b, args) = Option.get(builtin_spine(t));
      List.concat_map(go(f), args) @ [Builtin(b, List.length(args))]
    | Linked.App(g, a) => go(f, g) @ go(f, a) @ [Apply]
    | Linked.Lam(_, b) =>
      let (fn, caps) = closure(f, b);
      [Closure(fn, caps, false)];
    | Linked.TLam(b)
  | Linked.Gen(_, b)
    | Linked.TApp(b, _)
    | Linked.Asc(b, _)
    | Linked.Seal(b, _) => go(f, b)
    | Linked.Cons(a, b) => go(f, a) @ go(f, b) @ [Cons]
    | Linked.If(c, a, b) => go(f, c) @ [If(go(f, a), go(f, b))]
    | Linked.Let(e, b)
    | Linked.Open(e, b) => go(f, e) @ [Bind] @ go(bump(f, 1), b) @ [Unbind(1)]
    | Linked.LetRec(_, e, b) =>
      let fval =
        switch (erased_head(e)) {
        | Linked.Lam(_, body) =>
          /* the λ sits under the let rec's binder: inside it, index 1 is the
             function itself (0 being its own parameter) */
          let (fn, caps) =
            closure(bump(f, 1), ~self_at=0, body);
          /* captures were computed in the scope that includes the function at
             0; shift them back out to this frame */
          let caps =
            List.map(
              fun
              | SLocal(j) => SLocal(j - 1)
              | s => s,
              caps,
            );
          [Closure(fn, caps, true)];
        | _ =>
          [Hole("let rec: not a function")]
          @ [Bind]
          @ go(bump(f, 1), e)
          @ [Unbind(1)]
        };
      fval @ [Bind] @ go(bump(f, 1), b) @ [Unbind(1)];
    | Linked.Record(fs) => List.concat_map(((_, e)) => go(f, e), fs) @ [Record(List.map(fst, fs))]
    | Linked.Proj(e, l) => go(f, e) @ [Field(l)]
    | Linked.Inj(l, e) => go(f, e) @ [Inj(l)]
    | Linked.Case(s, arms) =>
      go(f, s) @ [Case(List.map(((l, b)) => (l, go(bump(f, 1), b)), arms))]
    | Linked.ListCase(s, n, c) => go(f, s) @ [ListCase(go(f, n), go(bump(f, 2), c))]
    | Linked.Struct(ms) =>
      let vals =
        List.filter_map(
          fun
          | Linked.MVal(x, e) => Some((x, e))
          | Linked.MType(_) => None,
          ms,
        );
      let n = List.length(vals);
      let (_, code) =
        List.fold_left(
          ((k, acc), (_, e)) => (k + 1, acc @ go(bump(f, k), e) @ [Bind]),
          (0, []),
          vals,
        );
      code
      @ List.mapi((k, _) => Local(n - 1 - k), vals)
      @ [Record(List.map(fst, vals)), Unbind(n)];
    | Linked.Hole(h) => [Hole(Linked.show_hole(h))]
    | Linked.Mark(m, _) => [Hole(why_mark(m))]
    };
  /* a let rec's closure is built in a frame one deeper than the code around
     it, so its own locals are off by one: `closure(bump(f,1))` sees the
     enclosing locals at j+1 and the function at 0 */
  let main = go({nlocals: 0, outer: _ => Hole("unbound index")}, t);
  {fns: List.rev(fns^), main};
};

/* ---- hashing and printing ---------------------------------------------------- */

let rec put_block = (p: Hash.token => unit, is: list(instr)) => {
  p(Nat(List.length(is)));
  List.iter(put_instr(p), is);
}
and put_instr = (p, i) => {
  let tag = n => p(Hash.Tag(n));
  switch (i) {
  | Local(n) =>
    tag(0);
    p(Nat(n));
  | Env(n) =>
    tag(1);
    p(Nat(n));
  | Self => tag(2)
  | Global(h) =>
    tag(3);
    p(Hashed(h));
  | Nat(n) =>
    tag(4);
    p(Nat(n));
  | Bool(b) =>
    tag(5);
    tag(b ? 1 : 0);
  | Text(s) =>
    tag(6);
    p(Text(s));
  | Nil => tag(7)
  | Closure(fn, caps, r) =>
    tag(8);
    p(Nat(fn));
    tag(r ? 1 : 0);
    p(Nat(List.length(caps)));
    List.iter(
      fun
      | SLocal(j) => {
          tag(0);
          p(Nat(j));
        }
      | SEnv(j) => {
          tag(1);
          p(Nat(j));
        }
      | SSelf => tag(2),
      caps,
    );
  | Apply => tag(9)
  | Bind => tag(10)
  | Unbind(n) =>
    tag(11);
    p(Nat(n));
  | Prim(o) =>
    tag(12);
    tag(Prim.tag(o));
  | Cons => tag(13)
  | If(a, b) =>
    tag(14);
    put_block(p, a);
    put_block(p, b);
  | ListCase(a, b) =>
    tag(15);
    put_block(p, a);
    put_block(p, b);
  | Record(ls) =>
    tag(16);
    p(Nat(List.length(ls)));
    List.iter(l => p(Text(l)), ls);
  | Field(l) =>
    tag(17);
    p(Text(l));
  | Inj(l) =>
    tag(18);
    p(Text(l));
  | Case(arms) =>
    tag(19);
    p(Nat(List.length(arms)));
    List.iter(
      ((l, b)) => {
        p(Text(l));
        put_block(p, b);
      },
      arms,
    );
  | Hole(why) =>
    tag(20);
    p(Text(why));
  | ExpectEq(k) =>
    tag(21);
    p(Nat(k));
  | ExpectBool(k) =>
    tag(22);
    p(Nat(k));
  | Builtin(b, n) =>
    tag(23);
    p(Text(b));
    p(Nat(n));
  | Update(ls) =>
    tag(24);
    p(Nat(List.length(ls)));
    List.iter(l => p(Text(l)), ls);
  | TypeV => tag(25)
  };
};

let put = (p: Hash.token => unit, c: t) => {
  p(Nat(List.length(c.fns)));
  List.iter(put_block(p), c.fns);
  put_block(p, c.main);
};

let show_src =
  fun
  | SLocal(j) => "l" ++ string_of_int(j)
  | SEnv(j) => "e" ++ string_of_int(j)
  | SSelf => "self";

let rec show_block = (ind: string, is: list(instr)): list(string) =>
  List.concat_map(
    i =>
      switch (i) {
      | If(a, b) =>
        [ind ++ "if"] @ show_block(ind ++ "  ", a) @ [ind ++ "else"] @ show_block(ind ++ "  ", b)
      | ListCase(a, b) =>
        [ind ++ "case []"]
        @ show_block(ind ++ "  ", a)
        @ [ind ++ "case ::"]
        @ show_block(ind ++ "  ", b)
      | Case(arms) =>
        List.concat_map(((l, b)) => [ind ++ "case `" ++ l] @ show_block(ind ++ "  ", b), arms)
      | i => [ind ++ show_instr(i)]
      },
    is,
  )
and show_instr =
  fun
  | Local(n) => "local " ++ string_of_int(n)
  | Env(n) => "env " ++ string_of_int(n)
  | Self => "self"
  | Global(h) => "global " ++ Hash.short(~len=6, h)
  | Nat(n) => "nat " ++ string_of_int(n)
  | Bool(b) => b ? "true" : "false"
  | Text(s) => "text \"" ++ String.escaped(s) ++ "\""
  | Nil => "nil"
  | Closure(fn, caps, r) =>
    (r ? "rec-closure f" : "closure f")
    ++ string_of_int(fn)
    ++ (caps == [] ? "" : " [" ++ String.concat(" ", List.map(show_src, caps)) ++ "]")
  | Apply => "apply"
  | Bind => "bind"
  | Unbind(n) => "unbind " ++ string_of_int(n)
  | Prim(o) => "prim " ++ Prim.symbol(o)
  | Cons => "cons"
  | Record(ls) => "record " ++ String.concat(" ", ls)
  | Field(l) => "field " ++ l
  | Inj(l) => "inj `" ++ l
  | Hole(why) => "hole (" ++ why ++ ")"
  | ExpectEq(k) => "expect== #" ++ string_of_int(k)
  | ExpectBool(k) => "expect #" ++ string_of_int(k)
  | Builtin(b, n) => "builtin #" ++ b ++ "/" ++ string_of_int(n)
  | Update(ls) => "update " ++ String.concat(" ", ls)
  | TypeV => "type"
  | If(_)
  | ListCase(_)
  | Case(_) => "…";

let show_lines = (c: t): list(string) =>
  List.concat(List.mapi((i, b) => ["f" ++ string_of_int(i) ++ ":", ...show_block("  ", b)], c.fns))
  @ ["main:", ...show_block("  ", c.main)];

let show = (c: t): string => String.concat("\n", show_lines(c));

/* the code objects this one names */
let globals = (c: t): list(Hash.t) => {
  let acc = ref([]);
  let rec block = is =>
    List.iter(
      fun
      | Global(h) =>
        if (!List.mem(h, acc^)) {
          acc := [h, ...acc^];
        }
      | If(a, b)
      | ListCase(a, b) => {
          block(a);
          block(b);
        }
      | Case(arms) => List.iter(((_, b)) => block(b), arms)
      | _ => (),
      is,
    );
  List.iter(block, c.fns);
  block(c.main);
  List.rev(acc^);
};
