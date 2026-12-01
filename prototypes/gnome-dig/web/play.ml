(* p34: the play view — run an app.

   An app is a value in the substrate; a *running* app is not. The session
   (which app, its current model, the messages so far) lives here, in the
   host, outside both the substrate and the UI's model: events and ticks
   step it through Host (the VM), then ask the UI to redraw.

   - the apps of the tree at the scope's cursor are listed; pick one;
   - its view is rendered: elements to DOM, a canvas to SVG; a click or an
     input sends its message; keys go to the app while the view has focus;
     `Every n msg` subscriptions tick;
   - the session panel shows the model (and its hash: models are values), the
     messages so far, rewind and reset;
   - when the app's code changes under a running session (an edit, or the
     cursor moving to another commit), the session keeps its model if the
     model's type is unchanged (Host.same_model), and restarts otherwise. *)
open! Core
open! Bonsai_web
open Js_of_ocaml
open P37_substrate
open Ui

type session =
  { key : string
  ; st : Store.t
  ; mutable app : Host.app
  ; mutable model : Value.t
  ; mutable msgs : Value.t list (* newest first *)
  ; mutable note : string
  ; mutable fired : (int * float) list (* last tick per period, ms *)
  ; mutable paused : bool
  }

let sessions : (string, session) Hashtbl.t = Hashtbl.create (module String)
let selected : (string * string list) option ref = ref None
let active : session option ref = ref None
let redraw : (unit -> unit) ref = ref (fun () -> ())

let step (s : session) msg =
  s.model <- Host.step s.st s.app s.model msg;
  s.msgs <- msg :: s.msgs
;;

let now () = Js.to_float (new%js Js.date_now)##getTime

(* one timer for whoever is on screen *)
let install ~(inject : Model.action -> unit Effect.t) =
  (redraw := fun () -> Effect.Expert.handle_non_dom_event_exn (inject Model.Play_refresh));
  ignore
    (Dom_html.window##setInterval
       (Js.wrap_callback (fun () ->
          match !active with
          | Some s when not s.paused ->
            let t = now () in
            let stepped = ref false in
            List.iter (Host.subs s.st s.app s.model) ~f:(function
              | Host.Every (ms, msg) when ms > 0 ->
                let last = Option.value (List.Assoc.find s.fired ms ~equal:Int.equal) ~default:0. in
                if Float.(t - last >= of_int ms)
                then (
                  s.fired <- (ms, t) :: List.Assoc.remove s.fired ms ~equal:Int.equal;
                  step s msg;
                  stepped := true)
              | _ -> ());
            if !stepped then !redraw ()
          | _ -> ()))
       30.
     : Dom_html.interval_id)
;;

(* the session for an app at this root: made on first sight; when the app's
   code differs from the session's, keep or restart the model *)
let session_for st tree path th =
  let key = tree ^ ":" ^ Model.path_key path in
  match Host.load st th with
  | Error why -> Error why
  | Ok app ->
    (match Hashtbl.find sessions key with
     | None ->
       let s = { key; st; app; model = app.init; msgs = []; note = ""; fired = []; paused = false } in
       Hashtbl.set sessions ~key ~data:s;
       Ok s
     | Some s when String.equal s.app.typed app.typed -> Ok s
     | Some s ->
       if Host.same_model s.app app
       then (
         s.note <- "the app changed; its model's type did not, so the session kept its model";
         s.app <- app)
       else (
         s.note <- "the app changed, and so did its model's type: the session restarted";
         s.app <- app;
         s.model <- app.init;
         s.msgs <- []);
       Ok s)
;;

let act_effect f = Effect.Many [ Effect.of_sync_fun f (); Effect.of_sync_fun (fun () -> !redraw ()) () ]

let rec render (s : session) (n : Host.node) : Vdom.Node.t =
  match n with
  | Host.Txt t -> Vdom.Node.text t
  | Host.Bad why -> span "dim" ("⚠ " ^ why)
  | Host.El (tag, attrs, kids) ->
    let attrs =
      List.map attrs ~f:(function
        | Host.Class c -> Vdom.Attr.class_ c
        | Host.Style (k, v) -> Vdom.Attr.style (Css_gen.create ~field:k ~value:v)
        | Host.Val v -> Vdom.Attr.value_prop v
        | Host.Title t -> Vdom.Attr.title t
        | Host.OnClick msg -> Vdom.Attr.on_click (fun _ -> act_effect (fun () -> step s msg))
        | Host.OnInput f ->
          Vdom.Attr.on_input (fun _ text ->
            act_effect (fun () -> step s (Pipeline.apply s.st f (Value.Text text)))))
    in
    Vdom.Node.create tag ~attrs (List.map kids ~f:(render s))
  | Host.Paint (w, h, ds) ->
    span "dim" (sprintf "[a painting %dx%d, %d commands: play it in the play page (scripts/play.sh)]" w h (Host.count_draws ds))
  | Host.Canvas (w, h, shapes) ->
    let a k v = Vdom.Attr.create k v in
    let i = Int.to_string in
    Vdom.Node.create_svg
      "svg"
      ~attrs:[ a "width" (i w); a "height" (i h); a "viewBox" (sprintf "0 0 %d %d" w h); cls "playcanvas" ]
      (List.map shapes ~f:(function
         | Host.Rect (x, y, rw, rh, c) ->
           Vdom.Node.create_svg "rect" ~attrs:[ a "x" (i x); a "y" (i y); a "width" (i rw); a "height" (i rh); a "fill" c ] []
         | Host.Circle (x, y, r, c) ->
           Vdom.Node.create_svg "circle" ~attrs:[ a "cx" (i x); a "cy" (i y); a "r" (i r); a "fill" c ] []
         | Host.Label (x, y, t, c) ->
           Vdom.Node.create_svg
             "text"
             ~attrs:[ a "x" (i x); a "y" (i y); a "fill" c; a "font-size" "11"; a "font-family" "monospace" ]
             [ Vdom.Node.text t ]))
;;

let view ~inject:_ (m : Model.t) =
  let st = Model.st () in
  let root = Model.cursor_root m in
  let apps =
    List.filter (Translate.flatten st (Translate.at st Store.L_typed root)) ~f:(fun (_, th) -> Host.is_app st th)
  in
  let pick =
    match !selected with
    | Some (tree, p) when String.equal tree m.current && List.exists apps ~f:(fun (q, _) -> List.equal String.equal p q) -> Some p
    | _ -> Option.map (List.hd apps) ~f:fst
  in
  let picker =
    div
      "playapps"
      (span "dim" "apps "
       :: List.map apps ~f:(fun (p, _) ->
         Vdom.Node.span
           ~attrs:
             [ cls ("act playpick" ^ if Option.equal (List.equal String.equal) pick (Some p) then " on" else "")
             ; Vdom.Attr.on_click (fun _ ->
                 act_effect (fun () -> selected := Some (m.current, p)))
             ]
           [ text (Model.path_key p) ]))
  in
  match pick with
  | None ->
    active := None;
    div "playview" [ div "dim" [ text "no apps in this tree at this commit. An app is a term of type { init, update, view : model -> Node msg } over the host's Node (deps/host)." ] ]
  | Some p ->
    let th = List.Assoc.find_exn apps p ~equal:(List.equal String.equal) in
    (match session_for st m.current p th with
     | Error why ->
       active := None;
       div "playview" [ picker; div "bad" [ text why ] ]
     | Ok s ->
       active := Some s;
       let keys =
         List.filter_map (Host.subs s.st s.app s.model) ~f:(function
           | Host.Keys f -> Some f
           | _ -> None)
       in
       let stage =
         Vdom.Node.div
           ~attrs:
             [ cls "playstage"
             ; Vdom.Attr.tabindex 0
             ; Vdom.Attr.title (if List.is_empty keys then "" else "click here, then use the keys")
             ; Vdom.Attr.on_keydown (fun ev ->
                 if List.is_empty keys
                 then Effect.Ignore
                 else (
                   let k = Js.to_string (Js.Optdef.get ev##.key (fun () -> Js.string "")) in
                   Dom.preventDefault ev;
                   Dom_html.stopPropagation ev;
                   act_effect (fun () ->
                     List.iter keys ~f:(fun f -> step s (Pipeline.apply s.st f (Value.Text k))))))
             ]
           [ render s (Host.node (Host.view_value s.st s.app s.model)) ]
       in
       let recent = List.take s.msgs 8 in
       let panel =
         div
           "playpanel"
           ([ div
                "playrow"
                [ span "dim" "model "
                ; Vdom.Node.code [ text (truncate 160 (Value.show s.model)) ]
                ; span "dim" (" #" ^ String.prefix (Host.value_hash s.model) 6)
                ]
            ; div
                "playrow"
                [ span "dim" (sprintf "%d message%s " (List.length s.msgs) (if List.length s.msgs = 1 then "" else "s"))
                ; span "dim" (String.concat ~sep:" · " (List.rev_map recent ~f:(fun v -> truncate 24 (Value.show v))))
                ]
            ; div
                "playrow"
                [ Vdom.Node.span
                    ~attrs:
                      [ cls "act"
                      ; Vdom.Attr.title "undo the last message: run the rest again from init (models are values)"
                      ; Vdom.Attr.on_click (fun _ ->
                          act_effect (fun () ->
                            match s.msgs with
                            | [] -> ()
                            | _ :: rest ->
                              let trace = Host.run s.st s.app (List.rev rest) in
                              s.model <- snd (List.last_exn trace);
                              s.msgs <- rest))
                      ]
                    [ text "⟲ rewind" ]
                ; Vdom.Node.span
                    ~attrs:
                      [ cls "act"
                      ; Vdom.Attr.on_click (fun _ ->
                          act_effect (fun () ->
                            s.model <- s.app.init;
                            s.msgs <- [];
                            s.note <- ""))
                      ]
                    [ text "reset" ]
                ; Vdom.Node.span
                    ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> act_effect (fun () -> s.paused <- not s.paused)) ]
                    [ text (if s.paused then "▶ resume ticks" else "⏸ pause ticks") ]
                ; span "dim" (" app #" ^ String.prefix s.app.typed 6)
                ]
            ]
            @ if String.is_empty s.note then [] else [ div "playnote" [ text s.note ] ])
       in
       div "playview" [ picker; stage; panel ])
;;
