(* UI state and the actions that change it.

   The store and the incremental engine are global and mutable, as in p23;
   the model holds the workspace (editing-layer declarations), the chains the
   last run produced, and what is selected. *)
open! Core
open P25_substrate

let store = Store.create ()
let engine = Workspace.create store

type t =
  { ws : Workspace.t
  ; chains : Workspace.chain list
  ; ran : (string * string) list (* cells the last update re-ran *)
  ; gave_up : bool
  ; selected : (string * string) option (* the cell the detail pane shows *)
  ; sub : int list
      (* the selected subexpression of the selected cell: a path of child
         indices through its named AST (λ: 0; app: 0 1; if: 0 1 2) *)
  ; residual : string list (* worktrees showing only their external needs *)
  ; drafts : (string * (string * string)) list (* worktree -> (name, target) *)
  ; message : string
  ; next_id : int
  ; ladder : ladder (* the sharing ladder, recomputed with the chains *)
  ; ladder_scope : string option (* a worktree id; None = the whole workspace *)
  ; ladder_rows : Ladder.level list (* levels shown, in display order *)
  ; ladder_open : bool
  ; hover : hover option
  ; picked_class : (Ladder.level * string) option
      (* a class picked in the ladder: the inspector shows it instead of a cell *)
  }

and ladder =
  { columns : Workspace.chain list (* in ladder order *)
  ; marks : Ladder.mark list
  }

and hover =
  | Hover_class of Ladder.level * string
  | Hover_cell of string * string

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
  | Add_worktree
  | Select of string * string
  | Select_sub of string * string * int list
  | Toggle_residual of string
  | Draft_name of string * string
  | Draft_target of string * string
  | Add_entry of string
  | Remove_entry of string * string
  | Pin_entry of string * string
  | Ladder_scope of string option
  | Ladder_row of int (* toggle a level, by index into Ladder.all *)
  | Ladder_open of bool
  | Hover_class of int * string (* level index, class hash *)
  | Hover_cell of string * string
  | Unhover
  | Pick_class of int * string
[@@deriving sexp, equal]

let level_index l =
  fst (List.findi_exn Ladder.all ~f:(fun _ l' -> Poly.equal l l'))
;;

let level_of_index i = List.nth_exn Ladder.all i

let key_equal (a1, b1) (a2, b2) = String.equal a1 a2 && String.equal b1 b2

(* The ladder over the chains in scope. Ordering searches column orders, so
   it is computed here, once per update, not on every render. *)
let relayout m =
  let chains =
    match m.ladder_scope with
    | None -> m.chains
    | Some cid ->
      List.filter m.chains ~f:(fun (ch : Workspace.chain) -> String.equal ch.canvas_id cid)
  in
  let columns = Ladder.order store chains m.ladder_rows in
  { m with ladder = { columns; marks = Ladder.marks store m.ws columns m.ladder_rows } }
;;

let recompute m =
  let ran = Workspace.update engine m.ws in
  relayout { m with ran; gave_up = engine.gave_up; chains = Workspace.chains engine }
;;

let chain_of _m k = Workspace.chain engine k
let reran m k = List.mem m.ran k ~equal:key_equal

(* ---- reading the store ------------------------------------------------- *)

let obj h = Store.get store h

let named_of (ch : Workspace.chain) =
  match ch.named with
  | Some s ->
    (match obj s.output with
     | Some (Store.Named n) -> Some n
     | _ -> None)
  | None -> None
;;

let esummary_of (ch : Workspace.chain) =
  match ch.esummary with
  | Some s ->
    (match obj s.output with
     | Some (Store.Esummary e) -> Some e
     | _ -> None)
  | None -> None
;;

let linked_obj (ch : Workspace.chain) =
  match Workspace.linked_of ch with
  | Some h ->
    (match obj h with
     | Some (Store.Linked l) -> Some (h, l)
     | _ -> None)
  | None -> None
;;

(* The annotated tree: every subexpression with its e-summary. *)
let annotated (ch : Workspace.chain) = Option.map (named_of ch) ~f:Esummary.annotate

(* How many cells in the workspace share this object (at its level). *)
let sharers m (level : Workspace.chain -> string option) h =
  List.count m.chains ~f:(fun ch ->
    match level ch with
    | Some h' -> String.equal h h'
    | None -> false)
;;

let step_out (s : Pipeline.step option) = Option.map s ~f:(fun s -> s.output)

(* The path to the deepest leaf, leftmost on ties: the default
   subexpression, so the strip shows the build-up from a leaf to the whole
   term, as Fig. 1's panels b-e do. *)
let default_sub (n : Esummary.node) =
  let rec go (n : Esummary.node) =
    match n.kids with
    | [] -> 0, []
    | kids ->
      List.foldi kids ~init:(-1, []) ~f:(fun i (bd, bp) k ->
        let d, p = go k in
        if d + 1 > bd then d + 1, i :: p else bd, bp)
  in
  snd (go n)
;;

let rec sub_node (n : Esummary.node) = function
  | [] -> Some n
  | i :: rest -> Option.bind (List.nth n.kids i) ~f:(fun k -> sub_node k rest)
;;

(* ---- editing ----------------------------------------------------------- *)

let map_canvas m cid ~f =
  { m with
    ws =
      List.map m.ws ~f:(fun (c : Workspace.canvas) -> if String.equal c.id cid then f c else c)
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

let set_draft m cid d = { m with drafts = List.Assoc.add m.drafts cid d ~equal:String.equal }

(* The target mini-syntax for a new context entry, as in p23:
     worktree/cell   live: whatever that cell currently links to
     #prefix         pinned: an exact linked term already in the store
     ?y              rename: leave it free as y *)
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
       | None -> Error ("no worktree " ^ cn)
       | Some c ->
         (match
            List.find c.cells ~f:(fun (k : Workspace.cell) ->
              String.equal k.id kn || String.equal k.label kn)
          with
          | None -> Error ("no cell " ^ kn ^ " in " ^ c.name)
          | Some k -> Ok (Workspace.Cell (c.id, k.id))))
    | None -> Error "target is worktree/cell, #hash or ?name")
;;

let fresh m prefix = prefix ^ Int.to_string m.next_id, { m with next_id = m.next_id + 1 }

(* Keep the selected subexpression only while it still exists. *)
let select_cell m k =
  let sub =
    match Option.bind (chain_of m k) ~f:annotated with
    | Some n -> default_sub n
    | None -> []
  in
  { m with selected = Some k; sub }
;;

let check_sub m =
  match m.selected with
  | None -> m
  | Some k ->
    (match Option.bind (chain_of m k) ~f:annotated with
     | Some n when Option.is_some (sub_node n m.sub) -> m
     | Some n -> { m with sub = default_sub n }
     | None -> { m with sub = [] })
;;

let apply_action m (a : action) =
  match a with
  | Set_text (cid, kid, text) ->
    let m = recompute (map_cell m cid kid ~f:(fun k -> { k with text })) in
    if Option.equal key_equal m.selected (Some (cid, kid))
    then check_sub m
    else select_cell m (cid, kid)
  | Set_label (cid, kid, label) -> recompute (map_cell m cid kid ~f:(fun k -> { k with label }))
  | Add_cell cid ->
    let kid, m = fresh m "k" in
    recompute
      (map_canvas m cid ~f:(fun c ->
         { c with cells = c.cells @ [ { Workspace.id = kid; label = ""; text = "" } ] }))
    |> fun m -> { m with selected = Some (cid, kid); sub = [] }
  | Remove_cell (cid, kid) ->
    let m =
      recompute
        (map_canvas m cid ~f:(fun c ->
           { c with
             cells =
               List.filter c.cells ~f:(fun (k : Workspace.cell) -> not (String.equal k.id kid))
           }))
    in
    if Option.equal key_equal m.selected (Some (cid, kid))
    then { m with selected = None; sub = [] }
    else m
  | Add_worktree ->
    let cid, m = fresh m "wt" in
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
  | Select (cid, kid) ->
    let m = { m with picked_class = None } in
    if Option.equal key_equal m.selected (Some (cid, kid)) then m else select_cell m (cid, kid)
  | Select_sub (cid, kid, path) ->
    { m with selected = Some (cid, kid); sub = path; picked_class = None }
  | Ladder_scope s -> relayout { m with ladder_scope = s }
  | Ladder_row i ->
    let l = level_of_index i in
    let rows =
      if List.mem m.ladder_rows l ~equal:Poly.equal
      then List.filter m.ladder_rows ~f:(fun l' -> not (Poly.equal l l'))
      else List.filter Ladder.all ~f:(fun l' -> Poly.equal l l' || List.mem m.ladder_rows l' ~equal:Poly.equal)
    in
    relayout { m with ladder_rows = rows }
  | Ladder_open b -> { m with ladder_open = b }
  | Hover_class (i, h) -> { m with hover = Some (Hover_class (level_of_index i, h)) }
  | Hover_cell (c, k) -> { m with hover = Some (Hover_cell (c, k)) }
  | Unhover -> { m with hover = None }
  | Pick_class (i, h) -> { m with picked_class = Some (level_of_index i, h) }
  | Toggle_residual cid ->
    { m with
      residual =
        (if List.mem m.residual cid ~equal:String.equal
         then List.filter m.residual ~f:(fun c -> not (String.equal c cid))
         else cid :: m.residual)
    }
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
              context = List.Assoc.remove c.context name ~equal:String.equal @ [ name, entry ]
            })
        in
        recompute { (set_draft m cid ("", "")) with message = "" })
  | Remove_entry (cid, name) ->
    recompute
      (map_canvas m cid ~f:(fun c ->
         { c with context = List.Assoc.remove c.context name ~equal:String.equal }))
  | Pin_entry (cid, name) ->
    recompute
      (map_canvas m cid ~f:(fun c ->
         { c with
           context =
             List.map c.context ~f:(fun (n, e) ->
               if not (String.equal n name)
               then n, e
               else (
                 match e with
                 | Workspace.Cell (c2, k2) ->
                   (match Option.bind (chain_of m (c2, k2)) ~f:Workspace.linked_of with
                    | Some h -> n, Workspace.Pinned h
                    | None -> n, e)
                 | _ -> n, e))
         }))
;;

let initial =
  recompute
    { ws = Seed.workspace
    ; chains = []
    ; ran = []
    ; gave_up = false
    ; selected = None
    ; sub = []
    ; residual = []
    ; drafts = []
    ; message = ""
    ; next_id = 1
    ; ladder = { columns = []; marks = [] }
    ; ladder_scope = None
    ; ladder_rows = Ladder.[ Named; Esummary; Structure; Varmap; Linked; Value ]
    ; ladder_open = true
    ; hover = None
    ; picked_class = None
    }
  |> fun m -> select_cell m ("fig1", "paper")
;;

(* Is this cell lit by the current hover (a class or a column)? *)
let lit m (key : string * string) =
  match m.hover with
  | None -> false
  | Some (Hover_cell (c, k)) -> key_equal key (c, k)
  | Some (Hover_class (l, h)) ->
    (match chain_of m key with
     | Some ch -> Option.equal String.equal (Ladder.get store ch l) (Some h)
     | None -> false)
;;
