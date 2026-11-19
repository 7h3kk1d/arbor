(* The inspector. Two parts:

   - the focused name over time: a grid of levels × commits (newest first,
     working first), with "=" where a cell equals the older commit's. Click a
     cell to move the cursor there and inspect the object;
   - the selected store object: its printed form, what it holds, what holds
     it, and the translations into and out of it. *)
open! Core
open! Bonsai_web
open P26_substrate
open Ui

let level_name h =
  match Model.get h with
  | Some o -> Store.level_name (Store.level_of o)
  | None -> "?"
;;

let sort_name h =
  match Model.get h with
  | Some o ->
    (match Store.sort_of o with
     | Store.S_causal -> "causal"
     | Store.S_ns -> "namespace"
     | Store.S_term -> if Model.is_failure h then "failure" else "term"
     | Store.S_other -> "context")
  | None -> "?"
;;

let held_by h =
  Stdlib.Hashtbl.fold
    (fun key _ acc ->
      if Model.is_scratch key
      then acc
      else
        List.fold (Store.children Model.store key) ~init:acc ~f:(fun acc (what, c) ->
          if String.equal c h then (what, key) :: acc else acc))
    Model.store.objects
    []
;;

let section title kids = if List.is_empty kids then [] else [ Vdom.Node.h3 [ text title ] ] @ kids

let name_card ~inject (m : Model.t) p =
  let roots = Model.root_history m in
  let cols =
    (if Model.is_dirty m then [ None, "working", Model.working_head m ] else [])
    @ List.rev_map (List.mapi roots ~f:(fun i (id, msg) -> i, id, msg)) ~f:(fun (i, id, _) ->
      Some id, sprintf "%d" (i + 1), id)
    |> List.map ~f:(fun (cur, label, root) ->
      let msg =
        match Store.get_causal Model.store root with
        | Some (Causal.Commit { msg; _ }) -> msg
        | _ -> "snapshot"
      in
      cur, label, root, msg)
  in
  let latest = Option.map (List.last roots) ~f:fst in
  let is_cursor cur =
    match cur, m.cursor with
    | None, None -> true
    | Some r, Some c -> String.equal r c
    | Some r, None -> (not (Model.is_dirty m)) && Option.equal String.equal (Some r) latest
    | None, Some _ -> false
  in
  let cursor_of cur =
    match cur with
    | Some r when Option.equal String.equal (Some r) latest && not (Model.is_dirty m) -> None
    | c -> c
  in
  let row li =
    let level = Model.level_of_index li in
    let hs = List.map cols ~f:(fun (_, _, root, _) -> Model.term_at_level level root p) in
    let cells =
      List.mapi cols ~f:(fun j (cur, _, _, _) ->
        let h = List.nth_exn hs j in
        let older = List.nth hs (j + 1) |> Option.join in
        let c = if is_cursor cur then " cur" else "" in
        match h with
        | None -> Vdom.Node.td ~attrs:[ cls ("nc none" ^ c) ] [ text "—" ]
        | Some h ->
          let eq = Option.equal String.equal (Some h) older in
          Vdom.Node.td
            ~attrs:
              [ cls ("nc" ^ (if eq then " same" else "") ^ c)
              ; Vdom.Attr.title "click the cell to move the cursor here"
              ; Vdom.Attr.on_click (fun _ -> move_cursor ~inject (Model.Cursor (cursor_of cur)))
              ]
            [ (if eq
               then text "="
               else
                 Xref.view
                   ~inject
                   m
                   ~style:Xref.Summary
                   ~n:22
                   ~at:(sprintf "card:%d:%s" li (Option.value cur ~default:"w"))
                   h)
            ])
    in
    Vdom.Node.tr
      (Vdom.Node.th ~attrs:[ cls ("nl " ^ Model.level_cls li) ] [ text (List.nth_exn level_names li) ]
       :: cells)
  in
  let source =
    match Model.term_at_level Store.L_text (Model.cursor_root m) p with
    | Some t -> Model.short_show t
    | None -> "(not present at the cursor)"
  in
  div
    "namecard"
    [ div
        "nchead"
        [ span "ncname" "history over commits"
        ; Vdom.Node.span
            ~attrs:
              [ cls "act"
              ; Vdom.Attr.title "show its directory in the timeline"
              ; Vdom.Attr.on_click (fun _ ->
                  Effect.Many [ inject (Model.Go (List.drop_last_exn p)); inject (Model.Open_view Model.Timeline) ])
              ]
            [ text "timeline" ]
        ; Vdom.Node.span
            ~attrs:[ cls "x"; Vdom.Attr.title "hide history"; Vdom.Attr.on_click (fun _ -> inject (Model.History false)) ]
            [ text "▾ hide" ]
        ]
    ; Vdom.Node.pre ~attrs:[ cls "obj" ] [ text source ]
    ; div
        "ncwrap"
        [ Vdom.Node.table
            ~attrs:[ cls "nctable" ]
            [ Vdom.Node.thead
                [ Vdom.Node.tr
                    (Vdom.Node.th []
                     :: List.map cols ~f:(fun (cur, label, _, msg) ->
                       Vdom.Node.th
                         ~attrs:
                           [ cls ("nch" ^ if is_cursor cur then " cur" else "")
                           ; Vdom.Attr.title msg
                           ; Vdom.Attr.on_click (fun _ -> move_cursor ~inject (Model.Cursor (cursor_of cur)))
                           ]
                         [ text label ]))
                ]
            ; Vdom.Node.tbody (List.map Model.all_level_indices ~f:row)
            ]
        ]
    ]
;;

let object_view ~inject h =
  let o = Model.get h in
  let body =
    match o with
    | Some o -> Store.show_obj_tree o
    | None -> "<not in store>"
  in
  let holds =
    List.map (Store.children Model.store h) ~f:(fun (what, c) ->
      div "row" [ span "what" what; chip ~inject c; span "dim" (" " ^ truncate 36 (Model.short_show c)) ])
  in
  let held =
    List.map (held_by h) ~f:(fun (what, p) ->
      div
        "row"
        [ span "what" (sprintf "as %s in a %s %s" what (level_name p) (sort_name p)); chip ~inject p ])
  in
  let edge_row dir (e : Store.edge) =
    let other = if String.equal dir "in" then e.input else e.output in
    div "row" [ span "what" e.proc; chip ~inject other; span "dim" (" " ^ truncate 30 (Model.short_show other)) ]
  in
  let dedup es =
    List.dedup_and_sort es ~compare:(fun (a : Store.edge) b ->
      [%compare: string * string * string] (a.proc, a.input, a.output) (b.proc, b.input, b.output))
  in
  let ins = List.map (dedup (Store.edges_into Model.store h)) ~f:(edge_row "in") in
  let outs = List.map (dedup (Store.edges_from Model.store h)) ~f:(edge_row "out") in
  let free =
    match o with
    | Some (Store.Linked _) ->
      (match Store.free_closure Model.store h with
       | [] -> []
       | fs ->
         [ div "row open" [ text ("open: needs " ^ String.concat ~sep:", " fs ^ " — filled by whoever links to it") ] ])
    | _ -> []
  in
  let history =
    match o with
    | Some (Store.Causal _) ->
      List.rev (Translate.history Model.store h)
      |> List.map ~f:(fun (c, v, msg) ->
        div "row" [ chip ~inject ~label:"⟲" c; span "what" (" " ^ msg ^ " "); chip ~inject v ])
    | _ -> []
  in
  let checkout =
    match o with
    | Some (Store.Ns (Store.L_text, _)) | Some (Store.Causal (Store.L_text, Causal.Commit _)) ->
      [ button "checkout into the draft" (fun () -> inject (Model.Checkout ([], h))) ]
    | _ -> []
  in
  [ div
      "dhead"
      [ span ("badge " ^ Model.level_class h) (level_name h)
      ; span "badge" (sort_name h)
      ; chip ~inject h
      ; Vdom.Node.span
          ~attrs:[ cls "x"; Vdom.Attr.on_click (fun _ -> inject (Model.Select None)) ]
          [ text "×" ]
      ]
  ; Vdom.Node.pre ~attrs:[ cls "obj" ] [ text body ]
  ]
  @ free
  @ section "history, newest first" history
  @ section "holds" holds
  @ section "held by" held
  @ section "translated from" ins
  @ section "translated to" outs
  @ checkout
;;

let legend =
  div
    "legend"
    [ Vdom.Node.h3 [ text "the model" ]
    ; Vdom.Node.pre
        [ text
            "Namespace(a, c) = Map Name (Term(a) | Child(c))\n\
             Causal(x)       = Init | Commit(x, msg, #Causal(x))\n\n\
             plain   root #Tree          dirs #Tree\n\
             rooted  root #Causal(Tree)  dirs #Tree\n\
             nested  root #Causal(Hist)  dirs #Causal(Hist)\n\n\
             Only text is authored; named, linked and value\n\
             are cached translations of it.\n\n\
             Scope: own namespace and below.\n\
             inc = sibling, lib/inc = into lib.\n\
             An unresolved name stays free; whoever\n\
             links to the open term fills it.\n\n\
             ▸ opens any reference in place; \"inspect\"\n\
             on an open one shows its provenance here.\n\
             keys: ← newer, → older (outside editors)\n\
             ⌘↵ commit from an editor"
        ]
    ]
;;

let view ~inject (m : Model.t) =
  if not m.inspector
  then text ""
  else
    Vdom.Node.div
      ~attrs:[ cls "pane right" ]
      ([ div
           "insphead"
           [ Vdom.Node.h2 [ text "inspector" ]
           ; Vdom.Node.span
               ~attrs:[ cls "x"; Vdom.Attr.on_click (fun _ -> inject (Model.Inspector false)) ]
               [ text "close ✕" ]
           ]
       ]
       @ (match m.selected with
          | Some h -> object_view ~inject h
          | None -> [])
       @ [ legend ])
;;
