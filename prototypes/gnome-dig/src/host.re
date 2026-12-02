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
  ("Node", "type Node msg = Txt Text | El Text [Attr msg] [Node msg] | Canvas Int Int [Shape] | Paint Int Int [Draw]"),
  ("Attr", "type Attr msg = Class Text | Style Text Text | OnClick msg | OnInput (Text -> msg) | Value Text | Title Text"),
  /* x y w h colour; cx cy r colour; x y text colour */
  ("Shape", "type Shape = Rect Int Int Int Int Text | Circle Int Int Int Text | Label Int Int Text Text"),
  ("Sub", "type Sub msg = Every Int msg | Keys (Text -> msg) | KeyUps (Text -> msg) | Frame (Float -> msg)"),
  /* gnome-dig: a painting is a list of canvas-2D commands, run in order on a
     W x H canvas, in its coordinates (floats). As the canvas does: styles and
     transforms persist until changed or restored; a path is begun, built,
     then filled or stroked. Group runs its commands between Save and Restore;
     Seq runs them as they are (a list nested, nothing saved). Pixels X Y W H SW SH PS
     draws an SW x SH image (each of PS a pixel, row by row, 0xRRGGBBAA) into the rectangle X Y W H,
     smoothed: the page's putImageData and drawImage, as a value. Align and Baseline set where
     text is put (textAlign, textBaseline). TextBoxPath T X Y PL EW H R begins a path: a box
     with corners of radius R round text T as the current font measures it (the host measures:
     the fonts are its), roundRect(X - tw/2 - PL, Y, tw + EW, H, R), tw the text's width. RoundRectR X Y W H TL TR BR BL
     a rounded rectangle's path with its own radius at each corner. ArcBack X Y R A0 A1 an arc
     anticlockwise (Arc's goes clockwise). Panel PIECES JOINER SPLIT ROOM MAXW K X Y TEXTX PILLL PILLW
     CENTER RADIUS LINEH PADH TEXTDY GAP PILLFILL FILL lays text out as the host measures it (the
     fonts are its; the page's own HUD layout): each piece wider than ROOM broken at SPLIT (each part
     but the last ending in SPLIT without its trailing space), the pieces joined by JOINER into as
     few lines as fit ROOM (greedy); TW the widest (no more than MAXW, if MAXW > 0); a rounded box
     (PILLFILL, RADIUS) at X (CENTER: X - TW/2 - PILLL), its top Y (Y < 0: the host's cursor),
     TW + PILLW wide, (PADH + LINEH n) K high; each line in FILL at TEXTX (CENTER: X), TEXTDY + LINEH j
     (times K) down; then the cursor is (PADH + GAP + LINEH n) K below the top. Below DS draws DS
     moved down to the cursor (what follows a panel whose height only the host knows); the cursor unmoved.
     Dash A B: strokes dashed A on, B off (the page's setLineDash([A, B])); Dash 0 0, solid again.
     StrokeText T X Y: T's outline drawn at X Y in the stroke colour (the page's strokeText).
     Identity: the transform set back to none (the page's setTransform(1, 0, 0, 1, 0, 0)), until the next Restore.
     Measure F T K: T measured in the font F (the context's own font left as it was: the page's measureText), and K of its width
     drawn; K's draws may measure again. Text laid out by its measure (words wrapped to a width, a box as wide as its widest line).
     Smooth B: whether pictures and Pixels are smoothed as they are scaled (imageSmoothingEnabled; on each frame). Blit W H F
     SX SY SW SH DX DY DW DH draws the part SX SY SW SH of the picture F (W x H) into DX DY DW DH:
     the page's drawImage of a part of a kept picture.
     Layer W H F draws a W x H picture at the origin (under the current
     transform, alpha, clip and blend), F {} being its commands. The host
     keeps a picture by F's key: its code and what it captured, hashed (a
     compiled closure's own key function; the VM's code hash and values), so
     F is called only for a picture not kept; equal keys, one picture, with no
     key written by hand. A picture's function should capture what it draws
     from and little more: a capture that changes every frame (the whole
     world) gives a new key every frame, a picture painted every frame. */
  (
    "Draw",
    "type Draw = Fill Text | Stroke Text | LineWidth Float | Alpha Float | Font Text | Cap Text | Join Text | Blend Text"
    ++ " | Save | Restore | Translate Float Float | Rotate Float | Scale Float Float"
    ++ " | Begin | MoveTo Float Float | LineTo Float Float | QuadTo Float Float Float Float"
    ++ " | BezierTo Float Float Float Float Float Float | Arc Float Float Float Float Float"
    ++ " | Ellipse Float Float Float Float Float Float Float | RectPath Float Float Float Float | RoundRect Float Float Float Float Float | Close"
    ++ " | FillPath | StrokePath | Clip | FillRect Float Float Float Float | StrokeRect Float Float Float Float"
    ++ " | FillText Text Float Float | LinearFill Float Float Float Float [Stop]"
    ++ " | RadialFill Float Float Float Float Float Float [Stop] | Group [Draw] | Seq [Draw] | Layer Float Float ({} -> [Draw])"
    ++ " | Pixels Float Float Float Float Int Int [Int] | Align Text | Baseline Text | TextBoxPath Text Float Float Float Float Float Float | RoundRectR Float Float Float Float Float Float Float Float | ArcBack Float Float Float Float Float"
    ++ " | Panel [Text] Text Text Float Float Float Float Float Float Float Float Bool Float Float Float Float Float Text Text | Below [Draw] | Smooth Bool"
    ++ " | Blit Float Float ({} -> [Draw]) Float Float Float Float Float Float Float Float | Dash Float Float | Identity | StrokeText Text Float Float | Measure Text Text (Float -> [Draw])",
  ),
  /* a gradient's colour stop: where (0 to 1), what colour */
  ("Stop", "type Stop = Stop Float Text"),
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

type draw =
  | DFill(string)
  | DStroke(string)
  | DLineWidth(float)
  | DAlpha(float)
  | DFont(string)
  | DCap(string)
  | DJoin(string)
  | DBlend(string)
  | DSave
  | DRestore
  | DTranslate(float, float)
  | DRotate(float)
  | DScale(float, float)
  | DBegin
  | DMoveTo(float, float)
  | DLineTo(float, float)
  | DQuadTo(float, float, float, float)
  | DBezierTo(float, float, float, float, float, float)
  | DArc(float, float, float, float, float)
  | DEllipse(float, float, float, float, float, float, float)
  | DRectPath(float, float, float, float)
  | DRoundRect(float, float, float, float, float)
  | DClose
  | DFillPath
  | DStrokePath
  | DClip
  | DFillRect(float, float, float, float)
  | DStrokeRect(float, float, float, float)
  | DFillText(string, float, float)
  | DLinear(float, float, float, float, list((float, string)))
  | DRadial(float, float, float, float, float, float, list((float, string)))
  | DGroup(list(draw))
  | DSeq(list(draw))
  | DPixels(float, float, float, float, int, int, list(int))
  | DAlign(string)
  | DBaseline(string)
  | DTextBoxPath(string, float, float, float, float, float, float)
  | DRoundRectR(float, float, float, float, float, float, float, float)
  | DArcBack(float, float, float, float, float)
  | DPanel(list(string), string, string, float, float, float, float, float, float, float, float, bool, float, float, float, float, float, string, string)
  | DBelow(list(draw))
  | DSmooth(bool)
  | DDash(float, float) /* setLineDash([a, b]); Dash 0 0, setLineDash([]) */
  | DIdentity /* setTransform(1, 0, 0, 1, 0, 0) */
  | DStrokeText(string, float, float)
  | DBlit(float, float, Value.t, float, float, float, float, float, float, float, float)
  | DLayer(float, float, Value.t) /* the function, called on a miss; kept by its key */
  | DMeasure(string, string, Value.t); /* the font, the text, the function of its width */

type node =
  | Txt(string)
  | El(string, list(attr), list(node))
  | Canvas(int, int, list(shape_))
  | Paint(int, int, list(draw))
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

let flt = v =>
  switch (v) {
  | Value.Float(x) => x
  | Value.Nat(n) => float_of_int(n)
  | _ => 0.
  };

let stop = (v: Value.t): option((float, string)) =>
  switch (v) {
  | Value.Inj("Stop", p) =>
    switch (fields(p)) {
    | [a, c] => Some((flt(a), text(c)))
    | _ => None
    }
  | _ => None
  };

let rec draw = (v: Value.t): option(draw) =>
  switch (v) {
  | Value.Inj(tag, p) =>
    let f = flt;
    switch (tag, fields(p)) {
    | ("Fill", [c]) => Some(DFill(text(c)))
    | ("Stroke", [c]) => Some(DStroke(text(c)))
    | ("LineWidth", [x]) => Some(DLineWidth(f(x)))
    | ("Alpha", [x]) => Some(DAlpha(f(x)))
    | ("Font", [x]) => Some(DFont(text(x)))
    | ("Cap", [x]) => Some(DCap(text(x)))
    | ("Join", [x]) => Some(DJoin(text(x)))
    | ("Blend", [x]) => Some(DBlend(text(x)))
    | ("Save", []) => Some(DSave)
    | ("Restore", []) => Some(DRestore)
    | ("Translate", [x, y]) => Some(DTranslate(f(x), f(y)))
    | ("Rotate", [a]) => Some(DRotate(f(a)))
    | ("Scale", [x, y]) => Some(DScale(f(x), f(y)))
    | ("Begin", []) => Some(DBegin)
    | ("MoveTo", [x, y]) => Some(DMoveTo(f(x), f(y)))
    | ("LineTo", [x, y]) => Some(DLineTo(f(x), f(y)))
    | ("QuadTo", [a, b, c, d]) => Some(DQuadTo(f(a), f(b), f(c), f(d)))
    | ("BezierTo", [a, b, c, d, e, g]) => Some(DBezierTo(f(a), f(b), f(c), f(d), f(e), f(g)))
    | ("Arc", [x, y, r, a0, a1]) => Some(DArc(f(x), f(y), f(r), f(a0), f(a1)))
    | ("Ellipse", [x, y, rx, ry, rot, a0, a1]) => Some(DEllipse(f(x), f(y), f(rx), f(ry), f(rot), f(a0), f(a1)))
    | ("RectPath", [x, y, w, h]) => Some(DRectPath(f(x), f(y), f(w), f(h)))
    | ("RoundRect", [x, y, w, h, r]) => Some(DRoundRect(f(x), f(y), f(w), f(h), f(r)))
    | ("Close", []) => Some(DClose)
    | ("FillPath", []) => Some(DFillPath)
    | ("StrokePath", []) => Some(DStrokePath)
    | ("Clip", []) => Some(DClip)
    | ("FillRect", [x, y, w, h]) => Some(DFillRect(f(x), f(y), f(w), f(h)))
    | ("StrokeRect", [x, y, w, h]) => Some(DStrokeRect(f(x), f(y), f(w), f(h)))
    | ("FillText", [t, x, y]) => Some(DFillText(text(t), f(x), f(y)))
    | ("LinearFill", [a, b, c, d, ss]) => Some(DLinear(f(a), f(b), f(c), f(d), List.filter_map(stop, list(ss))))
    | ("RadialFill", [a, b, c, d, e, g, ss]) =>
      Some(DRadial(f(a), f(b), f(c), f(d), f(e), f(g), List.filter_map(stop, list(ss))))
    | ("Group", [ds]) => Some(DGroup(List.filter_map(draw, list(ds))))
    | ("Seq", [ds]) => Some(DSeq(List.filter_map(draw, list(ds))))
    | ("Pixels", [x, y, w, h, Value.Nat(sw), Value.Nat(sh), ps]) =>
      Some(DPixels(f(x), f(y), f(w), f(h), sw, sh, List.filter_map(fun | Value.Nat(n) => Some(n) | _ => None, list(ps))))
    | ("Layer", [w, h, fn]) => Some(DLayer(f(w), f(h), fn))
    | ("Measure", [ft, t, fn]) => Some(DMeasure(text(ft), text(t), fn))
    | ("Align", [t]) => Some(DAlign(text(t)))
    | ("Panel", [ps, j, sp, room, mw, k, x, y, tx, pl, pw, c, rad, lh, ph, tdy, gap, pf, fl]) =>
      Some(DPanel(switch (ps) { | Value.List(l) => List.map(text, l) | _ => [] }, text(j), text(sp), f(room), f(mw), f(k), f(x), f(y), f(tx), f(pl), f(pw),
                  switch (c) { | Value.Bool(b) => b | _ => false }, f(rad), f(lh), f(ph), f(tdy), f(gap), text(pf), text(fl)))
    | ("Dash", [a, b]) => Some(DDash(f(a), f(b)))
    | ("Identity", []) => Some(DIdentity)
    | ("StrokeText", [t, x, y]) => Some(DStrokeText(text(t), f(x), f(y)))
    | ("Smooth", [b]) => Some(DSmooth(switch (b) { | Value.Bool(x) => x | _ => true }))
    | ("Below", [ds]) => Some(DBelow(List.filter_map(draw, list(ds))))
    | ("ArcBack", [x, y, r, a0, a1]) => Some(DArcBack(f(x), f(y), f(r), f(a0), f(a1)))
    | ("RoundRectR", [x, y, w, h, a, b, c, d]) => Some(DRoundRectR(f(x), f(y), f(w), f(h), f(a), f(b), f(c), f(d)))
    | ("Baseline", [t]) => Some(DBaseline(text(t)))
    | ("TextBoxPath", [t, x, y, pl, ew, h, r]) => Some(DTextBoxPath(text(t), f(x), f(y), f(pl), f(ew), f(h), f(r)))
    | ("Blit", [w, h, fn, sx, sy, sw, sh, dx, dy, dw, dh]) => Some(DBlit(f(w), f(h), fn, f(sx), f(sy), f(sw), f(sh), f(dx), f(dy), f(dw), f(dh)))
    | _ => None
    };
  | _ => None
  };

/* the texts a painting writes, where: what an agent reads of a picture */
let rec painted_texts = (ds: list(draw)): list((string, float, float)) =>
  List.concat_map(
    fun
    | DFillText(t, x, y) | DStrokeText(t, x, y) => [(t, x, y)]
    | DGroup(ds) | DBelow(ds) => painted_texts(ds)
    | DSeq(ds) => painted_texts(ds)
    | _ => [],
    ds,
  );

let rec count_draws = (ds: list(draw)): int =>
  List.fold_left((n, d) => n + (switch (d) { | DGroup(ds) => 1 + count_draws(ds) | DSeq(ds) | DBelow(ds) => count_draws(ds) | _ => 1 }), 0, ds);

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
  | Value.Inj("Paint", p) =>
    switch (fields(p)) {
    | [w, h, ds] => Paint(int(w), int(h), List.filter_map(draw, list(ds)))
    | _ => Bad("Paint")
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
  | Paint(w, h, ds) =>
    indent
    ++ Printf.sprintf("[painting %dx%d: %d commands]", w, h, count_draws(ds))
    ++ String.concat("", List.map(((t, x, y)) => Printf.sprintf("\n%s  text %.0f,%.0f %S", indent, x, y, t), painted_texts(ds)))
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
  | Keys(Value.t)
  | KeyUps(Value.t)
  | Frame(Value.t); /* gnome-dig: once a display frame, with its time in ms */

/* gnome-dig: subscriptions from their values (as the app's subs function returns them) */
let subs_of_values = (vs: list(Value.t)): list(sub) =>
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
      | Value.Inj("KeyUps", p) =>
        switch (fields(p)) {
        | [f] => Some(KeyUps(f))
        | _ => None
        }
      | Value.Inj("Frame", p) =>
        switch (fields(p)) {
        | [f] => Some(Frame(f))
        | _ => None
        }
      | _ => None
      },
    vs,
  );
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
        | Value.Inj("KeyUps", p) =>
          switch (fields(p)) {
          | [f] => Some(KeyUps(f))
          | _ => None
          }
        | Value.Inj("Frame", p) =>
          switch (fields(p)) {
          | [f] => Some(Frame(f))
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
