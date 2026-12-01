(* The store view. By default it shows a neighbourhood: the selected object
   (or the focused name's objects at the cursor, or the cursor's roots), and
   everything within two hops of it by structure (holds / held by) or by
   translation. "Everything" draws all objects reachable from the chosen
   working trees' heads instead.

   Columns are level × sort (causal, namespace, term); empty columns are
   dropped. Solid edges are structure (a causal holds its value and parent; a
   namespace its entries; a linked term its refs). Dashed edges are
   translations from the store's edge log, followed through levels that are
   not drawn (text → cst → syntax tree → named shows as one edge). *)
open! Core
open! Bonsai_web
open P38_substrate
open Ui

type node =
  { h : string
  ; key : int (* level position * 3 + sort *)
  ; label : string
  ; kind : string
  }

type edge =
  { src : string
  ; dst : string
  ; what : string
  ; structural : bool
  }

let sort_index = function
  | Store.S_causal -> 0
  | Store.S_ns -> 1
  | _ -> 2
;;

let level_pos l = List.findi Model.levels ~f:(fun _ l' -> Poly.equal l l') |> Option.map ~f:fst

let label_of h =
  match Model.get h with
  | Some (Store.Causal (_, Causal.Init)) -> "⟲ empty", "causal"
  | Some (Store.Causal (_, Causal.Commit { msg; _ })) -> "⟲ " ^ truncate 18 msg, "causal"
  | Some (Store.Ns (_, ns)) ->
    ( "{"
      ^ truncate
          20
          (String.concat
             ~sep:" "
             (List.map ns.entries ~f:(fun (n, e) ->
                match e with
                | Namespace.Term _ -> n
                | Namespace.Graft _ -> n ^ "/⇢"
                | Namespace.Child _ -> n ^ "/")))
      ^ "}"
    , if Poly.equal ns.sort Namespace.ChildCausal then "ns nsc" else "ns" )
  | Some (Store.Failure (_, msg)) -> "⚠ " ^ truncate 20 msg, "term failed"
  | Some o -> truncate 22 (Store.show_obj o), "term"
  | None -> "?", "term"
;;

(* reverse structural index, built on demand *)
let held_by () =
  let tbl = Hashtbl.create (module String) in
  Stdlib.Hashtbl.iter
    (fun key _ ->
      if not (Model.is_scratch key)
      then
        List.iter (Store.children (Model.st ()) key) ~f:(fun (what, c) ->
          Hashtbl.add_multi tbl ~key:c ~data:(what, key)))
    (Model.st ()).objects;
  tbl
;;

let collect (m : Model.t) =
  let levels = List.map m.g_levels ~f:Model.level_of_index in
  let shown h =
    match Model.level_of_hash h with
    | Some l -> List.mem levels l ~equal:Poly.equal
    | None -> false
  in
  let follow_parent what = m.g_history || not (String.equal what "parent") in
  (* translation neighbours, followed through objects that are not drawn *)
  let trans_out h =
    let acc = ref [] in
    let rec go depth procs x =
      List.iter (Store.edges_from (Model.st ()) x) ~f:(fun (e : Store.edge) ->
        let procs = procs @ [ e.proc ] in
        if String.equal e.output x
        then ()
        else if shown e.output
        then acc := (e.output, String.concat ~sep:"·" procs) :: !acc
        else if depth < 3
        then go (depth + 1) procs e.output)
    in
    go 0 [] h;
    !acc
  in
  let seen = Hash_set.create (module String) in
  let order = Queue.create () in
  let add h =
    if shown h && not (Hash_set.mem seen h)
    then (
      Hash_set.add seen h;
      Queue.enqueue order h;
      true)
    else false
  in
  if m.g_all
  then (
    let roots =
      List.concat_map m.g_trees ~f:(fun id ->
        match Model.find m id with
        | None -> []
        | Some w -> List.map levels ~f:(fun l -> Translate.at (Model.st ()) l w.head))
    in
    let rec visit h =
      if add h
      then
        List.iter (Store.children (Model.st ()) h) ~f:(fun (what, c) ->
          if follow_parent what then visit c)
    in
    List.iter roots ~f:visit)
  else (
    let root = Model.cursor_root m in
    let seeds =
      match m.selected, m.focus with
      | Some h, _ when Option.is_some (Model.get h) -> [ h ]
      | _, Some p ->
        List.filter_map levels ~f:(fun l -> Model.term_at_level l root p)
      | _ -> List.map levels ~f:(fun l -> Translate.at (Model.st ()) l root)
    in
    let up = held_by () in
    let trans_in h =
      List.filter_map (Store.edges_into (Model.st ()) h) ~f:(fun (e : Store.edge) ->
        if shown e.input then Some e.input else None)
    in
    let nbrs h =
      List.filter_map (Store.children (Model.st ()) h) ~f:(fun (what, c) ->
        if follow_parent what then Some c else None)
      @ List.map (Hashtbl.find_multi up h) ~f:snd
      @ (if m.g_translations then List.map (trans_out h) ~f:fst @ trans_in h else [])
    in
    let frontier = ref (List.filter seeds ~f:add) in
    for _ = 1 to 2 do
      let next =
        List.concat_map !frontier ~f:(fun h ->
          List.filter (nbrs h) ~f:(fun c -> Hash_set.length seen < 90 && add c))
      in
      frontier := next
    done);
  let edges = Queue.create () in
  Queue.iter order ~f:(fun h ->
    List.iter (Store.children (Model.st ()) h) ~f:(fun (what, c) ->
      if follow_parent what && Hash_set.mem seen c
      then Queue.enqueue edges { src = h; dst = c; what; structural = true });
    if m.g_translations
    then
      List.iter (trans_out h) ~f:(fun (o, what) ->
        if Hash_set.mem seen o
        then Queue.enqueue edges { src = h; dst = o; what; structural = false }));
  let edges =
    Queue.to_list edges
    |> List.dedup_and_sort ~compare:(fun a b ->
      [%compare: string * string * bool] (a.src, a.dst, a.structural) (b.src, b.dst, b.structural))
  in
  let nodes =
    Queue.to_list order
    |> List.filter_map ~f:(fun h ->
      match Model.get h with
      | None -> None
      | Some o ->
        let lp = Option.value (level_pos (Store.level_of o)) ~default:0 in
        let label, kind = label_of h in
        Some { h; key = (lp * 3) + sort_index (Store.sort_of o); label; kind })
  in
  nodes, edges
;;

(* rows: discovery order, then a few barycentre sweeps over all edges *)
let layout nodes edges col_of =
  let row = Hashtbl.create (module String) in
  let by_col = Hashtbl.create (module Int) in
  List.iter nodes ~f:(fun n -> Hashtbl.add_multi by_col ~key:(col_of n) ~data:n.h);
  Hashtbl.iteri by_col ~f:(fun ~key:_ ~data ->
    List.iteri (List.rev data) ~f:(fun i h -> Hashtbl.set row ~key:h ~data:(Float.of_int i)));
  let nbrs = Hashtbl.create (module String) in
  List.iter edges ~f:(fun e ->
    Hashtbl.add_multi nbrs ~key:e.src ~data:e.dst;
    Hashtbl.add_multi nbrs ~key:e.dst ~data:e.src);
  for _ = 1 to 4 do
    Hashtbl.iteri by_col ~f:(fun ~key:_ ~data ->
      let scored =
        List.map data ~f:(fun h ->
          let own = Hashtbl.find_exn row h in
          let ns = Hashtbl.find_multi nbrs h |> List.filter_map ~f:(Hashtbl.find row) in
          let b =
            if List.is_empty ns
            then own
            else (own +. List.fold ns ~init:0. ~f:( +. )) /. Float.of_int (List.length ns + 1)
          in
          b, own, h)
      in
      let sorted =
        List.sort scored ~compare:(fun (a, x, _) (b, y, _) -> [%compare: float * float] (a, x) (b, y))
      in
      List.iteri sorted ~f:(fun i (_, _, h) -> Hashtbl.set row ~key:h ~data:(Float.of_int i)))
  done;
  fun h -> Option.value_map (Hashtbl.find row h) ~default:0 ~f:Float.to_int
;;

let col_w = 168
let col_gap = 38
let row_h = 30
let node_h = 24
let top = 34
let x_of col = 8 + (col * (col_w + col_gap))
let y_of r = top + (r * row_h)
let svg tag attrs kids = Vdom.Node.create_svg tag ~attrs kids
let a k v = Vdom.Attr.create k v

let controls ~inject (m : Model.t) =
  div
    "gctl"
    ([ check ~label:"everything" m.g_all (inject (Model.G_all (not m.g_all))) ]
     @ (if m.g_all
        then
          span "dim" " trees:"
          :: List.map m.wts ~f:(fun (w : Working.t) ->
            check ~label:w.name (List.mem m.g_trees w.id ~equal:String.equal) (inject (Model.G_tree w.id)))
        else [])
     @ [ span "dim" " levels:" ]
     @ List.mapi level_names ~f:(fun i n ->
       check ~label:n (List.mem m.g_levels i ~equal:Int.equal) (inject (Model.G_level i)))
     @ [ span "dim" " show:"
       ; check ~label:"history (parents)" m.g_history (inject (Model.G_history (not m.g_history)))
       ; check ~label:"translations" m.g_translations (inject (Model.G_translations (not m.g_translations)))
       ])
;;

let view ~inject (m : Model.t) =
  let nodes, edges = collect m in
  let keys = List.map nodes ~f:(fun n -> n.key) |> List.dedup_and_sort ~compare:Int.compare in
  let col_of n = fst (List.findi_exn keys ~f:(fun _ k -> k = n.key)) in
  let row = layout nodes edges col_of in
  let max_row = List.fold nodes ~init:0 ~f:(fun acc n -> Int.max acc (row n.h)) in
  let width = x_of (List.length keys) in
  let height = y_of (max_row + 1) + 20 in
  let pos = Hashtbl.create (module String) in
  List.iter nodes ~f:(fun n -> Hashtbl.set pos ~key:n.h ~data:(col_of n, row n.h));
  let focus = match m.hover with Some h -> Some h | None -> m.selected in
  let touches e =
    match focus with
    | Some h -> String.equal e.src h || String.equal e.dst h
    | None -> false
  in
  let lit =
    match focus with
    | None -> String.Set.empty
    | Some h ->
      List.fold edges ~init:(String.Set.singleton h) ~f:(fun acc e ->
        if touches e then Set.add (Set.add acc e.src) e.dst else acc)
  in
  (* the focused name's objects, at every level, at the cursor *)
  let named =
    match m.focus with
    | None -> String.Set.empty
    | Some p ->
      List.filter_map Model.levels ~f:(fun l -> Model.term_at_level l (Model.cursor_root m) p)
      |> String.Set.of_list
  in
  let edge_view e =
    match Hashtbl.find pos e.src, Hashtbl.find pos e.dst with
    | Some (c1, r1), Some (c2, r2) ->
      let y1 = Float.of_int (y_of r1 + (node_h / 2)) in
      let y2 = Float.of_int (y_of r2 + (node_h / 2)) in
      let d =
        if c1 = c2
        then (
          let x = Float.of_int (x_of c1 + col_w) in
          let bulge = 18. +. (Float.abs (y2 -. y1) /. 8.) in
          sprintf "M %.0f %.0f C %.0f %.0f, %.0f %.0f, %.0f %.0f" x y1 (x +. bulge) y1 (x +. bulge) y2 x y2)
        else (
          let x1, x2 =
            if c1 < c2
            then Float.of_int (x_of c1 + col_w), Float.of_int (x_of c2)
            else Float.of_int (x_of c1), Float.of_int (x_of c2 + col_w)
          in
          let mx = (x1 +. x2) /. 2. in
          sprintf "M %.0f %.0f C %.0f %.0f, %.0f %.0f, %.0f %.0f" x1 y1 mx y1 mx y2 x2 y2)
      in
      let c =
        (if e.structural then "ge struct" else "ge trans")
        ^ (if String.equal e.what "parent" then " parent" else "")
        ^ (if touches e then " lit" else "")
        ^ if Option.is_some focus && not (touches e) then " faded" else ""
      in
      Some (svg "path" [ a "d" d; a "class" c ] [ svg "title" [] [ text e.what ] ])
    | _ -> None
  in
  let node_view n =
    let c, r = Hashtbl.find_exn pos n.h in
    let sel = Option.equal String.equal m.selected (Some n.h) in
    Vdom.Node.div
      ~key:n.h
      ~attrs:
        [ cls
            ("gn " ^ n.kind ^ " " ^ Model.level_class n.h
             ^ (if sel then " sel" else "")
             ^ (if Set.mem named n.h then " named" else "")
             ^ if Option.is_some focus && not (Set.mem lit n.h) then " faded" else "")
        ; Vdom.Attr.style
            (Css_gen.concat
               [ Css_gen.left (`Px (x_of c)); Css_gen.top (`Px (y_of r)); Css_gen.width (`Px col_w) ])
        ; Vdom.Attr.title (Model.short_show n.h ^ "\n#" ^ n.h)
        ; Vdom.Attr.on_mouseenter (fun _ -> inject (Model.Hover (Some n.h)))
        ; Vdom.Attr.on_mouseleave (fun _ -> inject (Model.Hover None))
        ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some n.h)))
        ]
      [ span "gl" n.label; span "gh" (short n.h) ]
  in
  let headers =
    List.mapi keys ~f:(fun i k ->
      let lp = k / 3 in
      Vdom.Node.div
        ~attrs:
          [ cls ("gcolh " ^ Model.level_cls lp)
          ; Vdom.Attr.style (Css_gen.concat [ Css_gen.left (`Px (x_of i)); Css_gen.width (`Px col_w) ])
          ]
        [ text (List.nth_exn level_names lp ^ " · " ^ List.nth_exn [ "causals"; "namespaces"; "terms" ] (k % 3)) ])
  in
  let about =
    if m.g_all
    then "everything reachable from the chosen trees' heads"
    else (
      match m.selected, m.focus with
      | Some h, _ -> "two hops around the selected object #" ^ short h ^ " (click any node to recentre)"
      | None, Some p -> "two hops around " ^ Model.path_key p ^ " at the cursor"
      | None, None -> "two hops around the cursor's root at each level")
  in
  div
    "graph"
    [ controls ~inject m
    ; div
        "gstats"
        [ text
            (sprintf
               "%s · %d objects, %d structural and %d translation edges"
               about
               (List.length nodes)
               (List.count edges ~f:(fun e -> e.structural))
               (List.count edges ~f:(fun e -> not e.structural)))
        ]
    ; (match m.selected with
       | Some h when not m.g_all ->
         div "gsel" [ span "dim" "centre: "; Xref.view ~inject m ~style:Xref.Summary ~n:60 ~at:"graph:sel" h ]
       | _ -> text "")
    ; Vdom.Node.div
        ~attrs:
          [ cls "gcanvas"
          ; Vdom.Attr.style (Css_gen.concat [ Css_gen.width (`Px width); Css_gen.height (`Px height) ])
          ]
        [ Vdom.Node.div ~key:"heads" ~attrs:[ cls "glayer" ] headers
        ; Vdom.Node.div
            ~key:"edges"
            ~attrs:[ cls "glayer" ]
            [ svg
                "svg"
                [ a "width" (Int.to_string width); a "height" (Int.to_string height); a "class" "gedges" ]
                (List.filter_map edges ~f:edge_view)
            ]
        ; Vdom.Node.div ~key:"nodes" ~attrs:[ cls "glayer" ] (List.map nodes ~f:node_view)
        ]
    ]
;;
