(* Module-level singleton: the one Store + Namespace the whole app shares, plus
   the mint source for new abstract types. The editing context's open set is UI
   state and lives in the Bonsai model, not here. Bootstrap seeds the Counter
   worked example so the app is demonstrable on load. *)

open P19_substrate

type t = {
  store : Store.t;
  ns : Namespace.t;
  att : Attachment.t;
  mint_src : Mint.source;
}

(* A curated tour of the substrate, one clean example per feature (see
   WALKTHROUGH.md). Reading order in the namespace:
     Counter           — abstract type, editor-enforced opacity, minimal sealing
     Celsius/Kelvin/Temp — two distinct abstract types + ops that span both
     Tally + step      — System-F: one polymorphic functor over two reps
     CounterSig / counter.impl / mk_counter / Box — translucent modules:
                         sig + struct + ascription (:>) + n-ary open
     CalSig / mk_calendar / Cal — ONE sig hiding TWO types (date, span)
     VecSig / Vec      — translucency: a manifest member stays transparent
     total             — local open: `open m as c in ...` INSIDE a function
     Geom.Point        — records as plain data + #-projection
     Paint.*           — rich editors: rgb / gray (same expansion type) / duo
                         (composed via @wmap) / gradient (computing expand,
                         @toggle, fold-built preview)
     Geom.pointEditor  — a rich editor with a 2D drag pad (@pad)
   Tests for each feature carry the `test` aspect and show in the tally; one,
   Counter.Tests.expected_failure, is deliberately false. *)
let seed ~store ~ns ~att ~mint_src =
  let int_h = Store.int_type store in
  let bool_h = Store.bool_type store in
  let arrow a b = Store.ingest_type store (Tnode.Arrow (a, b)) in
  let prod a b = Store.ingest_type store (Tnode.Product (a, b)) in
  let abstract name witness =
    let h = Store.ingest_type store (Tnode.Opaque { mint = Mint.fresh mint_src; witness }) in
    (try Namespace.rebind ns ~name h with _ -> ());
    h
  in
  (* commit [term : ann] with [opens] transparent, bind it, return its hash *)
  let bind name opens term ann =
    let ctx = Editing_context.make () in
    List.iter (fun o -> Editing_context.open_type ctx o) opens;
    match Editing_context.commit store ctx ~term ~ann with
    | Ok (h, _) -> (try Namespace.rebind ns ~name h with _ -> ()); Some h
    | Error _ -> None
  in
  let var n = Node.Var n in
  let lit n = Node.Lit n in
  let app f x = Node.App (f, x) in
  (* parse + resolve + commit a definition from surface strings — used for the
     System-F functor below, where building nodes by hand is unwieldy *)
  let define_str name opens ty_s expr_s =
    match Parse.parse_ty ty_s, Parse.parse_expr expr_s with
    | Ok sty, Ok se -> (
        (* resolve the annotation FIRST (with minting) so a record interface mints
           its field labels before the body's record literal resolves them *)
        match Resolver.resolve_ty ~ns ~st:store ~mint:(Some mint_src) sty with
        | Error _ -> None
        | Ok ann -> (
            match Resolver.resolve ~ctx:[] ~mint:(Some mint_src) ~ns ~st:store se with
            | Error _ -> None
            | Ok node ->
                let ctx = Editing_context.make () in
                List.iter (fun o -> Editing_context.open_type ctx o) opens;
                (match Editing_context.commit store ctx ~term:node ~ann with
                 | Ok (h, _) -> (try Namespace.rebind ns ~name h with _ -> ()); Some h
                 | Error _ -> None)))
    | _ -> None
  in
  (* ---- Counter, over Int ---- *)
  let counter = abstract "Counter.t" int_h in
  ignore (bind "Counter.empty" [ counter ] (lit 0) counter);
  let incr =
    bind "Counter.incr" [ counter ]
      (Node.Lam (counter, Node.Prim (Node.Add, [ var 0; lit 1 ]))) (arrow counter counter)
  in
  let get = bind "Counter.get" [ counter ] (Node.Lam (counter, var 0)) (arrow counter int_h) in
  ignore
    (bind "Counter.decr" [ counter ]
       (Node.Lam (counter, Node.Prim (Node.Sub, [ var 0; lit 1 ]))) (arrow counter counter));
  ignore get;
  (match incr with
   | Some incr ->
       (* a consumer composed at the abstract level — stays an ordinary
          (unsealed) term, since it never touches the representation *)
       ignore
         (bind "bump2" []
            (Node.Lam (counter, app (Node.Ref incr) (app (Node.Ref incr) (var 0))))
            (arrow counter counter))
   | _ -> ());
  (* ---- Temperature: Celsius + Kelvin; conversions open BOTH ---- *)
  let celsius = abstract "Celsius.t" int_h in
  let kelvin = abstract "Kelvin.t" int_h in
  ignore (bind "Celsius.freezing" [ celsius ] (lit 0) celsius);
  ignore (bind "Kelvin.value" [ kelvin ] (Node.Lam (kelvin, var 0)) (arrow kelvin int_h));
  let c2k =
    bind "Temp.c_to_k" [ celsius; kelvin ]
      (Node.Lam (celsius, Node.Prim (Node.Add, [ var 0; lit 273 ]))) (arrow celsius kelvin)
  in
  let k2c =
    bind "Temp.k_to_c" [ kelvin; celsius ]
      (Node.Lam (kelvin, Node.Prim (Node.Sub, [ var 0; lit 273 ]))) (arrow kelvin celsius)
  in
  (match c2k, k2c with
   | Some c2k, Some k2c ->
       ignore
         (bind "Temp.round_trip" []
            (Node.Lam (celsius, app (Node.Ref k2c) (app (Node.Ref c2k) (var 0))))
            (arrow celsius celsius))
   | _ -> ());
  (* ---- tests: boolean expressions, marked with the `test` aspect ---- *)
  let r name =
    match Namespace.resolve ns name with Some h -> Node.Ref h | None -> lit 0
  in
  let eqn a b = Node.Prim (Node.Eq, [ a; b ]) in
  let test name opens term =
    match bind name opens term bool_h with
    | Some h -> Attachment.mark att ~aspect:"test" h
    | None -> ()
  in
  (* Public tests live in <Module>.Tests and use only the abstract API (open
     nothing). *)
  test "Counter.Tests.empty" [] (eqn (app (r "Counter.get") (r "Counter.empty")) (lit 0));
  test "Counter.Tests.bump2" []
    (eqn (app (r "Counter.get") (app (r "bump2") (r "Counter.empty"))) (lit 2));
  (* deliberately false: demonstrates the fail badge and the tally's has-fail state *)
  test "Counter.Tests.expected_failure" [] (eqn (app (r "Counter.get") (r "Counter.empty")) (lit 1));
  test "Temp.Tests.c_to_k" []
    (eqn (app (r "Kelvin.value") (app (r "Temp.c_to_k") (r "Celsius.freezing"))) (lit 273));
  (* Internal tests live in <Module>.Tests.Internal and unseal the type — they
     compare an abstract value directly to its representation, so they open
     Counter.t (and seal accordingly). *)
  test "Counter.Tests.Internal.empty_is_zero" [ counter ] (eqn (r "Counter.empty") (lit 0));
  test "Counter.Tests.Internal.incr_is_one" [ counter ]
    (eqn (app (r "Counter.incr") (r "Counter.empty")) (lit 1));
  (* ---- a second counter over a Product representation ---- *)
  let tally = abstract "Tally.t" (prod int_h int_h) in
  ignore (define_str "Tally.start" [ tally ] "Tally.t" "(0, 0)");
  ignore (define_str "Tally.incr" [ tally ] "Tally.t -> Tally.t" "\\x: Tally.t. (fst x + 1, snd x)");
  ignore (define_str "Tally.decr" [ tally ] "Tally.t -> Tally.t" "\\x: Tally.t. (fst x - 1, snd x)");
  ignore (define_str "Tally.get" [ tally ] "Tally.t -> Int" "\\x: Tally.t. fst x");
  (* ---- the functor: one polymorphic `step`, applied to either counter ---- *)
  ignore
    (define_str "step" []
       "forall t. (t -> t) * (t -> t) -> t -> Bool -> t"
       "/\\t. \\ops: (t -> t) * (t -> t). \\x: t. \\b: Bool. if b then (fst ops) x else (snd ops) x");
  (* functor tests — the SAME step applied to two different representations *)
  let test_str name expr_s =
    match define_str name [] "Bool" expr_s with
    | Some h -> Attachment.mark att ~aspect:"test" h
    | None -> ()
  in
  test_str "Functor.Tests.step_up_counter"
    "Counter.get (step [Counter.t] (Counter.incr, Counter.decr) Counter.empty true) == 1";
  test_str "Functor.Tests.step_down_tally"
    "Tally.get (step [Tally.t] (Tally.incr, Tally.decr) Tally.start false) == 0 - 1";
  (* ---- p17: translucent modules — sig / struct / ascription / open ---- *)
  (* declare a type by name; a sig declaration is the mint site for its
     component labels (t, empty, incr, get share labels with every struct and
     sig that uses those names — ascription matches BY LABEL) *)
  let define_type name body_s =
    match Parse.parse_ty body_s with
    | Ok sty -> (
        match Resolver.resolve_ty ~ns ~st:store ~mint:(Some mint_src) sty with
        | Ok h -> (try Namespace.rebind ns ~name h with _ -> ()); Some h
        | Error _ -> None)
    | Error _ -> None
  in
  (* bind a term with no annotation (its synthesized type) — used for raw
     struct implementations, whose fully-manifest sig is the point *)
  let define_raw name expr_s =
    match Parse.parse_expr expr_s with
    | Ok se -> (
        match Resolver.resolve ~ctx:[] ~mint:(Some mint_src) ~ns ~st:store se with
        | Ok node -> (
            match Store.ingest_term store node with
            | Ok h -> (try Namespace.rebind ns ~name h with _ -> ()); Some h
            | Error _ -> None)
        | Error _ -> None)
    | Error _ -> None
  in
  ignore
    (define_type "CounterSig" "sig { type t, empty: t, incr: t -> t, get: t -> Int }");
  (* the implementation is a STRUCT: type members + term members in one value.
     `raw` is a private member — the ascription below drops it (width). The
     unascribed binding stays fully transparent (every type member manifest). *)
  ignore
    (define_raw "counter.impl"
       "struct { type t = Int, empty = 0, incr = \\x: t. x + 1, get = \\x: t. x, raw = \\x: t. x }");
  (* ascription `M :> S` is the sealing gesture (the p14 pack, recast): purely
     structural, no mint — both factory branches unify at the ONE sig type *)
  ignore
    (define_str "counter.sealed" [] "CounterSig" "counter.impl :> CounterSig");
  ignore
    (define_str "mk_counter" [] "Bool -> CounterSig"
       ("\\fast: Bool. if fast then counter.impl :> CounterSig"
        ^ " else (struct { type t = Int * Int, empty = (0, 0), incr = \\p: t. (fst p + 1, snd p), get = \\p: t. fst p }) :> CounterSig"));
  (* ---- n-ary top-level open: one gesture, names recovered from labels ---- *)
  let open_module name expr_s =
    let leaf nm = match String.rindex_opt nm '.' with Some i -> String.sub nm (i + 1) (String.length nm - i - 1) | None -> nm in
    let bind_labeled (lh, h) =
      match Namespace.name_of ns lh with
      | Some nm -> (try Namespace.rebind ns ~name:(name ^ "." ^ leaf nm) h with _ -> ())
      | None -> ()
    in
    match Parse.parse_expr expr_s with
    | Ok se -> (
        match Resolver.resolve ~ctx:[] ~ns ~st:store se with
        | Ok node -> (
            match Open_module.open_package store mint_src node with
            | Ok { Open_module.type_bindings; module_hash; fields } ->
                List.iter bind_labeled type_bindings;
                (try Namespace.rebind ns ~name module_hash with _ -> ());
                List.iter bind_labeled fields
            | Error _ -> ())
        | Error _ -> ())
    | Error _ -> ()
  in
  open_module "Box" "mk_counter true";
  test_str "Module.Tests.opened_box" "Box.get (Box.incr (Box.incr Box.empty)) == 2";
  (* generativity: a SECOND open of the same package mints a fresh, incompatible
     abstraction — Box.t and Box2.t render as distinct abstracts in the browser;
     try `Box.get Box2.empty` live to see the rejection *)
  open_module "Box2" "mk_counter true";
  (* ---- ONE sig hiding TWO types: date and span stay distinct ---- *)
  ignore
    (define_type "CalSig"
       "sig { type date, type span, origin: date, after: Int -> span, shift: date -> span -> date, between: date -> date -> span, length_of: span -> Int }");
  ignore
    (define_str "mk_calendar" [] "Int -> CalSig"
       {|\base: Int. (struct { type date = Int, type span = Int, origin = base, after = \n: Int. n, shift = \d: date. \s: span. d + s, between = \a: date. \b: date. b - a, length_of = \s: span. s }) :> CalSig|});
  open_module "Cal" "mk_calendar 0";
  test_str "Calendar.Tests.length"
    "Cal.length_of (Cal.between Cal.origin (Cal.shift Cal.origin (Cal.after 30))) == 30";
  (* ---- translucency: `scalar` stays manifest through sealing AND opening ---- *)
  ignore
    (define_type "VecSig"
       "sig { type scalar = Int, type v, zero: v, one: v, add: v -> v -> v, smul: scalar -> v -> v, norm1: v -> scalar }");
  ignore
    (define_str "vec.sealed" [] "VecSig"
       "(struct { type scalar = Int, type v = Int * Int, zero = (0, 0), one = (1, 1), add = \\a: v. \\b: v. (fst a + fst b, snd a + snd b), smul = \\k: scalar. \\a: v. (k mul fst a, k mul snd a), norm1 = \\a: v. fst a + snd a }) :> VecSig");
  open_module "Vec" "vec.sealed";
  (* Vec.scalar is bound to Int itself — a literal 3 feeds smul directly *)
  test_str "Vec.Tests.translucent_scalar" "Vec.norm1 (Vec.smul 3 Vec.one) == 6";
  (* ---- the p15 open-question, answered: open INSIDE a function body ----
     scoped like unpack (no mint; avoidance keeps the hidden type in); works
     over any CounterSig value, whichever witness it carries *)
  ignore
    (define_str "total" [] "CounterSig -> Int"
       "\\m: CounterSig. open m as c in c#get (c#incr (c#incr c#empty))");
  test_str "LocalOpen.Tests.int_rep" "total (mk_counter true) == 2";
  test_str "LocalOpen.Tests.pair_rep" "total (mk_counter false) == 2";
  (* ---- p16: records as plain data + #-projection ---- *)
  ignore (define_type "Geom.Point" "{ x: Int, y: Int }");
  ignore (define_str "Geom.origin" [] "Geom.Point" "{ x = 0, y = 0 }");
  ignore (define_str "Geom.example" [] "Geom.Point" "{ x = 3, y = 4 }");
  ignore
    (define_str "Geom.taxicab" [] "Geom.Point -> Int" "\\p: Geom.Point. p#x + p#y");
  test_str "Records.Tests.projection" "Geom.example#x + Geom.example#y == 7";
  test_str "Records.Tests.taxicab" "Geom.taxicab Geom.example == 7";
  (* ---- p18: rich editors — user-definable GUIs as stored definitions ----

     A provider is an ordinary module ascribed to a five-component sig. Nothing
     below is privileged by the substrate: the only thing that makes these
     "editors" is the `rich-editor` mark, and the only thing that makes one
     applicable to a term is that their expansion types are equal.

     Five of them, each earning its place:
       Paint.rgb      — three sliders + a live patch over a { r, g, b } model
       Paint.gray     — a DIFFERENT model (one channel) at the SAME expansion
                        type, so a Color term offers two editors and can switch
       Paint.duo      — its `view` CALLS Paint.rgb's, lifted by @wmap
       Paint.gradient — a different EXPANSION TYPE (List Color), an `expand` that
                        computes rather than returns its model, a Bool in the
                        model (@toggle), and a preview strip built with `fold`
       Geom.pointEditor — a 2D drag surface (@pad): one gesture, two coordinates *)
  let provider name sig_s struct_s =
    match define_type (name ^ "Sig") sig_s with
    | None -> ()
    | Some _ -> (
        match define_str name [] (name ^ "Sig") (struct_s ^ " :> " ^ name ^ "Sig") with
        | Some h -> Attachment.mark att ~aspect:Rich_editor.aspect h
        | None -> ())
  in
  ignore (define_type "Paint.Color" "{ r: Int, g: Int, b: Int }");
  provider "Paint.rgb"
    ("sig { type model = Paint.Color, init: model, view: model -> Widget model, "
     ^ "expand: model -> Paint.Color, absorb: Paint.Color -> model }")
    ("struct { type model = Paint.Color, init = { r = 120, g = 80, b = 200 }, "
     ^ "view = \\m: Paint.Color. @col [| @row [| "
     ^ "@slider m#r (\\n: Int. { r = n, g = m#g, b = m#b }), "
     ^ "@slider m#g (\\n: Int. { r = m#r, g = n, b = m#b }), "
     ^ "@slider m#b (\\n: Int. { r = m#r, g = m#g, b = n }) |], "
     ^ "@swatch [Paint.Color] m#r m#g m#b |], "
     ^ "expand = \\m: Paint.Color. m, absorb = \\c: Paint.Color. c }");
  (* `absorb` here is LOSSY on purpose (it keeps only the red channel): switching
     a Color term from rgb to gray discards two channels. That is why no
     round-trip law is imposed on absorb/expand — see 00-scope.md. *)
  provider "Paint.gray"
    ("sig { type model = Int, init: model, view: model -> Widget model, "
     ^ "expand: model -> Paint.Color, absorb: Paint.Color -> model }")
    ("struct { type model = Int, init = 128, "
     ^ "view = \\m: Int. @col [| @slider m (\\n: Int. n), @swatch [Int] m m m |], "
     ^ "expand = \\m: Int. { r = m, g = m, b = m }, absorb = \\c: Paint.Color. c#r }");
  (* widget composition: duo's view embeds rgb's twice, and @wmap lifts each
     embedded model update into the correct half of the outer model *)
  ignore (define_type "Paint.Duo" "{ lo: Paint.Color, hi: Paint.Color }");
  provider "Paint.duo"
    ("sig { type model = Paint.Duo, init: model, view: model -> Widget model, "
     ^ "expand: model -> Paint.Duo, absorb: Paint.Duo -> model }")
    ("struct { type model = Paint.Duo, "
     ^ "init = { lo = { r = 200, g = 40, b = 40 }, hi = { r = 40, g = 80, b = 200 } }, "
     ^ "view = \\m: Paint.Duo. @col [| "
     ^ "@wmap (\\c: Paint.Color. { lo = c, hi = m#hi }) (Paint.rgb#view m#lo), "
     ^ "@wmap (\\c: Paint.Color. { lo = m#lo, hi = c }) (Paint.rgb#view m#hi) |], "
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
    ("sig { type model = Paint.GradM, init: model, view: model -> Widget model, "
     ^ "expand: model -> List Paint.Color, absorb: List Paint.Color -> model }")
    ("struct { type model = Paint.GradM, "
     ^ "init = { lo = { r = 20, g = 30, b = 90 }, hi = { r = 240, g = 180, b = 60 }, flip = false }, "
     ^ "view = \\m: Paint.GradM. @col [| "
     ^ "@wmap (\\c: Paint.Color. { lo = c, hi = m#hi, flip = m#flip }) (Paint.rgb#view m#lo), "
     ^ "@wmap (\\c: Paint.Color. { lo = m#lo, hi = c, flip = m#flip }) (Paint.rgb#view m#hi), "
     ^ "@toggle m#flip (\\f: Bool. { lo = m#lo, hi = m#hi, flip = f }), "
     (* the preview strip: fold the SAME stops the expansion produces into a row
        of swatches, so what you see is what the committed term means *)
     ^ "@row (fold (Paint.stops m) (nil [Widget Paint.GradM]) "
     ^ "(\\c: Paint.Color. \\acc: List (Widget Paint.GradM). "
     ^ "cons (@swatch [Paint.GradM] c#r c#g c#b) acc)) |], "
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
    ("sig { type model = Geom.Point, init: model, view: model -> Widget model, "
     ^ "expand: model -> Geom.Point, absorb: Geom.Point -> model }")
    ("struct { type model = Geom.Point, init = { x = 60, y = 180 }, "
     ^ "view = \\p: Geom.Point. @col [| "
     ^ "@pad p#x p#y (\\nx: Int. \\ny: Int. { x = nx, y = ny }), "
     ^ "@row [| @slider p#x (\\n: Int. { x = n, y = p#y }), "
     ^ "@slider p#y (\\n: Int. { x = p#x, y = n }) |] |], "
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
     List (Widget Tab.Model). *)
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
  (* the cell's variant decides which WIDGET it gets — `case` in a view *)
  ignore
    (define_raw "Tab.cellView"
       "\\m: Tab.Model. \\k: Int. \\x: Tab.Cell.         case x of {           ctext s -> @field s (\\ns: Str. { m with rows = Tab.setAt k (inject [Tab.Cell] ctext ns) m#rows }),           cnum n -> @slider n (\\nn: Int. { m with rows = Tab.setAt k (inject [Tab.Cell] cnum nn) m#rows })         }");
  ignore
    (define_raw "Tab.rowView"
       "\\m: Tab.Model. \\k: Int. \\x: Tab.Cell.         @row [| Tab.cellView m k x,                 @button \"x\" (\\b: Bool. { m with rows = Tab.removeAt k m#rows }) |]");
  ignore
    (define_raw "Tab.views"
       "\\m: Tab.Model.         (fold m#rows (\\k: Int. nil [Widget Tab.Model])           (\\x: Tab.Cell. \\acc: Int -> List (Widget Tab.Model). \\k: Int.              cons (Tab.rowView m k x) (acc (k + 1)))) 0");
  ignore
    (define_raw "Tab.controls"
       "\\m: Tab.Model.         @row [| @button \"+ text\" (\\b: Bool. { m with rows = Tab.app [Tab.Cell] m#rows [| inject [Tab.Cell] ctext \"\" |] }),                 @button \"+ num\" (\\b: Bool. { m with rows = Tab.app [Tab.Cell] m#rows [| inject [Tab.Cell] cnum 0 |] }),                 @button \"reset\" (\\b: Bool. { m with rows = Tab.blank 3 }) |]");
  ignore
    (define_raw "Tab.view"
       "\\m: Tab.Model.         @col (Tab.app [Widget Tab.Model] (Tab.views m) [| Tab.controls m |])");
  provider "Tab.editor"
    ("sig { type model = Tab.Model, init: model, view: model -> Widget model, "
     ^ "expand: model -> List Tab.Cell, absorb: List Tab.Cell -> model }")
    ("struct { type model = Tab.Model, init = { rows = Tab.blank 2 }, "
     ^ "view = Tab.view, expand = \\m: Tab.Model. m#rows, "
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
     ^ "Paint.black (\\c: Paint.Color. \\acc: Paint.Color. c))#r == 100")

let create () =
  let store = Store.create () in
  let ns = Namespace.create () in
  let att = Attachment.create () in
  let mint_src = Mint.make_source () in
  seed ~store ~ns ~att ~mint_src;
  { store; ns; att; mint_src }

let global : t = create ()
