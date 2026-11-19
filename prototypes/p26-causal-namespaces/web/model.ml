(* UI state and the actions that change it.

   The store is global and append-only, as in p23. The model holds the
   working trees (editing-layer state: drafts and heads) and what the views
   are looking at. Three things are shared by every view:

   - the cursor: one commit of the current tree's root history (or the
     working state), which the tree view, the diff, the store view and the
     inspector all read;
   - the focused name: a path in the current tree, highlighted wherever it
     appears, and shown over time in the inspector;
   - the selected object: a store hash, shown in the inspector. *)
open! Core
open P26_substrate

let store = Store.create ()

type view =
  | Timeline
  | Tree
  | Graph
  | Compare
[@@deriving sexp, equal]

(* The workbench: a row of editor groups, each a strip of tabs. A term tab
   names a working tree and a path in its draft; a view tab is one of the
   centre views (each open at most once). *)
type tab =
  | Term of string * string list
  | View of view
[@@deriving sexp, equal]

type group =
  { tabs : tab list
  ; active : int
  }
[@@deriving sexp, equal]

type t =
  { wts : Working.t list
  ; current : string (* working tree id *)
  ; path : string list (* the directory the timeline looks at *)
  ; level : int (* index into Translate.levels *)
  ; groups : group list (* left to right, never empty *)
  ; active_group : int
  ; draft_folded : String.Set.t (* explorer directories folded shut, by tree:path *)
  ; history_open : bool (* term tabs show the name's history *)
  ; cursor : string option (* a root commit (text causal); None = latest *)
  ; against : string option
      (* the root commit the cursor's changes are measured from; None = its parent *)
  ; focus : string list option (* a name path in the current tree *)
  ; selected : string option (* a store hash *)
  ; hover : string option (* a store hash, in the graph *)
  ; expanded : String.Set.t
      (* references opened in place, by location: a view-specific prefix and the hash *)
  ; inspector : bool (* the right-hand pane is open *)
  ; compact : bool (* summaries on one line, truncated, instead of in full *)
  ; folded : String.Set.t (* timeline directory rows folded shut, by tree:path *)
  ; msg : string
  ; adding : (string * string) list (* tree:dir -> what is typed in its add box *)
  ; renaming : (string list * string) option
  ; new_name : string
  ; new_shape : string
  ; show_diff : bool
  ; changes_only : bool
  ; levels_as_rows : bool
  ; g_all : bool (* the store view draws everything, not a neighbourhood *)
  ; g_trees : string list
  ; g_history : bool
  ; g_translations : bool
  ; g_levels : int list
  ; cmp : string * string
  ; next_id : int
  ; note : string
  }

module Model = struct
  type nonrec t = t

  let sexp_of_t (_ : t) = Sexp.Atom "<model>"
  let t_of_sexp (_ : Sexp.t) : t = failwith "Model.t_of_sexp"
  let equal = phys_equal
end

type action =
  | Switch of string
  | New_name of string
  | New_shape of string
  | Create
  | Delete of string
  | Set_text of string list * string
  | Remove of string list
  | Restore of string list (* put a removed entry back from the head *)
  | Adding of string list * string
  | Add_term of string list
  | Add_dir of string list
  | Rename_start of string list
  | Rename_text of string
  | Rename_done
  | Rename_cancel
  | Msg of string
  | Commit
  | Checkout of string list * string (* path, text namespace or causal *)
  | Discard
  | Go of string list
  | Level of int
  | Open_view of view
  | Activate of int * int (* group, tab *)
  | Activate_group of int
  | Close of int * int
  | Close_group of int
  | Move_tab of int * int * bool (* group, tab, to the right *)
  | Split of int
  | Fold_draft of string list
  | History of bool
  | Cursor of string option
  | Against of string option (* compare the cursor with this commit; None = its parent *)
  | Step of int (* move the cursor: -1 older, +1 newer *)
  | Focus of string list option
  | Pick of string list * string (* focus a name and select an object *)
  | Select of string option
  | Hover of string option
  | Toggle of string (* open or close a reference in place *)
  | Collapse_all
  | Inspector of bool
  | Compact of bool
  | Fold of string list (* fold or unfold a directory row in the timeline *)
  | Show_diff of bool
  | Changes_only of bool
  | Levels_as_rows of bool
  | G_all of bool
  | G_tree of string
  | G_history of bool
  | G_translations of bool
  | G_level of int
  | Cmp_a of string
  | Cmp_b of string
[@@deriving sexp, equal]

let levels = Translate.levels
let level_of_index i = List.nth_exn levels i
let level_names = List.map levels ~f:(function
  | Store.L_text -> "text"
  | Store.L_cst -> "cst"
  | Store.L_stree -> "syntax tree"
  | Store.L_named -> "named"
  | Store.L_linked -> "linked"
  | Store.L_value -> "value"
  | l -> Store.level_name l)
;;

let level_count = List.length levels
let all_level_indices = List.range 0 level_count

let level_index l =
  Option.value_map (List.findi levels ~f:(fun _ l' -> Poly.equal l l')) ~default:0 ~f:fst
;;

(* one CSS class per level, so colour means "which level" everywhere *)
let level_cls_of_level = function
  | Store.L_text -> "lv-text"
  | Store.L_cst -> "lv-cst"
  | Store.L_stree -> "lv-stree"
  | Store.L_named -> "lv-named"
  | Store.L_linked | Store.L_erased -> "lv-linked"
  | Store.L_value -> "lv-value"
  | _ -> "lv-other"
;;

let level_cls i = level_cls_of_level (List.nth_exn levels i)

let initial =
  (* drafts read back from their heads, so their order is the namespace's *)
  let wts =
    List.map (Seed.workspace store) ~f:(fun (w : Working.t) -> Working.checkout store w w.head)
  in
  let ids = List.map wts ~f:(fun (w : Working.t) -> w.id) in
  { wts
  ; current = List.hd_exn ids
  ; path = []
  ; level = level_count - 1
  ; groups =
      [ { tabs = [ Term (List.hd_exn ids, [ "main" ]) ]; active = 0 }
      ; { tabs = [ View Timeline ]; active = 0 }
      ]
  ; active_group = 0
  ; draft_folded = String.Set.empty
  ; history_open = true
  ; cursor = None
  ; against = None
  ; focus = Some [ "main" ]
  ; selected = None
  ; hover = None
  ; expanded = String.Set.empty
  ; inspector = false
  ; compact = false
  ; folded = String.Set.empty
  ; msg = ""
  ; adding = []
  ; renaming = None
  ; new_name = ""
  ; new_shape = "nested"
  ; show_diff = true
  ; changes_only = false
  ; levels_as_rows = false
  ; g_all = false
  ; g_trees = [ List.hd_exn ids ]
  ; g_history = false
  ; g_translations = true
  ; g_levels = [ 0; 3; 4; 5 ] (* text, named, linked, value *)
  ; cmp = List.nth_exn ids 0, List.nth_exn ids 1
  ; next_id = 1
  ; note = ""
  }
;;

let current m = List.find_exn m.wts ~f:(fun (w : Working.t) -> String.equal w.id m.current)
let find m id = List.find m.wts ~f:(fun (w : Working.t) -> String.equal w.id id)

let replace m (w : Working.t) =
  { m with
    wts =
      List.map m.wts ~f:(fun (w' : Working.t) -> if String.equal w'.id w.id then w else w')
  }
;;

let path_key p = String.concat ~sep:"/" p

let valid_name s =
  (not (String.is_empty s))
  && Char.is_alpha s.[0]
  && String.for_all s ~f:(fun c -> Char.is_alphanum c || Char.equal c '_' || Char.equal c '\'')
;;

let rec dir_at (d : Working.draft) = function
  | [] -> Some d
  | k :: rest ->
    (match List.Assoc.find d k ~equal:String.equal with
     | Some (Working.Dir sub) -> dir_at sub rest
     | _ -> None)
;;

let item_at (d : Working.draft) p =
  match List.rev p with
  | [] -> None
  | n :: rdir -> Option.bind (dir_at d (List.rev rdir)) ~f:(fun d -> List.Assoc.find d n ~equal:String.equal)
;;

let edit_draft m f =
  let w = current m in
  replace m { w with draft = f w.draft }
;;

let add_key m dir = m.current ^ ":" ^ path_key dir

(* The working state as a commit would build it, in the tree's own shape,
   without moving the head. Equal to the head when nothing changed. *)
let working_head_of (w : Working.t) =
  if Working.dirty store w then (Working.commit store w "(working)").head else w.head
;;

let working_head m = working_head_of (current m)

(* The root commits, oldest first; for a plain tree, its one snapshot. *)
let root_history_of (w : Working.t) =
  match Store.get_causal store w.head with
  | Some _ -> List.map (Translate.history store w.head) ~f:(fun (id, _, msg) -> id, msg)
  | None -> [ w.head, "snapshot" ]
;;

let root_history m = root_history_of (current m)
let is_dirty m = Working.dirty store (current m)

(* What the cursor points at: a root commit, or the working state. *)
let cursor_root m =
  match m.cursor with
  | Some h -> h
  | None -> working_head m
;;

let cursor_is_working m = Option.is_none m.cursor && is_dirty m

let step m d =
  let ids = List.map (root_history m) ~f:fst in
  let n = List.length ids in
  (* positions: 0..n-1 commits, n = working/latest *)
  let last = if is_dirty m then n else n - 1 in
  let pos =
    match m.cursor with
    | None -> last
    | Some h ->
      Option.value_map (List.findi ids ~f:(fun _ x -> String.equal x h)) ~default:last ~f:fst
  in
  let pos = Int.clamp_exn (pos + d) ~min:0 ~max:(Int.max 0 last) in
  if pos >= n || (pos = n - 1 && not (is_dirty m)) then None else Some (List.nth_exn ids pos)
;;

let rec prefix_of a b =
  match a, b with
  | [], _ -> true
  | x :: a, y :: b -> String.equal x y && prefix_of a b
  | _ -> false
;;


(* ---- the workbench ------------------------------------------------------ *)

let switch_tree m id =
  if String.equal id m.current
  then m
  else
    { m with
      current = id
    ; path = []
    ; cursor = None
    ; against = None
    ; focus = None
    ; renaming = None
    ; note = ""
    }
;;

let group_at m g = List.nth m.groups g

let active_tab_of (g : group) = List.nth g.tabs g.active

let active_tab m = Option.bind (group_at m m.active_group) ~f:active_tab_of

(* After the active tab changes: a term tab makes its tree current and its
   name the focus. A view tab leaves both alone, so the last term stays
   highlighted while you look at the timeline. *)
let sync m =
  let g = Int.clamp_exn m.active_group ~min:0 ~max:(List.length m.groups - 1) in
  let m = { m with active_group = g } in
  match active_tab m with
  | Some (Term (tid, p)) ->
    let m = switch_tree m tid in
    { m with focus = Some p }
  | _ -> m
;;

let set_group m gi f = { m with groups = List.mapi m.groups ~f:(fun i g -> if i = gi then f g else g) }

let find_tab m t =
  List.find_mapi m.groups ~f:(fun gi g ->
    Option.map (List.findi g.tabs ~f:(fun _ t' -> equal_tab t t')) ~f:(fun (ti, _) -> gi, ti))
;;

let activate m gi ti = sync { (set_group m gi (fun g -> { g with active = ti })) with active_group = gi }

let append m gi t =
  let m = set_group m gi (fun g -> { tabs = g.tabs @ [ t ]; active = List.length g.tabs }) in
  sync { m with active_group = gi }
;;

let is_term = function
  | Term _ -> true
  | View _ -> false
;;

(* Where a term opens: the active group if it is showing a term; otherwise
   the nearest group that holds a term, else the nearest neighbour, so the
   view you clicked from stays on screen beside it. *)
let term_target m =
  let ag = m.active_group in
  match active_tab m with
  | Some (Term _) | None -> ag
  | Some (View _) ->
    let others =
      List.filter_mapi m.groups ~f:(fun i g -> if i = ag then None else Some (abs (i - ag), i, g))
      |> List.sort ~compare:(fun (d, i, _) (d', i', _) -> [%compare: int * int] (d, -i) (d', -i'))
    in
    (match List.find others ~f:(fun (_, _, g) -> List.exists g.tabs ~f:is_term) with
     | Some (_, i, _) -> i
     | None ->
       (match others with
        | (_, i, _) :: _ -> i
        | [] -> ag))
;;

let open_tab m t ~target =
  match find_tab m t with
  | Some (gi, ti) -> activate m gi ti
  | None -> append m (target m) t
;;

let open_term m p = open_tab m (Term (m.current, p)) ~target:term_target
let open_view m v = open_tab m (View v) ~target:(fun m -> m.active_group)

let drop_empty_groups m =
  let groups = List.filter m.groups ~f:(fun g -> not (List.is_empty g.tabs)) in
  if List.is_empty groups
  then { m with groups = [ { tabs = []; active = 0 } ]; active_group = 0 }
  else (
    (* keep the active group pointing at the same group, or its left neighbour *)
    let before = List.take m.groups m.active_group in
    let removed_before = List.count before ~f:(fun g -> List.is_empty g.tabs) in
    { m with groups; active_group = Int.max 0 (m.active_group - removed_before) })
;;

let remove_tab m gi ti =
  let m =
    set_group m gi (fun g ->
      let tabs = List.filteri g.tabs ~f:(fun i _ -> i <> ti) in
      let active = if g.active > ti || g.active >= List.length tabs then Int.max 0 (g.active - 1) else g.active in
      { tabs; active })
  in
  m
;;

let close m gi ti =
  let only_group = List.length m.groups = 1 in
  let m = remove_tab m gi ti in
  sync (if only_group then m else drop_empty_groups m)
;;

let insert_group m at g =
  let before, after = List.split_n m.groups at in
  { m with groups = before @ [ g ] @ after }
;;

let move_tab m gi ti right =
  match Option.bind (group_at m gi) ~f:(fun g -> List.nth g.tabs ti) with
  | None -> m
  | Some t ->
    let n = List.length m.groups in
    if (not right) && gi = 0
    then (
      (* moving left from the first group makes a new group on the left *)
      let m = remove_tab m gi ti in
      let m = insert_group m 0 { tabs = [ t ]; active = 0 } in
      sync (drop_empty_groups { m with active_group = 0 }))
    else if right && gi = n - 1
    then (
      let m = remove_tab m gi ti in
      let m = insert_group m n { tabs = [ t ]; active = 0 } in
      sync (drop_empty_groups { m with active_group = n }))
    else (
      let dst = if right then gi + 1 else gi - 1 in
      let m = remove_tab m gi ti in
      let m = set_group m dst (fun g -> { tabs = g.tabs @ [ t ]; active = List.length g.tabs }) in
      sync (drop_empty_groups { m with active_group = dst }))
;;

(* split: the active tab moves to a new group on the right; with a single tab,
   the new group starts empty *)
let split m gi =
  match group_at m gi with
  | None -> m
  | Some g when List.length g.tabs >= 2 ->
    let t = List.nth_exn g.tabs g.active in
    let m = remove_tab m gi g.active in
    sync { (insert_group m (gi + 1) { tabs = [ t ]; active = 0 }) with active_group = gi + 1 }
  | Some _ -> { (insert_group m (gi + 1) { tabs = []; active = 0 }) with active_group = gi + 1 }
;;

(* tabs follow renames and disappear with their tree *)
let rename_tabs m tid p p' =
  let rewrite q = if prefix_of p q then p' @ List.drop q (List.length p) else q in
  { m with
    groups =
      List.map m.groups ~f:(fun g ->
        { g with
          tabs =
            List.map g.tabs ~f:(function
              | Term (t, q) when String.equal t tid -> Term (t, rewrite q)
              | t -> t)
        })
  }
;;

let drop_tree_tabs m tid =
  let m =
    { m with
      groups =
        List.map m.groups ~f:(fun g ->
          let keep = function
            | Term (t, _) -> not (String.equal t tid)
            | View _ -> true
          in
          let tabs = List.filter g.tabs ~f:keep in
          { tabs; active = Int.min g.active (Int.max 0 (List.length tabs - 1)) })
    }
  in
  sync (if List.length m.groups > 1 then drop_empty_groups m else m)
;;

(* "name = expr" adds a term with that source; a bare name adds an empty one. *)
let parse_add s =
  match String.lsplit2 s ~on:'=' with
  | Some (n, src) -> String.strip n, String.strip src
  | None -> String.strip s, ""
;;

let add_item m dir make =
  let key = add_key m dir in
  let typed = Option.value (List.Assoc.find m.adding key ~equal:String.equal) ~default:"" in
  let name, src = parse_add typed in
  let w = current m in
  let exists =
    match dir_at w.draft dir with
    | Some d -> List.Assoc.mem d name ~equal:String.equal
    | None -> true
  in
  if not (valid_name name)
  then { m with note = sprintf "%S is not a name (letters, digits, _ and ')" name }
  else if exists
  then { m with note = sprintf "%s already exists here" name }
  else (
    let m = edit_draft m (fun d -> Working.add d (dir @ [ name ]) (make src)) in
    { m with
      adding = List.Assoc.remove m.adding key ~equal:String.equal
    ; note = ""
    }
    |> fun m -> open_term m (dir @ [ name ]))
;;

let apply_action m a =
  match a with
  | Switch id -> switch_tree m id
  | New_name s -> { m with new_name = s }
  | New_shape s -> { m with new_shape = s }
  | Create ->
    let m = { m with focus = None } in
    let name = if String.is_empty m.new_name then sprintf "tree %d" m.next_id else m.new_name in
    let shape = Option.value (Working.shape_of_string m.new_shape) ~default:Working.Nested in
    let id = sprintf "w%d" m.next_id in
    let w = Working.create store ~id ~name shape in
    { m with
      wts = m.wts @ [ w ]
    ; current = id
    ; path = []
    ; cursor = None
    ; focus = None
    ; new_name = ""
    ; next_id = m.next_id + 1
    ; g_trees = m.g_trees @ [ id ]
    }
  | Delete id ->
    let wts = List.filter m.wts ~f:(fun (w : Working.t) -> not (String.equal w.id id)) in
    if List.is_empty wts
    then m
    else
      drop_tree_tabs
        { (if String.equal m.current id then switch_tree m (List.hd_exn wts).id else m) with
          wts
        ; g_trees = List.filter m.g_trees ~f:(fun t -> not (String.equal t id))
        }
        id
  | Set_text (p, s) -> { (edit_draft m (fun d -> Working.set_text d p s)) with cursor = None }
  | Remove p ->
    { (edit_draft m (fun d -> Working.remove d p)) with cursor = None }
  | Restore p ->
    let w = current m in
    (match item_at (Working.draft_of store w.head) p with
     | Some it -> { (edit_draft m (fun d -> Working.add d p it)) with cursor = None }
     | None -> m)
  | Adding (dir, s) ->
    let key = add_key m dir in
    { m with adding = List.Assoc.add m.adding key s ~equal:String.equal }
  | Add_term dir -> { (add_item m dir (fun src -> Working.Text src)) with cursor = None }
  | Add_dir dir -> { (add_item m dir (fun _ -> Working.Dir [])) with cursor = None }
  | Rename_start p ->
    { m with renaming = Some (p, Option.value (List.last p) ~default:"") }
  | Rename_text s ->
    (match m.renaming with
     | Some (p, _) -> { m with renaming = Some (p, s) }
     | None -> m)
  | Rename_cancel -> { m with renaming = None }
  | Rename_done ->
    (match m.renaming with
     | None -> m
     | Some (p, s) ->
       let s = String.strip s in
       let dir = List.drop_last_exn p in
       let w = current m in
       let taken =
         match dir_at w.draft dir with
         | Some d -> List.Assoc.mem d s ~equal:String.equal
         | None -> true
       in
       if String.equal s (List.last_exn p)
       then { m with renaming = None }
       else if not (valid_name s)
       then { m with note = sprintf "%S is not a name" s }
       else if taken
       then { m with note = sprintf "%s already exists here" s }
       else (
         let m = edit_draft m (fun d -> Working.rename_at d p s) in
         let m = rename_tabs m m.current p (dir @ [ s ]) in
         let focus =
           Option.map m.focus ~f:(fun f -> if prefix_of p f then dir @ [ s ] @ List.drop f (List.length p) else f)
         in
         { m with renaming = None; note = ""; cursor = None; focus }))
  | Msg s -> { m with msg = s }
  | Commit ->
    let w = current m in
    if not (Working.dirty store w)
    then { m with note = "nothing to commit" }
    else (
      let msg = if String.is_empty m.msg then "edit" else m.msg in
      let w' = Working.commit store w msg in
      { (replace m w') with msg = ""; note = ""; cursor = None })
  | Checkout (p, h) ->
    let note =
      sprintf "checked out #%s into %s" (String.prefix h 6)
        (if List.is_empty p then "the root" else path_key p ^ "/")
    in
    let m =
      if List.is_empty p
      then replace m (Working.checkout store (current m) h)
      else
        edit_draft m (fun d ->
          Working.update_at d p (fun _ -> Some (Working.Dir (Working.draft_of store h))))
    in
    { m with note; cursor = None }
  | Discard ->
    let w = current m in
    let w' = Working.checkout store w w.head in
    { (replace m w') with note = ""; cursor = None; renaming = None }
  | Go p -> { m with path = p }
  | Level i -> { m with level = i }
  | Open_view v -> open_view m v
  | Activate (g, t) -> activate m g t
  | Activate_group g ->
    if g = m.active_group
    then m
    else (
      match group_at m g with
      | Some gr -> activate m g gr.active
      | None -> m)
  | Close (g, t) -> close m g t
  | Close_group g ->
    if List.length m.groups <= 1
    then m
    else sync (drop_empty_groups (set_group m g (fun _ -> { tabs = []; active = 0 })))
  | Move_tab (g, t, right) -> move_tab m g t right
  | Split g -> split m g
  | Fold_draft p ->
    let k = m.current ^ ":" ^ path_key p in
    { m with
      draft_folded =
        (if Set.mem m.draft_folded k then Set.remove m.draft_folded k else Set.add m.draft_folded k)
    }
  | History b -> { m with history_open = b }
  | Cursor c -> { m with cursor = c }
  | Against a -> { m with against = a; show_diff = true }
  | Step d -> { m with cursor = step m d }
  | Focus (Some p) -> open_term m p
  | Focus None -> m
  | Pick (p, h) -> { (open_term m p) with selected = Some h }
  | Select h -> { m with selected = h }
  | Hover h -> { m with hover = h }
  | Toggle k ->
    { m with
      expanded = (if Set.mem m.expanded k then Set.remove m.expanded k else Set.add m.expanded k)
    }
  | Collapse_all -> { m with expanded = String.Set.empty }
  | Inspector b -> { m with inspector = b }
  | Compact b -> { m with compact = b }
  | Fold p ->
    let k = m.current ^ ":" ^ path_key p in
    { m with folded = (if Set.mem m.folded k then Set.remove m.folded k else Set.add m.folded k) }
  | Show_diff b -> { m with show_diff = b }
  | Changes_only b -> { m with changes_only = b }
  | Levels_as_rows b -> { m with levels_as_rows = b }
  | G_all b -> { m with g_all = b }
  | G_tree id ->
    { m with
      g_trees =
        (if List.mem m.g_trees id ~equal:String.equal
         then List.filter m.g_trees ~f:(fun t -> not (String.equal t id))
         else m.g_trees @ [ id ])
    }
  | G_history b -> { m with g_history = b }
  | G_translations b -> { m with g_translations = b }
  | G_level i ->
    { m with
      g_levels =
        (if List.mem m.g_levels i ~equal:Int.equal
         then List.filter m.g_levels ~f:(fun j -> j <> i)
         else List.sort (i :: m.g_levels) ~compare:Int.compare)
    }
  | Cmp_a id -> { m with cmp = id, snd m.cmp }
  | Cmp_b id -> { m with cmp = fst m.cmp, id }
;;

(* ---- queries the views share ------------------------------------------- *)

let get h = Store.get store h
let is_failure h = Store.is_failure store h

let level_of_hash h =
  match get h with
  | Some o -> Some (Store.level_of o)
  | None -> None
;;

let level_class h =
  match level_of_hash h with
  | Some l -> level_cls_of_level l
  | None -> "lv-other"
;;

let short_show h =
  match get h with
  | Some o -> Store.show_obj o
  | None -> "?"
;;

let failure_msg h =
  match get h with
  | Some (Store.Failure (_, msg)) -> Some msg
  | _ -> None
;;

(* The term at a name path, at a level, in a text root (namespace or causal). *)
let term_at_level level root p = Translate.term_at store (Translate.at store level root) p

let focused m p =
  match m.focus with
  | Some f -> List.equal String.equal f p
  | None -> false
;;

(* The root commit a timeline column belongs to. Rooted columns are root
   commits already; a nested path's own causal maps to the first root commit
   that holds it. *)
let root_commit_for m (c : Translate.column) =
  let roots = root_history m in
  if List.exists roots ~f:(fun (id, _) -> String.equal id c.id)
  then Some c.id
  else
    List.find_map roots ~f:(fun (id, _) ->
      match Translate.descend store id m.path with
      | Some h when String.equal h c.id -> Some id
      | _ -> None)
;;

(* A free name a term still needs, explained against the draft it sits in.
   Scope is downward only, so a qualified name into a directory that exists
   but lacks the entry is almost certainly a typo. *)
let explain_free (d : Working.draft) (dir : string list) (x : string) =
  match String.rsplit2 x ~on:'/' with
  | Some (q, n) ->
    let qp = String.split q ~on:'/' in
    (match dir_at d (dir @ qp) with
     | None -> sprintf "no directory %s/ here" q
     | Some sub ->
       if List.Assoc.mem sub n ~equal:String.equal
       then sprintf "%s is free inside %s/" x q
       else sprintf "%s/ has no %s" q n)
  | None ->
    let rec find_all prefix (d : Working.draft) =
      List.concat_map d ~f:(fun (k, it) ->
        match (it : Working.item) with
        | Text _ when String.equal k x -> [ prefix @ [ k ] ]
        | Dir sub -> find_all (prefix @ [ k ]) sub
        | _ -> [])
    in
    let here = Option.value (dir_at d dir) ~default:[] in
    (match find_all [] here with
     | p :: _ -> sprintf "%s is free; did you mean %s?" x (path_key p)
     | [] -> sprintf "%s is free; whoever uses this fills it" x)
;;

(* A timeline column, re-read at a level. Columns are always computed at
   text, so they line up across levels. A column's id is either the path's
   own causal (nested; or the root) or a root commit the path is projected
   from (rooted). *)
let ns_at level path (c : Translate.column) =
  let id' = Translate.at store level c.id in
  let own = Option.equal String.equal c.ns (Translate.ns_of store c.id) in
  if own
  then Translate.ns_of store id'
  else Option.bind (Translate.descend store id' path) ~f:(Translate.ns_of store)
;;

(* Temporary commits built for the working column: present in the store but
   not part of any history. Views that scan the store skip them. *)
let is_scratch h =
  match Store.get_causal store h with
  | Some (Causal.Commit { msg = "(working)"; _ }) -> true
  | _ -> false
;;

let is_folded m p = Set.mem m.folded (m.current ^ ":" ^ path_key p)

(* "3 · step = 2" for a root commit of the current tree *)
let commit_label m id =
  match List.findi (root_history m) ~f:(fun _ (x, _) -> String.equal x id) with
  | Some (i, (_, msg)) -> sprintf "%d · %s" (i + 1) msg
  | None -> if String.equal id (working_head m) then "working" else "#" ^ String.prefix id 6
;;
