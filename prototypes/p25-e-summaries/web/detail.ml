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

(* A class picked in the ladder: its members side by side, then every
   merge or split that involves it, with the explanations. *)
let class_view ~inject (m : Model.t) (l : Ladder.level) (h : string) =
  let cols = m.ladder.columns in
  let members =
    List.filter cols ~f:(fun ch -> Option.equal String.equal (Ladder.get Model.store ch l) (Some h))
  in
  let title_of (c, k) = Workspace.cell_title m.ws c k in
  let member (ch : Workspace.chain) =
    let key = Ladder.key_of ch in
    div
      "member"
      [ Vdom.Node.div
          ~attrs:
            [ cls "mtitle"
            ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (fst key, snd key)))
            ]
          [ text (title_of key) ]
      ; Vdom.Node.pre
          ~attrs:[ cls "srcview" ]
          [ text
              (Option.value_map (Workspace.find_cell m.ws (fst key) (snd key)) ~default:"" ~f:(fun k ->
                 k.text))
          ]
      ; (match Model.annotated ch with
         | Some root -> div "cardfig" [ Figure.structure_panel ~scale:0.7 ~sub:[] root; Figure.varmap_panel ~scale:0.7 root ]
         | None -> Vdom.Node.none)
      ]
  in
  let involved =
    List.filter m.ladder.marks ~f:(fun (mk : Ladder.mark) ->
      (* marks relating at least two of these cells *)
      List.count (List.concat mk.groups) ~f:(fun k ->
        List.exists members ~f:(fun ch -> Model.key_equal (Ladder.key_of ch) k))
      >= 2)
  in
  let mark_view (mk : Ladder.mark) =
    div
      ("markrow " ^ match mk.kind with Ladder.Merge -> "merge" | Split -> "split")
      ([ div
           "markhead"
           [ text
               (match mk.kind with
                | Ladder.Merge -> "⋈ " ^ Ladder.name mk.from ^ " → " ^ Ladder.name mk.level ^ ": merge"
                | Split -> "✂ " ^ Ladder.name mk.from ^ " → " ^ Ladder.name mk.level ^ ": split")
           ]
       ; div
           "groups"
           (List.map mk.groups ~f:(fun g ->
              span "group" (String.concat ~sep:", " (List.map g ~f:title_of))))
       ]
       @ List.map mk.why ~f:(fun w -> div "why" [ text w ]))
  in
  div
    "pane detail"
    ([ Vdom.Node.h2
         [ text
             (Printf.sprintf "%s #%s · %d cells" (Ladder.name l) (short h) (List.length members))
         ]
     ; div "objview" [ text (show_hash h) ]
     ; Vdom.Node.h3 [ text "members" ]
     ; div "members" (List.map members ~f:member)
     ; Vdom.Node.h3 [ text "where sharing changes" ]
     ]
     @
     match involved with
     | [] -> [ div "dim" [ text "no merge or split touches these cells at the levels shown" ] ]
     | ms -> List.map ms ~f:mark_view)
;;

let view ~inject (m : Model.t) =
  match m.picked_class with
  | Some (l, h) -> class_view ~inject m l h
  | None ->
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
