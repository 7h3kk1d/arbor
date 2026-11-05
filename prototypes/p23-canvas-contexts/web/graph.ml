(* Centre pane: the store as a 2-D graph, one column per level.

   A node is placed the first time it appears and never moves (Model.place).
   Edges are the store's recorded translations between nodes on screen, plus
   dashed ref edges from a linked term to the linked terms it refers to.

   Layers can be switched off. A hidden layer's nodes are not drawn and its
   column closes up; derivations that passed through it are drawn as one
   dotted edge from the nearest shown node before it to each shown node after
   it ("via strip, desugar" in its tooltip), so the chain still reads.

   A node no current chain touches is "stale": drawn dashed at once, and faded
   by CSS after the configured delay. Fading is a CSS transition on a keyed
   element, so it needs no timer here. *)
open! Core
open! Bonsai_web
open P23_substrate
open Ui

let col_w = 122
let node_w = 100
let node_h = 46
let row_h = 58
let pad_x = 14
let pad_y = 34

let y_of row = pad_y + (row * row_h)

let svg tag attrs kids = Vdom.Node.create_svg tag ~attrs kids
let a k v = Vdom.Attr.create k v
let fi = Int.to_string

type edge_kind =
  | Derivation of Store.edge
  | Via of string list (* procs along a path through hidden layers *)
  | Ref

let path_between ~x_of (p1 : Model.placed) (p2 : Model.placed) =
  let y1 = y_of p1.row + (node_h / 2) in
  let y2 = y_of p2.row + (node_h / 2) in
  if p1.col = p2.col
  then (
    (* same column: an arc out to the right *)
    let x = x_of p1.col + node_w in
    (* kept inside the gutter, so arcs never cross into the next column *)
    let bulge = Int.min (col_w - node_w - 4) (10 + (Int.abs (p2.row - p1.row) * 3)) in
    sprintf "M %d %d C %d %d, %d %d, %d %d" x y1 (x + bulge) y1 (x + bulge) y2 x y2)
  else (
    let x1 = x_of p1.col + node_w in
    let x2 = x_of p2.col in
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
  let live = Model.live_set m.chains in
  let focus_set =
    match Option.bind m.focus ~f:(Model.chain_of m) with
    | Some ch -> String.Set.of_list (Model.chain_nodes ch)
    | None -> String.Set.empty
  in
  let visible h =
    match m.scope with
    | Model.Session -> Map.mem m.seen h
    | Live -> Map.mem m.seen h && Set.mem live h
  in
  (* in scope, whether or not their layer is shown *)
  let in_scope = Map.filter_keys m.seen ~f:visible in
  let nodes = Map.filter_keys in_scope ~f:(Model.hash_shown m) in
  (* shown columns close up: a column's x is its rank among the shown ones *)
  let shown_cols =
    List.filter (List.init (Array.length Model.columns) ~f:Fn.id) ~f:(Model.layer_shown m)
  in
  let x_of col =
    let rank =
      Option.value
        (List.findi shown_cols ~f:(fun _ c -> c = col) |> Option.map ~f:fst)
        ~default:0
    in
    pad_x + (rank * col_w)
  in
  (* derivations among in-scope nodes; parallel ones collapse to one *)
  let all_deriv =
    List.fold Model.store.edges ~init:[] ~f:(fun acc (e : Store.edge) ->
      if Map.mem in_scope e.input
         && Map.mem in_scope e.output
         && not
              (List.exists acc ~f:(fun ((e' : Store.edge)) ->
                 String.equal e'.input e.input && String.equal e'.output e.output))
      then e :: acc
      else acc)
  in
  let out_of h = List.filter all_deriv ~f:(fun e -> String.equal e.input h) in
  (* from each shown node, follow edges through hidden nodes to shown ones *)
  let deriv =
    Map.fold nodes ~init:[] ~f:(fun ~key:src ~data:_ acc ->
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
      walk acc [] (String.Set.singleton src) src)
  in
  let refs =
    Map.fold nodes ~init:[] ~f:(fun ~key:h ~data:_ acc ->
      match Store.get Model.store h with
      | Some (Store.Linked l) ->
        List.fold (Linked.refs l) ~init:acc ~f:(fun acc r ->
          if Map.mem nodes r then (r, h, Ref) :: acc else acc)
      | _ -> acc)
  in
  let edges = deriv @ refs in
  let max_row = Map.fold nodes ~init:0 ~f:(fun ~key:_ ~data acc -> Int.max acc data.row) in
  let width = pad_x + (List.length shown_cols * col_w) + 40 in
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
    in
    let c =
      kcls
      ^ (if is_live then " live" else " stale")
      ^ if is_focus then " focus" else ""
    in
    svg
      "path"
      ([ a "d" (path_between ~x_of p1 p2); a "class" c ]
       @
       if is_live || m.fade = 0
       then []
       else [ a "style" ("transition-delay: " ^ fade_delay m) ])
      [ svg "title" [] [ text label ] ]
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
        ; a "y" (fi (y_of p2.row + node_h - 4))
        ; a "class" "elabel"
        ; a "text-anchor" "end"
        ]
        [ text ("#" ^ String.prefix c.reduced 4) ]
    | _ -> Vdom.Node.none
  in
  (* convergence counts real edges, whether or not the inputs are shown *)
  let in_degree h = List.count all_deriv ~f:(fun e -> String.equal e.output h) in
  let node_view (h, (p : Model.placed)) =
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
        ; Vdom.Attr.style
            (Css_gen.concat
               ([ Css_gen.left (`Px (x_of p.col))
                ; Css_gen.top (`Px (y_of p.row))
                ; Css_gen.width (`Px node_w)
                ]
                @
                if Set.mem live h || m.fade = 0
                then []
                else [ Css_gen.create ~field:"transition-delay" ~value:(fade_delay m) ]))
        ; Vdom.Attr.title summary
        ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some h)))
        ]
      [ div
          "nhead"
          [ span "nh" ("#" ^ short h)
          ; (if deg > 1 then span "conv" (sprintf "⇉%d" deg) else Vdom.Node.none)
          ]
      ; div "nbody" [ text ((if failed then "⚠ " else "") ^ truncate 14 summary) ]
      ]
  in
  let headers =
    List.map shown_cols ~f:(fun i ->
      let name = Model.columns.(i) in
         Vdom.Node.div
           ~attrs:
             [ cls "colhead"
             ; Vdom.Attr.style
                 (Css_gen.concat [ Css_gen.left (`Px (x_of i)); Css_gen.width (`Px node_w) ])
             ]
           [ text name ])
  in
  let layers =
    div
      "controls layers"
      ([ span "k" "layers" ]
       @ Array.to_list
           (Array.mapi Model.columns ~f:(fun i name ->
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
                [ text name ])))
  in
  let controls =
    div
      "controls"
      [ span "k" "layout"
      ; Vdom.Node.select
          ~attrs:
            [ Vdom.Attr.on_change (fun _ v ->
                inject (Model.Set_layout (if String.equal v "packed" then Packed else Aligned)))
            ]
          [ Vdom.Node.option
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
      ; span "k" "fade after"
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
      ; span "k" "s (0 = never)"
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
    [ Vdom.Node.h2 [ text "store, by level" ]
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
        (headers
         @ [ svg
               "svg"
               [ a "width" (fi width); a "height" (fi height); a "class" "edges" ]
               (List.map edges ~f:edge_view @ List.map edges ~f:edge_label)
           ]
         @ List.map (Map.to_alist nodes) ~f:node_view)
    ]
;;
