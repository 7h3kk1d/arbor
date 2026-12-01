(* The commit cursor, shared by every view: a scrubber (newest on the left,
   like the timeline) and the diff of the commit it points at. *)
open! Core
open! Bonsai_web
open P38_substrate
open Ui

let summary changes =
  let count f = List.count changes ~f in
  let a = count (function Translate.Added _ -> true | _ -> false) in
  let r = count (function Translate.Removed _ -> true | _ -> false) in
  let g = count (function Translate.Changed _ -> true | _ -> false) in
  let h = count (function Translate.History_only _ -> true | _ -> false) in
  List.filter_map
    [ a, "c-add", "+"; g, "c-chg", "~"; r, "c-rem", "−"; h, "c-hist", "⟲" ]
    ~f:(fun (n, c, s) -> if n = 0 then None else Some (span c (s ^ Int.to_string n)))
;;

(* The changes a root (text causal or tree) introduced at a level. *)
let changes_of (m : Model.t) level root =
  let w = Model.current m in
  match Store.get_causal (Model.st ()) root with
  | Some _ -> Translate.commit_diff (Model.st ()) level root
  | None ->
    (* plain: the working tree against the head, or the head against nothing *)
    let at h = Translate.at (Model.st ()) level h in
    if String.equal root w.head
    then Translate.diff (Model.st ()) None (Some (at w.head)) ()
    else Translate.diff (Model.st ()) (Some (at w.head)) (Some (at root)) ()
;;

let scrubber ~inject (m : Model.t) =
  let roots = Model.root_history m in
  let n = List.length roots in
  let working = Model.is_dirty m in
  let at_cursor id =
    match m.cursor with
    | Some c -> String.equal c id
    | None -> (not working) && Option.equal String.equal (Option.map (List.last roots) ~f:fst) (Some id)
  in
  let level = Model.level_of_index m.level in
  let pill ?(base = false) ?(on_shift = fun () -> Effect.Ignore) ?(tests = []) ~on ~label ~title ~changes act =
    Vdom.Node.span
      ~attrs:
        [ cls ("pill" ^ (if on then " on" else "") ^ if base then " base" else "")
        ; Vdom.Attr.title title
        ; Vdom.Attr.on_click (fun ev ->
            if Js_of_ocaml.Js.to_bool ev##.shiftKey then on_shift () else act)
        ]
      ((text label :: (if List.is_empty changes then [] else [ span "psum" " " ] @ summary changes)) @ tests)
  in
  (* p32: each commit's tests, rolled up: ✓ if every one passes *)
  let tests_of id =
    let k = Testcache.counts id in
    if Testing.total k = 0
    then []
    else if Testing.all_pass k
    then [ Vdom.Node.span ~attrs:[ cls "ptests t-pass"; Vdom.Attr.title ("tests: " ^ Testing.show_counts k) ] [ text " ✓" ] ]
    else
      [ Vdom.Node.span
          ~attrs:[ cls "ptests t-fail"; Vdom.Attr.title ("tests: " ^ Testing.show_counts k) ]
          [ text (sprintf " ✗%d" (k.fail + k.indeterminate + k.broken)) ]
      ]
  in

  let working_pill =
    if working
    then
      [ pill
          ~on:(Option.is_none m.cursor)
          ~label:"working"
          ~title:"uncommitted changes"
          ~changes:(changes_of m level (Model.working_head m))
          (move_cursor ~inject (Model.Cursor None))
      ]
    else []
  in
  let pills =
    List.rev
      (List.mapi roots ~f:(fun i (id, msg) ->
         pill
           ~base:(Option.equal String.equal m.against (Some id))
           ~on_shift:(fun () -> inject (Model.Diff_with id))
           ~on:(at_cursor id)
           ~label:
             (sprintf "%d %s" (i + 1) (truncate 16 msg)
              (* with no changes, the newest commit is where you edit *)
              ^ if i = n - 1 && not working then " · working" else "")
           ~title:
             (msg
              ^ "\n#"
              ^ id
              ^ (if i = n - 1 && working then "\nthe version before your edits (read-only)" else "")
              ^ (if i = n - 1 && not working then "\nno changes: this is the working draft" else "")
              ^ "\n⇧-click: open a diff of this commit against the cursor")
           ~changes:(changes_of m level id)
           ~tests:(tests_of id)
           (move_cursor ~inject (Model.Cursor (if i = n - 1 && not working then None else Some id)))))
  in
  div
    "scrubber"
    ([ button ~c:"btn small" ~title:"newer (←)" "‹" (fun () -> move_cursor ~inject (Model.Step 1))
     ; button ~c:"btn small" ~title:"older (→)" "›" (fun () -> move_cursor ~inject (Model.Step (-1)))
     ]
     @ working_pill
     @ pills)
;;

let diff_panel ~inject (m : Model.t) =
  if not m.show_diff
  then text ""
  else (
    let level = Model.level_of_index m.level in
    let root = Model.cursor_root m in
    let changes =
      match m.against with
      | Some a -> Translate.diff_between (Model.st ()) level a root
      | None -> changes_of m level root
    in
    (* a removal and an addition of the same object is a rename *)
    let renames =
      List.filter_map changes ~f:(function
        | Translate.Removed (from, h) ->
          List.find_map changes ~f:(function
            | Translate.Added (to_, h') when String.equal h h' -> Some (from, to_, h)
            | _ -> None)
        | _ -> None)
    in
    let renamed p = List.exists renames ~f:(fun (a, b, _) -> String.equal a p || String.equal b p) in
    let changes =
      List.filter changes ~f:(fun c ->
        match c with
        | Translate.Removed (p, _) | Translate.Added (p, _) -> not (renamed p)
        | _ -> true)
    in
    let lname = List.nth_exn level_names m.level in
    let this = if Model.cursor_is_working m then "working" else Model.commit_label m root in
    let against_picker =
      let roots = Model.root_history m in
      Vdom.Node.select
        ~attrs:
          [ cls "against"
          ; Vdom.Attr.title "measure the cursor's changes from this commit (or ⇧-click a commit pill)"
          ; Vdom.Attr.on_change (fun _ v ->
              inject (Model.Against (if String.is_empty v then None else Some v)))
          ]
        (Vdom.Node.option
           ~attrs:([ Vdom.Attr.value "" ] @ if Option.is_none m.against then [ Vdom.Attr.selected ] else [])
           [ text (if Model.cursor_is_working m then "the head" else "its parent") ]
         :: List.rev
              (List.mapi roots ~f:(fun i (id, msg) ->
                 Vdom.Node.option
                   ~attrs:
                     ([ Vdom.Attr.value id ]
                      @ if Option.equal String.equal m.against (Some id) then [ Vdom.Attr.selected ] else [])
                   [ text (sprintf "%d · %s" (i + 1) (truncate 28 msg)) ])))
    in
    let path_of c = String.split (String.chop_suffix_if_exists (Translate.change_path c) ~suffix:"/") ~on:'/' in
    let row (c : Translate.change) =
      let sym, k, hs =
        match c with
        | Added (_, h) -> "+", "add", [ h ]
        | Removed (_, h) -> "−", "rem", [ h ]
        | Changed (_, x, y) -> "~", "chg", [ x; y ]
        | History_only (_, x, y) -> "⟲", "hist", [ x; y ]
        | Regrafted (_, x, y) -> "⇢", "chg", [ x; y ]
      in
      let side h =
        let style =
          match Model.get h with
          | Some (Store.Causal _) | Some (Store.Ns _) -> Xref.Hash
          | _ -> Xref.Summary
        in
        Vdom.Node.span
          ~attrs:[ cls "dval" ]
          [ Xref.view ~inject m ~style ~n:40 ~at:("diff:" ^ Translate.change_path c) h ]
      in
      let is_term h =
        match Model.get h with
        | Some (Store.Causal _) | Some (Store.Ns _) -> false
        | _ -> true
      in
      let at = "diff:" ^ Translate.change_path c in
      (* a term change is one block: removed tokens struck, added ones marked *)
      let body =
        match c with
        | Changed (_, x, y) when is_term x && is_term y ->
          [ Vdom.Node.span
              ~attrs:[ cls "dval" ]
              [ Xref.view
                  ~inject
                  m
                  ~style:Xref.Summary
                  ~label_node:(Tdiff.render ~max_lines:12 (Tdiff.ops_between x y))
                  ~at
                  y
              ]
          ]
        | Added (_, h) when is_term h ->
          [ Vdom.Node.span
              ~attrs:[ cls "dval" ]
              [ Xref.view ~inject m ~style:Xref.Summary ~label_node:(Tdiff.whole Tdiff.Add h) ~at h ]
          ]
        | Removed (_, h) when is_term h ->
          [ Vdom.Node.span
              ~attrs:[ cls "dval" ]
              [ Xref.view ~inject m ~style:Xref.Summary ~label_node:(Tdiff.whole Tdiff.Del h) ~at h ]
          ]
        | _ -> List.intersperse (List.map hs ~f:side) ~sep:(span "darrow" " → ")
      in
      Vdom.Node.div
        ~attrs:[ cls ("drow " ^ k ^ if Model.focused m (path_of c) then " focused" else "") ]
        ([ span "dsym" sym
         ; Vdom.Node.span
             ~attrs:
               [ cls "dpath"; Vdom.Attr.on_click (fun _ -> focus_name ~inject (path_of c)) ]
             [ text (Translate.change_path c) ]
         ]
         @ body
         @
         match c with
         | History_only _ -> [ span "dim" "  history moved; namespace unchanged" ]
         | _ -> [])
    in
    div
      "diffpanel"
      ([ div
           "dtitle"
           [ text "changes in "
           ; span "dmsg" this
           ; text "  compared with "
           ; against_picker
           ; (match m.against with
              | Some _ ->
                Vdom.Node.span
                  ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.Against None)) ]
                  [ text " reset" ]
              | None -> text "")
           ; text "  at "
           ; span (Model.level_cls m.level) lname
           ; Vdom.Node.span
               ~attrs:[ cls "x"; Vdom.Attr.on_click (fun _ -> inject (Model.Show_diff false)) ]
               [ text " hide" ]
           ]
       ]
       @ List.map renames ~f:(fun (a, b, h) ->
         div
           "drow mv"
           [ span "dsym" "↦"
           ; span "dpath" (a ^ " → " ^ b)
           ; Xref.view ~inject m ~at:("diff:mv:" ^ a) h
           ; span "dim" "  renamed: same object, new name; callers still say the old one"
           ])
       @
       if List.is_empty changes && List.is_empty renames
       then [ div "dim" [ text ("no changes at " ^ lname) ] ]
       else List.map changes ~f:row))
;;
