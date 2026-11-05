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
  ; fade : int (* seconds before a node no chain touches fades; 0 = never *)
  ; layout : layout
  ; scope : scope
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
  | Select of string option
  | Draft_name of string * string
  | Draft_target of string * string
  | Add_entry of string
  | Remove_entry of string * string
  | Pin_entry of string * string
  | Set_fade of int
  | Set_layout of layout
  | Set_scope of scope
  | Toggle_layer of int
  | Forget_stale
[@@deriving sexp, equal]

(* ---- levels as columns ------------------------------------------------ *)

let columns =
  [| "text"; "cst"; "syntax tree"; "named ast"; "erased ast"; "linked"; "value"; "bindings" |]
;;

let bindings_col = 7

(* Left to right on screen. Bindings sit just before linked: they are the
   other input to every link. *)
let display_order = [ 0; 1; 2; 3; 4; 7; 5; 6 ]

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
      { key = binding_key cv.id name; canvas = cv.id; name; entry; target; uses }))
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

let place ~layout ~gen (seen : placed String.Map.t) chains =
  let occupied =
    ref
      (Map.fold seen ~init:Set.Poly.empty ~f:(fun ~key:_ ~data acc ->
         Set.add acc (data.col, data.row)))
  in
  let free_row col from =
    let rec go r = if Set.mem !occupied (col, r) then go (r + 1) else r in
    go from
  in
  List.fold chains ~init:seen ~f:(fun seen ch ->
    let prev = ref 0 in
    List.fold (chain_nodes ch) ~init:seen ~f:(fun seen h ->
      match Map.find seen h with
      | Some p ->
        prev := p.row;
        seen
      | None ->
        (match column_of_hash h with
         | None -> seen
         | Some col ->
           let from =
             match layout with
             | Aligned -> !prev
             | Packed -> 0
           in
           let row = free_row col from in
           occupied := Set.add !occupied (col, row);
           prev := row;
           Map.set seen ~key:h ~data:{ col; row; born = gen })))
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
        | Aligned ->
          let first_use = List.find_map b.uses ~f:(fun (_, h, _) -> row_of h) in
          Option.value
            (Option.first_some first_use (Option.bind b.target ~f:row_of))
            ~default:0
      in
      let taken r =
        Map.exists seen ~f:(fun p -> p.col = bindings_col && p.row = r)
      in
      let rec free r = if taken r then free (r + 1) else r in
      Map.set seen ~key:b.key ~data:{ col = bindings_col; row = free anchor; born = gen }))
;;

let recompute m =
  let ran = Workspace.update engine m.ws in
  let chains = Workspace.chains engine in
  let ran_chains =
    List.filter_map ran ~f:(fun k -> Workspace.chain engine k)
  in
  let bindings = compute_bindings m.ws chains in
  let gen = m.gen + 1 in
  let seen = place ~layout:m.layout ~gen m.seen ran_chains in
  let seen = place_bindings ~layout:m.layout ~gen seen bindings in
  { m with chains; ran; gave_up = engine.gave_up; bindings; seen; gen }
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
  | Focus (cid, kid) -> { m with focus = Some (cid, kid) }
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
  | Set_layout l -> { m with layout = l }
  | Set_scope s -> { m with scope = s }
  | Toggle_layer c ->
    { m with
      hidden =
        (if List.mem m.hidden c ~equal:Int.equal
         then List.filter m.hidden ~f:(fun x -> x <> c)
         else c :: m.hidden)
    }
  | Forget_stale ->
    let live = live_set m in
    { m with seen = Map.filter_keys m.seen ~f:(Set.mem live) }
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
    ; fade = 12
    ; layout = Aligned
    ; scope = Session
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
