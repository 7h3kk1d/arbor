(* Right pane: the selected object, and its provenance in both directions.

   "Which inputs reached this?" is a scan of the edge log by output; "what was
   made from this?" is the same scan by input. For a link edge the three
   contexts it ran under are shown, so it is visible which full contexts
   collapsed onto one reduced context. *)
open! Core
open! Bonsai_web
open P23_substrate
open Ui

let edge_row ~inject ~(dir : [ `In | `Out ]) (e : Store.edge) =
  let other = match dir with `In -> e.input | `Out -> e.output in
  div
    "erow"
    ([ span "eproc" e.proc
     ; span "earr" (match dir with `In -> "←" | `Out -> "→")
     ; hash_chip ~inject other
     ; span "esum" (truncate 34 (show_hash other))
     ]
     @
     match e.ctx with
     | None -> []
     | Some c ->
       [ div
           "ectx"
           [ hash_chip ~inject ~label:"full " c.full
           ; hash_chip ~inject ~label:"direct " c.direct
           ; hash_chip ~inject ~label:"transitive " c.reduced
           ]
       ])
;;

(* A selected binding: its declaration, what it resolves to, and every link
   in its canvas that used it. *)
let binding_body ~inject (m : Model.t) (b : Model.binding) =
  let decl =
    match b.entry with
    | Workspace.Cell (c, k) ->
      "live: whatever " ^ Workspace.cell_title m.ws c k ^ " links to now"
    | Pinned h -> "pinned: exactly #" ^ short h
    | Rename y -> "rename: leave it free, as ?" ^ y
  in
  let target =
    match b.target with
    | Some h ->
      [ div
          "erow"
          [ span "eproc" "resolves to"
          ; hash_chip ~inject h
          ; span "esum" (truncate 34 (show_hash h))
          ]
      ]
    | None ->
      [ div
          "note"
          [ text
              (match b.entry with
               | Workspace.Rename _ -> "a rename resolves to no term"
               | _ -> "does not resolve: the cell does not link")
          ]
      ]
  in
  let use_row (cell, h, (u : Model.use)) =
    div
      "erow"
      [ span "eproc" (b.canvas ^ "/" ^ cell)
      ; span
          (match u with
           | Direct -> "earr"
           | Transitive -> "earr"
           | Unresolved _ -> "earr bad")
          (match u with
           | Direct -> "uses it"
           | Transitive -> "uses it via a dependency"
           | Unresolved why -> "needs it: " ^ why)
      ; hash_chip ~inject h
      ]
  in
  [ div
      "dhead"
      [ span "lvlname lvl7" "binding"
      ; Vdom.Node.button
          ~attrs:[ cls "mini"; Vdom.Attr.on_click (fun _ -> inject (Model.Select None)) ]
          [ text "×" ]
      ]
  ; Vdom.Node.pre [ text (b.canvas ^ " :  " ^ b.name ^ "  ↦  " ^ decl) ]
  ]
  @ target
  @ [ Vdom.Node.h3 [ text (sprintf "used by (%d)" (List.length b.uses)) ] ]
  @ List.map b.uses ~f:use_row
  @ [ div
        "note"
        [ text
            "A binding is a declaration, not a store object, so it has no hash. \
             What gets hashed is the context a link resolved it into: see the \
             full / direct / transitive chips under each cell."
        ]
    ]
;;

let view ~inject (m : Model.t) =
  let body =
    match m.selected with
    | Some key when Model.is_binding_key key ->
      (match Model.binding_of m key with
       | Some b -> binding_body ~inject m b
       | None -> [ div "note" [ text "This binding has been removed." ] ])
    | None ->
      [ div
          "note"
          [ text
              "Click a node or a hash to see the object, the translations that \
               produced it, and what was made from it."
          ]
      ]
    | Some h ->
      let obj = Store.get Model.store h in
      let level =
        match obj with
        | Some o -> Store.level_name (Store.level_of o)
        | None -> "?"
      in
      let ins = Store.edges_into Model.store h in
      let outs = Store.edges_from Model.store h in
      let extra =
        match obj with
        | Some (Store.Linked _ | Store.Value _) ->
          let fr = Store.free_closure Model.store h in
          [ div
              "kv"
              [ span "k" "free (transitive)"
              ; text (if List.is_empty fr then "none: closed" else String.concat ~sep:", " fr)
              ]
          ]
        | _ -> []
      in
      [ div
          "dhead"
          [ span ("lvlname " ^ level_class h) level
          ; Vdom.Node.button
              ~attrs:[ cls "mini"; Vdom.Attr.on_click (fun _ -> inject (Model.Select None)) ]
              [ text "×" ]
          ]
      ; div "fullhash" [ text h ]
      ; Vdom.Node.pre
          [ text
              (match obj with
               | Some o -> Store.show_obj_tree o
               | None -> "<not in store>")
          ]
      ]
      @ extra
      @ [ Vdom.Node.h3 [ text (sprintf "reached from (%d)" (List.length ins)) ] ]
      @ List.map ins ~f:(edge_row ~inject ~dir:`In)
      @ [ Vdom.Node.h3 [ text (sprintf "made into (%d)" (List.length outs)) ] ]
      @ List.map outs ~f:(edge_row ~inject ~dir:`Out)
  in
  div
    "pane detail"
    ([ Vdom.Node.h2 [ text "selected" ] ]
     @ body
     @ [ Vdom.Node.h3 [ text "reading the chain" ]
       ; div
           "note"
           [ text
               "text → cst is lossless: every token, with whitespace (ws, drawn \
                · ⏎ ⇥) and comments attached to the token after them; it prints \
                back to the exact text. cst → syntax tree drops that trivia and \
                keeps parens and sugar. syntax tree → named ast removes the sugar \
                (parens, multi-arg λ, let, infix, lists) and keeps names. syntax \
                tree → erased ast also drops every name: binders become $i, free \
                variables ?i by first occurrence. named → linked fills free names \
                from the canvas context: @h is a ref to another linked term, ?x a \
                name left free. A ref to an open term is instantiated under the \
                same context, so its free names are filled too (or propagate). \
                ⇉n on a node: n distinct inputs converged on it. Layers switched off \
                close up; a dotted edge passes through them."
           ]
       ])
;;
