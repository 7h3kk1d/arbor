/* Values back to terms.

   A rich editor's interaction loop runs `handler(n)` through the evaluator to
   get the *new model as a value*, but the model must be persisted as a stored
   definition (it is what the committed invocation references). So the loop is
   eval -> reify -> ingest.

   The interesting case is the failure: `VClosure` has no term form here — a
   closure's body is a `Node.t` but its captured environment is a list of values
   with no de Bruijn context to place them in. That failure *is* the paper's
   "the model type must support automatic serialization (so functions cannot
   appear in models)" constraint. We did not have to state it as a rule; it
   falls out of asking for the model as a term.

   The store is needed only to synthesize a list's element type, which `Nil`
   carries but a `VNil` value has erased. */

let rec of_value = (~st: Store.t, v: Eval.value): result(Node.t, string) => {
  let (let*) = Result.bind;
  switch (v) {
  | Eval.VInt(n) => Ok(Node.Lit(n))
  | Eval.VBool(b) => Ok(Node.BoolLit(b))
  | Eval.VStr(s) => Ok(Node.StrLit(s))
  | Eval.VPair(a, b) =>
    let* a' = of_value(~st, a);
    let* b' = of_value(~st, b);
    Ok(Node.Pair(a', b'));
  | Eval.VNil =>
    Error("cannot reify an empty list: its element type is not recoverable")
  | Eval.VCons(_, _) =>
    let rec spine = (v: Eval.value): result(list(Node.t), string) =>
      switch (v) {
      | Eval.VNil => Ok([])
      | Eval.VCons(h, t) =>
        let* h' = of_value(~st, h);
        let* rest = spine(t);
        Ok([h', ...rest]);
      | _ => Error("cannot reify an improper list")
      };
    let* elems = spine(v);
    switch (elems) {
    | [] => Error("cannot reify an empty list")
    | [head, ..._] =>
      /* pin Nil's element type from the head, as the `[| ... |]` desugaring does */
      switch (Typecheck.synth_top(Store.build_env(st), [], head)) {
      | Error(m) => Error("cannot reify a list: " ++ m)
      | Ok(elem_h) =>
        let rec build = xs =>
          switch (xs) {
          | [] => Node.Nil(elem_h)
          | [h, ...t] => Node.Cons(h, build(t))
          };
        Ok(build(elems));
      }
    };
  | Eval.VInject(vty, tag, payload) =>
    let* p' = of_value(~st, payload);
    Ok(Node.Inject(vty, tag, p'));
  | Eval.VRecord(fields) =>
    let rec go = (acc, fs) =>
      switch (fs) {
      | [] => Ok(List.rev(acc))
      | [(l, fv), ...rest] =>
        let* fv' = of_value(~st, fv);
        go([(l, fv'), ...acc], rest);
      };
    let* fields' = go([], fields);
    Ok(Node.Record_lit(fields'));
  | Eval.VClosure(_, _) =>
    Error("cannot reify a function into a model: models must be serializable")
  /* p18 had a second refusal here, for `VWidget`. It is gone and the rule is
     unchanged: a widget is now a `VInject` of a `VRecord` whose handler fields
     are closures, so reifying one fails at the closure. The special case was
     redundant with the general rule all along. */
  };
};
