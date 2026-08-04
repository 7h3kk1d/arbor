/* Rich editors — user-definable GUIs as stored definitions.

   A *provider* is an ordinary p17 module: a `Struct` ascribed to a sig with five
   components — a manifest type and four values.

     sig { type model = M,
           init:   model,
           view:   model -> Ui[model],
           expand: model -> T,
           absorb: T -> model }

   p19 note: `Ui[model]` is no longer a substrate type. It is a *parameterized
   type synonym* bound in the namespace, expanded to a `mu`/`variant` datatype
   whose constructors are ordinary stored definitions (`src/ui_vocab.re`). So this
   protocol now names its widget vocabulary the same way it names its five
   components — by a name resolved through the namespace, defaulting to `Ui`. An
   interface that seeds a different vocabulary under a different name passes
   `~vocab` and gets providers for that one instead; the substrate has no opinion.

   `T` is the **expansion type** — the type of the definitions this editor
   produces. Nothing about the provider is special-cased by the substrate; the
   registry is one bit in the Attachment marker store, and `Ascribe` gives width
   subtyping, so a provider's helper members are private to it.

   **Why `model` is manifest rather than opaque.** Making it opaque is the
   obvious first instinct, and it does not work — twice over. `expand : model ->
   T` mentions the hidden type in its *domain*, so `Project_field` refuses to
   project it out of the sealed module (avoidance, correctly). And a model has to
   be storable as an ordinary term to be referenced by a committed invocation,
   but no ordinary term has an opaque type — you would need a `Seal` per model,
   i.e. p12's unbundled path. So opacity and serializability pull against each
   other here, and p18 keeps serializability. The information hiding that
   survives is width subtyping, which is the part clients actually rely on.

   Two departures from Omar et al. worth naming, both consequences of arbor
   having a content-addressed store rather than a quotation mechanism:

   1. **Dispatch is by type, and plural.** Hazel invokes a livelit by name (`$c`)
      at a site. Here `compatible` asks "which providers expand to *this* type",
      so a term may have several editors and the user picks. "Same type" is hash
      equality on a canonical form, not name matching.

   2. **The expansion needs no quotation.** Hazel's `expand` returns an encoded
      `Exp` because it has no store. Here the committed invocation is literally
      `App(Ref(expand), Ref(model))` — a term, ingested normally. Its structure
      is therefore its own provenance record, which is what makes reopening an
      editor on a committed definition free (see `provenance`).

   `absorb` is the inverse, and it is required rather than optional: switching
   between two compatible editors on one term has no provenance to lean on, so
   it must go through the value. This is the paper's SS7 "pushing edits from
   computed results back into livelits" arriving early. No round-trip law is
   imposed — a lossy editor is a legitimate thing to write. */

let aspect = "rich-editor";

/* The five component names a provider's sig must declare. Names, not hashes:
   labels are minted per-name by the namespace, so the protocol is "the label
   bound to `view`", and two providers agree because they resolve the same name
   to the same label (p16's intentional-sharing rule). */
let c_model = "model";
let c_init = "init";
let c_view = "view";
let c_expand = "expand";
let c_absorb = "absorb";

type provider = {
  def: Hash.t, /* the ascribed module definition */
  expansion_ty: Hash.t, /* T — what this editor produces */
  model_ty: Hash.t, /* M — the model's representation */
  init: Hash.t, /* projection term hashes, ready to apply */
  view: Hash.t,
  expand: Hash.t,
  absorb: Hash.t,
};

/* Look up a component by the label currently bound to `name`. */
let comp = (ns: Namespace.t, comps, name: string) =>
  switch (Namespace.resolve(ns, name)) {
  | None => None
  | Some(lh) =>
    switch (List.find_opt(((l, _)) => Hash.equal(l, lh), comps)) {
    | Some((_, c)) => Some((lh, c))
    | None => None
    }
  };

/* Does this definition have provider shape, and do its components have the
   *right* types? Pure apart from ingesting the five projection terms, which are
   content-addressed and so idempotent.

   Returning `None` rather than an error is deliberate: this runs over every
   marked definition on every render, and "not a provider" is an ordinary answer.
   The checks are real, though — a module with a `view` of the wrong shape is
   rejected here rather than blowing up later in the interface. */
let inspect_uncached =
    (~vocab: string, st: Store.t, ns: Namespace.t, h: Hash.t): option(provider) => {
  let env = Store.build_env(st);
  let eq = (a, b) => Typecheck.equal_ty(env, [], a, b);
  let arrow = t =>
    switch (Store.find(st, Typecheck.whnf(env, [], t))) {
    | Some(Definition.Type(Tnode.Arrow(d, c))) => Some((d, c))
    | _ => None
    };
  switch (Store.type_of(st, h)) {
  | None => None
  | Some(ty) =>
    switch (Store.find(st, ty)) {
    /* k must be 0: with a hidden type, `expand : model -> T` could not even be
       projected (its domain mentions the hidden type). See the header. */
    | Some(Definition.Type(Tnode.Sig(comps)))
        when Tnode.opaque_ranks(comps) == [] =>
      let sval = name =>
        switch (comp(ns, comps, name)) {
        | Some((lh, Tnode.Sval(t))) => Some((lh, t))
        | _ => None
        };
      switch (
        comp(ns, comps, c_model),
        sval(c_init),
        sval(c_view),
        sval(c_expand),
        sval(c_absorb),
      ) {
      | (
          Some((_, Tnode.Smanifest(m))),
          Some((il, init_t)),
          Some((vl, view_t)),
          Some((el, expand_t)),
          Some((al, absorb_t)),
        ) =>
        switch (arrow(view_t), arrow(expand_t), arrow(absorb_t)) {
        | (Some((vd, vc)), Some((ed, t)), Some((ad, ac)))
            when
              eq(init_t, m) /* init : model */
              && eq(vd, m)
              /* view : model -> Ui[model], with `Ui` expanded from the namespace */
              && (
                switch (Ui_vocab.ui_of(~st, ~ns, ~vocab, m)) {
                | Some(ui) => eq(vc, ui)
                | None => false
                }
              )
              && eq(ed, m) /* expand : model -> T */
              && eq(ad, t)
              && eq(ac, m) => /* absorb : T -> model */
          let proj = l => Store.ingest_term(st, Node.Project_field(Node.Ref(h), l));
          switch (proj(il), proj(vl), proj(el), proj(al)) {
          | (Ok(init), Ok(view), Ok(expand), Ok(absorb)) =>
            Some({def: h, expansion_ty: t, model_ty: m, init, view, expand, absorb})
          | _ => None
          };
        | _ => None
        }
      | _ => None
      };
    | _ => None
    }
  };
};

/* `inspect` is memoized because the interface calls it a LOT: the browser asks
   "is this a provider?" and "was this made by one?" for every visible row, so a
   naive implementation ran ~640 inspections per render, each type-checking five
   projection terms. That measured 125 ms natively and about a second under
   js_of_ocaml — the editor lag this cache removes.

   The key is (store id, definition hash), not the hash alone: a hash's type and
   structure never change, but content addressing means the same definition has
   the same hash in EVERY store, so a hash-only key would let a cache populated
   against one store answer for another whose projection terms don't exist. The
   remaining dependency is which labels the component names (`model`, `view`, …)
   resolve to, so namespace-mutating gestures call `invalidate`. Renders never
   mutate, so the cache survives exactly the traffic that matters. */
let cache: Hashtbl.t((int, string, Hash.t), option(provider)) =
  Hashtbl.create(64);

let invalidate = (): unit => Hashtbl.reset(cache);

let inspect =
    (~vocab: string="Ui", st: Store.t, ns: Namespace.t, h: Hash.t)
    : option(provider) => {
  let key = (Store.id(st), vocab, h);
  switch (Hashtbl.find_opt(cache, key)) {
  | Some(r) => r
  | None =>
    let r = inspect_uncached(~vocab, st, ns, h);
    Hashtbl.replace(cache, key, r);
    r;
  };
};

/* Every registered provider, in namespace-name order for a stable UI listing.
   Callers rendering many rows should compute this ONCE and pass it down rather
   than calling it per row. */
let all =
    (~vocab: string="Ui", st: Store.t, ns: Namespace.t, att: Attachment.t)
    : list(provider) =>
  Attachment.marked(att, ~aspect)
  |> List.filter_map(inspect(~vocab, st, ns))
  |> List.sort((a, b) =>
       compare(Namespace.name_of(ns, a.def), Namespace.name_of(ns, b.def))
     );

/* The providers that can view/edit a term of type `ty`. Type-directed dispatch:
   no index, just the marked set filtered by expansion-type equality. Empty is
   the ordinary answer (the interface falls back to plain text). */
let compatible =
    (st: Store.t, ns: Namespace.t, att: Attachment.t, ~ty: Hash.t)
    : list(provider) => {
  let env = Store.build_env(st);
  all(st, ns, att)
  |> List.filter(p => Typecheck.equal_ty(env, [], p.expansion_ty, ty));
};

/* Ingest `expand model` — the committed form of an invocation. */
let invoke = (st: Store.t, p: provider, ~model: Hash.t): result(Hash.t, string) =>
  Store.ingest_term(st, Node.App(Node.Ref(p.expand), Node.Ref(model)));

/* Was this term produced by `p`? Recovers the exact model rather than a
   value-equal reconstruction, which is why reopening an editor on its own
   output is lossless even when `absorb . expand` is not the identity. */
let provenance = (st: Store.t, p: provider, h: Hash.t): option(Hash.t) =>
  switch (Store.find(st, h)) {
  | Some(Definition.Term(Node.App(Node.Ref(f), Node.Ref(m))))
      when Hash.equal(f, p.expand) =>
    Some(m)
  | _ => None
  };

/* Open `p` on an arbitrary term of its expansion type: evaluate, absorb, reify,
   store. This is the path for editing a term `p` did not create, and for
   switching from one compatible editor to another. */
let absorb_into = (st: Store.t, p: provider, ~term: Hash.t): result(Hash.t, string) => {
  let (let*) = Result.bind;
  let* v = Eval.eval_top(st, Node.App(Node.Ref(p.absorb), Node.Ref(term)));
  let* node = Reify.of_value(~st, v);
  Store.ingest_term(st, node);
};

/* The model a freshly-opened editor starts from. */
let fresh_model = (st: Store.t, p: provider): result(Hash.t, string) => {
  let (let*) = Result.bind;
  let* v = Eval.eval_top(st, Node.Ref(p.init));
  let* node = Reify.of_value(~st, v);
  Store.ingest_term(st, node);
};

/* Render a model through `p`'s view — which in p19 means *evaluate* it and hand
   back the value. There is nothing to unwrap: a GUI is an ordinary value of the
   vocabulary's datatype, and turning it into pixels is `Ui_vocab.decode` plus one
   host-side renderer. The handlers inside it are still arbor closures. */
let render = (st: Store.t, p: provider, ~model: Hash.t): result(Eval.value, string) =>
  Eval.eval_top(st, Node.App(Node.Ref(p.view), Node.Ref(model)));

/* Apply a widget handler and store the resulting model. One per handler arity:
   sliders take an Int, toggles a Bool, and a pad's handler is curried over two
   Ints so a single gesture produces one model. */
let step_value = (st: Store.t, v: Eval.value): result(Hash.t, string) => {
  let (let*) = Result.bind;
  let* node = Reify.of_value(~st, v);
  Store.ingest_term(st, node);
};

/* Applying a widget handler gets its own fuel budget: an editor's handler is
   ordinary user code and may now recurse, and the interface calls this on every
   drag event. */
let apply1 = (st: Store.t, handler: Eval.value, a: Eval.value): result(Eval.value, string) =>
  Eval.apply_top(st, handler, a);

let step = (st: Store.t, ~handler: Eval.value, ~arg: int): result(Hash.t, string) => {
  let (let*) = Result.bind;
  let* v = apply1(st, handler, Eval.VInt(arg));
  step_value(st, v);
};

let step_str = (st: Store.t, ~handler: Eval.value, ~arg: string): result(Hash.t, string) => {
  let (let*) = Result.bind;
  let* v = apply1(st, handler, Eval.VStr(arg));
  step_value(st, v);
};

let step_bool = (st: Store.t, ~handler: Eval.value, ~arg: bool): result(Hash.t, string) => {
  let (let*) = Result.bind;
  let* v = apply1(st, handler, Eval.VBool(arg));
  step_value(st, v);
};

let step2 = (st: Store.t, ~handler: Eval.value, ~x: int, ~y: int): result(Hash.t, string) => {
  let (let*) = Result.bind;
  let* f = apply1(st, handler, Eval.VInt(x));
  let* v = apply1(st, f, Eval.VInt(y));
  step_value(st, v);
};
