(* The timeline: one column per commit of the selected directory's history,
   newest first, one row per name. The working state is the first column
   when there is one, built in the tree's own shape so it lines up with the
   commits. A cell equal to the one to its right (the older commit) is
   dimmed. "Show changes" turns each cell into a token diff against the older
   one (removed struck, added marked), shows unchanged cells as =, and drops
   rows that never change. "Levels as rows" shows every level for every name at once. *)
open! Core
open! Bonsai_web
open P38_substrate
open Ui

type col =
  { c : Translate.column
  ; root : string option (* the root commit, or None for the working state *)
  ; num : int option
  }

let entries h =
  match Option.bind h ~f:(fun h -> Store.get_ns (Model.st ()) h) with
  | Some ns -> ns.entries
  | None -> []
;;

let view ~inject (m : Model.t) =
  let w = Model.current m in
  let roots = Model.root_history m in
  let wh = Model.working_head m in
  let cols =
    Translate.history_at (Model.st ()) Store.L_text wh m.path
    |> List.map ~f:(fun (c : Translate.column) ->
      let root = Model.root_commit_for m c in
      let num =
        Option.bind root ~f:(fun r ->
          List.findi roots ~f:(fun _ (id, _) -> String.equal id r) |> Option.map ~f:(fun (i, _) -> i + 1))
      in
      { c; root; num })
    |> List.rev
  in
  let shown_levels = if m.levels_as_rows then Model.all_level_indices else [ m.level ] in
  let ns_at li (col : col) = Model.ns_at (Model.level_of_index li) m.path col.c in
  (* ns per (level, column), computed once *)
  let table = List.map shown_levels ~f:(fun li -> li, List.map cols ~f:(fun col -> col, ns_at li col)) in
  (* the entry at a path relative to the column's namespace: directories are
     entered through their slot (a tree, or the head of a causal) *)
  let entry ns rel =
    match ns, List.rev rel with
    | None, _ | _, [] -> None
    | Some h, n :: rdir ->
      Option.bind (Translate.descend (Model.st ()) h (List.rev rdir)) ~f:(fun d ->
        Option.bind (Translate.view (Model.st ()) d) ~f:(fun v -> match Namespace.find_term v n with Some e -> Some e | None -> Namespace.find_slot v n))
  in
  let all_ns = List.concat_map table ~f:(fun (_, cs) -> List.map cs ~f:snd) in
  let children_of rel =
    let names =
      List.concat_map all_ns ~f:(fun ns ->
        match ns with
        | None -> []
        | Some h ->
          (match
             Option.bind (Translate.descend (Model.st ()) h rel) ~f:(Translate.view (Model.st ()))
           with
           | Some v -> List.map v.entries ~f:fst
           | None -> []))
      |> List.dedup_and_sort ~compare:String.compare
    in
    let is_dir n =
      List.exists all_ns ~f:(fun ns ->
        match entry ns (rel @ [ n ]) with
        | Some (Namespace.Child _) -> true
        | _ -> false)
    in
    List.filter_map names ~f:(fun n -> if is_dir n then None else Some (n, false))
    @ List.filter_map names ~f:(fun n -> if is_dir n then Some (n, true) else None)
  in
  let same a b =
    match a, b with
    | Some (Namespace.Term x), Some (Namespace.Term y) | Some (Namespace.Child x), Some (Namespace.Child y) ->
      String.equal x y
    | None, None -> true
    | _ -> false
  in
  (* a row changes if some column differs from the next older one *)
  let row_changes li rel =
    let cs = List.Assoc.find_exn table li ~equal:Int.equal in
    let es = List.map cs ~f:(fun (_, ns) -> entry ns rel) in
    let rec go = function
      | a :: (b :: _ as rest) -> (not (same a b)) || go rest
      | [ Some _ ] -> true (* only one column: it was added there *)
      | _ -> false
    in
    go es
  in
  (* the rows: a flattened tree, directories followed by their entries
     unless folded. Under "show changes", a directory stays if it or
     anything below it changes. *)
  let rec build depth rel =
    List.concat_map (children_of rel) ~f:(fun (n, dir) ->
      let r = rel @ [ n ] in
      let changes = List.exists shown_levels ~f:(fun li -> row_changes li r) in
      if not dir
      then if m.changes_only && not changes then [] else [ r, depth, false ]
      else (
        let below = if Model.is_folded m (m.path @ r) then [] else build (depth + 1) r in
        if m.changes_only && (not changes) && List.is_empty below
        then []
        else (r, depth, true) :: below))
  in
  let names = build 0 [] in
  let cursor_col (col : col) =
    match col.root, m.cursor with
    | None, None -> true
    | Some r, Some c -> String.equal r c
    | Some r, None ->
      (not (Model.is_dirty m))
      && Option.equal String.equal (Option.map (List.last roots) ~f:fst) (Some r)
    | None, Some _ -> false
  in
  let set_cursor (col : col) =
    match col.root with
    | None -> inject (Model.Cursor None)
    | Some r ->
      let latest = Option.equal String.equal (Option.map (List.last roots) ~f:fst) (Some r) in
      inject (Model.Cursor (if latest && not (Model.is_dirty m) then None else Some r))
  in
  let head_cell (col : col) =
    let on = cursor_col col in
    let label =
      match col.num with
      | Some k -> sprintf "%d · %s" k col.c.msg
      | None -> "working"
    in
    Vdom.Node.th
      ~attrs:
        [ cls
            ("colh"
             ^ (if on then " cur" else "")
             ^ (if Option.is_none col.root then " working" else "")
             ^ if Option.is_some col.root && Option.equal String.equal col.root m.against then " base" else "")
        ; Vdom.Attr.title
            (col.c.msg ^ "\ncommit #" ^ col.c.id
             ^ "\nclick: move the cursor here\n⇧-click: compare the cursor with this commit")
        ; Vdom.Attr.on_click (fun ev ->
            match col.root with
            | Some r when Js_of_ocaml.Js.to_bool ev##.shiftKey -> inject (Model.Against (Some r))
            | _ -> set_cursor col)
        ]
      [ div "msg" [ text label ]
      ; div
          "acts"
          (match col.root with
           | None -> []
           | Some _ ->
             [ Vdom.Node.span
                 ~attrs:
                   [ cls "act"
                   ; Vdom.Attr.title "load this commit into the draft, at this directory"
                   ; Vdom.Attr.on_click (fun ev ->
                       Js_of_ocaml.Dom_html.stopPropagation ev;
                       inject (Model.Checkout (m.path, Option.value col.c.ns ~default:col.c.id)))
                   ]
                 [ text "checkout" ]
             ])
      ]
  in
  let cell li prev (col, ns) rel =
    let e = entry ns rel in
    let eq = (not (List.is_empty prev)) && same e (List.hd_exn prev) in
    let cur = if cursor_col col then " cur" else "" in
    let p = m.path @ rel in
    let dname = Model.path_key rel ^ "/" in
    let older = match prev with [ o ] -> o | _ -> None in
    let has_older = not (List.is_empty prev) in
    let at = sprintf "tl:%d:%s:%s" li (Option.value col.root ~default:"w") (Model.path_key p) in
    match e with
    | None ->
      (match older with
       | Some (Namespace.Term h') when m.changes_only ->
         (* it existed in the older commit and is gone here *)
         Vdom.Node.td
           ~attrs:[ cls ("cell gone" ^ cur); Vdom.Attr.title "removed in this commit" ]
           [ div "cin" [ span "csym rem" "−"; Tdiff.whole Tdiff.Del h' ] ]
       | _ -> Vdom.Node.td ~attrs:[ cls ("cell none" ^ cur) ] [ text "" ])
    | Some _ when eq && m.changes_only ->
      Vdom.Node.td
        ~attrs:[ cls ("cell blank" ^ cur); Vdom.Attr.title "unchanged from the older commit" ]
        [ text "=" ]
    | Some (Namespace.Term h) ->
      (* under "changes only", show how this cell differs from the older one *)
      let sym, label_node =
        if not m.changes_only
        then text "", None
        else (
          match older with
          | Some (Namespace.Term h') when not (String.equal h h') ->
            span "csym chg" "~", Some (Tdiff.render ~max_lines:12 (Tdiff.ops_between h' h))
          | None when has_older -> span "csym add" "+", Some (Tdiff.whole Tdiff.Add h)
          | _ -> text "", None)
      in
      Vdom.Node.td
        ~attrs:
          [ cls ("cell" ^ (if eq then " same" else "") ^ (if Model.is_failure h then " failed" else "") ^ cur)
          ; Vdom.Attr.on_click (fun _ -> Effect.Many [ set_cursor col; pick ~inject p h ])
          ; Vdom.Attr.title (Model.short_show h ^ "\n#" ^ h)
          ]
        [ div
            "cin"
            [ (if eq then span "eq" "=" else sym)
            ; Xref.view ~inject m ~style:Xref.Summary ?label_node ~n:28 ~at h
            ]
        ]
    | Some (Namespace.Graft h) ->
      (* a dependency: someone else's history, named by its version *)
      let label =
        "⇢ "
        ^ Option.value (Model.version_label h) ~default:("#" ^ short h)
      in
      Vdom.Node.td
        ~attrs:
          [ cls ("cell dircell graft" ^ (if eq then " same" else "") ^ cur)
          ; Vdom.Attr.title (dname ^ " is a grafted dependency: #" ^ h)
          ]
        [ (if eq then span "eq" "=" else text "")
        ; Xref.view ~inject m ~label ~at:(sprintf "tl:%d:%s:%s" li (Option.value col.root ~default:"w") (Model.path_key p)) h
        ]
    | Some (Namespace.Child h) ->
      let prev_h =
        match prev with
        | [ Some (Namespace.Child x) ] -> Some x
        | _ -> None
      in
      (* how many of the directory's own commits this root commit advances it by:
         walk back from its head to the head the older column held *)
      let covers =
        match Model.get h with
        | Some (Store.Causal (_, Causal.Commit _)) ->
          let chain = List.rev_map (Translate.history (Model.st ()) h) ~f:(fun (c, _, _) -> c) in
          (match prev_h with
           | None -> Some (List.length chain)
           | Some x ->
             List.findi chain ~f:(fun _ c -> String.equal c x) |> Option.map ~f:fst)
        | _ -> None
      in
      let k = List.length (Translate.history (Model.st ()) h) in
      (* the directory's history moved but its contents at this level did not:
         its new commits are empty here (they changed something at a lower level) *)
      let empty =
        match covers, prev_h with
        | Some c, Some x when c > 0 ->
          Option.equal String.equal (Translate.ns_of (Model.st ()) h) (Translate.ns_of (Model.st ()) x)
        | _ -> false
      in
      let label =
        match Model.get h with
        | Some (Store.Causal (_, Causal.Init)) -> "⟲ empty"
        | Some (Store.Causal (_, Causal.Commit _)) ->
          (match covers with
           | Some 0 -> sprintf "⟲ @%d" k
           | Some c -> sprintf "⟲ @%d +%d%s" k c (if empty then " · empty" else "")
           | None -> sprintf "⟲ @%d ↺" k)
        | Some (Store.Ns (_, _)) -> "tree #" ^ short h
        | _ -> "?"
      in
      let title =
        match Model.get h with
        | Some (Store.Causal (_, Causal.Commit _)) ->
          sprintf
            "%s has its own history. This root commit holds one hash: %s's commit %d.\n%s\nclick \
             the label: show %s's own history"
            dname
            dname
            k
            (match covers with
             | Some 0 -> "= this root commit kept it where it was"
             | Some c when empty ->
               sprintf
                 "Advancing the root to here moves %s from its commit %d to its commit %d, but its \
                  contents are the same at this level: the new commit%s changed something only at a \
                  lower level (e.g. layout or comments). Translation keeps one commit per commit, so \
                  at this level %s empty."
                 dname
                 (k - c)
                 k
                 (if c = 1 then "" else "s")
                 (if c = 1 then "it is" else "they are")
             | Some c ->
               sprintf
                 "Advancing the root to here moves %s from its commit %d to its commit %d (%d commit%s)"
                 dname
                 (k - c)
                 k
                 c
                 (if c = 1 then "" else "s")
             | None ->
               "↺ its previous head is not an ancestor of this one: the root moved it to a \
                different history (a reset)")
            dname
        | _ -> sprintf "#%s\nclick the label: open %s" h dname
      in
      Vdom.Node.td
        ~attrs:
          [ cls ("cell dircell" ^ (if eq then " same" else "") ^ (if empty then " empty" else "") ^ cur)
          ; Vdom.Attr.title title
          ]
        [ (if eq then span "eq" "=" else text "")
        ; Xref.view
            ~inject
            m
            ~label
            ~on_label:(fun () -> inject (Model.Go p))
            ~at:(sprintf "tl:%d:%s:%s" li (Option.value col.root ~default:"w") (Model.path_key p))
            h
        ]
  in
  let rows =
    List.concat_map names ~f:(fun (rel, depth, is_dir) ->
      let p = m.path @ rel in
      let n = List.last_exn rel in
      let foc = if Model.focused m p then " focused" else "" in
      List.mapi shown_levels ~f:(fun i li ->
        let cs = List.Assoc.find_exn table li ~equal:Int.equal in
        (* compare each column with the next (older) one *)
        let cells =
          List.mapi cs ~f:(fun j cn ->
            let older = List.drop cs (j + 1) |> List.hd |> Option.map ~f:(fun (_, ns) -> entry ns rel) in
            let prev = match older with Some e -> [ e ] | None -> [] in
            cell li prev cn rel)
        in
        let rowh =
          let pad = Vdom.Attr.style (Css_gen.padding_left (`Px (6 + (depth * 14)))) in
          Vdom.Node.th
            ~attrs:[ cls ("rowh" ^ (if is_dir then " dirrow" else "") ^ foc); pad ]
            (if i <> 0
             then []
             else if is_dir
             then
               [ Vdom.Node.span
                   ~attrs:
                     [ cls "fold"
                     ; Vdom.Attr.title "fold / unfold"
                     ; Vdom.Attr.on_click (fun _ -> inject (Model.Fold p))
                     ]
                   [ text (if Model.is_folded m p then "▸ " else "▾ ") ]
               ; Vdom.Node.span
                   ~attrs:
                     [ cls "rname"
                     ; Vdom.Attr.title "show this directory's own history"
                     ; Vdom.Attr.on_click (fun _ -> inject (Model.Go p))
                     ]
                   [ text (n ^ "/") ]
               ]
             else
               [ Vdom.Node.span
                   ~attrs:[ cls "rname"; Vdom.Attr.on_click (fun _ -> focus_name ~inject p) ]
                   [ text n ]
               ])
        in
        let lvl =
          if m.levels_as_rows
          then [ Vdom.Node.td ~attrs:[ cls ("lvlh " ^ Model.level_cls li) ] [ text (List.nth_exn level_names li) ] ]
          else []
        in
        Vdom.Node.tr
          ~attrs:[ cls ((if m.levels_as_rows && i = 0 then "grp" else "") ^ foc) ]
          ((rowh :: lvl) @ cells)))
  in
  let explain =
    ignore (w : Working.t);
    match m.path with
    | _ :: _ ->
      "This directory's own history: it has a commit only where it changed."
    | [] ->
      "Every directory has its own history. A root commit holds one hash per directory: that \
       directory's current commit (⟲ @k), which points back through its own parents. Advancing the root \
       by one commit advances each directory by however many of its own commits lie between the old \
       and new heads (+n); = means it stayed put, ↺ that it was reset. ⇢ is a grafted dependency,        named by its registry version; every edit is a commit, so the newest column is the change in progress."
  in
  let crumbs =
    let rec go acc = function
      | [] -> []
      | k :: rest ->
        let p = acc @ [ k ] in
        text " / "
        :: Vdom.Node.span
             ~attrs:[ cls "crumb"; Vdom.Attr.on_click (fun _ -> inject (Model.Go p)) ]
             [ text k ]
        :: go p rest
    in
    div
      "crumbs"
      (Vdom.Node.span
         ~attrs:[ cls "crumb"; Vdom.Attr.on_click (fun _ -> inject (Model.Go [])) ]
         [ text w.name ]
       :: go [] m.path)
  in
  div
    "timeline"
    [ div
        "tlbar"
        [ crumbs
        ; Vdom.Node.span
            ~attrs:
              [ Vdom.Attr.title
                  "Show each commit as a change from the commit to its right (the older one): \
                   removed text struck, added text highlighted, unchanged cells shown as =, and rows \
                   that never change hidden."
              ]
            [ check ~label:"show changes" m.changes_only (inject (Model.Changes_only (not m.changes_only))) ]
        ; check
            ~label:"all levels as rows"
            m.levels_as_rows
            (inject (Model.Levels_as_rows (not m.levels_as_rows)))
        ]
    ; div "explain" [ text explain ]
    ; (if List.is_empty cols && List.is_empty names
       then div "dim" [ text "nothing here yet: add a term on the left and commit" ]
       else
         div
           "tlwrap"
           [ Vdom.Node.table
               ~attrs:[ cls "tl-table" ]
               [ Vdom.Node.thead
                   [ Vdom.Node.tr
                       ((Vdom.Node.th ~attrs:[ cls "corner" ] [] :: (if m.levels_as_rows then [ Vdom.Node.th ~attrs:[ cls "corner" ] [] ] else []))
                        @ List.map cols ~f:head_cell)
                   ]
               ; Vdom.Node.tbody rows
               ]
           ])
    ]
;;
