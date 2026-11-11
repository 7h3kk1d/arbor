(* The sharing ladder: one row per level, one column per cell.

   Cells holding one object at a level are joined by a bar; an unshared cell
   is a dim dot, so the picture is mostly empty and the bars are the content.
   Columns are ordered by `Ladder.order` to keep bars unbroken; a class that
   still is not contiguous is joined by arcs under its row.

   Where sharing changes between a level and the one it is computed from, a
   mark explains it, on hover:
     ⋈  a merge: the bar joins cells the level above kept apart
     ✂  a split: cells the level above shared fall apart (only at linked)

   Hovering a bar or a column lights up the matching cards in the bands;
   clicking a bar shows the class in the inspector, clicking a column header
   selects the cell. *)
open! Core
open! Bonsai_web
open P25_substrate
open Ui

let svg tag attrs kids = Vdom.Node.create_svg tag ~attrs kids
let a k v = Vdom.Attr.create k v
let ff = Figure.ff
let tooltip s = svg "title" [] [ Vdom.Node.text s ]
let label_w = 112.
let cw = 54.
let header_h = 74.
let rh = 26.

let level_cls l =
  "lv-"
  ^ String.map (Ladder.name l) ~f:(fun c -> if Char.equal c ' ' then '-' else c)
;;

let row_label l =
  match l with
  | Ladder.Structure -> "├ structure"
  | Varmap -> "└ varmap"
  | l -> Ladder.name l
;;

let view ~inject (m : Model.t) =
  let cols = m.ladder.columns in
  let rows = m.ladder_rows in
  let n = List.length cols in
  let x i = label_w +. (Float.of_int i *. cw) +. (cw /. 2.) in
  let y r = header_h +. (Float.of_int r *. rh) +. (rh /. 2.) in
  let index = Hashtbl.Poly.create () in
  List.iteri cols ~f:(fun i ch -> Hashtbl.set index ~key:(Ladder.key_of ch) ~data:i);
  let col_of k = Hashtbl.find_exn index k in
  let title_of (c, k) = Workspace.cell_title m.ws c k in
  let width = label_w +. (Float.of_int n *. cw) +. 24. in
  let height = header_h +. (Float.of_int (List.length rows) *. rh) +. 14. in
  let lit_cols =
    List.filter_mapi cols ~f:(fun i ch -> if Model.lit m (Ladder.key_of ch) then Some i else None)
  in
  let highlights =
    List.map lit_cols ~f:(fun i ->
      svg
        "rect"
        [ a "x" (ff (x i -. (cw /. 2.) +. 3.))
        ; a "y" (ff (header_h -. 4.))
        ; a "width" (ff (cw -. 6.))
        ; a "height" (ff (Float.of_int (List.length rows) *. rh +. 8.))
        ; a "rx" "4"
        ; a "class" "colhl"
        ]
        [])
  in
  let headers =
    List.mapi cols ~f:(fun i ch ->
      let key = Ladder.key_of ch in
      let selected = Option.equal Model.key_equal m.selected (Some key) in
      svg
        "text"
        [ a "x" (ff (x i))
        ; a "y" (ff (header_h -. 8.))
        ; a "transform" (Printf.sprintf "rotate(-38 %s %s)" (ff (x i)) (ff (header_h -. 8.)))
        ; a "class" ("colhead" ^ if selected then " selected" else "")
        ; Vdom.Attr.on_mouseenter (fun _ -> inject (Model.Hover_cell (fst key, snd key)))
        ; Vdom.Attr.on_mouseleave (fun _ -> inject Model.Unhover)
        ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (fst key, snd key)))
        ]
        [ Vdom.Node.text (title_of key) ])
  in
  let row r l =
    let yy = y r in
    let li = Model.level_index l in
    let classes = Ladder.classes Model.store cols l in
    let shared = Ladder.shared classes in
    let in_shared = Hashtbl.Poly.create () in
    List.iter shared ~f:(fun c -> List.iter c.members ~f:(fun k -> Hashtbl.set in_shared ~key:k ~data:()));
    let label =
      svg
        "text"
        [ a "x" "6"; a "y" (ff yy); a "class" ("rowlabel " ^ level_cls l); a "dominant-baseline" "central" ]
        [ Vdom.Node.text (row_label l) ]
    in
    let bars =
      List.map shared ~f:(fun (c : Ladder.klass) ->
        let is = List.sort (List.map c.members ~f:col_of) ~compare:Int.compare in
        (* contiguous runs *)
        let runs =
          List.fold is ~init:[] ~f:(fun acc i ->
            match acc with
            | (s, e) :: rest when i = e + 1 -> (s, i) :: rest
            | _ -> (i, i) :: acc)
          |> List.rev
        in
        let run_lines =
          List.filter_map runs ~f:(fun (s, e) ->
            if s = e
            then None
            else
              Some
                (svg
                   "line"
                   [ a "x1" (ff (x s)); a "x2" (ff (x e)); a "y1" (ff yy); a "y2" (ff yy); a "class" ("bar " ^ level_cls l) ]
                   []))
        in
        let arcs =
          List.zip_exn (List.drop_last_exn runs) (List.tl_exn runs)
          |> List.map ~f:(fun ((_, e), (s, _)) ->
            let x1 = x e
            and x2 = x s in
            svg
              "path"
              [ a "d" (Printf.sprintf "M %s %s Q %s %s %s %s" (ff x1) (ff (yy +. 3.)) (ff ((x1 +. x2) /. 2.)) (ff (yy +. 14.)) (ff x2) (ff (yy +. 3.)))
              ; a "class" ("arc " ^ level_cls l)
              ]
              [])
        in
        let dots =
          List.map is ~f:(fun i -> svg "circle" [ a "cx" (ff (x i)); a "cy" (ff yy); a "r" "4.5"; a "class" ("dot " ^ level_cls l) ] [])
        in
        svg
          "g"
          [ a "class" "klass"
          ; Vdom.Attr.on_mouseenter (fun _ -> inject (Model.Hover_class (li, c.hash)))
          ; Vdom.Attr.on_mouseleave (fun _ -> inject Model.Unhover)
          ; Vdom.Attr.on_click (fun _ -> inject (Model.Pick_class (li, c.hash)))
          ]
          (tooltip
             (Printf.sprintf
                "%s #%s shared by %d cells: %s"
                (Ladder.name l)
                (short c.hash)
                (List.length c.members)
                (String.concat ~sep:", " (List.map c.members ~f:title_of)))
           :: (run_lines @ arcs @ dots)))
    in
    let solos =
      List.filter_mapi cols ~f:(fun i ch ->
        let k = Ladder.key_of ch in
        if Hashtbl.mem in_shared k
        then None
        else (
          match Ladder.get Model.store ch l with
          | Some h when Ladder.trivial Model.store h ->
            Some
              (svg
                 "g"
                 [ a "class" "closed" ]
                 [ tooltip (title_of k ^ ": closed, no free names"); Figure.text_at ~cls:"closedglyph" (x i) yy "∅" ])
          | Some _ -> Some (svg "circle" [ a "cx" (ff (x i)); a "cy" (ff yy); a "r" "2.5"; a "class" "solo" ] [])
          | None ->
            Some
              (svg
                 "circle"
                 [ a "cx" (ff (x i)); a "cy" (ff yy); a "r" "2.5"; a "class" "absent" ]
                 [ tooltip (title_of k ^ ": nothing at " ^ Ladder.name l ^ " (failed or not reached)") ])))
    in
    let marks =
      List.filter m.ladder.marks ~f:(fun mk -> Poly.equal mk.level l)
      |> List.map ~f:(fun (mk : Ladder.mark) ->
        let why =
          (match mk.kind with
           | Merge -> "⋈ merge at " ^ Ladder.name l ^ " of what " ^ Ladder.name mk.from ^ " kept apart"
           | Split -> "✂ split at " ^ Ladder.name l ^ " of what " ^ Ladder.name mk.from ^ " shared")
          ^ "\n"
          ^ String.concat
              ~sep:"\n"
              (List.map mk.why ~f:(fun w -> "• " ^ w))
          ^ "\n\ngroups: "
          ^ String.concat
              ~sep:" | "
              (List.map mk.groups ~f:(fun g -> String.concat ~sep:", " (List.map g ~f:title_of)))
        in
        let pick_level = match mk.kind with Merge -> l | Split -> mk.from in
        let attrs =
          [ Vdom.Attr.on_click (fun _ -> inject (Model.Pick_class (Model.level_index pick_level, mk.hash)))
          ; Vdom.Attr.on_mouseenter (fun _ ->
              inject (Model.Hover_class (Model.level_index pick_level, mk.hash)))
          ; Vdom.Attr.on_mouseleave (fun _ -> inject Model.Unhover)
          ]
        in
        match mk.kind with
        | Merge ->
          let last =
            List.fold (List.concat mk.groups) ~init:0 ~f:(fun acc k -> Int.max acc (col_of k))
          in
          svg
            "g"
            (a "class" "mark merge" :: attrs)
            [ tooltip why; Figure.text_at ~cls:"markglyph" (x last +. 15.) yy "⋈" ]
        | Split ->
          let reps = List.map mk.groups ~f:(fun g -> col_of (List.hd_exn g)) in
          let lo = List.fold reps ~init:Int.max_value ~f:Int.min in
          let hi = List.fold reps ~init:0 ~f:Int.max in
          let mid = (x lo +. x hi) /. 2. in
          svg
            "g"
            (a "class" "mark split" :: attrs)
            [ tooltip why
            ; svg "line" [ a "x1" (ff (x lo)); a "x2" (ff (x hi)); a "y1" (ff yy); a "y2" (ff yy); a "class" "splitline" ] []
            ; svg "rect" [ a "x" (ff (mid -. 8.)); a "y" (ff (yy -. 8.)); a "width" "16"; a "height" "16"; a "rx" "3"; a "class" "markbg" ] []
            ; Figure.text_at ~cls:"markglyph" mid yy "✂"
            ])
    in
    svg
      "g"
      [ a "class" "row" ]
      ((if r % 2 = 0
        then [ svg "rect" [ a "x" "0"; a "y" (ff (yy -. (rh /. 2.))); a "width" (ff width); a "height" (ff rh); a "class" "rowbg" ] [] ]
        else [])
       @ [ label ]
       @ solos
       @ bars
       @ marks)
  in
  let controls =
    div
      "lctrl"
      [ Vdom.Node.button
          ~attrs:[ cls "mini"; Vdom.Attr.on_click (fun _ -> inject (Model.Ladder_open (not m.ladder_open))) ]
          [ text (if m.ladder_open then "▾" else "▸") ]
      ; span "h" "sharing"
      ; Vdom.Node.select
          ~attrs:
            [ cls "scope"
            ; Vdom.Attr.on_change (fun _ v ->
                inject (Model.Ladder_scope (if String.is_empty v then None else Some v)))
            ]
          (Vdom.Node.option
             ~attrs:[ Vdom.Attr.value ""; Vdom.Attr.bool_property "selected" (Option.is_none m.ladder_scope) ]
             [ text "whole workspace" ]
           :: List.map m.ws ~f:(fun (cv : Workspace.canvas) ->
             Vdom.Node.option
               ~attrs:
                 [ Vdom.Attr.value cv.id
                 ; Vdom.Attr.bool_property "selected" (Option.equal String.equal m.ladder_scope (Some cv.id))
                 ]
               [ text cv.name ]))
      ; div
          "rowtoggles"
          (List.mapi Ladder.all ~f:(fun i l ->
             let on = List.mem rows l ~equal:Poly.equal in
             Vdom.Node.button
               ~attrs:
                 [ cls ("rowtog " ^ level_cls l ^ if on then " on" else "")
                 ; Vdom.Attr.on_click (fun _ -> inject (Model.Ladder_row i))
                 ]
               [ text (Ladder.name l) ]))
      ; span "legend" "bar: cells sharing one object · ⋈ merge · ✂ split — hover a mark for why"
      ]
  in
  Vdom.Node.div
    ~key:"ladder"
    ~attrs:[ cls "ladder" ]
    [ controls
    ; (if m.ladder_open
       then
         div
           "lscroll"
           [ svg
               "svg"
               [ a "class" "laddersvg"; a "width" (ff width); a "height" (ff height) ]
               (highlights @ headers @ List.mapi rows ~f:row)
           ]
       else Vdom.Node.none)
    ]
;;
