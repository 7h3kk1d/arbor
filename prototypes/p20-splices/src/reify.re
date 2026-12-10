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

   p19's JSON tree editor — the first editor with a RECURSIVE model — turned up two
   places where a value had thrown away exactly what its term form needs, and both
   were fixed the same way: by carrying the type in the value. `Eval.VFold` now holds
   its `Mu` (a folded document was indistinguishable from its unrolling, so this
   emitted the unrolling and every nested position rejected it), and `Eval.VNil` holds
   its element type (an empty object could not be stored at all). Together with
   `VInject`'s variant type, that is three value forms carrying type information for
   no other reason than reification.

   Which is the general shape worth remembering: **in a content-addressed substrate,
   reification is part of the semantics**, so a value must retain whatever its term
   form cannot reconstruct. The alternative is a type-directed reify, threading an
   expected type through every case. */

let rec of_value = (~st: Store.t, v: Eval.value): result(Node.t, string) => {
  let (let*) = Result.bind;
  switch (v) {
  /* p20: **the one place that does not strip.** A value that came from a definition
     reifies back to the reference, not to the inlined tree — which is what makes an
     embedded definition a splice: the untouched subtrees of a model keep naming it
     across an interaction, so the stored document depends on it rather than copying
     it. Everything else about `VRef` is invisible (`Eval.force`).

     Note what this quietly widens. `VClosure` below is still refused, and p18 read
     that refusal as "models must be serializable". A model may now hold a function
     BY REFERENCE — what it may not hold is an *anonymous* closure. See the scope
     doc; it is the door to a spliced formula. */
  | Eval.VRef(h, _) => Ok(Node.Ref(h))
  | Eval.VInt(n) => Ok(Node.Lit(n))
  | Eval.VBool(b) => Ok(Node.BoolLit(b))
  | Eval.VStr(s) => Ok(Node.StrLit(s))
  | Eval.VPair(a, b) =>
    let* a' = of_value(~st, a);
    let* b' = of_value(~st, b);
    Ok(Node.Pair(a', b'));
  | Eval.VNil(elem) => Ok(Node.Nil(elem))
  | Eval.VCons(_, _) =>
    let rec spine = (v: Eval.value): result(list(Node.t), string) =>
      switch (v) {
      | Eval.VNil(_) => Ok([])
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
  /* the Mu type came along with the value precisely so this line can exist — see
     `Eval.VFold`. Without it a recursive model reifies to its unrolling, and every
     nested position that expects the recursive type rejects it. */
  | Eval.VFold(mu, v) =>
    let* v' = of_value(~st, v);
    Ok(Node.Fold_mu(mu, v'));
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
