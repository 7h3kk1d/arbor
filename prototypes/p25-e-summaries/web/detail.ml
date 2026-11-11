(* The inspector: the selected cell drawn as the paper's Fig. 1.

   (a) its named AST; click a node to pick a subexpression.
   (b...) the e-summary of the picked subexpression, then of each enclosing
   one out to the whole term.
   Then the linked map: the same structure, with the VarMap's keys rewritten
   by the worktree's context, and the levels as text. *)
open! Core
open! Bonsai_web
open P25_substrate
open Ui

let names_list ctx =
  match Context.names ctx with
  | [] -> "∅"
  | ns -> "{" ^ String.concat ~sep:", " ns ^ "}"
;;

let fact k v = div "fact" [ span "k" k; Vdom.Node.span ~attrs:[ cls "v" ] [ text v ] ]

let view ~inject (m : Model.t) =
  match m.selected with
  | None -> div "pane detail" [ div "dim" [ text "select a cell" ] ]
  | Some ((cid, kid) as key) ->
    let title = Workspace.cell_title m.ws cid kid in
    (match Model.chain_of m key with
     | None -> div "pane detail" [ text "no such cell" ]
     | Some ch ->
       (match Model.annotated ch with
        | None ->
          div
            "pane detail"
            [ Vdom.Node.h2 [ text title ]; div "value failed" [ text (show_hash ch.cst.output) ] ]
        | Some root ->
          let pick path = inject (Model.Select_sub (cid, kid, path)) in
          let es = root.summary in
          let linked =
            match Model.linked_obj ch with
            | Some (_, l) ->
              [ Vdom.Node.h3 [ text "linked: the same structure, keys rewritten" ]
              ; div
                  "pair"
                  [ Figure.captioned "Structure" (Figure.structure_panel ~sub:[] root)
                  ; Figure.captioned
                      "linked map"
                      (Figure.varmap_panel
                         ~entries:(List.map l.links ~f:(fun (k, pt) -> Linked.show_key k, pt))
                         ~cls_of:(fun s -> if String.is_prefix s ~prefix:"@" then "c-external" else "c-unbound")
                         root)
                  ]
              ; fact "linked" (Linked.show_summary l)
              ; fact "as a term" (Linked.show l)
              ]
            | None -> []
          in
          let ctx =
            match ch.link with
            | Some (_, li) ->
              [ fact "direct ctx" (names_list li.direct)
              ; fact "transitive ctx" (names_list li.reduced)
              ]
            | None -> []
          in
          div
            "pane detail"
            ([ Vdom.Node.h2 [ text title ]
             ; Vdom.Node.pre ~attrs:[ cls "srcview" ] [ text (String.concat ~sep:"\n" [ Option.value_map (Workspace.find_cell m.ws cid kid) ~default:"" ~f:(fun k -> k.text) ]) ]
             ; Vdom.Node.h3 [ text "a · input — click a node to pick a subexpression" ]
             ; div "fig1a" [ Figure.input_panel ~pick ~sub:m.sub root ]
             ; Vdom.Node.h3 [ text "e-summaries, from the picked subexpression out" ]
             ; div "strip" (Figure.strip ~sub:m.sub root)
             ]
             @ linked
             @ [ Vdom.Node.h3 [ text "levels" ]
               ; fact "named" (Named.show root.term)
               ; fact "e-summary" (Esummary.show es)
               ; fact "rebuild" (Named.show (Esummary.rebuild es))
               ; fact "structure #" (Structure.hash es.structure |> short)
               ]
             @ ctx
             @ (match ch.value with
                | Some s -> [ fact "value" (show_hash s.output) ]
                | None -> [])
             @ List.map ch.problems ~f:(fun (n, p) -> div "flag problem" [ text (n ^ ": " ^ p) ])
             @
             match ch.open_names with
             | [] -> []
             | ns -> [ div "flag open" [ text ("open: needs " ^ String.concat ~sep:", " ns) ] ])))
;;
