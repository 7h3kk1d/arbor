(* Render a widget tree to vdom.

   This is the whole host-side surface of a rich editor: the GUI's *structure*
   and its *event wiring* both come out of the stored program (the provider's
   `view`), and all this module decides is what a slider or a patch looks like in
   a browser. A terminal or native interface would replace exactly this file.

   Interaction runs the substrate inside the DOM handler — parse-free here, but
   the same convention Ops.eval already uses on every keystroke: apply the arbor
   closure to the new value, reify the resulting model, ingest it, and inject the
   new model hash. The Bonsai model therefore never holds a closure. *)

open! Core
open! Bonsai_web
open P19_substrate

let slider_max = 255

let rec render ~(s : Substrate.t) ~(inject : State.action -> unit Vdom.Effect.t)
    (w : Eval.widget) : Vdom.Node.t =
  match w with
  | Eval.WSlider (cur, handler) ->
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
                Vdom.Attr.on_input (fun _ v ->
                    match Int.of_string_opt (String.strip v) with
                    | None -> Vdom.Effect.Ignore
                    | Some n -> (
                        (* the handler is the provider's own `Int -> model` *)
                        match Rich_editor.step s.store ~handler ~arg:n with
                        | Ok mh -> inject (State.Set_editor_model mh)
                        | Error _ -> Vdom.Effect.Ignore));
              ]
            ();
          Vdom.Node.span
            ~attrs:[ Vdom.Attr.class_ "w-slider-val" ]
            [ Vdom.Node.text (Int.to_string cur) ];
        ]
  | Eval.WLabel text ->
      Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "w-label" ] [ Vdom.Node.text text ]
  | Eval.WField (cur, handler) ->
      Vdom.Node.input
        ~attrs:
          [
            Vdom.Attr.class_ "w-field";
            Vdom.Attr.type_ "text";
            Vdom.Attr.create "autocomplete" "off";
            Vdom.Attr.create "spellcheck" "false";
            Vdom.Attr.value_prop cur;
            Vdom.Attr.on_input (fun _ v ->
                match Rich_editor.step_str s.store ~handler ~arg:v with
                | Ok mh -> inject (State.Set_editor_model mh)
                | Error _ -> Vdom.Effect.Ignore);
          ]
        ()
  | Eval.WButton (label, handler) ->
      Vdom.Node.button
        ~attrs:
          [
            Vdom.Attr.class_ "w-button";
            Vdom.Attr.on_click (fun _ ->
                (* the Bool is vestigial; a button carries no data *)
                match Rich_editor.step_bool s.store ~handler ~arg:true with
                | Ok mh -> inject (State.Set_editor_model mh)
                | Error _ -> Vdom.Effect.Ignore);
          ]
        [ Vdom.Node.text label ]
  | Eval.WToggle (cur, handler) ->
      Vdom.Node.div
        ~attrs:[ Vdom.Attr.class_ "w-toggle" ]
        [
          Vdom.Node.button
            ~attrs:
              [
                Vdom.Attr.classes [ "btn-mini"; (if cur then "btn-open-on" else "") ];
                Vdom.Attr.on_click (fun _ ->
                    match Rich_editor.step_bool s.store ~handler ~arg:(not cur) with
                    | Ok mh -> inject (State.Set_editor_model mh)
                    | Error _ -> Vdom.Effect.Ignore);
              ]
            [ Vdom.Node.text (if cur then "on" else "off") ];
        ]
  | Eval.WPad (x, y, handler) ->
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
        | Some (nx, ny) -> (
            match Rich_editor.step2 s.store ~handler ~x:nx ~y:ny with
            | Ok mh -> inject (State.Set_editor_model mh)
            | Error _ -> Vdom.Effect.Ignore)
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
  | Eval.WSwatch (r, g, b) ->
      let clamp v = Int.max 0 (Int.min slider_max v) in
      let css =
        Printf.sprintf "background-color: rgb(%d, %d, %d)" (clamp r) (clamp g) (clamp b)
      in
      Vdom.Node.div
        ~attrs:[ Vdom.Attr.class_ "w-swatch"; Vdom.Attr.create "style" css ]
        []
  | Eval.WRow ws ->
      Vdom.Node.div
        ~attrs:[ Vdom.Attr.class_ "w-row" ]
        (List.map ws ~f:(render ~s ~inject))
  | Eval.WCol ws ->
      Vdom.Node.div
        ~attrs:[ Vdom.Attr.class_ "w-col" ]
        (List.map ws ~f:(render ~s ~inject))

(* The open-session block: the GUI itself, the model's current value, a name, and
   commit/close. Rendering re-derives the widget from (provider, model) — so an
   interaction is: new model hash -> re-render -> new widget. *)
let session_block ~(s : Substrate.t) ~(inject : State.action -> unit Vdom.Effect.t)
    (sn : State.session) : Vdom.Node.t =
  let note txt =
    Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "detail-note" ] [ Vdom.Node.text txt ]
  in
  let body =
    match Rich_editor.inspect s.store s.ns sn.provider with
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
            [
              render ~s ~inject w;
              note ("model: " ^ value);
              note ("expands to: " ^ expansion);
            ])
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
                  Vdom.Attr.on_input (fun _ v -> inject (State.Set_editor_name v));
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
