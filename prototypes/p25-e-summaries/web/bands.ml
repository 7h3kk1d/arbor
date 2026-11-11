(* The canvas: one band per worktree.

   A band has its context (the bindings it declares, editable), the joined
   VarMap of its cells, and one card per cell. A card is an editor plus the
   cell's e-summary drawn small, Structure | VarMap, as in Fig. 1(e).

   Editors are keyed by cell and cards are only ever appended, so a textarea
   is never detached by a keyed reorder (p23's focus bug). *)
open! Core
open! Bonsai_web
open P25_substrate
open Ui

let context_view ~inject (m : Model.t) (cv : Workspace.canvas) =
  let rows =
    List.map cv.context ~f:(fun (name, e) ->
      div
        "ctxrow"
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
              [ cls "mini"; Vdom.Attr.on_click (fun _ -> inject (Model.Remove_entry (cv.id, name))) ]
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
            ; Vdom.Attr.placeholder "lib/one · #hash · ?y"
            ; Vdom.Attr.value_prop dt
            ; Vdom.Attr.on_input (fun _ v -> inject (Model.Draft_target (cv.id, v)))
            ]
          ()
      ; Vdom.Node.button
          ~attrs:[ cls "mini"; Vdom.Attr.on_click (fun _ -> inject (Model.Add_entry cv.id)) ]
          [ text "bind" ]
      ]
  in
  div "context" (rows @ [ add ])
;;

let cell_title (k : Workspace.cell) = if String.is_empty k.label then k.id else k.label

(* The joined VarMap: one row per free name, one column per cell. A row is
   the name's joined position tree: it branches first by cell (the columns),
   then follows each cell's own tree (the skeleton in that column). *)
let joined_view ~inject (m : Model.t) (cv : Workspace.canvas) =
  let residual = List.mem m.residual cv.id ~equal:String.equal in
  let entries = Worktree.joined Model.engine cv in
  let entries = if residual then Worktree.residual entries else entries in
  let roots =
    List.map cv.cells ~f:(fun k ->
      k, Option.bind (Model.chain_of m (cv.id, k.id)) ~f:Model.annotated)
  in
  let head =
    Vdom.Node.tr
      (Vdom.Node.th [ text (if residual then "needs from outside" else "free in " ^ cv.name) ]
       :: List.map roots ~f:(fun (k, _) ->
         Vdom.Node.th
           ~attrs:
             [ cls "cellhead"
             ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (cv.id, k.id)))
             ]
           [ text (cell_title k) ]))
  in
  let row (en : Worktree.entry) =
    let c = class_of_classification en.classification in
    Vdom.Node.tr
      (Vdom.Node.td
         ~attrs:[ cls "rowhead" ]
         [ div
             "namecell"
             [ span ("vname " ^ c) en.name
             ; span ("vclass " ^ c) (Worktree.show_classification en.classification)
             ]
         ; Vdom.Node.div
             ~attrs:[ cls "jpt"; Vdom.Attr.title "the joined position tree: one branch per cell" ]
             [ text (Postree.show en.joined) ]
         ]
       :: List.map roots ~f:(fun ((k : Workspace.cell), root) ->
         match List.Assoc.find en.uses k.id ~equal:String.equal, root with
         | Some pt, Some root ->
           let _, _, kids = Figure.varmap_tree ~cls:c root en.name pt in
           let ps = Figure.layout root in
           let w, h = Figure.extent ps in
           Vdom.Node.td
             ~attrs:
               [ cls "occ"
               ; Vdom.Attr.title (k.text ^ "\n" ^ en.name ^ " ↦ " ^ Postree.show pt)
               ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (cv.id, k.id)))
               ]
             [ Figure.frame ~scale:0.42 ~top:(Figure.dy *. 0.75) ~cls:"fig mini" ~w ~h kids ]
         | _ -> Vdom.Node.td ~attrs:[ cls "none" ] [ text "·" ]))
  in
  div
    "joined"
    [ div
        "jhead"
        [ span "h" "joined VarMap"
        ; Vdom.Node.label
            [ Vdom.Node.input
                ~attrs:
                  [ Vdom.Attr.type_ "checkbox"
                  ; Vdom.Attr.bool_property "checked" residual
                  ; Vdom.Attr.on_change (fun _ _ -> inject (Model.Toggle_residual cv.id))
                  ]
                ()
            ; text " residual: drop names bound to this worktree's own cells"
            ]
        ]
    ; (match entries with
       | [] -> div "dim" [ text "no free names" ]
       | _ -> Vdom.Node.table ~attrs:[ cls "jtable" ] (head :: List.map entries ~f:row))
    ]
;;

let card ~inject (m : Model.t) (cv : Workspace.canvas) (k : Workspace.cell) =
  let key = cv.id, k.id in
  let selected = Option.equal Model.key_equal m.selected (Some key) in
  let ch = Model.chain_of m key in
  let lines = Int.max 1 (List.length (String.split_lines k.text)) in
  let chips =
    match ch with
    | None -> []
    | Some ch ->
      [ level_chip m ~level:"named" ~get:(fun c -> Model.step_out c.Workspace.named) ch
      ; level_chip m ~level:"e-summary" ~get:(fun c -> Model.step_out c.Workspace.esummary) ch
      ; level_chip m ~level:"structure" ~get:(fun c -> Model.step_out c.Workspace.structure) ch
      ; level_chip m ~level:"linked" ~get:Workspace.linked_of ch
      ]
  in
  let value =
    match Option.bind ch ~f:(fun ch -> ch.value) with
    | Some s -> span (if s.failed then "value failed" else "value") (truncate 48 (show_hash s.output))
    | None ->
      (match ch with
       | Some ch when ch.cst.failed -> span "value failed" (truncate 48 (show_hash ch.cst.output))
       | _ -> Vdom.Node.none)
  in
  let figure =
    match Option.bind ch ~f:Model.annotated with
    | Some root ->
      div
        "cardfig"
        [ Figure.structure_panel ~scale:0.62 ~sub:[] root; Figure.varmap_panel ~scale:0.62 root ]
    | None -> Vdom.Node.none
  in
  let ran = Model.reran m key in
  Vdom.Node.div
    ~key:("card:" ^ cv.id ^ ":" ^ k.id)
    ~attrs:
      [ cls ("card" ^ (if selected then " selected" else "") ^ if Model.lit m key then " lit" else "")
      ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (cv.id, k.id)))
      ]
    [ div
        "cardhead"
        [ Vdom.Node.input
            ~attrs:
              [ cls "label"
              ; Vdom.Attr.placeholder k.id
              ; Vdom.Attr.value_prop k.label
              ; Vdom.Attr.title "the name other worktrees bind this cell by"
              ; Vdom.Attr.on_input (fun _ v -> inject (Model.Set_label (cv.id, k.id, v)))
              ]
            ()
        ; span (if ran then "ran yes" else "ran no") (if ran then "ran" else "cached")
        ; Vdom.Node.button
            ~attrs:
              [ cls "mini"; Vdom.Attr.on_click (fun _ -> inject (Model.Remove_cell (cv.id, k.id))) ]
            [ text "×" ]
        ]
    ; Vdom.Node.textarea
        ~attrs:
          [ cls "src"
          ; Vdom.Attr.create "rows" (Int.to_string lines)
          ; Vdom.Attr.create "spellcheck" "false"
          ; Vdom.Attr.value_prop k.text
          ; Vdom.Attr.on_input (fun _ v -> inject (Model.Set_text (cv.id, k.id, v)))
          ; Vdom.Attr.on_focus (fun _ -> inject (Model.Select (cv.id, k.id)))
          ]
        []
    ; div "chips" chips
    ; div "valrow" [ value ]
    ; figure
    ]
;;

let band ~inject (m : Model.t) (cv : Workspace.canvas) =
  let open_names = Workspace.open_names_of Model.engine cv in
  Vdom.Node.div
    ~key:("band:" ^ cv.id)
    ~attrs:[ cls "band" ]
    [ div
        "bandhead"
        [ span "wtname" cv.name
        ; (match open_names with
           | [] -> span "closed" "closed"
           | ns -> span "notclosed" ("open in " ^ String.concat ~sep:", " ns))
        ; Vdom.Node.button
            ~attrs:[ cls "mini"; Vdom.Attr.on_click (fun _ -> inject (Model.Add_cell cv.id)) ]
            [ text "+ cell" ]
        ]
    ; context_view ~inject m cv
    ; joined_view ~inject m cv
    ; div "cards" (List.map cv.cells ~f:(card ~inject m cv))
    ]
;;

let view ~inject (m : Model.t) =
  div
    "pane canvas"
    ([ div
         "top"
         [ Vdom.Node.h1 [ text "p25 — e-summaries" ]
         ; span
             "sub"
             "structure + VarMap (Maziarz et al., PLDI '21) as the open-term representation"
         ; Vdom.Node.button
             ~attrs:[ cls "mini"; Vdom.Attr.on_click (fun _ -> inject Model.Add_worktree) ]
             [ text "+ worktree" ]
         ; (if String.is_empty m.message then Vdom.Node.none else span "msg" m.message)
         ; (if m.gave_up then span "msg" "run cap hit: a cycle among live cells" else Vdom.Node.none)
         ]
     ; Sharing.view ~inject m
     ]
     @ List.map m.ws ~f:(band ~inject m))
;;
