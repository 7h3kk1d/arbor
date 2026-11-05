(* Pieces the inspector shows for a canvas and for a cell: a canvas's
   bindings, editable; and a cell's chain, one chip per level, followed by the
   three context hashes its link recorded. The chips are the same objects the
   graph draws, so clicking one selects it there too. (This was the left pane
   before cells moved onto the canvas.) *)
open! Core
open! Bonsai_web
open P23_substrate
open Ui

let entry_desc (m : Model.t) (e : Workspace.entry) =
  match e with
  | Workspace.Cell (c, k) -> "live " ^ Workspace.cell_title m.ws c k
  | Pinned h -> "pinned #" ^ short h
  | Rename y -> "rename ?" ^ y
;;

let context_view ~inject (m : Model.t) (cv : Workspace.canvas) =
  let rows =
    List.map cv.context ~f:(fun (name, e) ->
      let key = Model.binding_key cv.id name in
      let selected =
        match m.selected with
        | Some s -> String.equal s key
        | None -> false
      in
      Vdom.Node.div
        ~attrs:
          [ cls (if selected then "ctxrow selected" else "ctxrow")
          ; Vdom.Attr.title "show this binding in the graph"
          ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some key)))
          ]
        [ span "ctxname" name
        ; span "ctxarrow" "↦"
        ; span
            (match e with
             | Workspace.Cell _ -> "ctxent live"
             | Pinned _ -> "ctxent pinned"
             | Rename _ -> "ctxent rename")
            (entry_desc m e)
        ; (match e with
           | Workspace.Cell _ ->
             Vdom.Node.button
               ~attrs:
                 [ cls "mini"
                 ; Vdom.Attr.title "pin: replace with the exact term it links to now"
                 ; Vdom.Attr.on_click (fun _ -> inject (Model.Pin_entry (cv.id, name)))
                 ]
               [ text "pin" ]
           | _ -> Vdom.Node.none)
        ; Vdom.Node.button
            ~attrs:
              [ cls "mini"
              ; Vdom.Attr.on_click (fun _ -> inject (Model.Remove_entry (cv.id, name)))
              ]
            [ text "×" ]
        ])
  in
  let dn, dt = Model.draft m cv.id in
  let add =
    div
      "ctxadd"
      [ Vdom.Node.input
          ~attrs:
            [ cls "ctxin name"
            ; Vdom.Attr.placeholder "name"
            ; Vdom.Attr.value_prop dn
            ; Vdom.Attr.on_input (fun _ v -> inject (Model.Draft_name (cv.id, v)))
            ]
          ()
      ; span "ctxarrow" "↦"
      ; Vdom.Node.input
          ~attrs:
            [ cls "ctxin target"
            ; Vdom.Attr.placeholder "lib/double · #hash · ?y"
            ; Vdom.Attr.value_prop dt
            ; Vdom.Attr.on_input (fun _ v -> inject (Model.Draft_target (cv.id, v)))
            ]
          ()
      ; Vdom.Node.button
          ~attrs:[ cls "mini"; Vdom.Attr.on_click (fun _ -> inject (Model.Add_entry cv.id)) ]
          [ text "bind" ]
      ]
  in
  div "context" ([ Vdom.Node.h3 [ text "context" ] ] @ rows @ [ add ])
;;

let names_list ctx =
  match Context.names ctx with
  | [] -> "∅"
  | ns -> "{" ^ String.concat ~sep:", " ns ^ "}"
;;

let chain_view ~inject (m : Model.t) (ch : Workspace.chain) =
  let step_chip ?label (s : Pipeline.step) =
    let c = hash_chip ~inject ?label s.output in
    if s.hit then Vdom.Node.span ~attrs:[ cls "hit"; Vdom.Attr.title "memo hit" ] [ c ] else c
  in
  let value_chip (s : Pipeline.step) =
    Vdom.Node.span
      ~attrs:
        [ cls (if s.failed then "valuechip failed" else "valuechip")
        ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some s.output)))
        ]
      [ text (truncate 40 (show_hash s.output)) ]
  in
  (* (column, chip) per stage reached; hidden layers drop out of the strip *)
  let opt col f = Option.map ~f:(fun x -> col, f x) in
  let stages =
    List.filter_opt
      [ Some (0, hash_chip ~inject ch.text)
      ; Some (1, step_chip ch.cst)
      ; opt 2 step_chip ch.stree
      ; opt 3 step_chip ch.named
      ; opt 4 step_chip ch.erased
      ; opt 5 (fun (s, _) -> step_chip s) ch.link
      ; opt 6 value_chip ch.value
      ]
    |> List.filter ~f:(fun (col, _) -> Model.layer_shown m col)
    |> List.map ~f:snd
    |> List.intersperse ~sep:(span "arr" "→")
  in
  let ctx_line =
    match ch.link with
    | None -> Vdom.Node.none
    | Some (s, li) ->
      div
        "ctxline"
        [ span "k" "ctx"
        ; hash_chip ~inject ~label:"full " li.info.full
        ; hash_chip ~inject ~label:"direct " li.info.direct
        ; span "names" (names_list li.direct)
        ; hash_chip ~inject ~label:"transitive " li.info.reduced
        ; span "names" (names_list li.reduced)
        ; span (if s.hit then "memo hit" else "memo miss") (if s.hit then "link: hit" else "link: ran")
        ]
  in
  let flags =
    (match ch.open_names with
     | [] -> []
     | ns ->
       [ div
           "flag open"
           [ text ("open: needs " ^ String.concat ~sep:", " ns ^ " — context not closed for this cell") ]
       ])
    @ List.map ch.problems ~f:(fun (n, p) ->
      div "flag problem" [ text (n ^ " is unbound here: " ^ p) ])
  in
  let ran =
    if Model.reran m (ch.canvas_id, ch.cell_id)
    then
      Vdom.Node.span
        ~key:(Int.to_string m.gen)
        ~attrs:[ cls "ran yes"; Vdom.Attr.title "re-ran in the last update" ]
        [ text "ran" ]
    else
      Vdom.Node.span
        ~attrs:[ cls "ran no"; Vdom.Attr.title "unchanged inputs: not re-run" ]
        [ text "cached" ]
  in
  div "chain" ([ div "stages" (ran :: stages); ctx_line ] @ flags)
;;
