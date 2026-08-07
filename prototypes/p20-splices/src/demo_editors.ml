(* The rich-editor demo content, as source text.

   Everything here is an ordinary arbor definition — the p18 editors (`Paint.rgb`,
   `Paint.gray`, `Paint.duo`, `Paint.gradient`, `Geom.pointEditor`) and p19's table
   editor, plus the widget vocabulary they are written against. It lives in `src/`
   rather than in `web/` for one reason: it is the most intricate arbor code in the
   prototype — a `view` that dispatches on a variant, an indexed list rebuild
   folded into a function of the index, a `fix` that generates rows — and it should
   be TESTED rather than eyeballed in a browser. `test/test_p20.re` seeds it into a
   fresh store and checks that every provider is recognized, every view renders,
   and every seeded test passes.

   `seed` returns the failures it collected rather than raising: a demo that seeds
   nine tenths of itself is still worth showing, and the interface can say what is
   missing. An empty list is the expected result. *)

let seed ~(store : Store.t) ~(ns : Namespace.t) ~(att : Attachment.t)
    ~(mint_src : Mint.source) : string list =
  let errors = ref [] in
  let fail where msg = errors := (where ^ ": " ^ msg) :: !errors in
  (* declare a type by name; a sig declaration is the mint site for its component
     labels (ascription matches BY LABEL) *)
  let define_type name body_s =
    match Parse.parse_ty body_s with
    | Error e -> fail name e; None
    | Ok sty -> (
        match Resolver.resolve_ty ~ns ~st:store ~mint:(Some mint_src) sty with
        | Error e -> fail name e; None
        | Ok h -> (try Namespace.rebind ns ~name h with _ -> ()); Some h)
  in
  (* parse + resolve + commit `name : ann = expr` *)
  let define_str name opens ty_s expr_s =
    match (Parse.parse_ty ty_s, Parse.parse_expr expr_s) with
    | Error e, _ | _, Error e -> fail name e; None
    | Ok sty, Ok se -> (
        (* resolve the annotation FIRST (with minting) so a record interface mints
           its field labels before the body's record literal resolves them *)
        match Resolver.resolve_ty ~ns ~st:store ~mint:(Some mint_src) sty with
        | Error e -> fail name e; None
        | Ok ann -> (
            match Resolver.resolve ~ctx:[] ~mint:(Some mint_src) ~ns ~st:store se with
            | Error e -> fail name e; None
            | Ok node -> (
                let ctx = Editing_context.make () in
                List.iter (fun o -> Editing_context.open_type ctx o) opens;
                match Editing_context.commit store ctx ~term:node ~ann with
                | Ok (h, _) -> (try Namespace.rebind ns ~name h with _ -> ()); Some h
                | Error e -> fail name e; None)))
  in
  (* bind a term with no annotation (its synthesized type) *)
  let define_raw name expr_s =
    match Parse.parse_expr expr_s with
    | Error e -> fail name e; None
    | Ok se -> (
        match Resolver.resolve ~ctx:[] ~mint:(Some mint_src) ~ns ~st:store se with
        | Error e -> fail name e; None
        | Ok node -> (
            match Store.ingest_term store node with
            | Error e -> fail name e; None
            | Ok h -> (try Namespace.rebind ns ~name h with _ -> ()); Some h))
  in
  (* declare a parameterized type synonym — a definition like any other since p19,
     so this is `define_type` with parameters *)
  let define_syn src =
    match Parse.parse_ty_decl src with
    | Error e -> fail src e; None
    | Ok (name, params, body) -> (
        match
          Resolver.declare_synonym ~ns ~st:store ~mint:(Some mint_src) ~name ~params
            body
        with
        | Error e -> fail name e; None
        | Ok h -> Some h)
  in
  (* a boolean expression carrying the `test` aspect *)
  let test_str name expr_s =
    match define_str name [] "Bool" expr_s with
    | Some h -> Attachment.mark att ~aspect:"test" h
    | None -> ()
  in
  (* ---- p18: rich editors — user-definable GUIs as stored definitions ----

     A provider is an ordinary module ascribed to a five-component sig. Nothing
     below is privileged by the substrate: the only thing that makes these
     "editors" is the `rich-editor` mark, and the only thing that makes one
     applicable to a term is that their expansion types are equal.

     Five of them, each earning its place:
       Paint.rgb      — three sliders + a live patch over a { r, g, b } model
       Paint.gray     — a DIFFERENT model (one channel) at the SAME expansion
                        type, so a Color term offers two editors and can switch
       Paint.duo      — its `view` CALLS Paint.rgb's, lifted by Ui.map
       Paint.gradient — a different EXPANSION TYPE (List Color), an `expand` that
                        computes rather than returns its model, a Bool in the
                        model (Ui.toggle), and a preview strip built with `fold`
       Geom.pointEditor — a 2D drag surface (Ui.pad): one gesture, two coordinates *)
  let provider name sig_s struct_s =
    match define_type (name ^ "Sig") sig_s with
    | None -> ()
    | Some _ -> (
        match define_str name [] (name ^ "Sig") (struct_s ^ " :> " ^ name ^ "Sig") with
        | Some h -> Attachment.mark att ~aspect:Rich_editor.aspect h
        | None -> ())
  in
  (* ---- p19: the widget vocabulary, seeded as ordinary definitions ----
     `Ui[m]`, `UiF[m, w]` and ten constructors including `Ui.map`. Nothing below
     this line uses a substrate widget form, because there are none left; every
     `Ui.slider [M] …` is an application of a stored polymorphic function. Look at
     `Ui.map` in the browser: it is the widget interpreter, in the store. *)
  (match Ui_vocab.seed ~st:store ~ns ~mint:mint_src with
   | Ok () -> ()
   | Error e -> fail "Ui (widget vocabulary)" e);
  (* declared by the p16 records section too; a record type is structural, so
     re-declaring is the same hash and the same labels *)
  ignore (define_type "Geom.Point" "{ x: Int, y: Int }");
  ignore (define_type "Paint.Color" "{ r: Int, g: Int, b: Int }");
  provider "Paint.rgb"
    ("sig { type model = Paint.Color, init: model, view: model -> Ui[model], "
     ^ "expand: model -> Paint.Color, absorb: Paint.Color -> model }")
    ("struct { type model = Paint.Color, init = { r = 120, g = 80, b = 200 }, "
     ^ "view = \\m: Paint.Color. Ui.col [Paint.Color] [| Ui.row [Paint.Color] [| "
     ^ "Ui.slider [Paint.Color] m#r (\\n: Int. { r = n, g = m#g, b = m#b }), "
     ^ "Ui.slider [Paint.Color] m#g (\\n: Int. { r = m#r, g = n, b = m#b }), "
     ^ "Ui.slider [Paint.Color] m#b (\\n: Int. { r = m#r, g = m#g, b = n }) |], "
     ^ "Ui.swatch [Paint.Color] m#r m#g m#b |], "
     ^ "expand = \\m: Paint.Color. m, absorb = \\c: Paint.Color. c }");
  (* `absorb` here is LOSSY on purpose (it keeps only the red channel): switching
     a Color term from rgb to gray discards two channels. That is why no
     round-trip law is imposed on absorb/expand — see 00-scope.md. *)
  provider "Paint.gray"
    ("sig { type model = Int, init: model, view: model -> Ui[model], "
     ^ "expand: model -> Paint.Color, absorb: Paint.Color -> model }")
    ("struct { type model = Int, init = 128, "
     ^ "view = \\m: Int. Ui.col [Int] [| Ui.slider [Int] m (\\n: Int. n), "
     ^ "Ui.swatch [Int] m m m |], "
     ^ "expand = \\m: Int. { r = m, g = m, b = m }, absorb = \\c: Paint.Color. c#r }");
  (* widget composition: duo's view embeds rgb's twice, and `Ui.map` lifts each
     embedded model update into the correct half of the outer model. In p18 that
     lift was a substrate constructor (`@wmap`); here it is a stored definition
     the user could have written, which is the whole point of the migration. *)
  ignore (define_type "Paint.Duo" "{ lo: Paint.Color, hi: Paint.Color }");
  provider "Paint.duo"
    ("sig { type model = Paint.Duo, init: model, view: model -> Ui[model], "
     ^ "expand: model -> Paint.Duo, absorb: Paint.Duo -> model }")
    ("struct { type model = Paint.Duo, "
     ^ "init = { lo = { r = 200, g = 40, b = 40 }, hi = { r = 40, g = 80, b = 200 } }, "
     ^ "view = \\m: Paint.Duo. Ui.col [Paint.Duo] [| "
     ^ "Ui.map [Paint.Color] [Paint.Duo] (\\c: Paint.Color. { lo = c, hi = m#hi }) "
     ^ "(Paint.rgb#view m#lo), "
     ^ "Ui.map [Paint.Color] [Paint.Duo] (\\c: Paint.Color. { lo = m#lo, hi = c }) "
     ^ "(Paint.rgb#view m#hi) |], "
     ^ "expand = \\m: Paint.Duo. m, absorb = \\q: Paint.Duo. q }");
  (* ---- the gradient editor: the one whose `expand` does real work ----
     `Paint.mix` interpolates (which is why p18 added a Div prim), and
     `Paint.stops` is shared by BOTH the expansion and the view's preview strip —
     so the preview is guaranteed to be what the term will mean. *)
  ignore (define_str "Paint.black" [] "Paint.Color" "{ r = 0, g = 0, b = 0 }");
  ignore
    (define_str "Paint.mix" [] "Paint.Color -> Paint.Color -> Int -> Paint.Color"
       ("\\x: Paint.Color. \\y: Paint.Color. \\k: Int. "
        ^ "{ r = x#r + (y#r - x#r) mul k div 4, "
        ^ "g = x#g + (y#g - x#g) mul k div 4, "
        ^ "b = x#b + (y#b - x#b) mul k div 4 }"));
  (* GradM reuses the lo/hi labels Paint.Duo declared — same name, same label
     (p16's intentional sharing); `flip` is new *)
  ignore
    (define_type "Paint.GradM"
       "{ lo: Paint.Color, hi: Paint.Color, flip: Bool }");
  ignore
    (define_str "Paint.stops" [] "Paint.GradM -> List Paint.Color"
       ("\\m: Paint.GradM. if m#flip "
        ^ "then [| Paint.mix m#hi m#lo 0, Paint.mix m#hi m#lo 1, Paint.mix m#hi m#lo 2, "
        ^ "Paint.mix m#hi m#lo 3, Paint.mix m#hi m#lo 4 |] "
        ^ "else [| Paint.mix m#lo m#hi 0, Paint.mix m#lo m#hi 1, Paint.mix m#lo m#hi 2, "
        ^ "Paint.mix m#lo m#hi 3, Paint.mix m#lo m#hi 4 |]"));
  provider "Paint.gradient"
    ("sig { type model = Paint.GradM, init: model, view: model -> Ui[model], "
     ^ "expand: model -> List Paint.Color, absorb: List Paint.Color -> model }")
    ("struct { type model = Paint.GradM, "
     ^ "init = { lo = { r = 20, g = 30, b = 90 }, hi = { r = 240, g = 180, b = 60 }, flip = false }, "
     ^ "view = \\m: Paint.GradM. Ui.col [Paint.GradM] [| "
     ^ "Ui.map [Paint.Color] [Paint.GradM] "
     ^ "(\\c: Paint.Color. { lo = c, hi = m#hi, flip = m#flip }) (Paint.rgb#view m#lo), "
     ^ "Ui.map [Paint.Color] [Paint.GradM] "
     ^ "(\\c: Paint.Color. { lo = m#lo, hi = c, flip = m#flip }) (Paint.rgb#view m#hi), "
     ^ "Ui.toggle [Paint.GradM] m#flip (\\f: Bool. { lo = m#lo, hi = m#hi, flip = f }), "
     (* the preview strip: fold the SAME stops the expansion produces into a row
        of swatches, so what you see is what the committed term means *)
     ^ "Ui.row [Paint.GradM] (fold (Paint.stops m) (nil [Ui[Paint.GradM]]) "
     ^ "(\\c: Paint.Color. \\acc: List Ui[Paint.GradM]. "
     ^ "cons (Ui.swatch [Paint.GradM] c#r c#g c#b) acc)) |], "
     ^ "expand = Paint.stops, "
     (* faithful absorb: first element via fold-returns-head, last via a
        (found, value) pair accumulator — endpoints survive a round trip *)
     ^ "absorb = \\cs: List Paint.Color. "
     ^ "{ lo = fold cs Paint.black (\\c: Paint.Color. \\acc: Paint.Color. c), "
     ^ "hi = snd (fold cs (false, Paint.black) "
     ^ "(\\c: Paint.Color. \\acc: Bool * Paint.Color. if fst acc then acc else (true, c))), "
     ^ "flip = false } }");
  (* ---- a 2D drag surface: one gesture sets both coordinates ---- *)
  provider "Geom.pointEditor"
    ("sig { type model = Geom.Point, init: model, view: model -> Ui[model], "
     ^ "expand: model -> Geom.Point, absorb: Geom.Point -> model }")
    ("struct { type model = Geom.Point, init = { x = 60, y = 180 }, "
     ^ "view = \\p: Geom.Point. Ui.col [Geom.Point] [| "
     ^ "Ui.pad [Geom.Point] p#x p#y (\\nx: Int. \\ny: Int. { x = nx, y = ny }), "
     ^ "Ui.row [Geom.Point] [| Ui.slider [Geom.Point] p#x (\\n: Int. { x = n, y = p#y }), "
     ^ "Ui.slider [Geom.Point] p#y (\\n: Int. { x = p#x, y = n }) |] |], "
     ^ "expand = \\p: Geom.Point. p, absorb = \\p: Geom.Point. p }");
  (* hand-written values, made by no editor at all — select one in the browser to
     see every compatible editor offered on a term none of them produced (the
     absorb path); an editor's own output shows the provenance path instead *)
  ignore (define_str "Paint.teal" [] "Paint.Color" "{ r = 0, g = 160, b = 160 }");
  test_str "RichEditors.Tests.expansion_type" "(Paint.rgb#expand Paint.rgb#init)#r == 120";
  test_str "RichEditors.Tests.gray_absorb_is_lossy"
    "(Paint.gray#expand (Paint.gray#absorb Paint.teal))#g == 0";
  test_str "RichEditors.Tests.rgb_absorb_is_faithful"
    "(Paint.rgb#expand (Paint.rgb#absorb Paint.teal))#g == 160";
  (* the gradient's endpoints survive expand-then-absorb, unlike gray's channels *)
  test_str "RichEditors.Tests.gradient_endpoints_round_trip"
    ("(Paint.gradient#absorb (Paint.gradient#expand Paint.gradient#init))#hi#r == 240");
  test_str "RichEditors.Tests.gradient_interpolates"
    "(Paint.mix Paint.black { r = 100, g = 100, b = 100 } 2)#r == 50";
  (* ---- p19: the table editor — the case p18 could not express ----

     p18's `expand` could not loop, so `Paint.gradient` has exactly five stops.
     A table needs *variable length*: add a row, delete a row. That needs
     generation (`fix`), a heterogeneous cell (a variant, eliminated by `case` to
     choose the widget), text (`Str`), and per-field update (`{ m with ... }`) —
     which is the whole of p19 in one editor.

     Lists have only `fold`, no destructuring, so indexed rebuild folds into a
     FUNCTION of the index and applies it to 0. That is the load-bearing trick
     here; `Tab.setAt` and `Tab.removeAt` are worth reading. *)
  ignore (define_type "Tab.Cell" "variant { ctext: Str, cnum: Int }");
  ignore (define_type "Tab.Model" "{ rows: List Tab.Cell }");
  (* System-F earns its keep: ONE append, used at List Tab.Cell AND at
     List Ui[Tab.Model]. *)
  ignore
    (define_raw "Tab.app"
       "/\\a. \\pre: List a. \\post: List a.         fold pre post (\\x: a. \\acc: List a. cons x acc)");
  ignore
    (define_raw "Tab.setAt"
       "\\i: Int. \\c: Tab.Cell. \\rows: List Tab.Cell.         (fold rows (\\k: Int. nil [Tab.Cell])           (\\x: Tab.Cell. \\acc: Int -> List Tab.Cell. \\k: Int.              if k == i then cons c (acc (k + 1)) else cons x (acc (k + 1)))) 0");
  ignore
    (define_raw "Tab.removeAt"
       "\\i: Int. \\rows: List Tab.Cell.         (fold rows (\\k: Int. nil [Tab.Cell])           (\\x: Tab.Cell. \\acc: Int -> List Tab.Cell. \\k: Int.              if k == i then acc (k + 1) else cons x (acc (k + 1)))) 0");
  (* GENERATION rather than consumption — `fold` cannot do this, `fix` can *)
  ignore
    (define_raw "Tab.blank"
       "fix f: Int -> List Tab.Cell. \\n: Int.         if n == 0 then nil [Tab.Cell]         else cons (inject [Tab.Cell] ctext \"\") (f (n - 1))");
  (* ---- p19: the table editor, in MVU form ----

     The one editor with real actions, and the one that shows what the `update`
     split buys. Compare the five replace-style editors above: every handler there
     rebuilds the whole model and therefore CLOSES OVER the model as of its render,
     so two interactions against one rendered widget both compute from that snapshot
     and the second silently wins. Here a handler builds an ACTION and `update` folds
     it into whatever the model is at the moment of the interaction.

     The visible consequence is that `cellView`, `rowView` and `controls` stop taking
     the model at all — `Tab.controls` is a CONSTANT — because a view that emits
     actions needs only the data it draws. That is not a stylistic win; it is the
     same reason the composition case gets simpler (`Ui.map [inner] [outer] Wrap`
     rather than a model rebuild capturing the outer model). *)
  ignore
    (define_type "Tab.Action"
       "variant { setText: { at: Int, text: Str }, setNum: { at: Int, num: Int }, \
        removeRow: Int, addText: {}, addNum: {}, reset: {} }");
  (* `{}` is unit — the empty record. Three of the six actions carry no data, which
     is exactly where p18's vestigial `Bool` stopped being tolerable. *)
  ignore
    (define_raw "Tab.update"
       "\\a: Tab.Action. \\m: Tab.Model. \
        case a of { \
          setText r -> { m with rows = Tab.setAt r#at (inject [Tab.Cell] ctext r#text) m#rows }, \
          setNum r -> { m with rows = Tab.setAt r#at (inject [Tab.Cell] cnum r#num) m#rows }, \
          removeRow i -> { m with rows = Tab.removeAt i m#rows }, \
          addText u -> { m with rows = Tab.app [Tab.Cell] m#rows [| inject [Tab.Cell] ctext \"\" |] }, \
          addNum u -> { m with rows = Tab.app [Tab.Cell] m#rows [| inject [Tab.Cell] cnum 0 |] }, \
          reset u -> { m with rows = Tab.blank 3 } \
        }");
  (* the cell's variant still decides which WIDGET it gets — `case` in a view — but
     the handler now names an action instead of computing a model *)
  ignore
    (define_raw "Tab.cellView"
       "\\k: Int. \\x: Tab.Cell. \
        case x of { \
          ctext s -> Ui.field [Tab.Action] s \
            (\\ns: Str. inject [Tab.Action] setText { at = k, text = ns }), \
          cnum n -> Ui.slider [Tab.Action] n \
            (\\nn: Int. inject [Tab.Action] setNum { at = k, num = nn }) \
        }");
  ignore
    (define_raw "Tab.rowView"
       "\\k: Int. \\x: Tab.Cell. \
        Ui.row [Tab.Action] [| Tab.cellView k x, \
          Ui.button [Tab.Action] \"x\" \
            (\\u: {}. inject [Tab.Action] removeRow k) |]");
  ignore
    (define_raw "Tab.views"
       "\\m: Tab.Model. \
        (fold m#rows (\\k: Int. nil [Ui[Tab.Action]]) \
          (\\x: Tab.Cell. \\acc: Int -> List Ui[Tab.Action]. \\k: Int. \
             cons (Tab.rowView k x) (acc (k + 1)))) 0");
  (* no model parameter at all — the controls are the same three buttons whatever
     the table contains *)
  ignore
    (define_raw "Tab.controls"
       "Ui.row [Tab.Action] [| \
          Ui.button [Tab.Action] \"+ text\" (\\u: {}. inject [Tab.Action] addText {}), \
          Ui.button [Tab.Action] \"+ num\" (\\u: {}. inject [Tab.Action] addNum {}), \
          Ui.button [Tab.Action] \"reset\" (\\u: {}. inject [Tab.Action] reset {}) |]");
  ignore
    (define_raw "Tab.view"
       "\\m: Tab.Model. \
        Ui.col [Tab.Action] (Tab.app [Ui[Tab.Action]] (Tab.views m) [| Tab.controls |])");
  provider "Tab.editor"
    ("sig { type model = Tab.Model, type action = Tab.Action, init: model, "
     ^ "view: model -> Ui[action], update: action -> model -> model, "
     ^ "expand: model -> List Tab.Cell, absorb: List Tab.Cell -> model }")
    ("struct { type model = Tab.Model, type action = Tab.Action, "
     ^ "init = { rows = Tab.blank 2 }, view = Tab.view, update = Tab.update, "
     ^ "expand = \\m: Tab.Model. m#rows, "
     ^ "absorb = \\cs: List Tab.Cell. { rows = cs } }");
  ignore (define_raw "Tab.demo" "Tab.blank 2");
  test_str "Table.Tests.blank_generates"
    "(fold (Tab.blank 4) 0 (\\x: Tab.Cell. \\acc: Int. acc + 1)) == 4";
  test_str "Table.Tests.setAt_replaces"
    ("(fold (Tab.setAt 1 (inject [Tab.Cell] cnum 9) (Tab.blank 3)) 0 "
     ^ "(\\x: Tab.Cell. \\acc: Int. case x of { ctext s -> acc, cnum n -> acc + n })) == 9");
  test_str "Table.Tests.removeAt_shortens"
    "(fold (Tab.removeAt 0 (Tab.blank 3)) 0 (\\x: Tab.Cell. \\acc: Int. acc + 1)) == 2";
  test_str "RichEditors.Tests.gradient_flip_reverses"
    ("(fold (Paint.stops { lo = Paint.black, hi = { r = 100, g = 0, b = 0 }, flip = true }) "
     ^ "Paint.black (\\c: Paint.Color. \\acc: Paint.Color. c))#r == 100");
  (* ---- p19: the JSON tree editor — recursion in the MODEL ----

     The table editor's model is a list, so its actions address a cell by one index.
     A tree needs a PATH, and the way to get one without inventing path machinery is
     to make the action type recursive too:

       type Json.ActF[a] = variant { …, into: { at: Int, sub: a } }
       Json.Act = mu a. Json.ActF[a]

     Then a parent's view maps its child's actions through `Json.aInto k`, and
     `Ui.map` — Elm's `Html.map`, a stored definition since the vocabulary moved into
     the store — builds the path one level at a time as the tree nests. A slider three
     levels down emits `into{0, into{2, into{1, setNum 42}}}` without any node knowing
     where it sits. That is the whole point of this editor, and it is the first thing
     here that needs recursion on BOTH sides of view/update.

     `Json.update`'s `into` arm is the mirror image: descend by rebuilding the
     addressed child with `upd r#sub` applied to it. Note `Json.onArr`/`Json.onObj`
     composed — `onObj f (onArr g j)` rewrites whichever container `j` is and passes
     the other through, which keeps the six-arm exhaustive `case` in two places
     instead of six.

     Where a SPLICE would go, when this line has holes again: one more arm on
     `Json.NodeF` — say `jexpr`, whose payload is a client sub-expression of type
     `Json` — plus a renderer case. The editor's shape is already right for it; what
     is missing is quotation-as-data (a model that can name a term) and an evaluator
     for incomplete programs. See open-questions. *)
  ignore
    (define_syn
       "type Json.NodeF[j] = variant { jnull: {}, jbool: Bool, jnum: Int, \
        jstr: Str, jarr: List j, jobj: List { key: Str, val: j } }");
  ignore (define_type "Json" "mu j. Json.NodeF[j]");
  ignore (define_type "Json.Field" "{ key: Str, val: Json }");
  ignore
    (define_syn
       "type Json.ActF[a] = variant { setNull: {}, setBool: Bool, setNum: Int, \
        setStr: Str, setArr: {}, setObj: {}, push: {}, remove: Int, \
        setKey: { at: Int, key: Str }, into: { at: Int, sub: a }, \
        setSub: Json }");
  ignore (define_type "Json.Act" "mu a. Json.ActF[a]");
  (* value constructors — `fold` of `inject`, exactly as the widget vocabulary's *)
  let jcon name body = ignore (define_raw name body) in
  jcon "Json.null" "fold [Json] (inject [Json.NodeF[Json]] jnull {})";
  jcon "Json.bool" "\\b: Bool. fold [Json] (inject [Json.NodeF[Json]] jbool b)";
  jcon "Json.num" "\\n: Int. fold [Json] (inject [Json.NodeF[Json]] jnum n)";
  jcon "Json.str" "\\s: Str. fold [Json] (inject [Json.NodeF[Json]] jstr s)";
  jcon "Json.arr" "\\xs: List Json. fold [Json] (inject [Json.NodeF[Json]] jarr xs)";
  jcon "Json.obj"
    "\\fs: List Json.Field. fold [Json] (inject [Json.NodeF[Json]] jobj fs)";
  jcon "Json.field" "\\k: Str. \\v: Json. { key = k, val = v }";
  (* action constructors *)
  let acon name body = ignore (define_raw name body) in
  acon "Json.aNull" "fold [Json.Act] (inject [Json.ActF[Json.Act]] setNull {})";
  acon "Json.aBool"
    "\\b: Bool. fold [Json.Act] (inject [Json.ActF[Json.Act]] setBool b)";
  acon "Json.aNum" "\\n: Int. fold [Json.Act] (inject [Json.ActF[Json.Act]] setNum n)";
  acon "Json.aStr" "\\s: Str. fold [Json.Act] (inject [Json.ActF[Json.Act]] setStr s)";
  acon "Json.aArr" "fold [Json.Act] (inject [Json.ActF[Json.Act]] setArr {})";
  acon "Json.aObj" "fold [Json.Act] (inject [Json.ActF[Json.Act]] setObj {})";
  acon "Json.aPush" "fold [Json.Act] (inject [Json.ActF[Json.Act]] push {})";
  acon "Json.aRemove"
    "\\i: Int. fold [Json.Act] (inject [Json.ActF[Json.Act]] remove i)";
  acon "Json.aSetKey"
    "\\i: Int. \\k: Str. \
     fold [Json.Act] (inject [Json.ActF[Json.Act]] setKey { at = i, key = k })";
  (* p20: replace the addressed subtree with a whole document. This is what the splice
     picker emits — and note the payload is an ordinary `Json`, not a reference to one.
     The reference rides along INSIDE the value (`Eval.VRef`), so neither the action
     type, the update function nor `expand` mentions splices at all. *)
  acon "Json.aSetSub"
    "\\d: Json. fold [Json.Act] (inject [Json.ActF[Json.Act]] setSub d)";
  (* the one that builds a path: wrap a child's action with the child's index *)
  acon "Json.aInto"
    "\\i: Int. \\a: Json.Act. \
     fold [Json.Act] (inject [Json.ActF[Json.Act]] into { at = i, sub = a })";
  (* polymorphic list helpers. Both editors needed these and neither could share
     them: there is no library layer, which is the honest signal that a prototype
     with two editors in it wants one. *)
  ignore
    (define_raw "Json.snoc"
       "/\\a. \\xs: List a. \\x: a. fold xs (cons x (nil [a])) \
        (\\y: a. \\acc: List a. cons y acc)");
  ignore
    (define_raw "Json.updAt"
       "/\\a. \\i: Int. \\g: a -> a. \\xs: List a. \
        (fold xs (\\k: Int. nil [a]) \
          (\\y: a. \\acc: Int -> List a. \\k: Int. \
             if k == i then cons (g y) (acc (k + 1)) else cons y (acc (k + 1)))) 0");
  ignore
    (define_raw "Json.dropAt"
       "/\\a. \\i: Int. \\xs: List a. \
        (fold xs (\\k: Int. nil [a]) \
          (\\y: a. \\acc: Int -> List a. \\k: Int. \
             if k == i then acc (k + 1) else cons y (acc (k + 1)))) 0");
  (* rewrite a container, pass anything else through. Composing the two is what
     keeps `update` from needing a six-arm case per action. *)
  ignore
    (define_raw "Json.onArr"
       "\\f: List Json -> List Json. \\j: Json. \
        case unfold j of { jarr xs -> Json.arr (f xs), jnull u -> j, jbool b -> j, \
          jnum n -> j, jstr s -> j, jobj fs -> j }");
  ignore
    (define_raw "Json.onObj"
       "\\f: List Json.Field -> List Json.Field. \\j: Json. \
        case unfold j of { jobj fs -> Json.obj (f fs), jnull u -> j, jbool b -> j, \
          jnum n -> j, jstr s -> j, jarr xs -> j }");
  ignore
    (define_raw "Json.update"
       "fix upd: Json.Act -> Json -> Json. \\a: Json.Act. \\j: Json. \
        case unfold a of { \
          setSub d -> d, \
          setNull u -> Json.null, \
          setBool b -> Json.bool b, \
          setNum n -> Json.num n, \
          setStr s -> Json.str s, \
          setArr u -> Json.arr (nil [Json]), \
          setObj u -> Json.obj (nil [Json.Field]), \
          push u -> \
            Json.onObj (\\fs: List Json.Field. \
              Json.snoc [Json.Field] fs (Json.field \"key\" Json.null)) \
              (Json.onArr (\\xs: List Json. Json.snoc [Json] xs Json.null) j), \
          remove i -> \
            Json.onObj (\\fs: List Json.Field. Json.dropAt [Json.Field] i fs) \
              (Json.onArr (\\xs: List Json. Json.dropAt [Json] i xs) j), \
          setKey r -> \
            Json.onObj (\\fs: List Json.Field. \
              Json.updAt [Json.Field] r#at (\\f: Json.Field. { f with key = r#key }) fs) j, \
          into r -> \
            Json.onObj (\\fs: List Json.Field. \
              Json.updAt [Json.Field] r#at \
                (\\f: Json.Field. { f with val = upd r#sub f#val }) fs) \
              (Json.onArr (\\xs: List Json. \
                 Json.updAt [Json] r#at (\\x: Json. upd r#sub x) xs) j) \
        }");
  (* ---- p20: a vocabulary EXTENSION, motivated rather than illustrative ----

     Creating a splice from inside the GUI needs a widget whose handler receives a
     *definition's value*, and only the host can produce one — resolving a name is a
     namespace operation, and the namespace is the interface's. p19 claimed a
     vocabulary extension was a legitimate thing to write; this is the first one that
     had to be written.

     `Json.UiF` is `UiF` plus `upick`. Variants have no width subtyping, so
     `Json.Ui[m]` is a DIFFERENT type from `Ui[m]` and none of `Ui.*` produces one.
     Rather than duplicate eleven constructors, `Json.Ui.lift` injects a `Ui[m]` into
     the bigger vocabulary — an explicit coercion where a subtyping language would have
     had none to write. That is the honest cost of extending a closed variant, and it
     is three definitions instead of eleven. *)
  ignore
    (define_syn
       "type Json.UiF[m, w] = variant { \
        uslider: { at: Int, on: Int -> m }, \
        utoggle: { at: Bool, on: Bool -> m }, \
        ufield: { at: Str, on: Str -> m }, \
        ubutton: { text: Str, on: {} -> m }, \
        upad: { x: Int, y: Int, on: Int -> Int -> m }, \
        uswatch: { r: Int, g: Int, b: Int }, \
        ulabel: Str, \
        urow: List w, \
        ucol: List w, \
        upick: { at: Str, on: Json -> m } }");
  ignore (define_syn "type Json.Ui[m] = mu w. Json.UiF[m, w]");
  let jui name body = ignore (define_raw name body) in
  jui "Json.Ui.row"
    "/\\m. \\ws: List Json.Ui[m]. \
     fold [Json.Ui[m]] (inject [Json.UiF[m, Json.Ui[m]]] urow ws)";
  jui "Json.Ui.col"
    "/\\m. \\ws: List Json.Ui[m]. \
     fold [Json.Ui[m]] (inject [Json.UiF[m, Json.Ui[m]]] ucol ws)";
  (* the picker itself: `at` is the name currently shown, `on` receives the chosen
     definition's VALUE — with its reference riding along inside it *)
  jui "Json.pick"
    "/\\m. \\at: Str. \\on: Json -> m. \
     fold [Json.Ui[m]] (inject [Json.UiF[m, Json.Ui[m]]] upick { at = at, on = on })";
  (* the injection. Every arm re-injects the same payload into the wider variant; only
     the layout arms recurse. *)
  jui "Json.Ui.lift"
    "/\\m. fix f: Ui[m] -> Json.Ui[m]. \\w: Ui[m]. \
     case unfold w of { \
       uslider q -> fold [Json.Ui[m]] (inject [Json.UiF[m, Json.Ui[m]]] uslider q), \
       utoggle q -> fold [Json.Ui[m]] (inject [Json.UiF[m, Json.Ui[m]]] utoggle q), \
       ufield q -> fold [Json.Ui[m]] (inject [Json.UiF[m, Json.Ui[m]]] ufield q), \
       ubutton q -> fold [Json.Ui[m]] (inject [Json.UiF[m, Json.Ui[m]]] ubutton q), \
       upad q -> fold [Json.Ui[m]] (inject [Json.UiF[m, Json.Ui[m]]] upad q), \
       uswatch q -> fold [Json.Ui[m]] (inject [Json.UiF[m, Json.Ui[m]]] uswatch q), \
       ulabel s -> fold [Json.Ui[m]] (inject [Json.UiF[m, Json.Ui[m]]] ulabel s), \
       urow ws -> Json.Ui.row [m] (fold ws (nil [Json.Ui[m]]) \
         (\\x: Ui[m]. \\acc: List Json.Ui[m]. cons (f x) acc)), \
       ucol ws -> Json.Ui.col [m] (fold ws (nil [Json.Ui[m]]) \
         (\\x: Ui[m]. \\acc: List Json.Ui[m]. cons (f x) acc)) \
     }";
  (* `Ui.map` for the wider vocabulary — ten arms instead of nine *)
  jui "Json.Ui.map"
    "/\\a. /\\b. \\f: a -> b. \
     fix rec: Json.Ui[a] -> Json.Ui[b]. \\w: Json.Ui[a]. \
     case unfold w of { \
       uslider q -> Json.Ui.lift [b] (Ui.slider [b] q#at (\\n: Int. f (q#on n))), \
       utoggle q -> Json.Ui.lift [b] (Ui.toggle [b] q#at (\\v: Bool. f (q#on v))), \
       ufield q -> Json.Ui.lift [b] (Ui.field [b] q#at (\\s: Str. f (q#on s))), \
       ubutton q -> Json.Ui.lift [b] (Ui.button [b] q#text (\\v: {}. f (q#on v))), \
       upad q -> Json.Ui.lift [b] (Ui.pad [b] q#x q#y (\\i: Int. \\j: Int. f (q#on i j))), \
       uswatch q -> Json.Ui.lift [b] (Ui.swatch [b] q#r q#g q#b), \
       ulabel s -> Json.Ui.lift [b] (Ui.label [b] s), \
       upick q -> Json.pick [b] q#at (\\d: Json. f (q#on d)), \
       urow ws -> Json.Ui.row [b] (fold ws (nil [Json.Ui[b]]) \
         (\\x: Json.Ui[a]. \\acc: List Json.Ui[b]. cons (rec x) acc)), \
       ucol ws -> Json.Ui.col [b] (fold ws (nil [Json.Ui[b]]) \
         (\\x: Json.Ui[a]. \\acc: List Json.Ui[b]. cons (rec x) acc)) \
     }";
  (* the retype bar: six buttons, no model and no index — a CONSTANT widget, which
     is what an action-emitting view makes possible *)
  ignore
    (define_raw "Json.retype"
       "Ui.row [Json.Act] [| \
          Ui.button [Json.Act] \"n\" (\\u: {}. Json.aNull), \
          Ui.button [Json.Act] \"b\" (\\u: {}. Json.aBool false), \
          Ui.button [Json.Act] \"#\" (\\u: {}. Json.aNum 0), \
          Ui.button [Json.Act] \"s\" (\\u: {}. Json.aStr \"\"), \
          Ui.button [Json.Act] \"[]\" (\\u: {}. Json.aArr), \
          Ui.button [Json.Act] \"{}\" (\\u: {}. Json.aObj) |]");
  (* children, indexed. Two things happen per child:
       `Json.Ui.map … (Json.aInto k)` turns the child's actions into path steps, and
       `Json.pick` offers to replace the child with a whole definition — a SPLICE.
     The pick's `at` is blank because the document holds a hash, not a name: arbor
     cannot see which definition a subtree came from. The detail pane can (it reads the
     stored model's `Ref` nodes), which is where a splice is named. *)
  ignore
    (define_raw "Json.rowsArr"
       "\\v: Json -> Json.Ui[Json.Act]. \\xs: List Json. \
        (fold xs (\\k: Int. nil [Json.Ui[Json.Act]]) \
          (\\x: Json. \\acc: Int -> List Json.Ui[Json.Act]. \\k: Int. \
             cons (Json.Ui.row [Json.Act] [| \
                     Json.Ui.map [Json.Act] [Json.Act] (Json.aInto k) (v x), \
                     Json.pick [Json.Act] \"\" \
                       (\\d: Json. Json.aInto k (Json.aSetSub d)), \
                     Json.Ui.lift [Json.Act] \
                       (Ui.button [Json.Act] \"x\" (\\u: {}. Json.aRemove k)) |]) \
                  (acc (k + 1)))) 0");
  ignore
    (define_raw "Json.rowsObj"
       "\\v: Json -> Json.Ui[Json.Act]. \\fs: List Json.Field. \
        (fold fs (\\k: Int. nil [Json.Ui[Json.Act]]) \
          (\\f: Json.Field. \\acc: Int -> List Json.Ui[Json.Act]. \\k: Int. \
             cons (Json.Ui.row [Json.Act] [| \
                     Json.Ui.lift [Json.Act] \
                       (Ui.field [Json.Act] f#key (\\s: Str. Json.aSetKey k s)), \
                     Json.Ui.map [Json.Act] [Json.Act] (Json.aInto k) (v f#val), \
                     Json.pick [Json.Act] \"\" \
                       (\\d: Json. Json.aInto k (Json.aSetSub d)), \
                     Json.Ui.lift [Json.Act] \
                       (Ui.button [Json.Act] \"x\" (\\u: {}. Json.aRemove k)) |]) \
                  (acc (k + 1)))) 0");
  ignore
    (define_raw "Json.view"
       "fix v: Json -> Json.Ui[Json.Act]. \\j: Json. \
        case unfold j of { \
          jnull u -> Json.Ui.row [Json.Act] [| \
            Json.Ui.lift [Json.Act] (Ui.label [Json.Act] \"null\"), \
            Json.Ui.lift [Json.Act] Json.retype |], \
          jbool b -> Json.Ui.row [Json.Act] [| \
            Json.Ui.lift [Json.Act] \
              (Ui.toggle [Json.Act] b (\\x: Bool. Json.aBool x)), \
            Json.Ui.lift [Json.Act] Json.retype |], \
          jnum n -> Json.Ui.row [Json.Act] [| \
            Json.Ui.lift [Json.Act] \
              (Ui.slider [Json.Act] n (\\x: Int. Json.aNum x)), \
            Json.Ui.lift [Json.Act] Json.retype |], \
          jstr s -> Json.Ui.row [Json.Act] [| \
            Json.Ui.lift [Json.Act] \
              (Ui.field [Json.Act] s (\\x: Str. Json.aStr x)), \
            Json.Ui.lift [Json.Act] Json.retype |], \
          jarr xs -> Json.Ui.col [Json.Act] \
            (cons (Json.Ui.row [Json.Act] [| \
                     Json.Ui.lift [Json.Act] (Ui.label [Json.Act] \"[ ]\"), \
                     Json.Ui.lift [Json.Act] \
                       (Ui.button [Json.Act] \"+\" (\\u: {}. Json.aPush)), \
                     Json.Ui.lift [Json.Act] Json.retype |]) \
                  (Json.rowsArr v xs)), \
          jobj fs -> Json.Ui.col [Json.Act] \
            (cons (Json.Ui.row [Json.Act] [| \
                     Json.Ui.lift [Json.Act] (Ui.label [Json.Act] \"{ }\"), \
                     Json.Ui.lift [Json.Act] \
                       (Ui.button [Json.Act] \"+\" (\\u: {}. Json.aPush)), \
                     Json.Ui.lift [Json.Act] Json.retype |]) \
                  (Json.rowsObj v fs)) \
        }");
  ignore
    (define_raw "Json.sample"
       "Json.obj [| Json.field \"name\" (Json.str \"arbor\"), \
          Json.field \"size\" (Json.num 3), \
          Json.field \"tags\" (Json.arr [| Json.str \"typed\", Json.bool true |]) |]");
  provider "Json.editor"
    ("sig { type model = Json, type action = Json.Act, init: model, "
     ^ "view: model -> Json.Ui[action], update: action -> model -> model, "
     ^ "expand: model -> Json, absorb: Json -> model }")
    ("struct { type model = Json, type action = Json.Act, init = Json.sample, "
     ^ "view = Json.view, update = Json.update, "
     ^ "expand = \\j: Json. j, absorb = \\j: Json. j }");
  (* ---- p20: splices ----

     Two ordinary definitions, and a document that EMBEDS them by name. Nothing here
     is new syntax: `Json.total` in a term position is a `Ref`, which already
     type-checked in p19. What p20 adds is that the reference survives editing, so this
     document *depends on* those definitions instead of copying their values — and the
     expansion takes them as values, because that is what evaluating a reference does.

     Open `Json.editor` on `Json.spliced` to see it: the spliced number and string show
     live, editing a sibling leaves the references in place, and editing THROUGH one
     detaches it (a rewritten subtree is a fresh value). *)
  ignore (define_raw "Json.total" "Json.num 42");
  ignore (define_raw "Json.tagline" "Json.str \"spliced\"");
  ignore
    (define_raw "Json.spliced"
       "Json.obj [| Json.field \"n\" Json.total, \
        Json.field \"t\" Json.tagline, \
        Json.field \"own\" (Json.num 1) |]");
  (* provenance is not content: the document with splices EQUALS the one written out,
     which is what keeps `==` usable over spliced documents *)
  test_str "Json.Tests.splice_is_not_content"
    ("Json.spliced == Json.obj [| Json.field \"n\" (Json.num 42), "
     ^ "Json.field \"t\" (Json.str \"spliced\"), "
     ^ "Json.field \"own\" (Json.num 1) |]");
  (* and the expansion just takes the value — `expand` is the identity and knows
     nothing about splices *)
  test_str "Json.Tests.splice_flows_into_expansion"
    "Json.editor#expand Json.spliced == Json.spliced";
  (* a document made by no editor — open the editor on it through `absorb` *)
  ignore
    (define_raw "Json.other"
       "Json.arr [| Json.num 1, Json.obj [| Json.field \"deep\" (Json.num 2) |] |]");
  (* `==` is structural on values, so a whole-document comparison is the clearest
     statement of what an action does *)
  test_str "Json.Tests.into_addresses_one_child"
    ("Json.update (Json.aInto 1 (Json.aNum 9)) Json.sample == "
     ^ "Json.obj [| Json.field \"name\" (Json.str \"arbor\"), "
     ^ "Json.field \"size\" (Json.num 9), "
     ^ "Json.field \"tags\" (Json.arr [| Json.str \"typed\", Json.bool true |]) |]");
  (* the path, two levels deep: `into 2` then `into 0` reaches tags[0] and nothing
     else moves. This is what `Ui.map` builds one level at a time in the view. *)
  test_str "Json.Tests.nested_path"
    ("Json.update (Json.aInto 2 (Json.aInto 0 (Json.aStr \"x\"))) Json.sample == "
     ^ "Json.obj [| Json.field \"name\" (Json.str \"arbor\"), "
     ^ "Json.field \"size\" (Json.num 3), "
     ^ "Json.field \"tags\" (Json.arr [| Json.str \"x\", Json.bool true |]) |]");
  (* push appends at the end, so removing the last index is the inverse *)
  test_str "Json.Tests.push_and_remove"
    ("Json.update (Json.aInto 2 (Json.aRemove 2)) "
     ^ "(Json.update (Json.aInto 2 Json.aPush) Json.sample) == Json.sample");
  (* an EMPTY container must survive being stored: `Reify` needs `Nil`'s element type,
     which is why `Eval.VNil` carries it now. The JSON editor is the first thing that
     could produce an empty list as part of a model. *)
  test_str "Json.Tests.empty_object_round_trips"
    "Json.update Json.aObj Json.sample == Json.obj (nil [Json.Field])";
  test_str "Json.Tests.empty_array_round_trips"
    "Json.update Json.aArr Json.sample == Json.arr (nil [Json])";
  (* retyping replaces the addressed node whatever it was *)
  test_str "Json.Tests.retype_replaces"
    ("Json.update (Json.aInto 0 Json.aObj) Json.sample == "
     ^ "Json.obj [| Json.field \"name\" (Json.obj (nil [Json.Field])), "
     ^ "Json.field \"size\" (Json.num 3), "
     ^ "Json.field \"tags\" (Json.arr [| Json.str \"typed\", Json.bool true |]) |]");
  List.rev !errors
