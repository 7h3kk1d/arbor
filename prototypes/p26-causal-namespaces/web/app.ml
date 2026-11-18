(* Three panes: working trees (tabs, the draft, commit), a centre view
   (timeline, tree, store or compare) under a sticky header with the commit
   cursor, and an inspector. *)
open! Core
open! Bonsai_web
open Js_of_ocaml
open Ui

module Action = struct
  type t = Model.action [@@deriving sexp, equal]
end

let centre ~inject (m : Model.t) =
  let tab v label =
    Vdom.Node.span
      ~attrs:
        [ cls ("vtab" ^ if Model.equal_view v m.view then " on" else "")
        ; Vdom.Attr.on_click (fun _ -> inject (Model.View v))
        ]
      [ text label ]
  in
  let body =
    match m.view with
    | Model.Timeline -> Timeline.view ~inject m
    | Model.Tree -> Treeview.view ~inject m
    | Model.Graph -> Graph.view ~inject m
    | Model.Compare -> Compare.view ~inject m
  in
  let diff =
    match m.view with
    | Model.Timeline | Model.Tree ->
      if m.show_diff
      then Cursor.diff_panel ~inject m
      else
        Vdom.Node.span
          ~attrs:[ cls "act showdiff"; Vdom.Attr.on_click (fun _ -> inject (Model.Show_diff true)) ]
          [ text "show changes at the cursor" ]
    | _ -> text ""
  in
  let card =
    match m.focus with
    | Some p -> Detail.name_card ~inject m p
    | None -> text ""
  in
  Vdom.Node.div
    ~attrs:[ cls "pane centre" ]
    [ div
        "ctop"
        [ div
            "crow"
            [ div
                "vtabs"
                [ tab Model.Timeline "timeline"
                ; tab Model.Tree "tree"
                ; tab Model.Graph "store"
                ; tab Model.Compare "compare"
                ]
            ; level_picker ~inject m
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
        ; (match m.view with
           | Model.Compare -> text ""
           | _ -> Cursor.scrubber ~inject m)
        ]
    ; div "cbody" [ card; body; diff ]
    ]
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
      ~apply_action:(fun ~inject:_ ~schedule_event:_ m a -> Model.apply_action m a)
  in
  let%arr m, inject = state_and_inject in
  Vdom.Node.div
    ~attrs:
      [ cls ("app" ^ (if m.inspector then "" else " noinsp") ^ if m.compact then " compact" else "")
      ; Vdom.Attr.tabindex 0
      ; keys ~inject
      ]
    [ Worktree.view ~inject m; centre ~inject m; Detail.view ~inject m ]
;;
