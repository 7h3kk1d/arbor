(* The commit cursor, shared by every view: a scrubber (newest on the left,
   like the timeline) and the diff of the commit it points at. *)
open! Core
open! Bonsai_web
open P26_substrate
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
  match Store.get_causal Model.store root with
  | Some _ -> Translate.commit_diff Model.store level root
  | None ->
    (* plain: the working tree against the head, or the head against nothing *)
    let at h = Translate.at Model.store level h in
    if String.equal root w.head
    then Translate.diff Model.store None (Some (at w.head)) ()
    else Translate.diff Model.store (Some (at w.head)) (Some (at root)) ()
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
  let pill ~on ~label ~title ~changes act =
    Vdom.Node.span
      ~attrs:
        [ cls ("pill" ^ if on then " on" else "")
        ; Vdom.Attr.title title
        ; Vdom.Attr.on_click (fun _ -> act)
        ]
      (text label :: (if List.is_empty changes then [] else [ span "psum" " " ] @ summary changes))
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
           ~on:(at_cursor id)
           ~label:(sprintf "%d %s" (i + 1) (truncate 16 msg))
           ~title:(msg ^ "\n#" ^ id)
           ~changes:(changes_of m level id)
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
    let changes = changes_of m level root in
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
    let title =
      if Model.cursor_is_working m
      then "working vs head"
      else (
        match Store.get_causal Model.store root with
        | Some (Causal.Commit { msg; _ }) -> sprintf "%S vs its parent" msg
        | _ -> "snapshot")
    in
    let path_of c = String.split (String.chop_suffix_if_exists (Translate.change_path c) ~suffix:"/") ~on:'/' in
    let row (c : Translate.change) =
      let sym, k, hs =
        match c with
        | Added (_, h) -> "+", "add", [ h ]
        | Removed (_, h) -> "−", "rem", [ h ]
        | Changed (_, x, y) -> "~", "chg", [ x; y ]
        | History_only (_, x, y) -> "⟲", "hist", [ x; y ]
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
      Vdom.Node.div
        ~attrs:[ cls ("drow " ^ k ^ if Model.focused m (path_of c) then " focused" else "") ]
        ([ span "dsym" sym
         ; Vdom.Node.span
             ~attrs:
               [ cls "dpath"; Vdom.Attr.on_click (fun _ -> focus_name ~inject (path_of c)) ]
             [ text (Translate.change_path c) ]
         ]
         @ List.intersperse (List.map hs ~f:side) ~sep:(span "darrow" " → ")
         @
         match c with
         | History_only _ -> [ span "dim" "  history moved; namespace unchanged" ]
         | _ -> [])
    in
    div
      "diffpanel"
      ([ div
           "dtitle"
           [ text ("changes · " ^ title ^ " · at ")
           ; span ("l" ^ Int.to_string m.level) lname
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
