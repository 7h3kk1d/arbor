(* Centre pane: the store as a 2-D graph, one column per level.

   A node is placed the first time it appears and never moves (Model.place).
   Edges are the store's recorded translations between nodes on screen, plus
   dashed ref edges from a linked term to the linked terms it refers to.

   Layers can be switched off. A hidden layer's nodes are not drawn and its
   column closes up; derivations that passed through it are drawn as one
   dotted edge from the nearest shown node before it to each shown node after
   it ("via strip, desugar" in its tooltip), so the chain still reads.

   Bindings are nodes too, in their own column just before linked. A binding
   has an edge in from the term it resolves to (a live cell's current linked
   term, or a pinned hash) and an edge out to every link that used it: solid
   when the cell's own text names it, dashed when only a dependency does, red
   when the cell needed it and it did not resolve.

   A node no current chain touches is "stale": drawn dashed at once, and faded
   by CSS after the configured delay. Fading is a CSS transition on a keyed
   element, so it needs no timer here. *)
open! Core
open! Bonsai_web
open P23_substrate
open Ui

(* Geometry is computed per render from the window width (see [fit]): the
   editor column takes what is left once every level column has its minimum,
   up to 560px, and anything beyond that widens the level columns. Kept in a
   ref set at the top of [view], so the helpers below read the current one. *)
type geometry =
  { col_w : int
  ; node_w : int
  ; editor_w : int
  ; node_h : int
  ; row_h : int
  }

let g = ref { col_w = 122; node_w = 100; editor_w = 214; node_h = 46; row_h = Model.row_h }
let pad_x = 14
let pad_y = 34

let fit ~viewport ~ncols =
  let avail = viewport - 360 - 40 in
  let fixed = pad_x + 22 + 40 in
  let min_col = 122 in
  let editor_w = Int.clamp_exn (avail - fixed - (ncols * min_col)) ~min:214 ~max:560 in
  let spare = Int.max 0 (avail - fixed - editor_w - (ncols * min_col)) in
  let node_w = Int.min 300 (100 + (spare / Int.max 1 ncols)) in
  { col_w = node_w + 22; node_w; editor_w; node_h = 46; row_h = Model.row_h }
;;

(* how many characters of a summary fit on a card *)
let card_chars () = Int.max 10 (((!g).node_w - 14) / 7)

let y_of row = pad_y + (row * (!g).row_h)

let svg tag attrs kids = Vdom.Node.create_svg tag ~attrs kids
let a k v = Vdom.Attr.create k v
let fi = Int.to_string

type edge_kind =
  | Derivation of Store.edge
  | Via of string list (* procs along a path through hidden layers *)
  | Ref
  | Bind_target of Model.binding (* resolved term (or followed text) -> binding *)
  | Occupant (* editor -> the text object currently in the cell *)
  | Bind_use of Model.binding * Model.use (* binding -> a link that used it *)

let width_of col = if col = Model.canvas_col then (!g).editor_w else (!g).node_w

let path_between ~x_of (p1 : Model.placed) (p2 : Model.placed) =
  let node_w1 = width_of p1.col in
  let node_w2 = width_of p2.col in
  let y1 = y_of p1.row + ((!g).node_h / 2) in
  let y2 = y_of p2.row + ((!g).node_h / 2) in
  if x_of p1.col > x_of p2.col
  then (
    (* leftwards (a resolved term into its binding): left side to right side *)
    let x1 = x_of p1.col in
    let x2 = x_of p2.col + node_w2 in
    let dx = (x1 - x2) / 2 in
    sprintf "M %d %d C %d %d, %d %d, %d %d" x1 y1 (x1 - dx) y1 (x2 + dx) y2 x2 y2)
  else if p1.col = p2.col
  then (
    (* same column: an arc out to the right *)
    let x = x_of p1.col + node_w1 in
    (* kept inside the gutter, so arcs never cross into the next column *)
    let bulge = Int.min ((!g).col_w - (!g).node_w - 4) (10 + (Int.abs (p2.row - p1.row) * 3)) in
    sprintf "M %d %d C %d %d, %d %d, %d %d" x y1 (x + bulge) y1 (x + bulge) y2 x y2)
  else (
    let x1 = x_of p1.col + node_w1 in
    let x2 = x_of p2.col in
    ignore node_w2;
    let dx = (x2 - x1) / 2 in
    sprintf "M %d %d C %d %d, %d %d, %d %d" x1 y1 (x1 + dx) y1 (x2 - dx) y2 x2 y2)
;;

(* The configurable fade delay goes straight onto each stale element as a
   transition-delay. (A CSS custom property set from here does not take: vdom
   assigns style fields by name, and custom properties need setProperty.)
   Only stale elements carry it, so a node that becomes live again brightens
   at once. *)
let fade_delay (m : Model.t) = Int.to_string m.fade ^ "s"

let view ~inject (m : Model.t) =
  let live =
    List.fold m.chains ~init:(Model.live_set m) ~f:(fun acc (ch : Workspace.chain) ->
      Set.add acc (Model.cell_key (ch.canvas_id, ch.cell_id)))
  in
  (* highlighted: the focused cell's chain and the bindings it used; and a
     selected binding with its target and the links that used it *)
  let focus_set =
    let chain_part =
      match Option.bind m.focus ~f:(Model.chain_of m) with
      | Some ch ->
        let used =
          List.filter_map m.bindings ~f:(fun b ->
            if String.equal b.canvas ch.canvas_id
               && List.exists b.uses ~f:(fun (k, _, _) -> String.equal k ch.cell_id)
            then Some b.key
            else None)
        in
        (Model.cell_key (ch.canvas_id, ch.cell_id) :: Model.chain_nodes ch) @ used
      | None -> []
    in
    let selected_part =
      match Option.bind m.selected ~f:(Model.binding_of m) with
      | Some b ->
        (b.key :: Option.to_list b.target) @ List.map b.uses ~f:(fun (_, h, _) -> h)
      | None -> []
    in
    String.Set.of_list (chain_part @ selected_part)
  in
  let visible h =
    match m.scope with
    | Model.Session -> Map.mem m.seen h
    | Live -> Map.mem m.seen h && Set.mem live h
  in
  (* in scope, whether or not their layer is shown *)
  let in_scope = Map.filter_keys m.seen ~f:visible in
  let nodes = Map.filter_keys in_scope ~f:(Model.hash_shown m) in
  (* Earlier versions: at most three are shown per slot. Stacked, they are
     cards behind the current one. As rows, each slot's versions get rows of
     their own below it, inserted across every column -- editors, headers and
     other chains shift down with them -- so lanes stay aligned. This is
     display only: layout still places one slot per stack, so switching back
     restores the stacks. *)
  let rows_mode = Model.equal_versions m.versions As_rows in
  let nodes = Map.filter nodes ~f:(fun p -> p.behind <= 3) in
  let extra =
    if not rows_mode
    then []
    else
      Map.fold nodes ~init:Int.Map.empty ~f:(fun ~key:_ ~data:p acc ->
        if p.behind > 0
        then Map.update acc p.row ~f:(fun o -> Int.max p.behind (Option.value o ~default:0))
        else acc)
      |> Map.to_alist
  in
  let drow r = r + List.sum (module Int) extra ~f:(fun (r', e) -> if r' < r then e else 0) in
  let nodes =
    if rows_mode
    then Map.map nodes ~f:(fun p -> { p with row = drow p.row + p.behind })
    else nodes
  in
  (* shown columns close up: a column's x is its rank among the shown ones *)
  let shown_cols = List.filter Model.display_order ~f:(Model.layer_shown m) in
  g := fit ~viewport:m.viewport ~ncols:(List.length shown_cols - 1);
  let x_of col =
    let rank =
      Option.value
        (List.findi shown_cols ~f:(fun _ c -> c = col) |> Option.map ~f:fst)
        ~default:0
    in
    if rank = 0 then pad_x else pad_x + (!g).editor_w + 22 + ((rank - 1) * (!g).col_w)
  in
  let lanes = Model.lanes m.ws in
  (* each editor stands in for its cell's current text object *)
  let editors =
    List.filter_map m.chains ~f:(fun (ch : Workspace.chain) ->
      let k = ch.canvas_id, ch.cell_id in
      Some
        ( Model.cell_key k
        , k
        , ch.text
        , ({ col = Model.canvas_col; row = drow (Model.lane_row lanes k); born = 0; behind = 0 }
           : Model.placed) ))
  in
  let current_texts = List.map editors ~f:(fun (_, _, t, _) -> t) in
  (* derivations among in-scope nodes; parallel ones collapse to one *)
  let all_deriv =
    List.fold Model.store.edges ~init:[] ~f:(fun acc (e : Store.edge) ->
      if (Map.mem in_scope e.input || List.mem current_texts e.input ~equal:String.equal)
         && Map.mem in_scope e.output
         && not
              (List.exists acc ~f:(fun ((e' : Store.edge)) ->
                 String.equal e'.input e.input && String.equal e'.output e.output))
      then e :: acc
      else acc)
  in
  let out_of h = List.filter all_deriv ~f:(fun e -> String.equal e.input h) in
  (* from each shown node, follow edges through hidden nodes to shown ones *)
  (* an editor points at its text node when that is shown; otherwise it
     stands in for it as the source of derivations *)
  let text_shown t = Map.mem nodes t in
  let sources =
    Map.fold nodes ~init:[] ~f:(fun ~key ~data:_ acc -> (key, key) :: acc)
    @ List.filter_map editors ~f:(fun (ek, _, t, _) ->
      if text_shown t then None else Some (ek, t))
  in
  let occupant_edges =
    List.filter_map editors ~f:(fun (ek, _, t, _) ->
      if text_shown t then Some (ek, t, Occupant) else None)
  in
  let deriv =
    List.fold sources ~init:[] ~f:(fun acc (src, start) ->
      let rec walk acc procs visited h =
        List.fold (out_of h) ~init:acc ~f:(fun acc (e : Store.edge) ->
          if Set.mem visited e.output
          then acc
          else if Map.mem nodes e.output
          then (
            let kind =
              match procs with
              | [] -> Derivation e
              | _ -> Via (List.rev (e.proc :: procs))
            in
            if List.exists acc ~f:(fun (i, o, _) ->
                 String.equal i src && String.equal o e.output)
            then acc
            else (src, e.output, kind) :: acc)
          else walk acc (e.proc :: procs) (Set.add visited e.output) e.output)
      in
      walk acc [] (String.Set.singleton start) start)
  in
  (* editors are drawn by edges like nodes, so give them positions *)
  let nodes =
    List.fold editors ~init:nodes ~f:(fun acc (ek, _, _, p) -> Map.set acc ~key:ek ~data:p)
  in
  let refs =
    Map.fold nodes ~init:[] ~f:(fun ~key:h ~data:_ acc ->
      match Store.get Model.store h with
      | Some (Store.Linked l) ->
        List.fold (Linked.refs l) ~init:acc ~f:(fun acc r ->
          if Map.mem nodes r then (r, h, Ref) :: acc else acc)
      | _ -> acc)
  in
  let binding_edges =
    List.concat_map m.bindings ~f:(fun b ->
      if not (Map.mem nodes b.key)
      then []
      else (
        (* live: drawn from the text it follows, so bindings to one cell
           visibly meet at its text; pinned: from the exact linked term *)
        let source =
          match b.entry, b.follows, b.target with
          | Workspace.Cell _, Some t, _ when Map.mem nodes t -> Some t
          | _, _, Some h when Map.mem nodes h -> Some h
          | _ -> None
        in
        let target =
          match source with
          | Some h -> [ h, b.key, Bind_target b ]
          | None -> []
        in
        let uses =
          List.filter_map b.uses ~f:(fun (_, h, u) ->
            if Map.mem nodes h then Some (b.key, h, Bind_use (b, u)) else None)
          |> List.dedup_and_sort ~compare:(fun (_, h1, _) (_, h2, _) -> String.compare h1 h2)
        in
        target @ uses))
  in
  (* shunted nodes are drawn without edges: they sit behind the node that
     replaced them, and their provenance is in the inspector *)
  let in_front k =
    rows_mode || Option.value_map (Map.find nodes k) ~default:true ~f:(fun p -> p.behind = 0)
  in
  let edges =
    List.filter
      (deriv @ refs @ binding_edges)
      ~f:(fun (i, o, _) -> in_front i && in_front o)
    @ occupant_edges
  in
  let max_row =
    Map.fold nodes ~init:(drow lanes.last_row) ~f:(fun ~key:_ ~data acc -> Int.max acc data.row)
  in
  let width = pad_x + (!g).editor_w + 22 + ((List.length shown_cols - 1) * (!g).col_w) + 40 in
  let height = y_of (max_row + 1) + 40 in
  let edge_view (i, o, kind) =
    let p1 = Map.find_exn nodes i in
    let p2 = Map.find_exn nodes o in
    let is_live = Set.mem live i && Set.mem live o in
    let is_focus = Set.mem focus_set i && Set.mem focus_set o in
    let label, kcls =
      match kind with
      | Derivation e ->
        let ctx =
          match e.ctx with
          | Some c -> " under #" ^ short c.reduced
          | None -> ""
        in
        e.proc ^ ctx, "edge " ^ e.proc
      | Via procs -> "via " ^ String.concat ~sep:", " procs, "edge via"
      | Ref -> "ref", "edge ref"
      | Occupant -> "this cell's current text", "edge occupant"
      | Bind_target b ->
        ( (match b.entry with
           | Workspace.Pinned _ -> b.name ^ " is pinned to this term"
           | Workspace.Cell _ -> b.name ^ " follows this cell's text"
           | Workspace.Rename _ -> b.name ^ " is renamed")
        , "edge bind "
          ^
          match b.entry with
          | Workspace.Pinned _ -> "pinned"
          | _ -> "livebind" )
      | Bind_use (b, Direct) -> b.name ^ ": used by this link", "edge binduse"
      | Bind_use (b, Transitive) ->
        b.name ^ ": used by this link through an open dependency", "edge binduse trans"
      | Bind_use (b, Unresolved why) -> b.name ^ ": needed here, unresolved: " ^ why, "edge binduse bad"
    in
    let c =
      kcls
      ^ (if is_live then " live" else " stale")
      ^ if is_focus then " focus" else ""
    in
    let arrow =
      match kind with
      | Bind_target _ | Bind_use _ -> [ a "marker-end" "url(#bindarrow)" ]
      | _ -> []
    in
    (* The path is given as the CSS [d] property too, so that when a node
       glides to a new row its edges morph with it. Keyed, so an edge's
       element follows the edge rather than its index in the list. The fade
       delay applies to stroke-opacity only, not to the morph. *)
    let d = path_between ~x_of p1 p2 in
    let delay = if is_live || m.fade = 0 then "0s" else fade_delay m in
    Vdom.Node.create_svg
      "path"
      ~key:(i ^ ">" ^ o)
      ~attrs:
        ([ a "d" d
         ; a "class" c
         ; a "style" (sprintf "d: path(\"%s\"); transition-delay: %s, 0s" d delay)
         ]
         @ arrow)
      [ svg "title" [] [ text label ] ]
  in
  (* oldest edges first, so new ones are appended (see the note on nodes) *)
  let born k = Option.value_map (Map.find nodes k) ~default:0 ~f:(fun p -> p.born) in
  let edges =
    List.stable_sort edges ~compare:(fun (i1, o1, _) (i2, o2, _) ->
      Int.compare (Int.max (born i1) (born o1)) (Int.max (born i2) (born o2)))
  in
  (* On the focused chain only, label link/instantiate edges with the reduced
     context they ran under, just left of the node they produced. *)
  let edge_label (i, o, kind) =
    match kind with
    | Derivation ({ proc = "link" | "instantiate"; ctx = Some c; _ } : Store.edge)
      when Set.mem focus_set i && Set.mem focus_set o ->
      let p2 = Map.find_exn nodes o in
      svg
        "text"
        [ a "x" (fi (x_of p2.col - 3))
        ; a "y" (fi (y_of p2.row + (!g).node_h - 4))
        ; a "class" "elabel"
        ; a "text-anchor" "end"
        ]
        [ text ("#" ^ String.prefix c.reduced 4) ]
    | _ -> Vdom.Node.none
  in
  (* convergence counts real edges, whether or not the inputs are shown *)
  let in_degree h =
    List.filter_map Model.store.edges ~f:(fun (e : Store.edge) ->
      if String.equal e.output h then Some e.input else None)
    |> List.dedup_and_sort ~compare:String.compare
    |> List.length
  in
  (* a shunted node peeks out from behind the one that replaced it *)
  let place_style h (p : Model.placed) =
    Vdom.Attr.style
      (Css_gen.concat
         ([ Css_gen.left (`Px (x_of p.col + if rows_mode then 0 else 5 * p.behind))
          ; Css_gen.top (`Px (y_of p.row - if rows_mode then 0 else 4 * p.behind))
          ; Css_gen.create
              ~field:"z-index"
              ~value:(Int.to_string (if rows_mode then 2 else 2 - Int.min p.behind 2))
          ; Css_gen.width (`Px (!g).node_w)
          ]
          @
          if Set.mem live h || m.fade = 0
          then []
          else
            (* opacity waits for the fade; box-shadow, left and top do not *)
            [ Css_gen.create
                ~field:"transition-delay"
                ~value:(fade_delay m ^ ", 0s, 0s, 0s")
            ]))
  in
  (* a binding node: the canvas and name, and what it is bound to *)
  let binding_view (h, (p : Model.placed)) =
    let b = Model.binding_of m h in
    let canvas, name =
      match b with
      | Some b -> b.canvas, b.name
      | None ->
        (match String.split h ~on:':' with
         | [ _; c; n ] -> c, n
         | _ -> "?", h)
    in
    let desc, kind =
      match b with
      | None -> "removed", "removed"
      | Some b ->
        (match b.entry with
         | Workspace.Cell (c, k) -> "live " ^ Workspace.cell_title m.ws c k, "livebind"
         | Pinned t -> "pinned #" ^ short t, "pinned"
         | Rename y -> "rename ?" ^ y, "rename")
    in
    let bad =
      match b with
      | Some b -> List.exists b.uses ~f:(fun (_, _, u) -> match u with Unresolved _ -> true | _ -> false)
      | None -> false
    in
    let c =
      String.concat
        ~sep:" "
        ([ "node"; "lvl7"; "binding"; kind ]
         @ (if Set.mem live h then [ "live" ] else [ "stale" ])
         @ (if Set.mem focus_set h then [ "focus" ] else [])
         @ (if p.born = m.gen then [ "fresh" ] else [])
         @ (if bad then [ "failed" ] else [])
         @
         match m.selected with
         | Some s when String.equal s h -> [ "selected" ]
         | _ -> [])
    in
    Vdom.Node.div
      ~key:h
      ~attrs:
        [ cls c
        ; place_style h p
        ; Vdom.Attr.title (canvas ^ " binds " ^ name ^ " ↦ " ^ desc)
        ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some h)))
        ]
      [ div "nhead" [ span "nh" canvas ]
      ; div "nbody" [ text (truncate (card_chars ()) (name ^ " ↦ " ^ desc)) ]
      ]
  in
  let node_view (h, (p : Model.placed)) =
    if Model.is_binding_key h then binding_view (h, p) else
    let obj = Store.get Model.store h in
    let failed = Store.is_failure Model.store h in
    let summary =
      match obj with
      | Some o -> Store.show_obj o
      | None -> "?"
    in
    let c =
      String.concat
        ~sep:" "
        ([ "node"; level_class h ]
         @ (if p.behind > 0 then [ (if rows_mode then "oldver" else "behind") ] else [])
         @ (if Set.mem live h then [ "live" ] else [ "stale" ])
         @ (if Set.mem focus_set h then [ "focus" ] else [])
         @ (if p.born = m.gen then [ "fresh" ] else [])
         @ (if failed then [ "failed" ] else [])
         @
         match m.selected with
         | Some s when String.equal s h -> [ "selected" ]
         | _ -> [])
    in
    let deg = in_degree h in
    Vdom.Node.div
      ~key:h
      ~attrs:
        [ cls c
        ; place_style h p
        ; Vdom.Attr.title summary
        ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some h)))
        ]
      [ div
          "nhead"
          [ span "nh" ("#" ^ short h)
          ; (if deg > 1 then span "conv" (sprintf "⇉%d" deg) else Vdom.Node.none)
          ]
      ; div "nbody" [ text ((if failed then "⚠ " else "") ^ truncate (card_chars ()) summary) ]
      ]
  in
  let selected_is k =
    match m.selected with
    | Some s -> String.equal s k
    | None -> false
  in
  (* A cell, edited in place. Keyed by cell, never by text hash, so typing
     keeps focus and cursor. Fixed height in the lane; it grows over the lanes
     below while focused, without moving anything. *)
  let editor_view (ek, (cid, kid), th, (p : Model.placed)) =
    let cell = Workspace.find_cell m.ws cid kid in
    let src = Option.value_map cell ~default:"" ~f:(fun (k : Workspace.cell) -> k.text) in
    let label = Option.value_map cell ~default:"" ~f:(fun (k : Workspace.cell) -> k.label) in
    let ch = Model.chain_of m (cid, kid) in
    let trouble =
      match ch with
      | Some ch ->
        ch.cst.failed
        || (not (List.is_empty ch.open_names))
        || (not (List.is_empty ch.problems))
        || Option.value_map ch.value ~default:false ~f:(fun (s : Pipeline.step) -> s.failed)
      | None -> false
    in
    let trail = Model.trail_of m (cid, kid) in
    let focused =
      match m.focus with
      | Some k -> Model.key_equal k (cid, kid)
      | None -> false
    in
    let lines = Int.max 1 (List.length (String.split_lines src)) in
    let span = Model.lane_rows lanes (cid, kid) in
    Vdom.Node.div
      ~key:ek
      ~attrs:
        [ cls
            (String.concat
               ~sep:" "
               ([ "editor" ]
                @ (if focused then [ "focus" ] else [])
                @ (if selected_is ek then [ "selected" ] else [])
                @ if trouble then [ "trouble" ] else []))
        ; Vdom.Attr.style
            (Css_gen.concat
               [ Css_gen.left (`Px (x_of Model.canvas_col))
               ; Css_gen.top (`Px (y_of p.row))
               ; Css_gen.width (`Px (!g).editor_w)
               ; Css_gen.height (`Px ((span * (!g).row_h) - ((!g).row_h - (!g).node_h)))
               ])
        ]
      [ div
          "ehead"
          [ Vdom.Node.input
              ~attrs:
                [ cls "elabel-in"
                ; Vdom.Attr.placeholder kid
                ; Vdom.Attr.value_prop label
                ; Vdom.Attr.title "label: other canvases bind to this cell as canvas/label"
                ; Vdom.Attr.on_input (fun _ v -> inject (Model.Set_label (cid, kid, v)))
                ]
              ()
          ; Vdom.Node.span
              ~attrs:
                [ cls "ehash lvl0"
                ; Vdom.Attr.title "this cell's current text object; click for the cell"
                ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some ek)))
                ]
              [ text ("#" ^ short th) ]
          ; (if Model.reran m (cid, kid)
             then
               Vdom.Node.span
                 ~key:(Int.to_string m.gen)
                 ~attrs:[ cls "rdot ran"; Vdom.Attr.title "re-ran in the last update" ]
                 [ text "●" ]
             else
               Vdom.Node.span
                 ~attrs:[ cls "rdot"; Vdom.Attr.title "cached: inputs unchanged" ]
                 [ text "●" ])
          ; (if trouble
             then
               Vdom.Node.span
                 ~attrs:
                   [ cls "etrouble"
                   ; Vdom.Attr.title "fails, or is open, or has an unresolved binding: click for details"
                   ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some ek)))
                   ]
                 [ text "⚠" ]
             else Vdom.Node.none)
          ; (if List.is_empty trail
             then Vdom.Node.none
             else
               Vdom.Node.span
                 ~attrs:
                   [ cls "etrail"
                   ; Vdom.Attr.title "earlier versions of this cell: click to see and restore"
                   ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some ek)))
                   ]
                 [ text (sprintf "↶%d" (List.length trail)) ])
          ; Vdom.Node.button
              ~attrs:
                [ cls "mini ex"
                ; Vdom.Attr.title "remove this cell"
                ; Vdom.Attr.on_click (fun _ -> inject (Model.Remove_cell (cid, kid)))
                ]
              [ text "×" ]
          ]
      ; Vdom.Node.textarea
          ~attrs:
            [ cls "esrc"
            ; Vdom.Attr.create "rows" (Int.to_string lines)
            ; Vdom.Attr.create "spellcheck" "false"
            ; Vdom.Attr.value_prop src
            ; Vdom.Attr.on_input (fun _ v -> inject (Model.Set_text (cid, kid, v)))
            ; Vdom.Attr.on_focus (fun _ -> inject (Model.Focus (cid, kid)))
            ; Vdom.Attr.on_blur (fun _ -> inject (Model.Blur (cid, kid)))
            ]
          []
      ]
  in
  let canvas_views =
    List.concat_map m.ws ~f:(fun (cv : Workspace.canvas) ->
      let row =
        drow (Option.value (List.Assoc.find lanes.canvas_row cv.id ~equal:String.equal) ~default:0)
      in
      let ck = Model.canvas_key cv.id in
      let open_names = Workspace.open_names_of Model.engine cv in
      [ Vdom.Node.div
          ~key:("band:" ^ cv.id)
          ~attrs:
            [ cls "band"
            ; Vdom.Attr.style
                (Css_gen.concat [ Css_gen.top (`Px (y_of row + 2)); Css_gen.width (`Px width) ])
            ]
          []
      ; Vdom.Node.div
          ~key:ck
          ~attrs:
            [ cls (if selected_is ck then "canvashdr selected" else "canvashdr")
            ; Vdom.Attr.style
                (Css_gen.concat
                   [ Css_gen.left (`Px (x_of Model.canvas_col))
                   ; Css_gen.top (`Px (y_of row + 14))
                   ; Css_gen.width (`Px (!g).editor_w)
                   ])
            ]
          [ Vdom.Node.span
              ~attrs:
                [ cls "cname"
                ; Vdom.Attr.title "this canvas's bindings"
                ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some ck)))
                ]
              [ text cv.name ]
          ; (match open_names with
             | [] -> span "closed" "closed"
             | ns -> span "notclosed" ("open: " ^ String.concat ~sep:", " ns))
          ; Vdom.Node.button
              ~attrs:
                [ cls "mini"
                ; Vdom.Attr.title "this canvas's bindings"
                ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some ck)))
                ]
              [ text (sprintf "bindings (%d)" (List.length cv.context)) ]
          ; Vdom.Node.button
              ~attrs:
                [ cls "mini"; Vdom.Attr.on_click (fun _ -> inject (Model.Add_cell cv.id)) ]
              [ text "+ cell" ]
          ]
      ])
    @ [ Vdom.Node.button
          ~key:"addcanvas"
          ~attrs:
            [ cls "mini addcanvas"
            ; Vdom.Attr.style
                (Css_gen.concat
                   [ Css_gen.left (`Px (x_of Model.canvas_col)); Css_gen.top (`Px (y_of (drow lanes.last_row) + 10)) ])
            ; Vdom.Attr.on_click (fun _ -> inject Model.Add_canvas)
            ]
          [ text "+ canvas" ]
      ]
  in
  let headers =
    List.map shown_cols ~f:(fun i ->
      let name = Model.columns.(i) in
         Vdom.Node.div
           ~attrs:
             [ cls "colhead"
             ; Vdom.Attr.style
                 (Css_gen.concat [ Css_gen.left (`Px (x_of i)); Css_gen.width (`Px (width_of i)) ])
             ]
           [ text name ])
  in
  let layers =
    div
      "controls layers"
      ([ span "k" "layers" ]
       @ List.map (List.tl_exn Model.display_order) ~f:(fun i ->
              let name = Model.columns.(i) in
              Vdom.Node.button
                ~attrs:
                  [ cls
                      ("layer lvl"
                       ^ Int.to_string i
                       ^ if Model.layer_shown m i then " on" else " off")
                  ; Vdom.Attr.title
                      (if Model.layer_shown m i then "hide this level" else "show this level")
                  ; Vdom.Attr.on_click (fun _ -> inject (Model.Toggle_layer i))
                  ]
                [ text name ]))
  in
  let controls =
    div
      "controls"
      [ span "k" "layout"
      ; Vdom.Node.select
          ~attrs:
            [ Vdom.Attr.on_change (fun _ v ->
                inject
                  (Model.Set_layout
                     (match v with
                      | "packed" -> Packed
                      | "aligned" -> Aligned
                      | _ -> Layered)))
            ]
          [ Vdom.Node.option
              ~attrs:
                ([ a "value" "layered" ]
                 @ if Model.equal_layout m.layout Layered then [ Vdom.Attr.selected ] else [])
              [ text "layered: fewer crossings" ]
          ; Vdom.Node.option
              ~attrs:
                ([ a "value" "aligned" ]
                 @ if Model.equal_layout m.layout Aligned then [ Vdom.Attr.selected ] else [])
              [ text "aligned with upstream" ]
          ; Vdom.Node.option
              ~attrs:
                ([ a "value" "packed" ]
                 @ if Model.equal_layout m.layout Packed then [ Vdom.Attr.selected ] else [])
              [ text "packed" ]
          ]
      ; span "k" "earlier versions"
      ; Vdom.Node.select
          ~attrs:
            [ Vdom.Attr.on_change (fun _ v ->
                inject (Model.Set_versions (if String.equal v "rows" then As_rows else Stacked)))
            ]
          [ Vdom.Node.option
              ~attrs:
                ([ a "value" "stacked" ]
                 @ if Model.equal_versions m.versions Stacked then [ Vdom.Attr.selected ] else [])
              [ text "stacked behind" ]
          ; Vdom.Node.option
              ~attrs:
                ([ a "value" "rows" ]
                 @ if Model.equal_versions m.versions As_rows then [ Vdom.Attr.selected ] else [])
              [ text "as rows below" ]
          ]
      ; span "k" "show"
      ; Vdom.Node.select
          ~attrs:
            [ Vdom.Attr.on_change (fun _ v ->
                inject (Model.Set_scope (if String.equal v "live" then Live else Session)))
            ]
          [ Vdom.Node.option
              ~attrs:
                ([ a "value" "session" ]
                 @ if Model.equal_scope m.scope Session then [ Vdom.Attr.selected ] else [])
              [ text "everything seen this session" ]
          ; Vdom.Node.option
              ~attrs:
                ([ a "value" "live" ]
                 @ if Model.equal_scope m.scope Live then [ Vdom.Attr.selected ] else [])
              [ text "live chains only" ]
          ]
      ; span "k" "fade, then forget, after"
      ; Vdom.Node.input
          ~attrs:
            [ cls "num"
            ; Vdom.Attr.type_ "number"
            ; Vdom.Attr.min 0.
            ; Vdom.Attr.value_prop (Int.to_string m.fade)
            ; Vdom.Attr.on_change (fun _ v ->
                inject (Model.Set_fade (Option.value (Int.of_string_opt v) ~default:0)))
            ]
          ()
      ; span "k" "s (0 = keep)"
      ; Vdom.Node.button
          ~attrs:[ cls "mini"; Vdom.Attr.on_click (fun _ -> inject Model.Forget_stale) ]
          [ text "forget stale" ]
      ; span
          "stats"
          (sprintf
             "last update re-ran %d of %d cells%s · store: %d objects · %d edges · memo %d hit / %d ran"
             (List.length m.ran)
             (List.length m.chains)
             (if m.gave_up then " (hit the run cap: a cycle is oscillating)" else "")
             (Stdlib.Hashtbl.length Model.store.objects)
             (List.length Model.store.edges)
             Model.store.hits
             Model.store.misses)
      ]
  in
  let fade_style =
    if m.fade = 0
    then "nofade"
    else "fading"
  in
  Vdom.Node.div
    ~attrs:[ cls "pane graphpane" ]
    [ Vdom.Node.h2 [ text "canvas and store, by level" ]
    ; controls
    ; layers
    ; Vdom.Node.div
        ~attrs:
          [ cls ("graph " ^ fade_style)
          ; Vdom.Attr.style
              (Css_gen.concat
                 [ Css_gen.width (`Px width)
                 ; Css_gen.height (`Px height)
                 ])
          ]
        (* Three layers, each its own element, so churn in one never
           reorders another. Editors used to share a child list with the
           store nodes; inserting or forgetting a node could make vdom's keyed
           reorder detach and re-insert an editor, and a detached textarea
           loses focus mid-typing. *)
        [ Vdom.Node.div ~key:"layer:heads" ~attrs:[ cls "layer-heads" ] headers
        ; Vdom.Node.div
            ~key:"layer:edges"
            ~attrs:[ cls "layer-edges" ]
            [ svg
               "svg"
               [ a "width" (fi width); a "height" (fi height); a "class" "edges" ]
               (svg
                  "defs"
                  []
                  [ svg
                      "marker"
                      [ a "id" "bindarrow"
                      ; a "viewBox" "0 0 8 8"
                      ; a "refX" "7"
                      ; a "refY" "4"
                      ; a "markerWidth" "6"
                      ; a "markerHeight" "6"
                      ; a "orient" "auto-start-reverse"
                      ]
                      [ svg "path" [ a "d" "M 0 0 L 8 4 L 0 8 z"; a "class" "arrowhead" ] [] ]
                  ]
                :: (List.map edges ~f:edge_view @ List.map edges ~f:edge_label))
            ]
        ; Vdom.Node.div
            ~key:"layer:nodes"
            ~attrs:[ cls "layer-nodes" ]
            (* Oldest first, so new nodes are appended. With keys sorted by
               hash, a new node landed mid-list and vdom's reorder re-inserted
               existing elements -- which restarts their styles and cancels the
               fade transition. *)
            (List.map
               (Map.to_alist nodes
                |> List.filter ~f:(fun (k, _) -> not (Model.is_cell_key k))
                |> List.stable_sort ~compare:(fun (_, (a : Model.placed)) (_, b) ->
                  Int.compare a.born b.born))
               ~f:node_view)
        ; Vdom.Node.div
            ~key:"layer:canvas"
            ~attrs:[ cls "layer-canvas" ]
            (canvas_views @ List.map editors ~f:editor_view)
        ]
    ]
;;
