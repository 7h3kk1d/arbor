(* The rich-editor demo content, as source text.

   Everything here is an ordinary arbor definition — the p18 editors (`Paint.rgb`,
   `Paint.gray`, `Paint.duo`, `Paint.gradient`, `Geom.pointEditor`) and p19's table
   editor, plus the widget vocabulary they are written against. It lives in `src/`
   rather than in `web/` for one reason: it is the most intricate arbor code in the
   prototype — a `view` that dispatches on a variant, an indexed list rebuild
   folded into a function of the index, a `fix` that generates rows — and it should
   be TESTED rather than eyeballed in a browser. `test/test_p19.re` seeds it into a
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
  List.rev !errors
