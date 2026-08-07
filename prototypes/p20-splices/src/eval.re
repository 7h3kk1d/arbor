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
  /* p19: the empty list carries its element type, for the same reason `VInject`
     carries its variant type and `VFold` its Mu: reification is part of the
     semantics here, and `Node.Nil` needs an element type that no value could
     otherwise supply. Found by the JSON tree editor, whose `setObj` action produces
     an empty object and could not be stored. */
  | VNil(Hash.t)
  | VCons(value, value)
  | VRecord(list((Hash.t, value))) /* (label-hash, field value) */
  /* (variant type, tag label, payload). The type is carried so a model holding a
     variant can be reified back into a term — `Inject` needs its variant type,
     and the value is the only thing reify has. The alternative is a
     type-directed reify, which would thread an expected type everywhere. */
  | VInject(Hash.t, Hash.t, value)
  /* p19: a folded value — `fold [mu t. B] e`, carrying its Mu type.
     The coercions were erased at first (`fold`/`unfold` both evaluated to their
     argument), which is sound and cost nothing until a rich editor's MODEL became
     recursive. `Reify` then could not put the `fold` back: the value of a `Json`
     document is indistinguishable from the value of its unrolling, so reify emitted
     the unrolled term and every nested position — where a `List Json`'s element type
     says `Json` — failed to type-check.
     Carrying the Mu type is the same courtesy `VInject` already pays `Variant`, and
     for the same reason: a value carries just enough type to be turned back into a
     term. `unfold` strips it; everything else treats it as transparent. */
  | VFold(Hash.t, value)
  /* p20: **which definition this value came from** — the whole of what a splice
     needs.

     `Ref(h)` in a model term already type-checks (`type_of_ref`) and already
     evaluates to the definition's value, so a document that embeds another
     definition is expressible without any new type or syntax. What broke was the
     round trip: evaluation threw the reference away, so the first interaction
     reified the *inlined* value and the link died. Carrying the hash means an
     untouched subtree keeps its reference across an interaction, which is what makes
     the reference a splice rather than a copy.

     This is the third value form to carry something for reification's sake, after
     `VInject` and (p19) `VFold`/`VNil` — and the first to carry a *definition*
     rather than a type. The rule they share: **reification is part of the semantics
     here, so a value must retain whatever its term form cannot reconstruct.**

     Unlike the other two, this one is semantically INVISIBLE: `force` strips it at
     every elimination, `value_eq` ignores it, and printing looks through it. It
     changes no result — only what `Reify` can see. */
  | VRef(Hash.t, value);
/* p18's `VWidget` and its host-side `widget` tree are gone in p19. A GUI is now
   an ordinary value of an ordinary stored datatype — a `VInject` of a `VRecord`
   whose handler fields are `VClosure`s — so the evaluator has no widget case and
   an interface decodes the value itself (`Ui_vocab.decode`). What survives
   unchanged is the property that made p18's design work: the handlers are arbor
   closures, so a GUI's event wiring comes out of the stored program. */

exception Stuck(string);

/* p19: a step budget. Recursion makes this mandatory rather than nice to have —
   the interface evaluates on every keystroke and every render, so one divergent
   term without a budget hangs the browser with no way back. `Out_of_fuel` is
   deliberately a DIFFERENT outcome from `Stuck`: a stuck term is wrong, whereas
   an exhausted budget only means "not yet", and a caller may legitimately retry
   with more. (p9 drew the same distinction and did not cache the latter.) */
exception Out_of_fuel;

/* Why 100_000, measured rather than guessed.

   `eval` is not tail-recursive, so each level of an arbor recursion costs several
   *host* stack frames. Under js_of_ocaml the JS stack gives out at an arbor depth
   of about 2000 — and at the measured ~50 steps per level, 2000 levels is very
   nearly 100_000 steps. So the step budget is set to land just *below* the host's
   own limit, which makes the clean "too expensive" report win the race against a
   stack overflow in the common case.

   Raising this number does not buy deeper recursion; it just lets the host crash
   first. That was learned the hard way: at 1_000_000 a depth-19000 term overflowed
   the JS stack, the exception escaped the DOM handler, and the interface silently
   stopped updating its feedback with no error shown at all. `Too_deep` below is
   the belt to this braces — a term that nests widely rather than deeply can still
   out-run the stack under any budget, and must report rather than vanish.

   The real fix is a tail-recursive (CEK-style) evaluator, which would make the
   step budget the only limit. Noted for a successor rather than done here. */
let default_fuel = 100_000;

type budget = {mutable left: int};

let spend = (b: budget): unit =>
  if (b.left <= 0) {
    raise(Out_of_fuel);
  } else {
    b.left = b.left - 1;
  };

/* p18's `compose_handler`, `compose_handler2` and `wmap` lived here: handler
   composition, hand-built as closures over synthesized `Node.t` bodies, because
   `Wmap` was a substrate constructor and had to be given a meaning. p19 deletes
   all three — `Ui.map` is a stored definition (`src/ui_vocab.re`) and composes
   handlers by ordinary application, so the evaluator has nothing to say. */

/* Strip provenance. Every ELIMINATION form calls this on the value it is about to
   inspect, which is what keeps `VRef` semantically invisible: a referenced function
   is applied, a referenced record is projected, a referenced variant is cased, and
   none of them can tell. The one place that does NOT strip is `Reify`.

   Recursive because a reference can name a definition that is itself a reference
   (`b = a` where `a = 1` gives `VRef(b, VRef(a, VInt 1))`), and an eliminator wants
   the value at the bottom. */
let rec force = (v: value): value =>
  switch (v) {
  | VRef(_, inner) => force(inner)
  | other => other
  };

let rec value_eq = (a: value, b: value): bool =>
  /* provenance is not content: a document that embeds a definition equals the same
     document written out, which is what makes `==` usable in tests over splices */
  switch (force(a), force(b)) {
  | (VInt(x), VInt(y)) => x == y
  | (VBool(x), VBool(y)) => x == y
  | (VStr(x), VStr(y)) => String.equal(x, y)
  | (VPair(a1, a2), VPair(b1, b2)) => value_eq(a1, b1) && value_eq(a2, b2)
  /* the element type is determined by the type, not the value: two empty lists are
     equal, and the checker has already required the sides to agree */
  | (VNil(_), VNil(_)) => true
  | (VCons(h1, t1), VCons(h2, t2)) => value_eq(h1, h2) && value_eq(t1, t2)
  | (VInject(_, l1, p1), VInject(_, l2, p2)) =>
    Hash.equal(l1, l2) && value_eq(p1, p2)
  /* the fold is a coercion, not data: two documents are equal when their unrollings
     are, and the Mu type is determined by the type, not by the value */
  | (VFold(_, a'), VFold(_, b')) => value_eq(a', b')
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

let rec eval = (~fuel: budget, st: Store.t, env: list(value), node: Node.t): value => {
  spend(fuel);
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
    let fv = eval(~fuel, st, env, f);
    let xv = eval(~fuel, st, env, x);
    switch (force(fv)) {
    | VClosure(cenv, body) => eval(~fuel, st, [xv, ...cenv], body)
    | _ => raise(Stuck("application of a non-function"))
    };
  | Node.Let(rhs, body) =>
    let rv = eval(~fuel, st, env, rhs);
    eval(~fuel, st, [rv, ...env], body);
  | Node.Pair(a, b) => VPair(eval(~fuel, st, env, a), eval(~fuel, st, env, b))
  | Node.Fst(p) =>
    switch (force(eval(~fuel, st, env, p))) {
    | VPair(a, _) => a
    | _ => raise(Stuck("fst of a non-pair"))
    }
  | Node.Snd(p) =>
    switch (force(eval(~fuel, st, env, p))) {
    | VPair(_, b) => b
    | _ => raise(Stuck("snd of a non-pair"))
    }
  | Node.If(c, t, e) =>
    switch (force(eval(~fuel, st, env, c))) {
    | VBool(true) => eval(~fuel, st, env, t)
    | VBool(false) => eval(~fuel, st, env, e)
    | _ => raise(Stuck("if on a non-bool"))
    }
  | Node.Prim(op, args) => eval_prim(~fuel, st, env, op, args)
  /* p20: the wrapper goes on here and NOWHERE else — in particular not in
     `eval_ref`, which `Seal` also uses: a seal is transparent and has no business
     claiming its impl's provenance. */
  | Node.Ref(h) => VRef(h, eval_ref(~fuel, st, h))
  | Node.Seal({impl, _}) => eval_ref(~fuel, st, impl) /* seal is transparent at runtime */
  | Node.TyLam(body) => eval(~fuel, st, env, body) /* type abstraction erases */
  | Node.TyApp(f, _) => eval(~fuel, st, env, f) /* type application erases */
  | Node.Struct(members) =>
    /* type members erase; the runtime value is a record of the value members */
    VRecord(
      List.filter_map(
        ((l, m)) =>
          switch (m) {
          | Node.Mtype(_) => None
          | Node.Mval(e) => Some((l, eval(~fuel, st, env, e)))
          },
        members,
      ),
    )
  | Node.Ascribe({impl, _}) => eval(~fuel, st, env, impl) /* ascription erases */
  | Node.Open({pkg, _}) => eval(~fuel, st, env, pkg) /* the extracted types erase */
  | Node.Open_local({scrut, body, _}) =>
    /* at runtime, a scoped open is just a let-binding of the module value */
    let v = eval(~fuel, st, env, scrut);
    eval(~fuel, st, [v, ...env], body);
  | Node.Nil(elem) => VNil(elem)
  | Node.Cons(h, t) => VCons(eval(~fuel, st, env, h), eval(~fuel, st, env, t))
  | Node.Fold(lst, z, f) =>
    let fv = eval(~fuel, st, env, f);
    let zv = eval(~fuel, st, env, z);
    let rec go = l =>
      switch (force(l)) {
      | VNil(_) => zv
      | VCons(hd, tl) => apply(~fuel, st, apply(~fuel, st, fv, hd), go(tl))
      | _ => raise(Stuck("fold: not a list"))
      };
    go(eval(~fuel, st, env, lst));
  | Node.Record_lit(fields) =>
    VRecord(List.map(((l, v)) => (l, eval(~fuel, st, env, v)), fields))
  /* the isorecursive coercions: `fold` wraps (so the value can be reified back into
     a term), `unfold` strips. They are still erased as far as *computation* goes —
     nothing inspects a VFold except `unfold` — but they are no longer invisible. */
  | Node.Fold_mu(mu, e) => VFold(mu, eval(~fuel, st, env, e))
  | Node.Unfold_mu(e) =>
    switch (force(eval(~fuel, st, env, e))) {
    | VFold(_, v) => v
    | _ => raise(Stuck("unfold: not a folded value"))
    }
  /* `fix f. body` — the recursive occurrence is bound to the very value being
     computed, so we tie the knot directly: the closure's captured environment
     contains that same closure. OCaml permits this because both `VClosure` and
     `::` are constructor applications, so the definition is statically
     constructive.

     Two wrong turns worth recording. Re-evaluating the `Fix` node from inside a
     closure body misaligns every de Bruijn index past the binder (the recursive
     call sits under an extra argument binder). And going through `lazy` does not
     help, because building the environment list is strict — `[Lazy.force(self),
     ...env]` forces the knot before `eval` ever runs.

     Requiring `body` to be a literal function is the CBV restriction, the same
     one OCaml's own `let rec` imposes, and saying so is better than diverging:
     `fix f: Int. f` has no value to compute. */
  | Node.Fix(_, Node.Lam(_, lam_body)) =>
    let rec v = VClosure([v, ...env], lam_body);
    v;
  | Node.Fix(_, _) =>
    raise(Stuck("fix: its body must be a function literal (call-by-value)"))
  | Node.Inject(vty, tag, payload) => VInject(vty, tag, eval(~fuel, st, env, payload))
  | Node.Case(scrut, arms) =>
    switch (force(eval(~fuel, st, env, scrut))) {
    | VInject(_, tag, payload) =>
      switch (List.find_opt(((l, _)) => Hash.equal(l, tag), arms)) {
      /* the arm binds the payload — the checker has already established that
         exactly one arm matches, so a miss here is an internal error */
      | Some((_, body)) => eval(~fuel, st, [payload, ...env], body)
      | None => raise(Stuck("case: no arm for this tag"))
      }
    | _ => raise(Stuck("case on a non-variant"))
    }
  | Node.Project_field(r, label) =>
    switch (force(eval(~fuel, st, env, r))) {
    | VRecord(fields) =>
      switch (List.find_opt(((l, _)) => Hash.equal(l, label), fields)) {
      | Some((_, v)) => v
      | None => raise(Stuck("projection: no such field"))
      }
    | _ => raise(Stuck("projection of a non-record"))
    }
  };
}

and apply = (~fuel: budget, st: Store.t, fv: value, arg: value): value =>
  switch (force(fv)) {
  | VClosure(cenv, body) => eval(~fuel, st, [arg, ...cenv], body)
  | _ => raise(Stuck("application of a non-function"))
  }

and eval_ref = (~fuel: budget, st: Store.t, h: Hash.t): value =>
  switch (Store.find(st, h)) {
  | Some(Definition.Term(node)) => eval(~fuel, st, [], node)
  | Some(Definition.Type(_)) => raise(Stuck("reference to a type in term position"))
  | Some(Definition.Label(_)) => raise(Stuck("reference to a label in term position"))
  | Some(Definition.Synonym(_)) =>
    raise(Stuck("reference to a type synonym in term position"))
  | None => raise(Stuck("dangling reference"))
  }

and eval_prim = (~fuel: budget, st: Store.t, env, op: Node.prim_op, args: list(Node.t)): value =>
  switch (op, args) {
  | (Node.Add, [a, b]) => int_bin(~fuel, st, env, a, b, (x, y) => x + y)
  | (Node.Sub, [a, b]) => int_bin(~fuel, st, env, a, b, (x, y) => x - y)
  | (Node.Mul, [a, b]) => int_bin(~fuel, st, env, a, b, (x, y) => x * y)
  | (Node.Div, [a, b]) =>
    int_bin(~fuel, st, env, a, b, (x, y) =>
      if (y == 0) {
        raise(Stuck("division by zero"));
      } else {
        x / y;
      }
    )
  | (Node.Concat, [a, b]) =>
    switch (force(eval(~fuel, st, env, a)), force(eval(~fuel, st, env, b))) {
    | (VStr(x), VStr(y)) => VStr(x ++ y)
    | (_, _) => raise(Stuck("++ on non-strings"))
    }
  | (Node.Eq, [a, b]) => VBool(value_eq(eval(~fuel, st, env, a), eval(~fuel, st, env, b)))
  | (_, _) => raise(Stuck("primitive arity mismatch"))
  }

and int_bin = (~fuel: budget, st: Store.t, env, a, b, f: (int, int) => int): value =>
  switch (force(eval(~fuel, st, env, a)), force(eval(~fuel, st, env, b))) {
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
  | VNil(_) => "[]"
  | VCons(_, _) => "[" ++ list_to_string(~label_name, v) ++ "]"
  /* transparent: a reader wants the document, not the coercions around it */
  | VFold(_, v) => to_string(~label_name, v)
  /* transparent: a reader wants the document, and which definition a subtree came
     from is not visible in arbor at all (see `Ops.splices_of` for the host's route) */
  | VRef(_, v) => to_string(~label_name, v)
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
    /* the empty record is unit; `{}` reads better than `{  }` and matches the
       surface literal */
    sorted == []
      ? "{}" : "{ " ++ String.concat(", ", List.map(field, sorted)) ++ " }";
  }
and list_to_string =
    (~label_name: Hash.t => option(string)=_ => None, v: value): string =>
  switch (v) {
  | VNil(_) => ""
  | VCons(h, VNil(_)) => to_string(~label_name, h)
  | VCons(h, t) =>
    to_string(~label_name, h) ++ ", " ++ list_to_string(~label_name, t)
  | other => to_string(~label_name, other)
  };

/* Three outcomes, not two: a stuck term is wrong, whereas an exhausted budget
   means only "not yet" and a caller may retry with more fuel. An interface that
   evaluates on every keystroke wants to tell them apart — the first is an error
   to show, the second says only that this term is expensive. (p9 drew the same
   line and declined to cache the latter.) */
type outcome =
  | Value(value)
  | Stuck_at(string)
  | Exhausted /* the step budget ran out */
  | Too_deep; /* the HOST stack ran out first — see default_fuel */

/* `run` FORCES its result, and the reason is worth stating: asking for the value of
   `Ref h` is asking for the definition's value, so a top-level provenance wrapper is
   vacuous — and if it survived here, `Reify` would turn `eval(Ref h)` back into
   `Ref h`, a fixpoint that hides the content instead of storing it.

   Forcing is SHALLOW, so this strips only the outermost wrapper: every reference
   nested inside a composite survives, which is exactly where a splice lives. That is
   also why the whole p19 test suite passes unchanged — `VRef` is invisible unless you
   are `Reify` looking at a subtree. */
let run = (~fuel: int=default_fuel, st: Store.t, node: Node.t): outcome => {
  let b = {left: fuel};
  try(Value(force(eval(~fuel=b, st, [], node)))) {
  | Stuck(m) => Stuck_at(m)
  | Out_of_fuel => Exhausted
  /* Catching this is not optional: uncaught, it escapes the caller's DOM event
     handler and the interface silently stops updating. */
  | Stack_overflow => Too_deep
  };
};

/* `apply` for callers outside the evaluator — a widget handler applied by the
   interface. Fresh budget, three outcomes collapsed to a result. */
let apply_top =
    (~fuel: int=default_fuel, st: Store.t, fv: value, arg: value)
    : result(value, string) => {
  let b = {left: fuel};
  try(Ok(apply(~fuel=b, st, fv, arg))) {
  | Stuck(m) => Error(m)
  | Out_of_fuel => Error("step budget exhausted")
  | Stack_overflow => Error("nested too deeply to evaluate")
  };
};

/* The pre-p19 shape, kept because most callers only want value-or-message. */
let eval_top = (st: Store.t, node: Node.t): result(value, string) =>
  switch (run(st, node)) {
  | Value(v) => Ok(v)
  | Stuck_at(m) => Error(m)
  | Exhausted =>
    Error("step budget exhausted (" ++ string_of_int(default_fuel) ++ " steps)")
  | Too_deep => Error("nested too deeply to evaluate")
  };
