/* The widget vocabulary, as stored definitions.

   p18's largest stated limit was that a rich editor's `view` is user-authored
   while the widget VOCABULARY is built into the substrate — ten `Node.t`
   constructors, a `Tnode.Widget`, ten checker rules, ten evaluator rules, ten
   parser productions. p19 moves all of it here, into ordinary definitions:

     type UiF[m, w] = variant { uslider: …, urow: List w, … }   -- one layer
     type Ui[m]     = mu w. UiF[m, w]                           -- the tree
     Ui.slider : forall m. Int -> (Int -> m) -> Ui[m]            -- constructors
     Ui.map    : forall a. forall b. (a -> b) -> Ui[a] -> Ui[b]  -- Elm's Html.map

   Nothing in `src/` outside this file knows what a widget is. The file is here
   rather than in `web/` only because the tests and the browser must seed the
   *same* vocabulary; it is content, not machinery — the substrate equivalent of a
   standard library, and a user could type every line of it into the work area.

   Three things worth reading for:

   1. **`Ui.map` is the payoff.** It had to be a substrate primitive in p18: it is
      polymorphic *and* structural, so no user-level definition could express it
      without recursion over a datatype the substrate owned. Here it is fifteen
      lines of arbor — `fix` + `unfold` + `case` + `fold` — which is to say the
      widget interpreter's one interesting job now lives in the store.

   2. **What it cost.** Every constructor use now carries an explicit type
      argument (`Ui.slider [Paint.Color] …` where p18 wrote `@slider …`), because
      arbor has no inference and `m` is not determined by the arguments alone at
      the constructor's own type. That is the honest price of the move.

   3. **What did NOT need to change.** The substrate never gained a kind system.
      `Ui[m]` is a parameterized type SYNONYM: a definition holding an arity and a
      body whose free type variables are its parameters (`syn.re`), expanded by
      substitution before anything else is hashed. So no type ever has kind
      `* -> *`. That was the one missing piece p19 found, and it is notation rather
      than type theory.

   The `uswatch` payload is `{ r: Int, g: Int, b: Int }`, which is structurally the
   same type as the demo's `Paint.Color`. Nothing arranges that and nothing depends
   on it — it is what content-addressed record types do when two people declare
   the same three fields. */

let (let*) = Result.bind;

/* ---- the datatype ---- */

/* One layer of the tree, parameterized by the model `m` and the recursive
   position `w`. Splitting the layer from the fixed point is the ordinary
   base-functor idiom, and here it is load-bearing rather than stylistic: an
   `inject` needs the *unrolled* variant type, which is exactly `UiF[m, Ui[m]]`. */
let uif_decl = {|type UiF[m, w] = variant {
  uslider: { at: Int, on: Int -> m },
  utoggle: { at: Bool, on: Bool -> m },
  ufield: { at: Str, on: Str -> m },
  ubutton: { text: Str, on: {} -> m },
  upad: { x: Int, y: Int, on: Int -> Int -> m },
  uswatch: { r: Int, g: Int, b: Int },
  ulabel: Str,
  urow: List w,
  ucol: List w
}|};

let ui_decl = "type Ui[m] = mu w. UiF[m, w]";

/* ---- constructors ----

   Each is `fold` (into the recursive type) of `inject` (into the unrolled
   variant) of a record. A user adding a widget kind writes one more of these
   plus one more arm above — and the substrate is untouched. */

let constructors: list((string, string, string)) = [
  (
    "Ui.slider",
    "forall m. Int -> (Int -> m) -> Ui[m]",
    {|/\m. \at: Int. \on: Int -> m.
        fold [Ui[m]] (inject [UiF[m, Ui[m]]] uslider { at = at, on = on })|},
  ),
  (
    "Ui.toggle",
    "forall m. Bool -> (Bool -> m) -> Ui[m]",
    {|/\m. \at: Bool. \on: Bool -> m.
        fold [Ui[m]] (inject [UiF[m, Ui[m]]] utoggle { at = at, on = on })|},
  ),
  (
    "Ui.field",
    "forall m. Str -> (Str -> m) -> Ui[m]",
    {|/\m. \at: Str. \on: Str -> m.
        fold [Ui[m]] (inject [UiF[m, Ui[m]]] ufield { at = at, on = on })|},
  ),
  /* the handler is `{} -> m`: a button carries no data, and `{}` — the empty
     record — is the unit type here, since a record's fields are labels and a record
     with none of them has exactly one value. p18 and early p19 used a vestigial
     `Bool` because there was no such type to write. */
  (
    "Ui.button",
    "forall m. Str -> ({} -> m) -> Ui[m]",
    {|/\m. \text: Str. \on: {} -> m.
        fold [Ui[m]] (inject [UiF[m, Ui[m]]] ubutton { text = text, on = on })|},
  ),
  /* the pad's handler stays curried: one drag gesture, one new model */
  (
    "Ui.pad",
    "forall m. Int -> Int -> (Int -> Int -> m) -> Ui[m]",
    {|/\m. \x: Int. \y: Int. \on: Int -> Int -> m.
        fold [Ui[m]] (inject [UiF[m, Ui[m]]] upad { x = x, y = y, on = on })|},
  ),
  /* inert: no handler, so it mentions no `m` — the type argument is all that
     places it in a particular editor's tree */
  (
    "Ui.swatch",
    "forall m. Int -> Int -> Int -> Ui[m]",
    {|/\m. \r: Int. \g: Int. \b: Int.
        fold [Ui[m]] (inject [UiF[m, Ui[m]]] uswatch { r = r, g = g, b = b })|},
  ),
  (
    "Ui.label",
    "forall m. Str -> Ui[m]",
    {|/\m. \s: Str. fold [Ui[m]] (inject [UiF[m, Ui[m]]] ulabel s)|},
  ),
  (
    "Ui.row",
    "forall m. List Ui[m] -> Ui[m]",
    {|/\m. \ws: List Ui[m]. fold [Ui[m]] (inject [UiF[m, Ui[m]]] urow ws)|},
  ),
  (
    "Ui.col",
    "forall m. List Ui[m] -> Ui[m]",
    {|/\m. \ws: List Ui[m]. fold [Ui[m]] (inject [UiF[m, Ui[m]]] ucol ws)|},
  ),
  /* `List.map` over the layout children, spelled out because `fold` is the only
     iterator. Separate from `Ui.map` so the recursive knot stays visible there. */
  (
    "Ui.mapList",
    "forall a. forall b. (Ui[a] -> Ui[b]) -> List Ui[a] -> List Ui[b]",
    {|/\a. /\b. \g: Ui[a] -> Ui[b]. \ws: List Ui[a].
        fold ws (nil [Ui[b]]) (\x: Ui[a]. \acc: List Ui[b]. cons (g x) acc)|},
  ),
  /* Elm's `Html.map`, and p18's `@wmap` node: reindex every handler in a tree
     from one model type to another. This is what makes embedding another editor's
     GUI type-check, and in p18 it could only be a primitive. */
  (
    "Ui.map",
    "forall a. forall b. (a -> b) -> Ui[a] -> Ui[b]",
    {|/\a. /\b. \f: a -> b.
        fix rec: Ui[a] -> Ui[b]. \w: Ui[a].
          case unfold w of {
            uslider q -> Ui.slider [b] q#at (\n: Int. f (q#on n)),
            utoggle q -> Ui.toggle [b] q#at (\v: Bool. f (q#on v)),
            ufield q -> Ui.field [b] q#at (\s: Str. f (q#on s)),
            ubutton q -> Ui.button [b] q#text (\v: {}. f (q#on v)),
            upad q -> Ui.pad [b] q#x q#y (\i: Int. \j: Int. f (q#on i j)),
            uswatch q -> Ui.swatch [b] q#r q#g q#b,
            ulabel s -> Ui.label [b] s,
            urow ws -> Ui.row [b] (Ui.mapList [a] [b] rec ws),
            ucol ws -> Ui.col [b] (Ui.mapList [a] [b] rec ws)
          }|},
  ),
];

/* ---- seeding ---- */

let declare_syn =
    (~st: Store.t, ~ns: Namespace.t, ~mint: Mint.source, src: string)
    : result(unit, string) => {
  let* (name, params, body) = Parse.parse_ty_decl(src);
  let* _ = Resolver.declare_synonym(~ns, ~st, ~mint=Some(mint), ~name, ~params, body);
  Ok();
};

/* Bind `name : ann = expr`, checking the annotation against the synthesized type.
   No editing context and no seals: the vocabulary touches no opaque type. */
let define =
    (
      ~st: Store.t,
      ~ns: Namespace.t,
      ~mint: Mint.source,
      ~name: string,
      ~ann: string,
      ~expr: string,
    )
    : result(Hash.t, string) => {
  let fail = m => Error(name ++ ": " ++ m);
  switch (Parse.parse_ty(ann), Parse.parse_expr(expr)) {
  | (Error(e), _)
  | (_, Error(e)) => fail(e)
  | (Ok(sty), Ok(se)) =>
    switch (Resolver.resolve_ty(~ns, ~st, ~mint=Some(mint), sty)) {
    | Error(e) => fail(e)
    | Ok(ann_h) =>
      switch (Resolver.resolve(~ctx=[], ~mint=Some(mint), ~ns, ~st, se)) {
      | Error(e) => fail(e)
      | Ok(node) =>
        switch (Store.ingest_term(st, node)) {
        | Error(e) => fail(e)
        | Ok(h) =>
          let env = Store.build_env(st);
          switch (Store.type_of(st, h)) {
          | Some(t) when Typecheck.equal_ty(env, [], t, ann_h) =>
            (try(Namespace.rebind(ns, ~name, h)) {
             | _ => ()
             });
            Ok(h);
          | Some(t) =>
            fail(
              "annotation mismatch: declared "
              ++ Pretty.ty(~ns, ~st, ann_h)
              ++ ", synthesized "
              ++ Pretty.ty(~ns, ~st, t),
            )
          | None => fail("no type recorded")
          };
        }
      }
    }
  };
};

/* Declare the datatype and bind every constructor. Idempotent (content
   addressing) and order-sensitive only in the way authoring is: `Ui` is declared
   after `UiF` because a synonym body is resolved at declaration. */
let seed =
    (~st: Store.t, ~ns: Namespace.t, ~mint: Mint.source): result(unit, string) => {
  let* () = declare_syn(~st, ~ns, ~mint, uif_decl);
  let* () = declare_syn(~st, ~ns, ~mint, ui_decl);
  List.fold_left(
    (acc, (name, ann, expr)) => {
      let* () = acc;
      let* _ = define(~st, ~ns, ~mint, ~name, ~ann, ~expr);
      Ok();
    },
    Ok(),
    constructors,
  );
};

/* `Ui[model]` for a model type the caller already holds as a hash — what a rich
   editor's `view` must return. Goes through the namespace's synonym table, so an
   interface that seeded a different vocabulary under the name `Ui` gets its own. */
let ui_of =
    (~st: Store.t, ~ns: Namespace.t, ~vocab: string="Ui", model: Hash.t)
    : option(Hash.t) =>
  switch (Resolver.expand_synonym(~ns, ~st, ~name=vocab, [model])) {
  | Ok(h) => Some(h)
  | Error(_) => None
  };

/* ---- decoding, for an interface that has to draw one ----

   The dual of the constructors above: one layer of an evaluated widget value,
   named. Worth being clear about what this is NOT — p18's `Eval.widget` was a
   value form the *evaluator* produced, which is why adding a widget kind meant
   editing the evaluator. This is a plain reader over ordinary values: no
   evaluator, no checker, no parser, no hash. A vocabulary is therefore a pair of
   things — definitions in the store, and one decoder that gives them pixels.

   `Unknown` is the honest case, and the whole point of the exercise: a user who
   adds an arm to `UiF` gets a vocabulary that type-checks, evaluates, and maps
   through `Ui.map` with no substrate change at all, and the interface shows a
   placeholder naming the tag until someone teaches it to draw one. */
type node =
  | Slider(int, Eval.value) /* current, handler : Int -> m */
  | Toggle(bool, Eval.value) /* handler : Bool -> m */
  | Field(string, Eval.value) /* handler : Str -> m */
  | Button(string, Eval.value) /* handler : {} -> m, applied with unit */
  | Pad(int, int, Eval.value) /* handler : Int -> Int -> m, curried */
  | Swatch(int, int, int)
  | Label(string)
  | Row(list(Eval.value))
  | Col(list(Eval.value))
  /* p20: a definition picker — `at` is the name to show, and the handler expects the
     chosen definition's VALUE. Only a host can produce one, because resolving a name
     is a namespace operation; that is why this arm exists at all.

     It is decoded here even though the BASE vocabulary has no `upick` arm. The
     decoder is a union over the vocabularies an interface can draw, not one decoder
     per vocabulary: a vocabulary that omits a tag simply never produces it. */
  | Pick(string, Eval.value)
  | Unknown(string);

/* a record's field, by the label its name resolves to. The record itself has already
   been forced by `decode`; a FIELD may still be a reference, and stays one — that is
   how a spliced child survives. */
let field = (fields, ~ns: Namespace.t, name: string): option(Eval.value) =>
  switch (Namespace.resolve(ns, name)) {
  | None => None
  | Some(lh) =>
    Option.map(snd, List.find_opt(((l, _)) => Hash.equal(l, lh), fields))
  };

let rec spine = (v: Eval.value): list(Eval.value) =>
  switch (Eval.force(v)) {
  | Eval.VNil(_) => []
  | Eval.VCons(h, t) => [h, ...spine(t)]
  | _ => []
  };

/* The nine tags this vocabulary defines. The decoder resolves each name FORWARD
   through the namespace and compares label *hashes*, rather than reading a name
   back off the label — a label may have several names bound to it, and only the
   forward direction is a function. This is the same move the rich-editor protocol
   makes for its five component names. */
let tags = [
  "uslider",
  "utoggle",
  "ufield",
  "ubutton",
  "upad",
  "uswatch",
  "ulabel",
  "urow",
  "ucol",
  "upick",
];

let is_tag = (~ns: Namespace.t, lh: Hash.t, name: string): bool =>
  switch (Namespace.resolve(ns, name)) {
  | Some(h) => Hash.equal(h, lh)
  | None => false
  };

/* Which of this vocabulary's tags a label is, or — for a tag from some other
   vocabulary — whatever name it happens to carry, for the placeholder to name. */
let tag_name = (~ns: Namespace.t, lh: Hash.t): string =>
  switch (List.find_opt(is_tag(~ns, lh), tags)) {
  | Some(n) => n
  | None =>
    switch (Namespace.name_of(ns, lh)) {
    | Some(n) => n
    | None => Hash.short(lh)
    }
  };

/* The definition a widget's payload came FROM, if it came from one.

   This is the hinge for authoring a splice by typing an expression. Provenance is
   invisible to *arbor* — a view cannot case on it, so `Json.view` cannot know that a
   number arrived from a definition — but it is not invisible to a DECODER, because a
   decoder inspects values. So an interface can render a slider showing `47` *and* the
   expression `32 + 15` that produced it, from the same widget.

   `Eval.force` is deliberately not applied to the field: the wrapper is the answer. */
let origin =
    (~ns: Namespace.t, v: Eval.value, name: string): option(Hash.t) => {
  let layer =
    switch (Eval.force(v)) {
    | Eval.VFold(_, inner) => Eval.force(inner)
    | other => other
    };
  switch (layer) {
  | Eval.VInject(_, _, payload) =>
    switch (Eval.force(payload)) {
    | Eval.VRecord(fs) =>
      switch (field(fs, ~ns, name)) {
      | Some(Eval.VRef(h, _)) => Some(h)
      | _ => None
      }
    | _ => None
    }
  | _ => None
  };
};

let decode = (~ns: Namespace.t, v: Eval.value): result(node, string) => {
  /* `Ui[m]` is a `mu`, so an evaluated widget arrives wrapped in its fold (p19's
     `Eval.VFold`) — and it may additionally have come from a definition, in which case
     it carries p20's `VRef`. `Eval.force` strips provenance; the fold is stripped
     here. Both are the decoder's business, not the caller's. */
  let v =
    switch (Eval.force(v)) {
    | Eval.VFold(_, inner) => Eval.force(inner)
    | other => other
    };
  /* a widget's own payload fields are inspected, so they force — a slider's position
     may itself be a referenced Int */
  let int_f = (fs, n) =>
    switch (Option.map(Eval.force, field(fs, ~ns, n))) {
    | Some(Eval.VInt(i)) => Some(i)
    | _ => None
    };
  let str_f = (fs, n) =>
    switch (Option.map(Eval.force, field(fs, ~ns, n))) {
    | Some(Eval.VStr(s)) => Some(s)
    | _ => None
    };
  switch (v) {
  | Eval.VInject(_, lh, payload) =>
    let tag = tag_name(~ns, lh);
    let fs =
      switch (payload) {
      | Eval.VRecord(fs) => fs
      | _ => []
      };
    switch (tag, payload) {
    | ("uslider", _) =>
      switch (int_f(fs, "at"), field(fs, ~ns, "on")) {
      | (Some(i), Some(h)) => Ok(Slider(i, h))
      | _ => Error("uslider: expected { at: Int, on: Int -> m }")
      }
    | ("utoggle", _) =>
      switch (Option.map(Eval.force, field(fs, ~ns, "at")), field(fs, ~ns, "on")) {
      | (Some(Eval.VBool(b)), Some(h)) => Ok(Toggle(b, h))
      | _ => Error("utoggle: expected { at: Bool, on: Bool -> m }")
      }
    | ("ufield", _) =>
      switch (str_f(fs, "at"), field(fs, ~ns, "on")) {
      | (Some(s), Some(h)) => Ok(Field(s, h))
      | _ => Error("ufield: expected { at: Str, on: Str -> m }")
      }
    | ("ubutton", _) =>
      switch (str_f(fs, "text"), field(fs, ~ns, "on")) {
      | (Some(s), Some(h)) => Ok(Button(s, h))
      | _ => Error("ubutton: expected { text: Str, on: {} -> m }")
      }
    | ("upad", _) =>
      switch (int_f(fs, "x"), int_f(fs, "y"), field(fs, ~ns, "on")) {
      | (Some(x), Some(y), Some(h)) => Ok(Pad(x, y, h))
      | _ => Error("upad: expected { x: Int, y: Int, on: Int -> Int -> m }")
      }
    | ("uswatch", _) =>
      switch (int_f(fs, "r"), int_f(fs, "g"), int_f(fs, "b")) {
      | (Some(r), Some(g), Some(b)) => Ok(Swatch(r, g, b))
      | _ => Error("uswatch: expected { r: Int, g: Int, b: Int }")
      }
    | ("ulabel", _) =>
      switch (Eval.force(payload)) {
      | Eval.VStr(s) => Ok(Label(s))
      | _ => Error("ulabel: expected Str")
      }
    | ("upick", _) =>
      switch (str_f(fs, "at"), field(fs, ~ns, "on")) {
      | (Some(s), Some(h)) => Ok(Pick(s, h))
      | _ => Error("upick: expected { at: Str, on: <a definition's type> -> m }")
      }
    | ("urow", _) => Ok(Row(spine(payload)))
    | ("ucol", _) => Ok(Col(spine(payload)))
    | (other, _) => Ok(Unknown(other))
    };
  | _ => Error("not a widget: a widget value is a tagged variant")
  };
};
