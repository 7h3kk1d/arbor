/* Call-by-value evaluator. Abstraction is erased at runtime: a `Seal` is
   transparent (evaluate its impl), and an abstract-type value is just its
   underlying representation value. So `bump2 Counter.empty` reduces through the
   seals to a plain Int. `Ref`/`Seal.impl` dereference into the store and
   evaluate the (closed) definition in the empty environment. */

type value =
  | VInt(int)
  | VBool(bool)
  | VStr(string)
  | VPair(value, value)
  | VClosure(list(value), Node.t) /* captured env, lambda body */
  | VNil
  | VCons(value, value)
  | VRecord(list((Hash.t, value))) /* (label-hash, field value) */
  /* (variant type, tag label, payload). The type is carried so a model holding a
     variant can be reified back into a term — `Inject` needs its variant type,
     and the value is the only thing reify has. The alternative is a
     type-directed reify, which would thread an expected type everywhere. */
  | VInject(Hash.t, Hash.t, value)
  | VWidget(widget)
/* p18: the host-side widget tree a rich editor's `view` evaluates to. A
   handler is an arbor closure of type `Int -> m`, which the interface applies
   on interaction to obtain the new model — so the GUI's event wiring lives in
   the stored program, and only the rendering is host-side. */
and widget =
  | WSlider(int, value) /* current value, handler : Int -> m */
  | WLabel(string) /* inert text */
  | WField(string, value) /* current text, handler : Str -> m */
  | WToggle(bool, value) /* handler : Bool -> m */
  | WPad(int, int, value) /* x, y, handler : Int -> Int -> m (curried) */
  | WSwatch(int, int, int)
  | WRow(list(widget))
  | WCol(list(widget));

exception Stuck(string);

/* `\x. f (h x)` as a closure capturing [f, h]. Under `App`'s environment
   discipline the argument lands at Var(0), so the captured pair sits at Var(1)
   and Var(2). This is all `Wmap` needs: no value form for composition, and
   handler composition is exactly what reindexes an embedded editor's updates
   into the enclosing model. */
let compose_handler = (f: value, h: value): value =>
  VClosure([f, h], Node.App(Node.Var(1), Node.App(Node.Var(2), Node.Var(0))));

/* `\x. \y. f (h x y)` for a pad's curried handler. Applying the outer closure
   puts x at Var(0) over [f, h]; the inner Lam then sees [y, x, f, h]. The inner
   Lam's annotation hash is never read — eval ignores a Lam's annotation, and a
   widget is never reified back into a term — so "" is safe here. */
let compose_handler2 = (f: value, h: value): value =>
  VClosure(
    [f, h],
    Node.Lam(
      "",
      Node.App(
        Node.Var(2),
        Node.App(Node.App(Node.Var(3), Node.Var(1)), Node.Var(0)),
      ),
    ),
  );

let rec wmap = (f: value, w: widget): widget =>
  switch (w) {
  | WSlider(cur, h) => WSlider(cur, compose_handler(f, h))
  | WField(cur, h) => WField(cur, compose_handler(f, h))
  | WLabel(_) => w /* inert: no handler to reindex */
  | WToggle(cur, h) => WToggle(cur, compose_handler(f, h))
  | WPad(x, y, h) => WPad(x, y, compose_handler2(f, h))
  | WSwatch(_, _, _) => w /* inert: no handler to reindex */
  | WRow(ws) => WRow(List.map(wmap(f), ws))
  | WCol(ws) => WCol(List.map(wmap(f), ws))
  };

let rec value_eq = (a: value, b: value): bool =>
  switch (a, b) {
  | (VInt(x), VInt(y)) => x == y
  | (VBool(x), VBool(y)) => x == y
  | (VStr(x), VStr(y)) => String.equal(x, y)
  | (VPair(a1, a2), VPair(b1, b2)) => value_eq(a1, b1) && value_eq(a2, b2)
  | (VNil, VNil) => true
  | (VCons(h1, t1), VCons(h2, t2)) => value_eq(h1, h2) && value_eq(t1, t2)
  | (VInject(_, l1, p1), VInject(_, l2, p2)) =>
    Hash.equal(l1, l2) && value_eq(p1, p2)
  | (VRecord(f1), VRecord(f2)) =>
    let sort = List.sort(((l1, _), (l2, _)) => String.compare(l1, l2));
    let (s1, s2) = (sort(f1), sort(f2));
    List.length(s1) == List.length(s2)
    && List.for_all2(
         ((la, va), (lb, vb)) => Hash.equal(la, lb) && value_eq(va, vb),
         s1,
         s2,
       );
  | (_, _) => false
  };

let rec eval = (st: Store.t, env: list(value), node: Node.t): value =>
  switch (node) {
  | Node.Var(i) =>
    switch (List.nth_opt(env, i)) {
    | Some(v) => v
    | None => raise(Stuck("unbound variable " ++ string_of_int(i)))
    }
  | Node.Lit(n) => VInt(n)
  | Node.BoolLit(b) => VBool(b)
  | Node.StrLit(s) => VStr(s)
  | Node.Lam(_, body) => VClosure(env, body)
  | Node.App(f, x) =>
    let fv = eval(st, env, f);
    let xv = eval(st, env, x);
    switch (fv) {
    | VClosure(cenv, body) => eval(st, [xv, ...cenv], body)
    | _ => raise(Stuck("application of a non-function"))
    };
  | Node.Let(rhs, body) =>
    let rv = eval(st, env, rhs);
    eval(st, [rv, ...env], body);
  | Node.Pair(a, b) => VPair(eval(st, env, a), eval(st, env, b))
  | Node.Fst(p) =>
    switch (eval(st, env, p)) {
    | VPair(a, _) => a
    | _ => raise(Stuck("fst of a non-pair"))
    }
  | Node.Snd(p) =>
    switch (eval(st, env, p)) {
    | VPair(_, b) => b
    | _ => raise(Stuck("snd of a non-pair"))
    }
  | Node.If(c, t, e) =>
    switch (eval(st, env, c)) {
    | VBool(true) => eval(st, env, t)
    | VBool(false) => eval(st, env, e)
    | _ => raise(Stuck("if on a non-bool"))
    }
  | Node.Prim(op, args) => eval_prim(st, env, op, args)
  | Node.Ref(h) => eval_ref(st, h)
  | Node.Seal({impl, _}) => eval_ref(st, impl) /* seal is transparent at runtime */
  | Node.TyLam(body) => eval(st, env, body) /* type abstraction erases */
  | Node.TyApp(f, _) => eval(st, env, f) /* type application erases */
  | Node.Struct(members) =>
    /* type members erase; the runtime value is a record of the value members */
    VRecord(
      List.filter_map(
        ((l, m)) =>
          switch (m) {
          | Node.Mtype(_) => None
          | Node.Mval(e) => Some((l, eval(st, env, e)))
          },
        members,
      ),
    )
  | Node.Ascribe({impl, _}) => eval(st, env, impl) /* ascription erases */
  | Node.Open({pkg, _}) => eval(st, env, pkg) /* the extracted types erase */
  | Node.Open_local({scrut, body, _}) =>
    /* at runtime, a scoped open is just a let-binding of the module value */
    let v = eval(st, env, scrut);
    eval(st, [v, ...env], body);
  | Node.Nil(_) => VNil
  | Node.Cons(h, t) => VCons(eval(st, env, h), eval(st, env, t))
  | Node.Fold(lst, z, f) =>
    let fv = eval(st, env, f);
    let zv = eval(st, env, z);
    let rec go = l =>
      switch (l) {
      | VNil => zv
      | VCons(hd, tl) => apply(st, apply(st, fv, hd), go(tl))
      | _ => raise(Stuck("fold: not a list"))
      };
    go(eval(st, env, lst));
  | Node.Record_lit(fields) =>
    VRecord(List.map(((l, v)) => (l, eval(st, env, v)), fields))
  | Node.Inject(vty, tag, payload) => VInject(vty, tag, eval(st, env, payload))
  | Node.Case(scrut, arms) =>
    switch (eval(st, env, scrut)) {
    | VInject(_, tag, payload) =>
      switch (List.find_opt(((l, _)) => Hash.equal(l, tag), arms)) {
      /* the arm binds the payload — the checker has already established that
         exactly one arm matches, so a miss here is an internal error */
      | Some((_, body)) => eval(st, [payload, ...env], body)
      | None => raise(Stuck("case: no arm for this tag"))
      }
    | _ => raise(Stuck("case on a non-variant"))
    }
  | Node.Project_field(r, label) =>
    switch (eval(st, env, r)) {
    | VRecord(fields) =>
      switch (List.find_opt(((l, _)) => Hash.equal(l, label), fields)) {
      | Some((_, v)) => v
      | None => raise(Stuck("projection: no such field"))
      }
    | _ => raise(Stuck("projection of a non-record"))
    }
  | Node.Wslider(cur, on_change) =>
    switch (eval(st, env, cur)) {
    | VInt(n) => VWidget(WSlider(n, eval(st, env, on_change)))
    | _ => raise(Stuck("slider: current value is not an Int"))
    }
  | Node.Wtoggle(cur, on_change) =>
    switch (eval(st, env, cur)) {
    | VBool(b) => VWidget(WToggle(b, eval(st, env, on_change)))
    | _ => raise(Stuck("toggle: current value is not a Bool"))
    }
  | Node.Wlabel(_, s) =>
    switch (eval(st, env, s)) {
    | VStr(x) => VWidget(WLabel(x))
    | _ => raise(Stuck("label: not a string"))
    }
  | Node.Wfield(cur, on_change) =>
    switch (eval(st, env, cur)) {
    | VStr(x) => VWidget(WField(x, eval(st, env, on_change)))
    | _ => raise(Stuck("field: current value is not a string"))
    }
  | Node.Wpad(x, y, on_change) =>
    switch (eval(st, env, x), eval(st, env, y)) {
    | (VInt(xv), VInt(yv)) => VWidget(WPad(xv, yv, eval(st, env, on_change)))
    | (_, _) => raise(Stuck("pad: coordinates are not Ints"))
    }
  | Node.Wswatch(_, r, g, bl) =>
    switch (eval(st, env, r), eval(st, env, g), eval(st, env, bl)) {
    | (VInt(x), VInt(y), VInt(z)) => VWidget(WSwatch(x, y, z))
    | (_, _, _) => raise(Stuck("swatch: components are not Ints"))
    }
  | Node.Wrow(ws) => VWidget(WRow(widget_spine(st, env, ws)))
  | Node.Wcol(ws) => VWidget(WCol(widget_spine(st, env, ws)))
  | Node.Wmap(f, w) =>
    let fv = eval(st, env, f);
    switch (eval(st, env, w)) {
    | VWidget(wv) => VWidget(wmap(fv, wv))
    | _ => raise(Stuck("widget map: second argument is not a widget"))
    };
  }

/* A `List(Widget(m))` value as a host list. The checker has already established
   the element type, so a non-widget element here is an internal error. */
and widget_spine = (st: Store.t, env, ws: Node.t): list(widget) => {
  let rec go = v =>
    switch (v) {
    | VNil => []
    | VCons(VWidget(w), tl) => [w, ...go(tl)]
    | VCons(_, _) => raise(Stuck("row/col: element is not a widget"))
    | _ => raise(Stuck("row/col: not a list"))
    };
  go(eval(st, env, ws));
}

and apply = (st: Store.t, fv: value, arg: value): value =>
  switch (fv) {
  | VClosure(cenv, body) => eval(st, [arg, ...cenv], body)
  | _ => raise(Stuck("application of a non-function"))
  }

and eval_ref = (st: Store.t, h: Hash.t): value =>
  switch (Store.find(st, h)) {
  | Some(Definition.Term(node)) => eval(st, [], node)
  | Some(Definition.Type(_)) => raise(Stuck("reference to a type in term position"))
  | Some(Definition.Label(_)) => raise(Stuck("reference to a label in term position"))
  | None => raise(Stuck("dangling reference"))
  }

and eval_prim = (st: Store.t, env, op: Node.prim_op, args: list(Node.t)): value =>
  switch (op, args) {
  | (Node.Add, [a, b]) => int_bin(st, env, a, b, (x, y) => x + y)
  | (Node.Sub, [a, b]) => int_bin(st, env, a, b, (x, y) => x - y)
  | (Node.Mul, [a, b]) => int_bin(st, env, a, b, (x, y) => x * y)
  | (Node.Div, [a, b]) =>
    int_bin(st, env, a, b, (x, y) =>
      if (y == 0) {
        raise(Stuck("division by zero"));
      } else {
        x / y;
      }
    )
  | (Node.Concat, [a, b]) =>
    switch (eval(st, env, a), eval(st, env, b)) {
    | (VStr(x), VStr(y)) => VStr(x ++ y)
    | (_, _) => raise(Stuck("++ on non-strings"))
    }
  | (Node.Eq, [a, b]) => VBool(value_eq(eval(st, env, a), eval(st, env, b)))
  | (_, _) => raise(Stuck("primitive arity mismatch"))
  }

and int_bin = (st: Store.t, env, a, b, f: (int, int) => int): value =>
  switch (eval(st, env, a), eval(st, env, b)) {
  | (VInt(x), VInt(y)) => VInt(f(x, y))
  | (_, _) => raise(Stuck("arithmetic on non-ints"))
  };

/* Render a string as a surface literal, escapes and quotes included. Shared with
   the pretty-printer, whose output has to re-parse (p18's round-trip
   obligation), so the escaping lives in one place. */
let quote_string = (s: string): string => {
  let b = Buffer.create(String.length(s) + 2);
  Buffer.add_char(b, '"');
  String.iter(
    c =>
      switch (c) {
      | '"' => Buffer.add_string(b, "\\\"")
      | '\\' => Buffer.add_string(b, "\\\\")
      | '\n' => Buffer.add_string(b, "\\n")
      | '\t' => Buffer.add_string(b, "\\t")
      | c => Buffer.add_char(b, c)
      },
    s,
  );
  Buffer.add_char(b, '"');
  Buffer.contents(b);
};

/* `~label_name` lets a caller that has a namespace render record fields as
   `{ r = 1, g = 2 }` instead of the positional `{ 1, 2 }`. Passed as a callback
   rather than a `Namespace.t` so this module keeps depending only on Store. */
let rec to_string =
        (~label_name: Hash.t => option(string)=_ => None, v: value): string =>
  switch (v) {
  | VInt(n) => string_of_int(n)
  | VBool(b) => b ? "true" : "false"
  /* quoted, so the rendering is unambiguous and matches the surface literal */
  | VStr(s) => quote_string(s)
  | VPair(a, b) =>
    "(" ++ to_string(~label_name, a) ++ ", " ++ to_string(~label_name, b) ++ ")"
  | VClosure(_, _) => "<closure>"
  | VWidget(_) => "<widget>"
  | VNil => "[]"
  | VCons(_, _) => "[" ++ list_to_string(~label_name, v) ++ "]"
  | VInject(_, tag, payload) =>
    let tag_s =
      switch (label_name(tag)) {
      | Some(n) => n
      | None => Hash.short(tag)
      };
    tag_s ++ " " ++ to_string(~label_name, payload);
  | VRecord(fields) =>
    /* sorted by label hash — the canonical field order, matching the type */
    let sorted =
      List.sort(((l1, _), (l2, _)) => String.compare(l1, l2), fields);
    let field = ((l, fv)) =>
      switch (label_name(l)) {
      | Some(n) => n ++ " = " ++ to_string(~label_name, fv)
      | None => to_string(~label_name, fv)
      };
    "{ " ++ String.concat(", ", List.map(field, sorted)) ++ " }";
  }
and list_to_string =
    (~label_name: Hash.t => option(string)=_ => None, v: value): string =>
  switch (v) {
  | VNil => ""
  | VCons(h, VNil) => to_string(~label_name, h)
  | VCons(h, t) =>
    to_string(~label_name, h) ++ ", " ++ list_to_string(~label_name, t)
  | other => to_string(~label_name, other)
  };

let eval_top = (st: Store.t, node: Node.t): result(value, string) =>
  try(Ok(eval(st, [], node))) {
  | Stuck(m) => Error(m)
  };
