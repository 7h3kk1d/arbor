(* Render a widget value to vdom.

   This is the whole host-side surface of a rich editor, and in p19 it is the
   whole host-side surface of the widget *vocabulary* too. The GUI's structure and
   its event wiring both come out of the stored program (the provider's `view`,
   built from the stored `Ui.*` constructors); all this module decides is what a
   slider or a patch looks like in a browser. A terminal or native interface would
   replace exactly this file.

   The p19 difference: there is no `Eval.widget` any more. `Rich_editor.render`
   hands back an ordinary `Eval.value` — a tagged variant of a record — and
   `Ui_vocab.decode` names one layer of it. So the boundary moved: the substrate
   knows nothing about widgets, and what the host must know is a set of TAG NAMES.
   A tag it does not know renders as a placeholder (see `Unknown`) instead of
   failing, which is what makes a vocabulary extension in the store a coherent
   thing to do — the definition type-checks, evaluates, and maps through `Ui.map`
   before this file has ever heard of it.

   Interaction runs the substrate inside the DOM handler, the same convention
   Ops.eval already uses on every keystroke: apply the arbor closure to the new
   value, reify the resulting model, ingest it, and inject the new model hash. The
   Bonsai model therefore never holds a closure. *)

open! Core
open! Bonsai_web
open P20_substrate

let slider_max = 255

(* An interaction stores what the handler produced — an action for an MVU provider,
   a model for a replace-style one — and hands the HASH to the interface, which folds
   it in its own state step. Deliberately not folded here: this tree closed over the
   model when it was rendered, so folding here would use a snapshot and two events
   between two renders would lose one. (Two clicks in one tick added one row, before
   this was moved.) *)
let rec render ~(s : Substrate.t) ~(p : Rich_editor.provider)
    ~(inject : State.action -> unit Vdom.Effect.t) (v : Eval.value) : Vdom.Node.t =
  let note cls txt =
    Vdom.Node.div ~attrs:[ Vdom.Attr.class_ cls ] [ Vdom.Node.text txt ]
  in
  let step handler args =
    match Rich_editor.interact s.store ~handler ~args with
    (* the store refused the action — a mis-typed splice reaches here, because the
       picker deliberately does not type-check and `Store.ingest_term` does *)
    | Error e -> inject (State.Editor_failed ("interaction: " ^ e))
    | Ok h ->
        inject
          (match p.Rich_editor.mvu with
           | Some _ -> State.Apply_editor_action h
           | None -> State.Set_editor_model h)
  in
  (* p20: author a scalar by TYPING an object-language expression.

     Any number or string in any editor can be given by an expression instead of by
     dragging or typing a literal: the interface parses what you type, resolves and
     ingests it as a definition, and hands the widget's own handler a value tagged with
     that definition (`Eval.VRef`). The handler is unchanged — it wanted an `Int` and an
     `Int` is what it gets — so the action it builds carries the reference along, and the
     document ends up holding `jnum <the definition>` rather than `jnum 47`.

     The box shows the EXPRESSION when the payload came from a definition (recovered
     with `Pretty.term`, which round-trips) and the literal otherwise, so the same box
     both displays and creates. Typing a bare name works too — a name is an expression —
     which is why this subsumes the splice picker for scalars.

     It is a host affordance rather than a vocabulary arm: the view cannot supply the
     text, because a view cannot see provenance. Whether it *should* be an arm (so a
     view could place it) is in open-questions. *)
  let splice_expr handler src =
    if String.is_empty (String.strip src) then Vdom.Effect.Ignore
    else
      let fail m = inject (State.Editor_failed ("expression: " ^ m)) in
      match Parse.parse_expr src with
      | Error e -> fail e
      | Ok se -> (
          match Resolver.resolve ~ctx:[] ~ns:s.ns ~st:s.store se with
          | Error e -> fail e
          | Ok node -> (
              match Store.ingest_term s.store node with
              | Error e -> fail e
              | Ok h -> (
                  match Eval.eval_top s.store (Node.Ref h) with
                  | Error e -> fail ("stuck: " ^ e)
                  (* tagged by hand: `Eval.run` forces its result, and this is the
                     interface stating the one thing only it knows *)
                  | Ok value -> step handler [ Eval.VRef (h, value) ])))
  in
  (* the box beside a scalar: its expression if it has one, else its literal *)
  let expr_box handler ~(literal : string) =
    let shown =
      match Ui_vocab.origin ~ns:s.ns v "at" with
      | None -> literal
      | Some h -> Option.value (Ops.source_text s h) ~default:literal
    in
    Vdom.Node.input
      ~attrs:
        [
          Vdom.Attr.class_ "w-expr";
          Vdom.Attr.type_ "text";
          Vdom.Attr.title "give this value with an expression (Enter to apply)";
          Vdom.Attr.create "autocomplete" "off";
          Vdom.Attr.create "spellcheck" "false";
          Vdom.Attr.value_prop shown;
          Vdom.Attr.on_change (fun _ src -> splice_expr handler src);
        ]
      ()
  in
  match Ui_vocab.decode ~ns:s.ns v with
  | Error e -> note "w-unknown" ("not a widget: " ^ e)
  | Ok (Ui_vocab.Slider (cur, handler)) ->
      Vdom.Node.div
        ~attrs:[ Vdom.Attr.class_ "w-slider" ]
        [
          Vdom.Node.input
            ~attrs:
              [
                Vdom.Attr.type_ "range";
                Vdom.Attr.create "min" "0";
                Vdom.Attr.create "max" (Int.to_string slider_max);
                Vdom.Attr.value_prop (Int.to_string cur);
                Vdom.Attr.on_input (fun _ txt ->
                    match Int.of_string_opt (String.strip txt) with
                    | None -> Vdom.Effect.Ignore
                    | Some n -> step handler [ Eval.VInt n ]);
              ]
            ();
          Vdom.Node.span
            ~attrs:[ Vdom.Attr.class_ "w-slider-val" ]
            [ Vdom.Node.text (Int.to_string cur) ];
          expr_box handler ~literal:(Int.to_string cur);
        ]
  | Ok (Ui_vocab.Label text) -> note "w-label" text
  | Ok (Ui_vocab.Field (cur, handler)) ->
      Vdom.Node.div
        ~attrs:[ Vdom.Attr.class_ "w-textcell" ]
        [
          Vdom.Node.input
            ~attrs:
              [
                Vdom.Attr.class_ "w-field";
                Vdom.Attr.type_ "text";
                Vdom.Attr.create "autocomplete" "off";
                Vdom.Attr.create "spellcheck" "false";
                Vdom.Attr.value_prop cur;
                Vdom.Attr.on_input (fun _ txt -> step handler [ Eval.VStr txt ]);
              ]
            ();
          (* a string can be an expression too: `"a" ++ "b"` *)
          expr_box handler ~literal:(Printf.sprintf "%S" cur);
        ]
  | Ok (Ui_vocab.Button (label, handler)) ->
      Vdom.Node.button
        ~attrs:
          [
            Vdom.Attr.class_ "w-button";
            (* a button carries no data, so its handler takes unit — the empty
               record, which is what `{}` means here *)
            Vdom.Attr.on_click (fun _ -> step handler [ Eval.VRecord [] ]);
          ]
        [ Vdom.Node.text label ]
  | Ok (Ui_vocab.Toggle (cur, handler)) ->
      Vdom.Node.div
        ~attrs:[ Vdom.Attr.class_ "w-toggle" ]
        [
          Vdom.Node.button
            ~attrs:
              [
                Vdom.Attr.classes [ "btn-mini"; (if cur then "btn-open-on" else "") ];
                Vdom.Attr.on_click (fun _ -> step handler [ Eval.VBool (not cur) ]);
              ]
            [ Vdom.Node.text (if cur then "on" else "off") ];
        ]
  | Ok (Ui_vocab.Pad (x, y, handler)) ->
      (* one drag sets both coordinates — the thing a pair of sliders can't do.
         Pointer position is read relative to the element's own box. *)
      let pct v = Float.of_int v /. Float.of_int slider_max *. 100.0 in
      let dot =
        Vdom.Node.div
          ~attrs:
            [
              Vdom.Attr.class_ "w-pad-dot";
              Vdom.Attr.create "style"
                (Printf.sprintf "left: %.2f%%; top: %.2f%%" (pct x) (pct (slider_max - y)));
            ]
          []
      in
      let from_event (e : Js_of_ocaml.Dom_html.mouseEvent Js_of_ocaml.Js.t) =
        let open Js_of_ocaml in
        Js.Opt.case e##.currentTarget
          (fun () -> None)
          (fun tgt ->
            let box = tgt##getBoundingClientRect in
            let w = box##.right -. box##.left and h = box##.bottom -. box##.top in
            if Float.(w <= 0.0 || h <= 0.0) then None
            else
              let fx = (Float.of_int e##.clientX -. box##.left) /. w in
              let fy = (Float.of_int e##.clientY -. box##.top) /. h in
              let clamp f = Float.max 0.0 (Float.min 1.0 f) in
              Some
                ( Int.of_float (clamp fx *. Float.of_int slider_max),
                  (* y grows upward, so invert the screen coordinate *)
                  slider_max - Int.of_float (clamp fy *. Float.of_int slider_max) ))
      in
      let set e =
        match from_event e with
        | None -> Vdom.Effect.Ignore
        (* curried: one gesture, two arguments, one new model *)
        | Some (nx, ny) -> step handler [ Eval.VInt nx; Eval.VInt ny ]
      in
      Vdom.Node.div
        ~attrs:
          [
            Vdom.Attr.class_ "w-pad";
            Vdom.Attr.on_click set;
            (* drag: only while the primary button is held. `buttons` exists on
               every real MouseEvent but isn't in this jsoo version's typed
               interface, so read it unsafely rather than tracking drag state. *)
            Vdom.Attr.on_mousemove (fun e ->
                let held : int = Js_of_ocaml.Js.Unsafe.get e "buttons" in
                if held land 1 = 1 then set e else Vdom.Effect.Ignore);
          ]
        [ dot ]
  | Ok (Ui_vocab.Swatch (r, g, b)) ->
      let clamp v = Int.max 0 (Int.min slider_max v) in
      let css =
        Printf.sprintf "background-color: rgb(%d, %d, %d)" (clamp r) (clamp g) (clamp b)
      in
      Vdom.Node.div
        ~attrs:[ Vdom.Attr.class_ "w-swatch"; Vdom.Attr.create "style" css ]
        []
  | Ok (Ui_vocab.Row kids) ->
      Vdom.Node.div
        ~attrs:[ Vdom.Attr.class_ "w-row" ]
        (List.map kids ~f:(render ~s ~p ~inject))
  | Ok (Ui_vocab.Col kids) ->
      Vdom.Node.div
        ~attrs:[ Vdom.Attr.class_ "w-col" ]
        (List.map kids ~f:(render ~s ~p ~inject))
  (* p20: the splice picker, and the only widget whose argument the HOST supplies.
     Type a definition's name; the interface resolves it through the namespace,
     evaluates it (which yields a value carrying `Eval.VRef`, so the reference rides
     along), and applies the handler to that value. The action the handler builds
     therefore embeds the definition rather than copying it.

     Note there is no type check here. The interface does not know what type the splice
     position expects — and does not need to: `Rich_editor.interact` ingests the action
     term, and a mis-typed splice is rejected there. The failure lands as a feedback
     error rather than as a wrong document. *)
  | Ok (Ui_vocab.Pick (cur, handler)) ->
      Vdom.Node.input
        ~attrs:
          [
            Vdom.Attr.class_ "w-pick";
            Vdom.Attr.type_ "text";
            Vdom.Attr.placeholder "splice a definition\u{2026}";
            Vdom.Attr.create "autocomplete" "off";
            Vdom.Attr.create "spellcheck" "false";
            Vdom.Attr.value_prop cur;
            (* `on_change`, not `on_input`: a name is resolved when you finish typing
               it (Enter or blur), because resolving every prefix would report an error
               on the way to a valid name. *)
            Vdom.Attr.on_change (fun _ nm ->
                let nm = String.strip nm in
                if String.is_empty nm then Vdom.Effect.Ignore
                else
                  match Namespace.resolve s.ns nm with
                  | None ->
                      inject
                        (State.Editor_failed
                           ("splice: no definition named `" ^ nm ^ "`"))
                  | Some h -> (
                    match Eval.eval_top s.store (Node.Ref h) with
                    | Error e ->
                        inject (State.Editor_failed ("splice: " ^ nm ^ " is stuck: " ^ e))
                    (* `Eval.run` forces its result, so the wrapper is put back HERE —
                       and putting it back is the interface stating the thing only it
                       knows: this value came from that definition. *)
                    | Ok v -> step handler [ Eval.VRef (h, v) ]));
          ]
        ()
  (* A tag this renderer has never heard of: the vocabulary was extended in the
     store and the browser has not caught up. Naming it is the useful thing to
     do — the definition is legitimate, and this is the exact seam where the
     substrate's job ends and an interface's begins. *)
  | Ok (Ui_vocab.Unknown tag) ->
      note "w-unknown" ("no rendering for widget tag `" ^ tag ^ "`")

(* The open-session block: the GUI itself, the model's current value, a name, and
   commit/close. Rendering re-derives the widget from (provider, model) — so an
   interaction is: new model hash -> re-render -> new widget. *)
let session_block ~(s : Substrate.t) ~(inject : State.action -> unit Vdom.Effect.t)
    (sn : State.session) : Vdom.Node.t =
  let note txt =
    Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "detail-note" ] [ Vdom.Node.text txt ]
  in
  let body =
    match Ops.inspect s sn.provider with
    | None -> [ note "this definition is no longer a rich editor" ]
    | Some p -> (
        match Rich_editor.render s.store p ~model:sn.model with
        | Error e -> [ note ("view failed: " ^ e) ]
        | Ok w ->
            let value =
              match Eval.eval_top s.store (Node.Ref sn.model) with
              | Ok v -> Ops.value_to_string s v
              | Error m -> "(stuck: " ^ m ^ ")"
            in
            let expansion =
              match Rich_editor.invoke s.store p ~model:sn.model with
              | Ok h -> (
                  match Eval.eval_top s.store (Node.Ref h) with
                  | Ok v -> Ops.value_to_string s v
                  | Error m -> "(stuck: " ^ m ^ ")")
              | Error e -> "(" ^ e ^ ")"
            in
            let splices = Ops.splices_of s sn.model in
            [
              render ~s ~p ~inject w;
              note ("model: " ^ value);
              note ("expands to: " ^ expansion);
            ]
            (* p20: which definitions this document embeds. The document holds hashes,
               so only the interface can put names to them. *)
            @ (if List.is_empty splices then []
               else [ note ("splices: " ^ String.concat ~sep:", " splices) ]))
  in
  Vdom.Node.div
    ~attrs:[ Vdom.Attr.class_ "editor-session" ]
    (Vdom.Node.div
       ~attrs:[ Vdom.Attr.class_ "editor-session-head" ]
       [
         Vdom.Node.span
           ~attrs:[ Vdom.Attr.class_ "chip chip-rich" ]
           [ Vdom.Node.text sn.pname ];
         Vdom.Node.span
           ~attrs:[ Vdom.Attr.class_ "editor-session-target" ]
           [
             Vdom.Node.text
               (match sn.target with
                | Some _ -> "editing an existing definition"
                | None -> "new definition");
           ];
         Vdom.Node.button
           ~attrs:
             [
               Vdom.Attr.class_ "btn-secondary";
               Vdom.Attr.on_click (fun _ -> inject State.Close_editor);
             ]
           [ Vdom.Node.text "close" ];
       ]
    :: body
    @ [
        Vdom.Node.div
          ~attrs:[ Vdom.Attr.class_ "editor-session-commit" ]
          [
            Vdom.Node.input
              ~attrs:
                [
                  Vdom.Attr.class_ "name-input";
                  Vdom.Attr.placeholder "name";
                  Vdom.Attr.value_prop sn.ename;
                  Vdom.Attr.on_input (fun _ txt -> inject (State.Set_editor_name txt));
                ]
              ();
            Vdom.Node.button
              ~attrs:
                [
                  Vdom.Attr.class_ "btn-primary";
                  Vdom.Attr.on_click (fun _ -> inject State.Commit_editor);
                ]
              [ Vdom.Node.text "commit" ];
          ];
      ])
