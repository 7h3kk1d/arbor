/* p34: apps, and the host that runs them.
 *
 * An app is a value: a closed term whose type is a record
 *
 *   { init: model, update: msg -> model -> model, view: model -> Node msg,
 *     subs: model -> [Sub msg] }          (subs optional)
 *
 * where `Node` is the host's declaration below. The substrate holds the app
 * (its text, its levels, its value: a record of closures) and anything
 * computed from it, such as a scripted run's result, which is an ordinary
 * term. It does not hold a *running* app: the host keeps a session (the
 * app's hash, the current model, the messages so far), renders the view and
 * feeds events in. A session is host state.
 *
 * The host's types are declarations like any other. Since a declaration is
 * its hash (p33), the host recognises *its* `Node` by hash: any tree that
 * holds the same four declarations (grafted from the registry's `host`
 * package, or written out) gets the same hashes, and its apps run. */

let decls = [
  ("Node", "type Node msg = Txt Text | El Text [Attr msg] [Node msg] | Canvas Int Int [Shape]"),
  ("Attr", "type Attr msg = Class Text | Style Text Text | OnClick msg | OnInput (Text -> msg) | Value Text | Title Text"),
  /* x y w h colour; cx cy r colour; x y text colour */
  ("Shape", "type Shape = Rect Int Int Int Int Text | Circle Int Int Int Text | Label Int Int Text Text"),
  ("Sub", "type Sub msg = Every Int msg | Keys (Text -> msg)"),
];

/* the wired hash of each declaration, built once in a scratch store */
let canonical: Lazy.t(list((string, Hash.t))) =
  lazy({
    let st = Store.create();
    let w = Working.create(st, ~id="host", ~name="host");
    let wt = Working.commit(st, {...w, draft: List.map(((n, s)) => (n, Working.Text(s)), decls)}, "host");
    let wired = Translate.flatten(st, Translate.at(st, Store.L_wired, wt.head));
    List.map(((n, _)) => (n, List.assoc([n], wired)), decls);
  });

let hash_of = n => List.assoc(n, Lazy.force(canonical));
let node_hash = () => hash_of("Node");

/* ---- what an app is ----------------------------------------------------------- */

type shape = {
  model: Ty.t,
  msg: Ty.t,
  has_subs: bool,
};

/* the model and message types, if `ty` is an app's type */
let rec unforall = (t: Ty.t): Ty.t =>
  switch (t) {
  | Ty.Forall(b) => unforall(Ty.subst0(b, Ty.Unknown))
  | t => t
  };

/* (an app whose message type nothing fixes is generalized: forall msg. …) */
let app_type = (ty: Ty.t): option(shape) =>
  switch (unforall(Ty.strip_inferred(ty))) {
  | Ty.Record(fs) =>
    switch (List.assoc_opt("init", fs), List.assoc_opt("update", fs), List.assoc_opt("view", fs)) {
    | (Some(model), Some(_), Some(Ty.Arrow(_, Ty.Data(Ty.HRef(h), [msg])))) when h == node_hash() =>
      Some({model, msg, has_subs: List.mem_assoc("subs", fs)})
    | _ => None
    }
  | _ => None
  };

let is_app = (st: Store.t, th: Hash.t): bool =>
  switch (Store.get(st, th)) {
  | Some(Store.Typed(_, ty)) => app_type(ty) != None
  | _ => false
  };

/* ---- loading and stepping ------------------------------------------------------ */

type app = {
  typed: Hash.t, /* the app's typed hash: its identity */
  model_ty: Ty.t,
  init: Value.t,
  update: Value.t,
  view: Value.t,
  subs: option(Value.t),
};

let load = (st: Store.t, th: Hash.t): result(app, string) =>
  switch (Store.get(st, th)) {
  | Some(Store.Typed(_, ty)) =>
    switch (app_type(ty)) {
    | None => Error("not an app: its type is " ++ Ty.show(ty))
    | Some(shape) =>
      let v = Pipeline.exec(st, Pipeline.compile(st, th).output).output;
      switch (Store.get(st, v)) {
      | Some(Store.Value(Value.Record(fs))) =>
        switch (List.assoc_opt("init", fs), List.assoc_opt("update", fs), List.assoc_opt("view", fs)) {
        | (Some(init), Some(update), Some(view)) =>
          Ok({typed: th, model_ty: shape.model, init, update, view, subs: List.assoc_opt("subs", fs)})
        | _ => Error("the app's value lacks init, update or view")
        }
      | Some(Store.Value(v)) => Error("the app's value is " ++ Value.show(v))
      | Some(Store.Failure(_, m)) => Error(m)
      | _ => Error("no value")
      };
    }
  | Some(Store.Failure(_, m)) => Error(m)
  | _ => Error("not typed")
  };

let step = (st, app: app, model: Value.t, msg: Value.t): Value.t =>
  Pipeline.apply(st, Pipeline.apply(st, app.update, msg), model);

let view_value = (st, app: app, model: Value.t): Value.t => Pipeline.apply(st, app.view, model);

/* Is a model of `old`'s still a model of `new_`? The host keeps a session's
   model across an edit to the app when the model's type did not change. */
let same_model = (old: app, new_: app): bool => Ty.strip_inferred(old.model_ty) == Ty.strip_inferred(new_.model_ty);

/* a value's own hash: models are values, so a session's states are
   content-addressed too */
let value_hash = (v: Value.t): Hash.t => Hash.digest(p => Value.put(p, v));

/* ---- reading a view ---------------------------------------------------------------- */

type attr =
  | Class(string)
  | Style(string, string)
  | OnClick(Value.t)
  | OnInput(Value.t) /* a function from the input's text to a message */
  | Val(string)
  | Title(string);

type shape_ =
  | Rect(int, int, int, int, string)
  | Circle(int, int, int, string)
  | Label(int, int, string, string);

type node =
  | Txt(string)
  | El(string, list(attr), list(node))
  | Canvas(int, int, list(shape_))
  | Bad(string);

let fields = (v: Value.t): list(Value.t) =>
  switch (v) {
  | Value.Record(fs) => List.map(snd, fs) /* _0, _1, … sorted */
  | _ => []
  };

let text = v =>
  switch (v) {
  | Value.Text(s) => s
  | v => Value.show(v)
  };
let int = v =>
  switch (v) {
  | Value.Nat(n) => n
  | _ => 0
  };
let list = v =>
  switch (v) {
  | Value.List(vs) => vs
  | _ => []
  };

let attr = (v: Value.t): option(attr) =>
  switch (v) {
  | Value.Inj(tag, p) =>
    switch (tag, fields(p)) {
    | ("Class", [c]) => Some(Class(text(c)))
    | ("Style", [k, x]) => Some(Style(text(k), text(x)))
    | ("OnClick", [m]) => Some(OnClick(m))
    | ("OnInput", [f]) => Some(OnInput(f))
    | ("Value", [x]) => Some(Val(text(x)))
    | ("Title", [x]) => Some(Title(text(x)))
    | _ => None
    }
  | _ => None
  };

let shape = (v: Value.t): option(shape_) =>
  switch (v) {
  | Value.Inj(tag, p) =>
    switch (tag, fields(p)) {
    | ("Rect", [x, y, w, h, c]) => Some(Rect(int(x), int(y), int(w), int(h), text(c)))
    | ("Circle", [x, y, r, c]) => Some(Circle(int(x), int(y), int(r), text(c)))
    | ("Label", [x, y, s, c]) => Some(Label(int(x), int(y), text(s), text(c)))
    | _ => None
    }
  | _ => None
  };

let rec node = (v: Value.t): node =>
  switch (v) {
  | Value.Inj("Txt", p) =>
    switch (fields(p)) {
    | [s] => Txt(text(s))
    | _ => Bad("Txt")
    }
  | Value.Inj("El", p) =>
    switch (fields(p)) {
    | [tag, attrs, kids] => El(text(tag), List.filter_map(attr, list(attrs)), List.map(node, list(kids)))
    | _ => Bad("El")
    }
  | Value.Inj("Canvas", p) =>
    switch (fields(p)) {
    | [w, h, shapes] => Canvas(int(w), int(h), List.filter_map(shape, list(shapes)))
    | _ => Bad("Canvas")
    }
  | Value.Indet(w) => Bad("?(" ++ w ++ ")")
  | v => Bad(Value.show(v))
  };

/* the view as text: what an agent (or a test) reads */
let rec render_text = (~indent="", n: node): string =>
  switch (n) {
  | Txt(s) => indent ++ s
  | Bad(why) => indent ++ "⚠ " ++ why
  | Canvas(w, h, shapes) =>
    indent
    ++ Printf.sprintf("[canvas %dx%d]", w, h)
    ++ String.concat(
         "",
         List.map(
           s =>
             "\n"
             ++ indent
             ++ "  "
             ++ (
               switch (s) {
               | Rect(x, y, w, h, c) => Printf.sprintf("rect %d,%d %dx%d %s", x, y, w, h, c)
               | Circle(x, y, r, c) => Printf.sprintf("circle %d,%d r%d %s", x, y, r, c)
               | Label(x, y, t, c) => Printf.sprintf("label %d,%d %S %s", x, y, t, c)
               }
             ),
           shapes,
         ),
       )
  | El(tag, attrs, kids) =>
    let a =
      String.concat(
        "",
        List.map(
          fun
          | Class(c) => " class=" ++ c
          | Style(k, x) => " " ++ k ++ ":" ++ x
          | OnClick(m) => " onclick=" ++ Value.show(m)
          | OnInput(_) => " oninput"
          | Val(x) => " value=" ++ x
          | Title(x) => " title=" ++ x,
          attrs,
        ),
      );
    switch (kids) {
    | [] => indent ++ "<" ++ tag ++ a ++ "/>"
    | [Txt(s)] => indent ++ "<" ++ tag ++ a ++ "> " ++ s
    | kids =>
      indent ++ "<" ++ tag ++ a ++ ">" ++ String.concat("", List.map(k => "\n" ++ render_text(~indent=indent ++ "  ", k), kids))
    };
  };

/* ---- subscriptions ---------------------------------------------------------------- */

type sub =
  | Every(int, Value.t)
  | Keys(Value.t);

let subs = (st, app: app, model: Value.t): list(sub) =>
  switch (app.subs) {
  | None => []
  | Some(f) =>
    List.filter_map(
      v =>
        switch (v) {
        | Value.Inj("Every", p) =>
          switch (fields(p)) {
          | [ms, m] => Some(Every(int(ms), m))
          | _ => None
          }
        | Value.Inj("Keys", p) =>
          switch (fields(p)) {
          | [f] => Some(Keys(f))
          | _ => None
          }
        | _ => None
        },
      list(Pipeline.apply(st, f, model)),
    )
  };

/* ---- a scripted run ------------------------------------------------------------------ */

/* Fold the messages through update from init: every model on the way */
let run = (st, app: app, msgs: list(Value.t)): list((option(Value.t), Value.t)) => {
  let (_, trace) =
    List.fold_left(
      ((model, acc), m) => {
        let next = step(st, app, model, m);
        (next, [(Some(m), next), ...acc]);
      },
      (app.init, [(None, app.init)]),
      msgs,
    );
  List.rev(trace);
};
