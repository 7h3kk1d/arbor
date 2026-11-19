(* The workbench: a row of editor groups. Each group is a tab strip and the
   active tab's body. Window management is deliberately small: split a group
   to the right, move a tab to the neighbouring group (off either end makes a
   new group), close a tab (a group closes with its last tab), and open a view
   from the group's + menu. *)
open! Core
open! Bonsai_web
open Js_of_ocaml
open Ui

let view_name = function
  | Model.Timeline -> "timeline"
  | Model.Tree -> "tree"
  | Model.Graph -> "store"
  | Model.Compare -> "compare"
;;

let all_views = [ Model.Timeline; Model.Tree; Model.Graph; Model.Compare ]

let stop f =
  fun ev ->
    Dom_html.stopPropagation ev;
    f
;;

(* ---- drag and drop ---- *)

(* the drop handlers must cancel dragover, or the browser refuses the drop *)
let accept ~inject d =
  Vdom.Attr.many
    [ Vdom.Attr.on_dragover (fun ev ->
        Dom.preventDefault ev;
        inject (Model.Drag_over (Some d)))
    ; Vdom.Attr.on_drop (fun ev ->
        Dom.preventDefault ev;
        Dom_html.stopPropagation ev;
        inject (Model.Drop d))
    ]
;;

(* over a tab: drop before it in its left half, after it in its right half *)
let accept_tab ~inject gi ti =
  let target (ev : Dom_html.dragEvent Js.t) =
    let el : < getBoundingClientRect : Dom_html.clientRect Js.t Js.meth > Js.t =
      Js.Unsafe.get ev "currentTarget"
    in
    let r = el##getBoundingClientRect in
    let mid = (r##.left +. r##.right) /. 2. in
    let x = Float.of_int ev##.clientX in
    Model.Into (gi, Some (if Float.( < ) x mid then ti else ti + 1))
  in
  Vdom.Attr.many
    [ Vdom.Attr.on_dragover (fun ev ->
        Dom.preventDefault ev;
        inject (Model.Drag_over (Some (target ev))))
    ; Vdom.Attr.on_drop (fun ev ->
        Dom.preventDefault ev;
        Dom_html.stopPropagation ev;
        inject (Model.Drop (target ev)))
    ]
;;

let hovering (m : Model.t) d = Option.equal Model.equal_drop m.drop_hover (Some d)

let tab_title (m : Model.t) = function
  | Model.View v -> view_name v, ""
  | Model.Term (tid, p) ->
    let base = Model.path_key p in
    let suffix =
      if String.equal tid m.current
      then ""
      else (
        match Model.find m tid with
        | Some w -> " · " ^ w.name
        | None -> " · ?")
    in
    let mark =
      match Model.find m tid with
      | None -> ""
      | Some w ->
        let head = P26_substrate.Working.draft_of Model.store w.head in
        (match Model.item_at w.draft p, Model.item_at head p with
         | None, _ -> " −"
         | Some _, None -> " +"
         | Some (P26_substrate.Working.Text a), Some (P26_substrate.Working.Text b) when not (String.equal a b) -> " ~"
         | _ -> "")
    in
    base ^ suffix, mark
;;

let body ~inject (m : Model.t) = function
  | Model.Term (tid, p) -> Editor.view ~inject m ~tree:tid p
  | Model.View v ->
    let main =
      match v with
      | Model.Timeline -> Timeline.view ~inject m
      | Model.Tree -> Treeview.view ~inject m
      | Model.Graph -> Graph.view ~inject m
      | Model.Compare -> Compare.view ~inject m
    in
    let diff =
      match v with
      | Model.Timeline | Model.Tree ->
        if m.show_diff
        then Cursor.diff_panel ~inject m
        else
          Vdom.Node.span
            ~attrs:[ cls "act showdiff"; Vdom.Attr.on_click (fun _ -> inject (Model.Show_diff true)) ]
            [ text "show changes at the cursor" ]
      | _ -> text ""
    in
    div "viewbody" [ main; diff ]
;;

let group_view ~inject (m : Model.t) n gi (g : Model.group) =
  let active_group = gi = m.active_group in
  let tab ti t =
    let title, mark = tab_title m t in
    let on = ti = g.active in
    let drop_mark =
      if hovering m (Model.Into (gi, Some ti))
      then " drop-before"
      else if hovering m (Model.Into (gi, Some (ti + 1)))
      then " drop-after"
      else ""
    in
    let dragged = Option.equal [%equal: int * int] m.dragging (Some (gi, ti)) in
    Vdom.Node.div
      ~key:(Sexp.to_string (Model.sexp_of_tab t))
      ~attrs:
        [ cls
            ("wtab"
             ^ (if on then " on" else "")
             ^ (if dragged then " dragged" else "")
             ^ drop_mark
             ^ match t with
               | Model.View _ -> " view"
               | Model.Term _ -> "")
        ; Vdom.Attr.title (title ^ "\ndrag to move or split")
        ; Vdom.Attr.draggable true
        ; Vdom.Attr.on_dragstart (fun ev ->
            (* Firefox only starts a drag that carries data *)
            ignore
              (Js.Unsafe.meth_call
                 (Js.Unsafe.get ev "dataTransfer")
                 "setData"
                 [| Js.Unsafe.inject (Js.string "text/plain"); Js.Unsafe.inject (Js.string title) |]
               : unit);
            inject (Model.Drag_start (gi, ti)))
        ; Vdom.Attr.on_dragend (fun _ -> inject Model.Drag_end)
        ; accept_tab ~inject gi ti
        ; Vdom.Attr.on_click (fun _ -> inject (Model.Activate (gi, ti)))
        ]
      [ span "wtitle" title
      ; (if String.is_empty mark then text "" else span ("wmark" ^ String.substr_replace_all mark ~pattern:" " ~with_:" m") mark)
      ; Vdom.Node.span
          ~attrs:
            [ cls "wact"
            ; Vdom.Attr.title "move to the group on the left"
            ; Vdom.Attr.on_click (stop (inject (Model.Move_tab (gi, ti, false))))
            ]
          [ text "◂" ]
      ; Vdom.Node.span
          ~attrs:
            [ cls "wact"
            ; Vdom.Attr.title "move to the group on the right"
            ; Vdom.Attr.on_click (stop (inject (Model.Move_tab (gi, ti, true))))
            ]
          [ text "▸" ]
      ; Vdom.Node.span
          ~attrs:[ cls "wact close"; Vdom.Attr.title "close"; Vdom.Attr.on_click (stop (inject (Model.Close (gi, ti)))) ]
          [ text "✕" ]
      ]
  in
  let open_views =
    List.filter all_views ~f:(fun v -> Option.is_none (Model.find_tab m (Model.View v)))
  in
  let menu =
    Vdom.Node.details
      ~attrs:[ cls "wmenu" ]
      [ Vdom.Node.summary ~attrs:[ Vdom.Attr.title "open a view here" ] [ text "+" ]
      ; div
          "wmenu-list"
          (List.map all_views ~f:(fun v ->
             let already = not (List.mem open_views v ~equal:Model.equal_view) in
             Vdom.Node.div
               ~attrs:
                 [ cls ("wmi" ^ if already then " dim" else "")
                 ; Vdom.Attr.on_click (fun ev ->
                     (* close the menu *)
                     Js.Opt.iter
                       (Js.Opt.bind ev##.target (fun t -> Js.some t))
                       (fun t ->
                         Js.Opt.iter (t##closest (Js.string "details")) (fun d ->
                           d##removeAttribute (Js.string "open")));
                     Effect.Many [ inject (Model.Activate_group gi); inject (Model.Open_view v) ])
                 ]
               [ text (view_name v ^ if already then " (open: go to it)" else "") ]))
      ]
  in
  let strip_tail =
    [ menu
    ; Vdom.Node.span
        ~attrs:[ cls "wact"; Vdom.Attr.title "split: the active tab moves to a new group on the right"; Vdom.Attr.on_click (fun _ -> inject (Model.Split gi)) ]
        [ text "◫" ]
    ]
    @
    if n > 1
    then
      [ Vdom.Node.span
          ~attrs:[ cls "wact"; Vdom.Attr.title "close this group"; Vdom.Attr.on_click (fun _ -> inject (Model.Close_group gi)) ]
          [ text "✕" ]
      ]
    else []
  in
  Vdom.Node.div
    ~key:(sprintf "group-%d" gi)
    ~attrs:
      [ cls ("group" ^ if active_group && n > 1 then " active" else "")
        (* mousedown, so the group is active before any click inside it is handled *)
      ; Vdom.Attr.on_mousedown (fun _ -> inject (Model.Activate_group gi))
      ]
    [ div
        "wstrip"
        [ Vdom.Node.div
            ~attrs:[ cls "wtabs" ]
            (List.mapi g.tabs ~f:tab
             @ [ Vdom.Node.div
                   ~attrs:
                     [ cls ("wfill" ^ if hovering m (Model.Into (gi, None)) then " drop-here" else "")
                     ; accept ~inject (Model.Into (gi, None))
                     ]
                   []
               ])
        ; div "wtail" strip_tail
        ]
    ; div
        "wbody"
        [ (* while a tab is dragged: drop zones over the body, a new group on
             either edge or into this group in the middle *)
          (match m.dragging with
           | None -> text ""
           | Some _ ->
             let zone c d label =
               Vdom.Node.div
                 ~attrs:[ cls ("dz " ^ c ^ if hovering m d then " hot" else ""); accept ~inject d ]
                 [ span "dzl" label ]
             in
             div
               "dzones"
               [ zone "left" (Model.New_at gi) "◧ new group"
               ; zone "mid" (Model.Into (gi, None)) "into this group"
               ; zone "right" (Model.New_at (gi + 1)) "new group ◨"
               ])
        ; (match Model.active_tab_of g with
           | Some t -> body ~inject m t
           | None ->
             div
               "wempty"
               [ text "Empty group. Open a term from the explorer, or a view from +." ])
        ]
    ]
;;

let view ~inject (m : Model.t) =
  let n = List.length m.groups in
  div "workbench" (List.mapi m.groups ~f:(group_view ~inject m n))
;;
