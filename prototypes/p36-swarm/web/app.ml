(* The shell: a top bar holding the level picker and the commit cursor, over
   the workbench, a <cwm-workspace> in which every pane is a window: the
   explorer (working tree, commit, draft as a file tree), terms, the views,
   and the inspector. *)
open! Core
open! Bonsai_web
open Js_of_ocaml
open Ui

module Action = struct
  type t = Model.action [@@deriving sexp, equal]
end

let centre ~inject (m : Model.t) =
  let topbar =
    div
      "ctop"
      [ div
          "crow"
          [ span "wtname" "p36"
          ; Vdom.Node.span
              ~attrs:
                [ cls "act tourbtn"
                ; Vdom.Attr.title "take the tour"
                ; Vdom.Attr.on_click (fun _ ->
                    Effect.of_sync_fun
                      (fun () -> ignore (Js.Unsafe.eval_string "window.p36Tour && window.p36Tour.start()" : Js.Unsafe.any))
                      ())
                ]
              [ text "?" ]
          ; span "dim" (if String.is_empty m.note then "" else m.note)
          ; Vdom.Node.span
              ~attrs:
                [ cls ("act" ^ if m.compact then " on" else "")
                ; Vdom.Attr.title "one line per cell, truncated (off: show each term in full, up to 8 lines)"
                ; Vdom.Attr.on_click (fun _ -> inject (Model.Compact (not m.compact)))
                ]
              [ text (if m.compact then "compact ✓" else "compact") ]
          ; Vdom.Node.span
              ~attrs:
                [ cls "act"
                ; Vdom.Attr.title "close every reference opened in place"
                ; Vdom.Attr.on_click (fun _ -> inject Model.Collapse_all)
                ]
              [ text "collapse all" ]
          ; Vdom.Node.span
              ~attrs:
                [ cls ("act" ^ if m.inspector then " on" else "")
                ; Vdom.Attr.on_click (fun _ -> inject (Model.Inspector (not m.inspector)))
                ]
              [ text (if m.inspector then "inspector ✕" else "inspector ◂") ]
          ]
      ]
  in
  Vdom.Node.div ~attrs:[ cls "pane centre" ] [ topbar; Workbench.view ~inject m ]
;;

(* ← / → move the cursor, except while typing *)
let keys ~inject =
  Vdom.Attr.on_keydown (fun ev ->
    let tag =
      Js.Opt.case ev##.target (fun () -> "") (fun t -> String.lowercase (Js.to_string t##.tagName))
    in
    if String.equal tag "input" || String.equal tag "textarea" || String.equal tag "select"
    then Effect.Ignore
    else (
      match Js.to_string (Js.Optdef.get ev##.key (fun () -> Js.string "")) with
      | "ArrowLeft" -> move_cursor ~inject (Model.Step 1)
      | "ArrowRight" -> move_cursor ~inject (Model.Step (-1))
      | _ -> Effect.Ignore))
;;

let component : Vdom.Node.t Bonsai.Computation.t =
  let open Bonsai.Let_syntax in
  let%sub state_and_inject =
    Bonsai.state_machine0
      (module Model.Model)
      (module Action)
      ~default_model:Model.initial
      ~apply_action:(fun ~inject:_ ~schedule_event m a ->
        (* requests for the window manager go out once the action is applied *)
        let m = Model.sync_registry ~before:m (Model.with_note_tree m a (Model.apply_action m a)) in
        if List.is_empty m.outbox
        then m
        else (
          schedule_event (Bridge.flush m);
          { m with outbox = [] }))
  in
  let%sub () =
    Bonsai.Edge.lifecycle
      ~on_activate:
        (let%map _, inject = state_and_inject in
         Effect.of_sync_fun (fun () -> Bridge.install ~inject; Play.install ~inject) ())
      ()
  in
  let%arr m, inject = state_and_inject in
  Vdom.Node.div
    ~attrs:[ cls ("app" ^ if m.compact then " compact" else ""); Vdom.Attr.tabindex 0; keys ~inject ]
    [ centre ~inject m ]
;;
