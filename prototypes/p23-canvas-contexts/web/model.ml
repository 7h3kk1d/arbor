(* UI state and the actions that change it.

   The store is global and append-only (see [store]); the model holds the
   workspace (editing-layer declarations), the chains the last run produced,
   and the graph's memory of what has been on screen this session. *)
open! Core
open P23_substrate

let store = Store.create ()

(* The incremental engine: one chain per cell, re-run only when something it
   read changed. Global and mutable, like the store. *)
let engine = Workspace.create store

type layout =
  | Aligned (* a new node sits level with its upstream node when it can *)
  | Packed (* a new node takes the first free row in its column *)
  | Layered
      (* aligned placement, then rows reordered within each column to cut
         edge crossings; see [layered] *)
[@@deriving sexp, equal]

(* How a cell's earlier versions are shown where it was edited. *)
type versions =
  | Stacked (* as cards tucked behind the current version *)
  | As_rows (* as rows of their own, just below the current version *)
[@@deriving sexp, equal]

type scope =
  | Session (* everything that has appeared this session *)
  | Live (* only what some cell's current chain touches *)
[@@deriving sexp, equal]

(* Where a node sits. Assigned once, on first appearance, and never moved:
   a node that is reused stays where it is. *)
type placed =
  { col : int
  ; row : int
  ; born : int
  ; behind : int
      (* 0 = in front; n = shunted n places back in a stack, by newer
         versions that took its slot *)
  }

(* A canvas binding, drawn as a node of its own between the terms it resolves
   to and the links that used it. Bindings are editing-layer declarations,
   not store objects, so a binding's key is its (canvas, name), not a hash. *)
type use =
  | Direct (* the cell's own text uses the name *)
  | Transitive (* only an open dependency the cell linked to uses it *)
  | Unresolved of string (* the cell needed it and it did not resolve *)

type binding =
  { key : string
  ; canvas : string
  ; name : string
  ; entry : Workspace.entry
  ; target : string option (* the linked term it resolves to now, if any *)
  ; follows : string option
      (* for a live binding: the target cell's current text, which is what it
         follows *)
  ; uses : (string * string * use) list (* cell id, that cell's linked hash, how *)
  }

type t =
  { ws : Workspace.t
  ; chains : Workspace.chain list
  ; ran : (string * string) list (* cells the last update re-ran *)
  ; gave_up : bool (* the last update hit the run cap *)
  ; bindings : binding list
  ; seen : placed String.Map.t
  ; gen : int
  ; selected : string option
  ; focus : (string * string) option
  ; editing : ((string * string) * string) option
      (* the cell being edited, and its text hash when editing began *)
  ; lane_rows : (string * int) list
      (* where each cell lane and canvas header was at the last update *)
  ; stale_since : float String.Map.t
      (* when each placed node was first seen stale, in seconds; cleared when
         it becomes live again *)
  ; trail : ((string * string) * string list) list
      (* per cell: earlier text hashes, newest first, one per editing session *)
  ; fade : int (* seconds before a node no chain touches fades; 0 = never *)
  ; layout : layout
  ; scope : scope
  ; versions : versions
  ; viewport : int (* window width, reported by the tick *)
  ; hidden : int list (* columns (levels) the user has switched off *)
  ; drafts : (string * (string * string)) list (* canvas -> (name, target) *)
  ; message : string
  ; next_id : int
  }

(* Bonsai wants sexp and equality on the model. The model is replaced on
   every action, so physical equality is the right cutoff, and nothing ever
   reads the sexp. *)
module Model = struct
  type nonrec t = t

  let sexp_of_t (_ : t) = Sexp.Atom "<model>"
  let t_of_sexp (_ : Sexp.t) : t = failwith "Model.t_of_sexp"
  let equal = phys_equal
end

type action =
  | Set_text of string * string * string
  | Set_label of string * string * string
  | Add_cell of string
  | Remove_cell of string * string
  | Add_canvas
  | Focus of string * string
  | Blur of string * string
  | Restore of string * string * string (* cell, text hash to put back *)
  | Select of string option
  | Draft_name of string * string
  | Draft_target of string * string
  | Add_entry of string
  | Remove_entry of string * string
  | Pin_entry of string * string
  | Set_fade of int
  | Set_layout of layout
  | Set_scope of scope
  | Set_versions of versions
  | Toggle_layer of int
  | Forget_stale
  | Tick of float * int (* seconds since the epoch; window width in px *)
[@@deriving sexp, equal]

(* ---- levels as columns ------------------------------------------------ *)

let columns =
  [| "text"
   ; "cst"
   ; "syntax tree"
   ; "named ast"
   ; "erased ast"
   ; "linked"
   ; "value"
   ; "bindings"
   ; "canvas"
  |]
;;

let bindings_col = 7
let canvas_col = 8

(* Left to right on screen. The canvas (the cells' editors) comes first, then
   the levels. Bindings sit just before linked: they are the other input to
   every link. *)
let display_order = [ 8; 0; 1; 2; 3; 4; 7; 5; 6 ]

let binding_key canvas name = "bind:" ^ canvas ^ ":" ^ name
let is_binding_key k = String.is_prefix k ~prefix:"bind:"

let column_of_hash h =
  if is_binding_key h
  then Some bindings_col
  else (
  match Store.get store h with
  | None -> None
  | Some o ->
    (match Store.level_of o with
     | Store.L_text -> Some 0
     | L_cst -> Some 1
     | L_stree -> Some 2
     | L_named -> Some 3
     | L_erased -> Some 4
     | L_linked -> Some 5
     | L_value -> Some 6
     | L_context -> None))
;;

(* ---- running ---------------------------------------------------------- *)

let compute_bindings (ws : Workspace.t) (chains : Workspace.chain list) =
  List.concat_map ws ~f:(fun (cv : Workspace.canvas) ->
    (* the last declaration of a name wins, as in the substrate *)
    let decls =
      List.fold cv.context ~init:[] ~f:(fun acc (n, e) ->
        List.Assoc.add acc n e ~equal:String.equal)
      |> List.rev
    in
    List.map decls ~f:(fun (name, entry) ->
      let target =
        match entry with
        | Workspace.Pinned h -> Some h
        | Rename _ -> None
        | Cell (c, k) -> Option.bind (Workspace.chain engine (c, k)) ~f:Workspace.linked_of
      in
      let follows =
        match entry with
        | Workspace.Cell (c, k) ->
          Option.map (Workspace.chain engine (c, k)) ~f:(fun (ch : Workspace.chain) -> ch.text)
        | _ -> None
      in
      let uses =
        List.filter_map chains ~f:(fun (ch : Workspace.chain) ->
          if not (String.equal ch.canvas_id cv.id)
          then None
          else (
            match ch.link with
            | None -> None
            | Some (s, li) ->
              (match List.Assoc.find ch.problems name ~equal:String.equal with
               | Some why -> Some (ch.cell_id, s.output, Unresolved why)
               | None ->
                 if List.mem (Context.names li.direct) name ~equal:String.equal
                 then Some (ch.cell_id, s.output, Direct)
                 else if List.mem (Context.names li.reduced) name ~equal:String.equal
                 then Some (ch.cell_id, s.output, Transitive)
                 else None)))
      in
      { key = binding_key cv.id name; canvas = cv.id; name; entry; target; follows; uses }))
;;

let binding_of m key = List.find m.bindings ~f:(fun b -> String.equal b.key key)

let chain_nodes (ch : Workspace.chain) = ch.nodes

(* Everything some current chain touches, plus every declared binding. *)
let live_set m =
  let from_chains =
    List.fold m.chains ~init:String.Set.empty ~f:(fun acc ch ->
      List.fold (chain_nodes ch) ~init:acc ~f:Set.add)
  in
  List.fold m.bindings ~init:from_chains ~f:(fun acc b -> Set.add acc b.key)
;;

(* ---- lanes -------------------------------------------------------------

   The text column is the canvas: each cell is an editor in a lane of its
   own, grouped into one band per canvas, with a header row on top. Lane rows
   are derived from the workspace's order, so adding a cell moves the editors
   below it down a row. Store nodes are placed once and never move, so their
   rows are anchored to the lane they first appeared in. *)

(* Vertical geometry is fixed: rows are 58px. A cell's lane is as many rows as
   its text needs, so a multi-line cell is shown whole. *)
let row_h = 58

let rows_for_text text =
  let lines = Int.max 1 (List.length (String.split_lines text)) in
  (* header 16px, 18px a line, padding 12px *)
  Int.max 1 ((16 + (18 * lines) + 12 + row_h - 12 - 1) / row_h)
;;

type lanes =
  { cell_row : ((string * string) * int) list
  ; cell_rows : ((string * string) * int) list (* how many rows each lane spans *)
  ; canvas_row : (string * int) list
  ; last_row : int (* the first free row after every band *)
  }

let lanes (ws : Workspace.t) =
  let r = ref 0 in
  let cells = ref [] in
  let spans = ref [] in
  let canvases = ref [] in
  List.iter ws ~f:(fun (cv : Workspace.canvas) ->
    canvases := (cv.id, !r) :: !canvases;
    incr r;
    List.iter cv.cells ~f:(fun (k : Workspace.cell) ->
      let n = rows_for_text k.text in
      cells := ((cv.id, k.id), !r) :: !cells;
      spans := ((cv.id, k.id), n) :: !spans;
      r := !r + n);
    incr r (* a gap between bands *));
  { cell_row = List.rev !cells
  ; cell_rows = List.rev !spans
  ; canvas_row = List.rev !canvases
  ; last_row = !r
  }
;;

let key_equal (a, b) (c, d) = String.equal a c && String.equal b d

let lane_row (l : lanes) k =
  Option.value (List.Assoc.find l.cell_row k ~equal:key_equal) ~default:0
;;

let lane_rows (l : lanes) k =
  Option.value (List.Assoc.find l.cell_rows k ~equal:key_equal) ~default:1
;;

let cell_key (c, k) = "cell:" ^ c ^ ":" ^ k
let canvas_key c = "canvas:" ^ c
let is_cell_key k = String.is_prefix k ~prefix:"cell:"
let is_canvas_key k = String.is_prefix k ~prefix:"canvas:"

let parse_cell_key k =
  match String.split k ~on:':' with
  | [ "cell"; c; kk ] -> Some (c, kk)
  | _ -> None
;;

let lane_anchors (l : lanes) =
  List.map l.cell_row ~f:(fun (k, r) -> cell_key k, r)
  @ List.map l.canvas_row ~f:(fun (c, r) -> canvas_key c, r)
;;

(* When lanes move (a cell or canvas was added or removed), placed nodes move
   with the lane above them, so a band's chains stay level with its editors.
   A node's shift is that of the nearest surviving anchor at or above its old
   row. Collisions, possible when a lane is removed, push the later node down
   a row. Typing never moves lanes, so nothing moves while you type. *)
let shift_with_lanes ~(old_rows : (string * int) list) ~(new_rows : (string * int) list) seen =
  let pairs =
    List.filter_map old_rows ~f:(fun (k, o) ->
      Option.map (List.Assoc.find new_rows k ~equal:String.equal) ~f:(fun n -> o, n - o))
    |> List.sort ~compare:(fun (a, _) (b, _) -> Int.compare a b)
  in
  if List.for_all pairs ~f:(fun (_, d) -> d = 0)
  then seen
  else (
    let delta r =
      List.fold pairs ~init:0 ~f:(fun acc (o, d) -> if o <= r then d else acc)
    in
    let moved =
      Map.to_alist seen
      |> List.map ~f:(fun (h, p) -> h, { p with row = Int.max 0 (p.row + delta p.row) })
      |> List.sort ~compare:(fun (_, a) (_, b) -> Int.compare a.row b.row)
    in
    let taken = Hash_set.Poly.create () in
    List.fold moved ~init:String.Map.empty ~f:(fun acc (h, p) ->
      let rec free r = if Hash_set.mem taken (p.col, r, p.behind) then free (r + 1) else r in
      let row = free p.row in
      Hash_set.add taken (p.col, row, p.behind);
      Map.set acc ~key:h ~data:{ p with row }))
;;

(* Place the nodes of chains that re-ran. A new node goes level with its
   upstream node (aligned) or its lane (packed). If that slot's front node is
   stale -- nothing current uses it, typically the previous version of the
   same cell -- the new node takes the slot and the old one is shunted back
   in a stack behind it, next to where it was. A slot held by a live node is
   skipped, and the search moves down a row. *)
let place ~layout ~gen ~(lanes : lanes) ~(live : String.Set.t) (seen : placed String.Map.t) chains
  =
  let front = Hashtbl.Poly.create () in
  Map.iteri seen ~f:(fun ~key ~data ->
    if data.behind = 0 then Hashtbl.set front ~key:(data.col, data.row) ~data:key);
  let usable col r =
    match Hashtbl.find front (col, r) with
    | None -> true
    | Some k -> not (Set.mem live k)
  in
  let rec slot col r = if usable col r then r else slot col (r + 1) in
  List.fold chains ~init:seen ~f:(fun seen (ch : Workspace.chain) ->
    let lane = lane_row lanes (ch.canvas_id, ch.cell_id) in
    let prev = ref lane in
    List.fold (chain_nodes ch) ~init:seen ~f:(fun seen h ->
      match Map.find seen h with
      | Some p when p.behind > 0 && usable p.col p.row ->
        (* a shunted version is current again (restored, or typed back): it
           returns to the front of its stack, and what was in front moves
           back one *)
        prev := p.row;
        Hashtbl.set front ~key:(p.col, p.row) ~data:h;
        Map.mapi seen ~f:(fun ~key ~data:q ->
          if String.equal key h
          then { q with behind = 0 }
          else if q.col = p.col && q.row = p.row && q.behind < p.behind
          then { q with behind = q.behind + 1 }
          else q)
      | Some p ->
        prev := p.row;
        seen
      | None ->
        (match column_of_hash h with
         | None -> seen
         | Some col ->
           let from =
             match layout with
             | Aligned | Layered -> !prev
             | Packed -> lane
           in
           let row = slot col from in
           let seen =
             if Hashtbl.mem front (col, row)
             then
               Map.map seen ~f:(fun p ->
                 if p.col = col && p.row = row then { p with behind = p.behind + 1 } else p)
             else seen
           in
           Hashtbl.set front ~key:(col, row) ~data:h;
           prev := row;
           Map.set seen ~key:h ~data:{ col; row; born = gen; behind = 0 })))
;;

(* Only cells that re-ran can have produced new nodes, so only their chains
   are placed. *)
(* A new binding node sits level with the first link that used it, else with
   the term it resolves to, so its edges stay short. *)
let place_bindings ~layout ~gen seen bindings =
  List.fold bindings ~init:seen ~f:(fun seen b ->
    if Map.mem seen b.key
    then seen
    else (
      let row_of h = Option.map (Map.find seen h) ~f:(fun p -> p.row) in
      let anchor =
        match layout with
        | Packed -> 0
        | Aligned | Layered ->
          let first_use = List.find_map b.uses ~f:(fun (_, h, _) -> row_of h) in
          Option.value
            (Option.first_some first_use (Option.bind b.target ~f:row_of))
            ~default:0
      in
      let taken r =
        Map.exists seen ~f:(fun p -> p.col = bindings_col && p.row = r)
      in
      let rec free r = if taken r then free (r + 1) else r in
      Map.set seen ~key:b.key ~data:{ col = bindings_col; row = free anchor; born = gen; behind = 0 }))
;;

(* ---- the layered scheme ---------------------------------------------------

   Columns stay levels; only the order of rows within a column changes. A
   stack (a slot's front node and the versions shunted behind it) moves as one.

   Each node is pulled towards the mean row of its neighbours:
   - a text node towards the lanes of the cells holding it;
   - a binding towards the lanes of the cells that used it;
   - anything else towards its neighbours in earlier columns (on a forward
     sweep) or later ones (on a backward sweep).
   Three sweeps -- forward, backward, forward -- is the usual barycentre
   heuristic for reducing crossings in a layered drawing.

   Stability: a pull smaller than 0.75 of a row is ignored, and a node with
   nothing to pull it stays where it was. Rows within a column are then
   assigned in pull order, each at its wanted row or just below the previous
   one. Existing nodes therefore move only when the order around them has to
   change, and the moves are animated. *)

let rank_of_col col =
  Option.value_map
    (List.findi display_order ~f:(fun _ c -> c = col))
    ~default:99
    ~f:fst
;;

let layered ~(lanes : lanes) ~(chains : Workspace.chain list) ~(bindings : binding list) seen =
  (* stacks: one representative per slot, the member nearest the front *)
  let slots =
    Map.fold seen ~init:Map.Poly.empty ~f:(fun ~key ~data acc ->
      Map.add_multi acc ~key:(data.col, data.row) ~data:(key, data.behind))
  in
  let rep_of = Hashtbl.create (module String) in
  let reps =
    Map.fold slots ~init:[] ~f:(fun ~key:(col, row) ~data:members acc ->
      let rep, _ =
        List.min_elt members ~compare:(fun (_, a) (_, b) -> Int.compare a b)
        |> Option.value_exn
      in
      List.iter members ~f:(fun (k, _) -> Hashtbl.set rep_of ~key:k ~data:rep);
      (rep, col, row) :: acc)
  in
  let row = Hashtbl.create (module String) in
  let col_of = Hashtbl.create (module String) in
  List.iter reps ~f:(fun (r, c, rw) ->
    Hashtbl.set row ~key:r ~data:rw;
    Hashtbl.set col_of ~key:r ~data:c);
  (* fixed anchors: lanes *)
  let anchors = Hashtbl.create (module String) in
  let anchor k r = Hashtbl.add_multi anchors ~key:k ~data:r in
  List.iter chains ~f:(fun ch ->
    match Hashtbl.find rep_of ch.text with
    | Some r -> anchor r (lane_row lanes (ch.canvas_id, ch.cell_id))
    | None -> ());
  List.iter bindings ~f:(fun b ->
    List.iter b.uses ~f:(fun (cell, _, _) -> anchor b.key (lane_row lanes (b.canvas, cell))));
  (* neighbours between representatives in different columns *)
  let preds = Hashtbl.create (module String) in
  let succs = Hashtbl.create (module String) in
  let link i o =
    match Hashtbl.find rep_of i, Hashtbl.find rep_of o with
    | Some ri, Some ro when not (String.equal ri ro) ->
      let ci = Hashtbl.find_exn col_of ri in
      let co = Hashtbl.find_exn col_of ro in
      if rank_of_col ci < rank_of_col co
      then (
        Hashtbl.add_multi preds ~key:ro ~data:ri;
        Hashtbl.add_multi succs ~key:ri ~data:ro)
      else if rank_of_col ci > rank_of_col co
      then (
        Hashtbl.add_multi preds ~key:ri ~data:ro;
        Hashtbl.add_multi succs ~key:ro ~data:ri)
    | _ -> ()
  in
  List.iter store.edges ~f:(fun (e : Store.edge) -> link e.input e.output);
  List.iter bindings ~f:(fun b ->
    List.iter b.uses ~f:(fun (_, h, _) -> link b.key h);
    Option.iter b.follows ~f:(fun t -> link t b.key));
  let mean l = List.sum (module Float) l ~f:Float.of_int /. Float.of_int (List.length l) in
  let cols = List.filter display_order ~f:(fun c -> c <> canvas_col) in
  let sweep ~forward =
    List.iter
      (if forward then cols else List.rev cols)
      ~f:(fun c ->
        let members = List.filter reps ~f:(fun (_, col, _) -> col = c) in
        let wanted (r, _, _) =
          let cur = Float.of_int (Hashtbl.find_exn row r) in
          let pulls =
            match Hashtbl.find anchors r with
            | Some rows -> rows
            | None ->
              let ns =
                Option.value
                  ~default:[]
                  (Hashtbl.find (if forward then preds else succs) r)
              in
              List.filter_map ns ~f:(Hashtbl.find row)
          in
          match pulls with
          | [] -> cur
          | rows ->
            let target = mean rows in
            if Float.( < ) (Float.abs (target -. cur)) 0.75 then cur else target
        in
        let ordered =
          List.map members ~f:(fun m -> m, wanted m)
          |> List.sort ~compare:(fun ((ra, _, _), wa) ((rb, _, _), wb) ->
            match Float.compare wa wb with
            | 0 ->
              (match Int.compare (Hashtbl.find_exn row ra) (Hashtbl.find_exn row rb) with
               | 0 -> String.compare ra rb
               | n -> n)
            | n -> n)
        in
        ignore
          (List.fold ordered ~init:(-1) ~f:(fun last ((r, _, _), w) ->
             let rw = Int.max (Float.iround_nearest_exn w) (last + 1) in
             let rw = Int.max rw 0 in
             Hashtbl.set row ~key:r ~data:rw;
             rw)))
  in
  sweep ~forward:true;
  sweep ~forward:false;
  sweep ~forward:true;
  (* every member of a stack follows its representative *)
  Map.mapi seen ~f:(fun ~key ~data ->
    match Hashtbl.find rep_of key with
    | Some r -> { data with row = Hashtbl.find_exn row r }
    | None -> data)
;;

let recompute m =
  let ran = Workspace.update engine m.ws in
  let chains = Workspace.chains engine in
  let ran_chains =
    List.filter_map ran ~f:(fun k -> Workspace.chain engine k)
  in
  let bindings = compute_bindings m.ws chains in
  let gen = m.gen + 1 in
  let lanes = lanes m.ws in
  let new_rows = lane_anchors lanes in
  let seen = shift_with_lanes ~old_rows:m.lane_rows ~new_rows m.seen in
  let live = live_set { m with chains; bindings } in
  let seen = place ~layout:m.layout ~gen ~lanes ~live seen ran_chains in
  let seen = place_bindings ~layout:m.layout ~gen seen bindings in
  let seen =
    match m.layout with
    | Layered -> layered ~lanes ~chains ~bindings seen
    | Aligned | Packed -> seen
  in
  { m with chains; ran; gave_up = engine.gave_up; bindings; seen; gen; lane_rows = new_rows }
;;

let reran m (cid, kid) =
  List.mem m.ran (cid, kid) ~equal:(fun (a, b) (c, d) ->
    String.equal a c && String.equal b d)
;;

let chain_of m (cid, kid) =
  List.find m.chains ~f:(fun (c : Workspace.chain) ->
    String.equal c.canvas_id cid && String.equal c.cell_id kid)
;;

(* ---- workspace edits -------------------------------------------------- *)

let map_canvas m cid ~f =
  { m with
    ws =
      List.map m.ws ~f:(fun (c : Workspace.canvas) ->
        if String.equal c.id cid then f c else c)
  }
;;

let map_cell m cid kid ~f =
  map_canvas m cid ~f:(fun c ->
    { c with
      cells =
        List.map c.cells ~f:(fun (k : Workspace.cell) ->
          if String.equal k.id kid then f k else k)
    })
;;

let draft m cid =
  Option.value (List.Assoc.find m.drafts cid ~equal:String.equal) ~default:("", "")
;;

let set_draft m cid d =
  { m with drafts = List.Assoc.add m.drafts cid d ~equal:String.equal }
;;

(* The target mini-syntax for a new context entry:
     canvas/cell   live: whatever that cell currently links to
     #prefix       pinned: an exact linked term already in the store
     ?y            rename: leave it free as y *)
let parse_target m (s : string) : (Workspace.entry, string) result =
  let s = String.strip s in
  if String.is_prefix s ~prefix:"?"
  then (
    let y = String.drop_prefix s 1 in
    if String.is_empty y then Error "rename needs a name: ?y" else Ok (Workspace.Rename y))
  else if String.is_prefix s ~prefix:"#" || String.is_prefix s ~prefix:"@"
  then (
    let p = String.drop_prefix s 1 in
    let matches =
      Stdlib.Hashtbl.fold
        (fun key data acc ->
          match data with
          | Store.Linked _ when String.is_prefix key ~prefix:p -> key :: acc
          | _ -> acc)
        store.objects
        []
    in
    match matches with
    | [ h ] -> Ok (Workspace.Pinned h)
    | [] -> Error ("no linked term with hash prefix " ^ p)
    | _ -> Error ("hash prefix " ^ p ^ " is ambiguous"))
  else (
    match String.lsplit2 s ~on:'/' with
    | Some (cn, kn) ->
      (match
         List.find m.ws ~f:(fun (c : Workspace.canvas) ->
           String.equal c.id cn || String.equal c.name cn)
       with
       | None -> Error ("no canvas " ^ cn)
       | Some c ->
         (match
            List.find c.cells ~f:(fun (k : Workspace.cell) ->
              String.equal k.id kn || String.equal k.label kn)
          with
          | None -> Error ("no cell " ^ kn ^ " in " ^ c.name)
          | Some k -> Ok (Workspace.Cell (c.id, k.id))))
    | None -> Error "target is canvas/cell, #hash or ?name")
;;

let current_text m k =
  Option.map (chain_of m k) ~f:(fun (ch : Workspace.chain) -> ch.text)
;;

let trail_of m k =
  Option.value (List.Assoc.find m.trail k ~equal:key_equal) ~default:[]
;;

(* Leaving a cell shunts the text it had when editing began into its trail,
   if the text changed. One trail entry per editing session, not per
   keystroke: every keystroke's text is still in the store. *)
let commit_trail m =
  match m.editing with
  | None -> m
  | Some (k, start) ->
    let m = { m with editing = None } in
    (match current_text m k with
     | Some now when not (String.equal now start) ->
       let old = trail_of m k in
       let t = if List.mem old start ~equal:String.equal then old else start :: old in
       { m with trail = List.Assoc.add m.trail k t ~equal:key_equal }
     | _ -> m)
;;

(* After forgetting, close the gaps a stack was left with, keeping its order. A
   stack that lost its front keeps its cards behind: a stale card is never
   promoted to look current. *)
let compact_stacks (seen : placed String.Map.t) =
  let slots =
    Map.fold seen ~init:Map.Poly.empty ~f:(fun ~key ~data acc ->
      Map.add_multi acc ~key:(data.col, data.row) ~data:(key, data.behind))
  in
  Map.fold slots ~init:seen ~f:(fun ~key:_ ~data:members acc ->
    let sorted = List.sort members ~compare:(fun (_, a) (_, b) -> Int.compare a b) in
    let base = match sorted with (_, 0) :: _ -> 0 | _ -> 1 in
    List.foldi sorted ~init:acc ~f:(fun i acc (k, _) ->
      Map.update acc k ~f:(function
        | Some p -> { p with behind = base + i }
        | None -> assert false)))
;;

(* Faded means forgotten: once a node has been stale for the fade delay plus
   the 1.5 s fade itself, it is dropped from the canvas, as "forget stale"
   would. The store keeps it; only its place on screen goes. Fade 0 means
   never fade, so never forget. *)
let tick m (now, width) =
  let m = if m.viewport = width then m else { m with viewport = width } in
  if m.fade = 0
  then if Map.is_empty m.stale_since then m else { m with stale_since = String.Map.empty }
  else (
    let live = live_set m in
    let stale_since =
      Map.filter_mapi m.seen ~f:(fun ~key ~data:_ ->
        if Set.mem live key
        then None
        else Some (Option.value (Map.find m.stale_since key) ~default:now))
    in
    let limit = Float.of_int m.fade +. 1.5 in
    let expired =
      Map.filter stale_since ~f:(fun since -> Float.( >= ) (now -. since) limit)
    in
    if Map.is_empty expired && Map.equal Float.equal stale_since m.stale_since
    then m
    else (
      let seen =
        Map.filter_keys m.seen ~f:(fun k -> not (Map.mem expired k)) |> compact_stacks
      in
      { m with
        seen
      ; stale_since = Map.filter_keys stale_since ~f:(fun k -> not (Map.mem expired k))
      }))
;;

let fresh m prefix = prefix ^ Int.to_string m.next_id, { m with next_id = m.next_id + 1 }

let apply_action m (a : action) =
  match a with
  | Set_text (cid, kid, text) ->
    recompute
      { (map_cell m cid kid ~f:(fun k -> { k with text })) with focus = Some (cid, kid) }
  | Set_label (cid, kid, label) -> recompute (map_cell m cid kid ~f:(fun k -> { k with label }))
  | Add_cell cid ->
    let kid, m = fresh m "k" in
    recompute
      { (map_canvas m cid ~f:(fun c ->
           { c with cells = c.cells @ [ { Workspace.id = kid; label = ""; text = "" } ] }))
        with
        focus = Some (cid, kid)
      }
  | Remove_cell (cid, kid) ->
    recompute
      (map_canvas m cid ~f:(fun c ->
         { c with
           cells = List.filter c.cells ~f:(fun (k : Workspace.cell) -> not (String.equal k.id kid))
         }))
  | Add_canvas ->
    let cid, m = fresh m "canvas" in
    let kid, m = fresh m "k" in
    recompute
      { m with
        ws =
          m.ws
          @ [ { Workspace.id = cid
              ; name = cid
              ; context = []
              ; cells = [ { Workspace.id = kid; label = ""; text = "" } ]
              }
            ]
      }
  | Focus (cid, kid) ->
    let m =
      match m.editing with
      | Some (k, _) when key_equal k (cid, kid) -> m
      | _ -> commit_trail m
    in
    let editing =
      match m.editing with
      | Some _ -> m.editing
      | None -> Option.map (current_text m (cid, kid)) ~f:(fun h -> (cid, kid), h)
    in
    { m with focus = Some (cid, kid); editing; selected = Some (cell_key (cid, kid)) }
  | Blur (cid, kid) ->
    (match m.editing with
     | Some (k, _) when key_equal k (cid, kid) -> commit_trail m
     | _ -> m)
  | Restore (cid, kid, h) ->
    (match Store.get store h with
     | Some (Store.Text text) ->
       (* restoring is an edit like any other: the text it replaces goes on
          the trail *)
       let m = commit_trail m in
       let m =
         match current_text m (cid, kid) with
         | Some now -> { m with editing = Some ((cid, kid), now) }
         | None -> m
       in
       let m = recompute (map_cell m cid kid ~f:(fun k -> { k with text })) in
       commit_trail m
     | _ -> m)
  | Select s -> { m with selected = s }
  | Draft_name (cid, n) -> set_draft m cid (n, snd (draft m cid))
  | Draft_target (cid, t) -> set_draft m cid (fst (draft m cid), t)
  | Add_entry cid ->
    let name, target = draft m cid in
    let name = String.strip name in
    if String.is_empty name
    then { m with message = "an entry needs a name" }
    else (
      match parse_target m target with
      | Error e -> { m with message = e }
      | Ok entry ->
        let m =
          map_canvas m cid ~f:(fun c ->
            { c with
              context =
                List.Assoc.remove c.context name ~equal:String.equal @ [ name, entry ]
            })
        in
        recompute { (set_draft m cid ("", "")) with message = "" })
  | Remove_entry (cid, name) ->
    recompute
      (map_canvas m cid ~f:(fun c ->
         { c with context = List.Assoc.remove c.context name ~equal:String.equal }))
  | Pin_entry (cid, name) ->
    let m' =
      map_canvas m cid ~f:(fun c ->
        { c with
          context =
            List.map c.context ~f:(fun (n, e) ->
              if not (String.equal n name)
              then n, e
              else (
                match e with
                | Workspace.Cell (c2, k2) ->
                  (match chain_of m (c2, k2) with
                   | Some { link = Some (s, _); _ } when not s.failed ->
                     n, Workspace.Pinned s.output
                   | _ -> n, e)
                | _ -> n, e))
        })
    in
    recompute m'
  | Set_fade n -> { m with fade = Int.max 0 n }
  | Set_layout l -> recompute { m with layout = l }
  | Set_scope s -> { m with scope = s }
  | Set_versions v -> { m with versions = v }
  | Toggle_layer c ->
    { m with
      hidden =
        (if List.mem m.hidden c ~equal:Int.equal
         then List.filter m.hidden ~f:(fun x -> x <> c)
         else c :: m.hidden)
    }
  | Tick (now, width) -> tick m (now, width)
  | Forget_stale ->
    let live = live_set m in
    { m with
      seen = Map.filter_keys m.seen ~f:(Set.mem live) |> compact_stacks
    ; stale_since = String.Map.empty
    }
;;

let initial =
  recompute
    { ws = Seed.workspace
    ; chains = []
    ; ran = []
    ; gave_up = false
    ; bindings = []
    ; seen = String.Map.empty
    ; gen = 0
    ; selected = None
    ; focus = Some ("main", "a")
    ; editing = None
    ; lane_rows = []
    ; stale_since = String.Map.empty
    ; trail = []
    ; fade = 12
    ; layout = Layered
    ; scope = Session
    ; versions = Stacked
    ; viewport = 1600
    ; hidden = [ 1 ] (* the lossless cst converges nothing; one click away *)
    ; drafts = []
    ; message = ""
    ; next_id = 1
    }
;;

let layer_shown m col = not (List.mem m.hidden col ~equal:Int.equal)

let hash_shown m h =
  match column_of_hash h with
  | Some c -> layer_shown m c
  | None -> true
;;
