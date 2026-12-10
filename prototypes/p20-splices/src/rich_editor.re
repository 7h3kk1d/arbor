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

/* The component names a provider's sig may declare. Names, not hashes: labels are
   minted per-name by the namespace, so the protocol is "the label bound to `view`",
   and two providers agree because they resolve the same name to the same label
   (p16's intentional-sharing rule). Five are required; `action` and `update` are the
   optional pair that makes an editor MVU. */
let c_model = "model";
let c_init = "init";
let c_view = "view";
let c_expand = "expand";
let c_absorb = "absorb";
let c_action = "action";
let c_update = "update";

/* p19: the model-view-update pair, when a provider declares it.

     type action = A,
     view:   model -> Ui[action],
     update: action -> model -> model

   Absent, a provider is the DEGENERATE case of the same protocol: `action = model`
   and `update = \a. \m. a`, which is exactly what "a handler returns the new model"
   means. So this generalizes the five-component shape rather than replacing it, and
   the five-component editors keep working unchanged.

   The vocabulary needed no change at all, because `Ui[m]` is parametric in what its
   handlers RETURN, not in "the model" — `Ui[action]` was already well-typed, and
   `Ui.map` is Elm's `Html.map`, which maps messages. p19 had simply been
   instantiating it at the model type.

   Why `action` is manifest, like `model`: `update : action -> model -> model`
   mentions it in the domain, so avoidance would refuse to project `update` out of a
   sealed module if it were opaque. Actions are never stored — they are consumed the
   instant they are produced — so unlike `model` this is not also a serializability
   argument, but the conclusion is the same. */
type mvu = {
  action_ty: Hash.t,
  update: Hash.t,
};

type provider = {
  def: Hash.t, /* the ascribed module definition */
  expansion_ty: Hash.t, /* T — what this editor produces */
  model_ty: Hash.t, /* M — the model's representation */
  init: Hash.t, /* projection term hashes, ready to apply */
  view: Hash.t,
  expand: Hash.t,
  absorb: Hash.t,
  mvu: option(mvu),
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
      /* the optional MVU pair, looked up first because `view`'s codomain depends
         on it: `Ui[action]` when present, `Ui[model]` when not */
      let mvu_parts =
        switch (comp(ns, comps, c_action), sval(c_update)) {
        | (Some((_, Tnode.Smanifest(a))), Some((ul, update_t))) =>
          Some((a, ul, update_t))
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
        /* what `view` must return: the vocabulary at the action type for an MVU
           provider, at the model type for a replace one */
        let handled =
          switch (mvu_parts) {
          | Some((a, _, _)) => a
          | None => m
          };
        /* update : action -> model -> model */
        let update_ok =
          switch (mvu_parts) {
          | None => true
          | Some((a, _, update_t)) =>
            switch (arrow(update_t)) {
            | Some((ud, urest)) when eq(ud, a) =>
              switch (arrow(urest)) {
              | Some((um, uc)) => eq(um, m) && eq(uc, m)
              | None => false
              }
            | _ => false
            }
          };
        switch (arrow(view_t), arrow(expand_t), arrow(absorb_t)) {
        | (Some((vd, vc)), Some((ed, t)), Some((ad, ac)))
            when
              eq(init_t, m) /* init : model */
              && eq(vd, m)
              /* view : model -> Ui[handled], with `Ui` expanded from the namespace */
              && (
                switch (Ui_vocab.ui_of(~st, ~ns, ~vocab, handled)) {
                | Some(ui) => eq(vc, ui)
                | None => false
                }
              )
              && eq(ed, m) /* expand : model -> T */
              && eq(ad, t)
              && eq(ac, m) /* absorb : T -> model */
              && update_ok =>
          let proj = l => Store.ingest_term(st, Node.Project_field(Node.Ref(h), l));
          let mvu =
            switch (mvu_parts) {
            | None => Some(None)
            | Some((a, ul, _)) =>
              switch (proj(ul)) {
              | Ok(u) => Some(Some({action_ty: a, update: u}))
              | Error(_) => None
              }
            };
          switch (proj(il), proj(vl), proj(el), proj(al), mvu) {
          | (Ok(init), Ok(view), Ok(expand), Ok(absorb), Some(mvu)) =>
            Some({
              def: h,
              expansion_ty: t,
              model_ty: m,
              init,
              view,
              expand,
              absorb,
              mvu,
            })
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

/* p20: the first provider to need a vocabulary other than `Ui` — the JSON editor's
   splice picker is an arm the base vocabulary does not have — so recognition takes a
   LIST of vocabularies and returns the first that fits.

   Which is the honest shape: a vocabulary is a set of tag names an interface knows how
   to draw, so "which vocabularies exist" is an interface fact, not a substrate one.
   The default stays `["Ui"]`; `web/ops.ml` passes the list the browser can render. */
let inspect_any =
    (~vocabs: list(string)=["Ui"], st: Store.t, ns: Namespace.t, h: Hash.t)
    : option(provider) =>
  List.fold_left(
    (acc, v) =>
      switch (acc) {
      | Some(_) => acc
      | None => inspect(~vocab=v, st, ns, h)
      },
    None,
    vocabs,
  );

/* Every registered provider, in namespace-name order for a stable UI listing.
   Callers rendering many rows should compute this ONCE and pass it down rather
   than calling it per row. */
let all =
    (~vocabs: list(string)=["Ui"], st: Store.t, ns: Namespace.t, att: Attachment.t)
    : list(provider) =>
  Attachment.marked(att, ~aspect)
  |> List.filter_map(inspect_any(~vocabs, st, ns))
  |> List.sort((a, b) =>
       compare(Namespace.name_of(ns, a.def), Namespace.name_of(ns, b.def))
     );

/* The providers that can view/edit a term of type `ty`. Type-directed dispatch:
   no index, just the marked set filtered by expansion-type equality. Empty is
   the ordinary answer (the interface falls back to plain text). */
let compatible =
    (
      ~vocabs: list(string)=["Ui"],
      st: Store.t,
      ns: Namespace.t,
      att: Attachment.t,
      ~ty: Hash.t,
    )
    : list(provider) => {
  let env = Store.build_env(st);
  all(~vocabs, st, ns, att)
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

/* Apply a widget handler, then store the resulting model.

   One function where p18 had four (`step`, `step_str`, `step_bool`, `step2`), which
   differed only in the handler's arity — `args` carries that instead. The MVU case
   adds one application in the middle:

     replace:  handler arg              -> a model
     MVU:      update (handler arg) m   -> a model

   which is the same computation with `update = \a. \m. a`, so both paths end in
   reify-and-ingest.

   The difference that matters is not the extra application, it is WHERE the model
   comes from. A replace-style handler closes over the model as of its render, so two
   interactions against one rendered widget both compute from that snapshot and the
   second silently wins. Here `~model` is the current model at the moment of the
   interaction, so an MVU editor's updates compose no matter how the interface batches
   its rendering.

   Each application gets its own fuel budget: a handler is ordinary user code, may
   recurse, and is called on every drag event. */
let apply1 = (st: Store.t, f: Eval.value, a: Eval.value): result(Eval.value, string) =>
  Eval.apply_top(st, f, a);

/* Apply a handler to its arguments — one for a slider/field/toggle/button, two for
   a pad's curried handler. What comes back is a model for a replace-style provider
   and an action for an MVU one; `step` is what knows the difference. */
let apply_handler =
    (st: Store.t, ~handler: Eval.value, ~args: list(Eval.value))
    : result(Eval.value, string) => {
  let (let*) = Result.bind;
  List.fold_left(
    (acc, a) => {
      let* f = acc;
      apply1(st, f, a);
    },
    Ok(handler),
    args,
  );
};

/* Reify a model value and ingest it. The refusal inside `Reify` is the paper's
   "models must be serializable" rule, which is why this can fail. */
let store_value = (st: Store.t, v: Eval.value): result(Hash.t, string) => {
  let (let*) = Result.bind;
  let* node = Reify.of_value(~st, v);
  Store.ingest_term(st, node);
};

/* Fold one stored action into a model: `update action model`, reified and ingested.

   This exists as its own step because of WHERE it has to be called. An interface
   builds its widget tree during a render, so anything the tree closes over — the
   model included — is a render-time snapshot. Applying `update` inside the DOM
   handler therefore folds the action into a stale model, and two events between two
   renders lose one update: exactly the bug MVU is supposed to remove, moved up one
   level. (Observed in the browser: two clicks in one tick added one row.)

   So the interface stores the ACTION and folds it in its own state-update step,
   where the current model is whatever the interface's state says it is. That is the
   real division of labour: the substrate supplies `update`, and the interface owns
   the fold. */
let fold_action =
    (st: Store.t, p: provider, ~action: Hash.t, ~model: Hash.t)
    : result(Hash.t, string) => {
  let (let*) = Result.bind;
  switch (p.mvu) {
  | None => Ok(action) /* replace-style: the "action" already IS the model */
  | Some({update, _}) =>
    let* u = Eval.eval_top(st, Node.Ref(update));
    let* a = Eval.eval_top(st, Node.Ref(action));
    let* m = Eval.eval_top(st, Node.Ref(model));
    let* partial = apply1(st, u, a);
    let* next = apply1(st, partial, m);
    store_value(st, next);
  };
};

/* Apply a handler and store what it produced — an action for an MVU provider, a
   model for a replace-style one. The caller folds (see `fold_action`); this returns
   the hash so nothing but a hash crosses into interface state. */
let interact =
    (st: Store.t, ~handler: Eval.value, ~args: list(Eval.value))
    : result(Hash.t, string) => {
  let (let*) = Result.bind;
  let* v = apply_handler(st, ~handler, ~args);
  store_value(st, v);
};

/* The whole loop in one call, for callers that hold the current model already (the
   test suite, a REPL, a non-incremental interface). */
let step =
    (
      st: Store.t,
      p: provider,
      ~model: Hash.t,
      ~handler: Eval.value,
      ~args: list(Eval.value),
    )
    : result(Hash.t, string) => {
  let (let*) = Result.bind;
  let* produced = interact(st, ~handler, ~args);
  fold_action(st, p, ~action=produced, ~model);
};
