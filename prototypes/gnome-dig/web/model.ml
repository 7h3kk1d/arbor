(* UI state and the actions that change it.

   p30: several parties (the app, a teammate, the registry), each with its own
   store, as in the substrate. Every working tree belongs to a party; `st ()`
   is the store of the party whose tree is being looked at, set whenever a
   window is localized or an action is applied (`use`). Views read `st ()` as
   p28's read its one global store.

   Working trees are jj-shaped: every edit is a commit (Change.edit), so the
   working state *is* the newest commit, and the scrubber needs no separate
   "working" position. "Commit" closes the change (Change.new_change);
   "Discard" abandons it. The model holds the
   working trees and what the views are looking at. Three things are shared by every view:

   - the cursor: one commit of the current tree's root history (or the
     working state), which the tree view, the diff, the store view and the
     inspector all read;
   - the focused name: a path in the current tree, highlighted wherever it
     appears, and shown over time in the inspector;
   - the selected object: a store hash, shown in the inspector. *)
open! Core
open P37_substrate

(* ---- parties ------------------------------------------------------------ *)

(* the demo world: an app with a real-looking history, a teammate's clone
   with work of their own, and a registry of seven packages (src/demo.re) *)
let from_party = Js_of_ocaml.Js.Optdef.test Js_of_ocaml.Js.Unsafe.global##._PARTY

let world =
  let demo = Demo.world () in
  (* gnome-dig: a page that defines window.PARTY (`p37 export --history`) shows
     that checkout as the app tree instead of the demo's *)
  let party = Js_of_ocaml.Js.Unsafe.global##._PARTY in
  if not (Js_of_ocaml.Js.Optdef.test party) then demo
  else begin
    let name = Js_of_ocaml.Js.to_string party##.name in
    let head = Js_of_ocaml.Js.to_string party##.head in
    let p = Remote.party name in
    let objs = party##.objects in
    Array.iter (Js_of_ocaml.Js.to_array (Js_of_ocaml.Js.object_keys objs)) ~f:(fun k ->
      let h = Js_of_ocaml.Js.to_string k in
      match Disk.decode (Js_of_ocaml.Js.to_string (Js_of_ocaml.Js.Unsafe.get objs k)) with
      | Some o -> ignore (Store.insert_verified p.st h o : bool)
      | None -> ());
    let wt = Working.create p.st ~id:"app" ~name in
    let wt = Working.checkout p.st { wt with head; base = head } head in
    { demo with app = p; app_wt = wt }
  end
let registry = world.reg
let mate = world.mate

let parties = [ world.app; mate; registry.party ]
let party_named n = List.find parties ~f:(fun (p : Remote.party) -> String.equal p.name n)
let current_party = ref world.app
let st () = !current_party.st

type view =
  | Timeline
  | Tree
  | Graph
  | Compare
  | Explorer
  | Inspector
  | Context (* the settings of the container it sits in: tree, commit, level *)
  | Registry (* packages and versions: graft one, unlist one *)
  | Tests (* p32: every test, its result and report *)
  | Play (* p34: run an app *)
[@@deriving sexp, equal]

(* ---- contexts --------------------------------------------------------------

   What a window looks at is an address, and addresses are partial: a
   container's payload holds defaults for everything inside it, a window's
   payload pins what it sets itself, and the rest is inherited (resolved
   through the window's ancestors, as the workspace reports them).

   A scope has a cursor: where you are looking in history (the scrubber).
   Each window has a binding for what it shows: the working draft (the only
   thing that can be edited), the head (moves when you commit), a fixed
   commit (read-only history), or the cursor (moves when you scrub). Terms
   start bound to working and views to the cursor, so scrubbing never takes
   an editor away. *)

type at =
  | Working
  | Head
  | At of string
  | Follow (* the scope's cursor *)
[@@deriving sexp, equal]

type field =
  | F_tree
  | F_at (* the window's binding *)
  | F_cursor (* the scope's place in history; never a window's own *)
  | F_level
  | F_against
[@@deriving sexp, equal]

type ctx =
  { tree : string
  ; at : at (* the binding *)
  ; cursor : string option (* the scope's cursor: a root commit, or None for the latest *)
  ; level : int
  ; against : string option
  ; dir : string list (* a view's directory (the timeline's); always the window's own *)
  ; history : bool (* a term shows its history card; hidden per window *)
  ; own : field list (* pinned by the window itself *)
  ; from : (field * string) list (* the container each inherited setting comes from *)
  ; root : string (* the root container: where settings nobody set are written *)
  ; names : (string * string) list (* container -> its title, for naming where a setting comes from *)
  ; parent : string (* the container the window sits in *)
  }
[@@deriving sexp, equal]

(* one side of a diff: unset parts come from the diff window's context *)
type side =
  { s_tree : string option
  ; s_at : at
  }
[@@deriving sexp, equal]

(* Windows are managed by <cwm-workspace> (compositional window management):
   it owns the layout, we own everything inside it. A window's payload is an
   address: a term names a working tree and a path in its draft; a view is
   one of the views (each open at most once: their state is global). *)
type tab =
  | Term of string * string list
  | View of view
  | Diff of side * side * string list option * bool (* a, b, a path (or the whole tree), inline *)
[@@deriving sexp, equal]

(* One window the workspace asks us to draw. [node] is its node in the
   workspace's layout document (to update its payload); [id] is the slot. *)
type placement =
  { id : string
  ; node : string
  ; tab : tab
  ; ctx : ctx
  }
[@@deriving sexp, equal]

(* A region of a container the workspace lays out and we fill: the header of
   a compare container, whose payload holds the two trees it compares. *)
type region =
  { rid : string
  ; container : string
  ; trees : string * string
  }
[@@deriving sexp, equal]

type value =
  | V_str of string
  | V_int of int
  | V_list of string list
  | V_null
[@@deriving sexp, equal]

(* Requests to the window manager, sent after the action that made them. *)
type wm =
  | Wm_open of tab * (string * value) list (* extra payload fields: pinned settings *)
  | Wm_patch of string * (string * value) list (* node, fields to merge into its payload *)
  | Wm_highlight of string option (* outline a container (a setting's source) *)
  | Wm_retarget of string * string list * string list (* tree, old path, new path *)
  | Wm_close_tree of string
  | Wm_close_view of view
[@@deriving sexp, equal]

type t =
  { wts : Working.t list
  ; owner : (string * string) list (* working tree id -> its party's name *)
  ; current : string (* working tree id *)
  ; path : string list (* the directory the timeline looks at *)
  ; level : int (* index into Translate.levels *)
  ; placements : placement list (* the windows, as the workspace last reported them *)
  ; regions : region list
  ; outbox : wm list (* requests for the workspace, sent once the action is applied *)
  ; draft_folded : String.Set.t (* explorer directories folded shut, by tree:path *)
  ; history_open : bool (* term tabs show the name's history *)
  ; cursor : string option (* a root commit (text causal); None = latest *)
  ; against : string option
      (* the root commit the cursor's changes are measured from; None = its parent *)
  ; focus : string list option (* a name path... *)
  ; focus_by : (string * string list) list
      (* each tree's own focused name: every party's explorer keeps its highlight *)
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
  ; note_tree : string (* p31: the tree the note is about (shown in its explorer only) *)
  ; dep_advice : (string * string list * string * string) option
    (* p31: after an upgrade in a tree: the tree, the dependency, old and new version *)
  ; new_name : string
  ; show_diff : bool
  ; changes_only : bool
  ; levels_as_rows : bool
  ; g_all : bool (* the store view draws everything, not a neighbourhood *)
  ; g_trees : string list
  ; g_history : bool
  ; g_translations : bool
  ; g_levels : int list
  ; cmp : string * string
  ; compare_base : (side * string list option) option (* "select for compare" *)
  ; lens_open : (string * field) option (* a window's setting whose menu is open *)
  ; next_id : int
  ; note : string
  ; copied : (string * string) option
      (* a commit copied to pin a dependency to: its hash and how it was named *)
  ; play_tick : int (* p34: bumped when a running app's session changes *)
  ; markers : (string * string) list
      (* tree:path -> the marker text being typed for a conflict term; the
         stored conflict is parsed from it on every keystroke *)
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
  | Undo
  | Squash (* fold the change in progress into the change below *)
  | Squash_graft of string list (* fold a dependency's newest patch into the one below *)
  | Open_graft of string list
  | Graft_pkg of string * string (* package, version: add at deps/<package>, or move it there *)
  | Set_version of string list * string * string
    (* path, package, version: add the dependency, or move it to that version
       (newer or older), replaying its local patches *)
  | Take_version of string list * string option (* resolve a version conflict: a side, or the removal *)
  | Set_window_view of string * string (* window node, view name: show another view in that window *)
  | Copy of string * string (* a commit and how it was named: to pin a dependency to it *)
  | Uncopy
  | Pin_dep of string list * string
    (* path, commit: add the dependency at that exact commit, or move it there,
       replaying its local patches *)
  | Install (* fetch what the current tree lacks from every other party *)
  | Merge_from of string (* another tree's head, merged into the current one *)
  | Rebase_onto of string (* move the current tree's line onto another tree's head *)
  | Unlist of string
  | Take_side of string list * string option (* resolve a conflict term: one side's text, or remove *)
  | Edit_markers of string list (* edit a conflict term as marker text *)
  | Set_markers of string list * string
  | Leave_markers of string list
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
  | Rename_done_as of bool (* p31: true rewrites the callers' text; false (as Rename_done) moves wires *)
  | Rename_cancel
  | Wire_name of string list * string * string (* p31: a term, one of its names, a target from the root ("" unwires) *)
  | Set_texts of (string list * string) list (* p31: several edits as one snapshot *)
  | Normalize (* p31: make every alias say what it means *)
  | Follow_renames of bool (* p31: after an upgrade, follow its renames: rewrite (true) or wire *)
  | Dismiss_advice
  | Msg of string
  | Commit
  | Checkout of string list * string (* path, text namespace or causal *)
  | Discard
  | Go of string list
  | Level of int
  | Open_view of view
  | Wm_placements of (placement list * region list)
  | Scoped of string * action (* an action from inside a window, in that window's context *)
  | Pin of string * field list (* placement: settings to fix to what it shows now *)
  | Unpin of string * field list (* placement: settings to inherit again *)
  | Open_changes of string (* placement of a term: its draft against the head *)
  | Diff_with of string (* in a context: this commit against what the context shows *)
  | Select_for_compare of string
  | Compare_with_selected of string
  | Set_inline of string * bool (* a diff window: inline or side by side *)
  | Lens_menu of (string * field) option (* open or close a window's setting menu *)
  | Highlight of string option (* outline a container while hovering what refers to it *)
  | Set_field of string * field * value (* placement: set a setting; V_null inherits *)
  | Restore_from of string (* a read-only term: copy what it shows into the draft, and edit it *)
  | Open_at of string * string (* a term, a commit: open it read-only at that commit *)
  | Diff_at of string * string (* a term, a commit: that commit against the working draft *)
  | Wm_focus of string option (* the focused window's placement id *)
  | Set_trees of string * (string * string)
  | Fold_draft of string list
  | History of bool
  | Cursor of string option
  | Against of string option (* compare the cursor with this commit; None = its parent *)
  | Step of int (* move the cursor: -1 older, +1 newer *)
  | Focus of string list option
  | Pick_test of string list (* p32: show a test's report, without opening its term *)
  | Play_refresh (* p34: a running app's session changed (host state): redraw *)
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
  | Store.L_resolved -> "resolved"
  | Store.L_wired -> "wired"
  | Store.L_linked -> "linked"
  | Store.L_typed -> "typed"
  | Store.L_code -> "code"
  | Store.L_value -> "value"
  | Store.L_test -> "test"
  | l -> Store.level_name l)
;;

let level_count = List.length levels

(* views open at the value, the end of the line *)
let value_index = Option.value_map (List.findi levels ~f:(fun _ l -> Poly.equal l Store.L_value)) ~default:0 ~f:fst
let is_branch i = Translate.is_branch (List.nth_exn levels i)

let branch_title = ""
;;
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
  | Store.L_resolved -> "lv-resolved"
  | Store.L_wired -> "lv-wired"
  | Store.L_linked -> "lv-linked"
  | Store.L_typed -> "lv-typed"
  | Store.L_code -> "lv-code"
  | Store.L_value -> "lv-value"
  | Store.L_test -> "lv-test"
  | _ -> "lv-other"
;;

let level_cls i = level_cls_of_level (List.nth_exn levels i)

let initial =
  (* drafts read back from their heads, so their order is the namespace's *)
  let app_wt = { world.app_wt with name = "app" } in
  let mate_wt = world.mate_wt in
  (* the registry is a tree like the others (packages/, index/), in its own
     party: it can be read and edited as one *)
  let wts = [ app_wt; mate_wt; registry.root ] in
  let ids = List.map wts ~f:(fun (w : Working.t) -> w.id) in
  { wts
  ; owner = [ "app", "app"; "mate", "mate"; registry.root.id, registry.party.name ]
  ; current = List.hd_exn ids
  ; path = []
  ; level = value_index
  ; placements = []
  ; regions = []
  ; outbox = []
  ; draft_folded = String.Set.empty
  ; history_open = true
  ; cursor = None
  ; against = None
  ; focus = Some (if from_party then [ "dig"; "play" ] else [ "pages"; "post" ])
  ; focus_by = [ "app", (if from_party then [ "dig"; "play" ] else [ "pages"; "post" ]); "mate", [ "config"; "postsPerPage" ] ]
  ; selected = None
  ; hover = None
  ; expanded = String.Set.empty
  ; inspector = false
  ; compact = false
  ; folded = String.Set.empty
  ; msg = ""
  ; adding = []
  ; renaming = None
  ; note_tree = ""
  ; dep_advice = None
  ; new_name = ""
  ; show_diff = true
  ; changes_only = false
  ; levels_as_rows = false
  ; g_all = false
  ; g_trees = [ List.hd_exn ids ]
  ; g_history = false
  ; g_translations = true
  ; g_levels = [ 0; 3; 5; 7 ] (* text, named, linked, value *)
  ; cmp = List.nth_exn ids 0, List.nth_exn ids 1
  ; compare_base = None
  ; lens_open = None
  ; next_id = 1
  ; note = ""
  ; copied = None
  ; play_tick = 0
  ; markers = []
  }
;;

let party_of m tree =
  Option.bind (List.Assoc.find m.owner tree ~equal:String.equal) ~f:party_named
  |> Option.value ~default:world.app
;;

(* look at a tree: views and actions read its party's store *)
let use m tree = current_party := party_of m tree
let current_p m = party_of m m.current

let current m =
  use m m.current;
  List.find_exn m.wts ~f:(fun (w : Working.t) -> String.equal w.id m.current)
;;
let find m id = List.find m.wts ~f:(fun (w : Working.t) -> String.equal w.id id)

let replace m (w : Working.t) =
  { m with
    wts =
      List.map m.wts ~f:(fun (w' : Working.t) -> if String.equal w'.id w.id then w else w')
  }
;;

let path_key p = String.concat ~sep:"/" p

(* p31: no keywords (a term named `open` could never be referred to) *)
let valid_name s = Syntax.is_name s

let rec dir_at (d : Working.draft) = function
  | [] -> Some d
  | k :: rest ->
    (match List.Assoc.find d k ~equal:String.equal with
     | Some (Working.Dir sub) -> dir_at sub.items rest
     | _ -> None)
;;

let item_at (d : Working.draft) p =
  match List.rev p with
  | [] -> None
  | n :: rdir -> Option.bind (dir_at d (List.rev rdir)) ~f:(fun d -> List.Assoc.find d n ~equal:String.equal)
;;

(* every edit is a commit: the draft is snapshotted at once *)
(* an edit, as the editor makes it: the draft changes, then whatever is now
   open is wired where a directory above holds it (amending the same change) *)
let edit_draft m f =
  let w = current m in
  let p = current_p m in
  replace m (Change.autowire p (Change.edit p w f))
;;

(* a working-tree operation of the current party *)
let with_wt m f =
  let w = current m in
  replace m (f (current_p m) w)
;;

let add_key m dir = m.current ^ ":" ^ path_key dir
let marker_key m path = m.current ^ ":" ^ path_key path

(* Every edit is a commit: the working state is the head. *)
let working_head_of (w : Working.t) = w.head

(* a change is in progress: the head is a snapshot on top of the base *)
let in_change (w : Working.t) = not (String.equal w.head w.base)

let working_head m = working_head_of (current m)

(* The root commits, oldest first; for a plain tree, its one snapshot. *)
let root_history_of (w : Working.t) =
  match Store.get_causal (st ()) w.head with
  | Some _ -> List.map (Translate.history (st ()) w.head) ~f:(fun (id, _, msg) -> id, msg)
  | None -> [ w.head, "snapshot" ]
;;

let root_history m = root_history_of (current m)
(* p28's "working pill" was the draft beside the commits; here the working
   state is the newest commit, so the scrubber never needs a separate one *)
let is_dirty (_ : t) = false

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

(* Focusing a window: a term window makes its tree current and its name the
   focus. A view leaves both alone, so the last term stays highlighted while
   you look at the timeline. *)
let on_focus m = function
  | Some (Term (tid, p)) ->
    let m = switch_tree m tid in
    { m with focus = Some p; focus_by = List.Assoc.add m.focus_by tid p ~equal:String.equal }
  | _ -> m
;;

let send m r = { m with outbox = m.outbox @ [ r ] }

(* Opening asks the workspace (it focuses the window if one is already open,
   which reports back through on_focus); the model follows at once. *)
let open_term m p = on_focus (send m (Wm_open (Term (m.current, p), []))) (Some (Term (m.current, p)))
let open_view m v = send m (Wm_open (View v, []))

(* windows follow renames, and close with their tree *)
let rename_tabs m tid p p' = send m (Wm_retarget (tid, p, p'))
let drop_tree_tabs m tid = send m (Wm_close_tree tid)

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
  then { m with note = sprintf "%S is not a name (letters, digits, _ and ', not a keyword)" name }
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


(* ---- contexts: what a window shows ---------------------------------------- *)

(* The scrubber has two kinds of position: the working draft (None) or a
   commit. With no changes, the newest commit *is* the draft: a cursor left
   on it reads as working, so editors following it can write. With changes,
   the newest commit is the version before them, read-only. *)
let normalize_cursor m (c : ctx) =
  match c.cursor, find m c.tree with
  | Some h, Some w when String.equal h w.head -> { c with cursor = None }
  | _ -> c
;;

let normalize m (p : placement) = { p with ctx = normalize_cursor m p.ctx }

let find_placement m id =
  Option.map (List.find m.placements ~f:(fun (p : placement) -> String.equal p.id id)) ~f:(normalize m)
;;

(* what a window shows: its binding, with the cursor resolved *)
let shown_at (c : ctx) =
  match c.at with
  | Follow ->
    (match c.cursor with
     | Some h -> At h
     | None -> Working)
  | a -> a
;;

(* the draft as of a commit: the working draft, the head, or a commit *)
let draft_at m tree at =
  match find m tree with
  | None -> None
  | Some (w : Working.t) ->
    Some
      (match at with
       | Working | Follow -> w.draft
       | Head -> Working.draft_of ~base:(Some w.base) (st ()) w.base
       | At c -> Working.draft_of ~base:(Some c) (st ()) c)
;;

(* the root object a diff measures: the working state as a commit would build it *)
let root_at m tree at =
  Option.map (find m tree) ~f:(fun (w : Working.t) ->
    match at with
    | Working | Follow -> working_head_of w
    | Head -> w.base
    | At c -> c)
;;

let at_label = function
  | Working -> "working"
  | Head -> "base"
  | At c -> "#" ^ String.prefix c 6
  | Follow -> "follow scrubber"
;;

(* a commit by its number and message in its tree's history, as the scrubber shows it *)
let at_name m tree at =
  match at with
  | At c ->
    (match find m tree with
     | Some w ->
       (match List.findi (root_history_of w) ~f:(fun _ (id, _) -> String.equal id c) with
        | Some (i, (_, msg)) ->
          sprintf "%d · %s" (i + 1) msg
          ^ if String.equal c w.head then " · working" else ""
        | None -> at_label at)
     | None -> at_label at)
  | _ -> at_label at
;;

let encode_at = function
  | Working -> V_str "working"
  | Head -> V_str "head"
  | At c -> V_str c
  | Follow -> V_str "follow"
;;

(* The model as a window sees it: its tree current, its commit under the
   cursor, its level and its baseline. Views written against the one global
   lens of p26 render unchanged inside any window. *)
let localize m (c : ctx) =
  use m c.tree;
  let cursor =
    match shown_at c with
    | Working | Follow -> None
    | Head ->
      (match find m c.tree with
       | Some w when in_change w -> Some w.base
       | _ -> None)
    | At h -> Some h
  in
  { m with current = c.tree; level = c.level; cursor; against = c.against; path = c.dir }
;;


let is_panel (p : placement) = equal_tab p.tab (View Context)

(* A window's localized model. A settings panel shows its scope's scrubber
   whatever its binding: showing (and moving) the cursor is what it is for. *)
let localize_placement m (p : placement) =
  let local = localize m p.ctx in
  if is_panel p then { local with cursor = p.ctx.cursor } else local
;;

(* Where a change to a setting goes: the window, if it pins it; a context
   panel always sets its container; otherwise wherever the setting comes
   from, or the root. *)
let target (p : placement) f =
  if List.mem p.ctx.own f ~equal:equal_field && not (equal_field f F_cursor)
  then p.node
  else if is_panel p
  then p.ctx.parent
  else Option.value (List.Assoc.find p.ctx.from f ~equal:equal_field) ~default:p.ctx.root
;;

let field_key = function
  | F_tree -> "tree"
  | F_at -> "at"
  | F_cursor -> "cursor"
  | F_level -> "level"
  | F_against -> "against"
;;

(* group per target node, so one window's change is one patch *)
let patches (changes : (string * string * value) list) =
  List.fold changes ~init:[] ~f:(fun acc (node, k, v) ->
    match List.Assoc.find acc node ~equal:String.equal with
    | Some fields -> List.Assoc.add acc node (fields @ [ k, v ]) ~equal:String.equal
    | None -> acc @ [ node, [ k, v ] ])
  |> List.map ~f:(fun (node, fields) -> Wm_patch (node, fields))
;;

let shown_fields (p : placement) =
  [ F_tree, V_str p.ctx.tree
  ; F_at, encode_at (shown_at p.ctx)
  ; F_level, V_int p.ctx.level
  ; F_against, Option.value_map p.ctx.against ~default:V_null ~f:(fun a -> V_str a)
  ]
;;

(* Which side of a conflict came from where, read off the history the
   conflict sits in (Labels): nothing is stored. *)
let conflict_labels root path (c : Store.conflict) =
  match List.rev path with
  | [] -> List.map c.adds ~f:(fun _ -> ""), List.map c.removes ~f:(fun _ -> "")
  | name :: rdir ->
    (match Translate.descend (st ()) root (List.rev rdir) with
     | Some dir -> Labels.for_conflict ~name:(fun h -> Registry.label registry ~st:(st ()) h) (st ()) ~dir ~name c
     | None -> List.map c.adds ~f:(fun _ -> ""), List.map c.removes ~f:(fun _ -> ""))
;;

(* The registry's tree is both a row of m.wts and Registry.root: whichever
   moved, the other follows. *)
let sync_registry ~before after =
  match find after registry.root.id with
  | None -> after
  | Some w ->
    let was = Option.value_map (find before registry.root.id) ~default:"" ~f:(fun (w : Working.t) -> w.head) in
    if not (String.equal w.head was)
    then (registry.root <- w; after)
    else if not (String.equal w.head registry.root.head)
    then replace after registry.root
    else after
;;

(* p31: a new note belongs to the tree the action was about *)
let with_note_tree before a after =
  if String.equal before.note after.note
  then after
  else (
    let tree =
      match a with
      | Scoped (pid, _) ->
        (match find_placement before pid with
         | Some p -> (localize_placement before p).current
         | None -> after.current)
      | _ -> after.current
    in
    { after with note_tree = tree })
;;

let rec apply_action m a =
  match a with
  | Switch id -> switch_tree m id
  | New_name s -> { m with new_name = s }
  | Create ->
    let m = { m with focus = None } in
    let name = if String.is_empty m.new_name then sprintf "tree %d" m.next_id else m.new_name in
    let id = sprintf "w%d" m.next_id in
    let party = (current_p m).name in
    let w = Working.create (st ()) ~id ~name in
    { m with
      wts = m.wts @ [ w ]
    ; owner = m.owner @ [ id, party ]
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
  | Set_text (p, s) -> { (edit_draft m (fun d -> Working.set_text d p s)) with cursor = None; note = "" }
  | Set_texts edits -> { (edit_draft m (fun d -> Working.set_texts d edits)) with cursor = None; note = "" }
  | Normalize ->
    let notes = ref [] in
    let m =
      edit_draft m (fun d ->
        let d, n = Refactor.normalize d in
        notes := n;
        d)
    in
    { m with
      note = (match !notes with [] -> "no aliases" | n -> "normalized: " ^ String.concat ~sep:" · " n)
    ; cursor = None
    }
  | Follow_renames rewrite ->
    (match m.dep_advice with
     | Some (tree, dep, old_c, new_c) when String.equal tree m.current ->
       let notes = ref [] in
       let mode = if rewrite then Refactor.Rewrite else Refactor.Wire in
       let m =
         edit_draft m (fun d ->
           let advice = Refactor.upgrade_advice (st ()) d dep old_c new_c in
           let d, n = Refactor.follow_renames ~mode d dep advice in
           notes := n;
           d)
       in
       { m with dep_advice = None; note = String.concat ~sep:" · " !notes; cursor = None }
     | _ -> m)
  | Dismiss_advice -> { m with dep_advice = None }
  | Remove p ->
    { (edit_draft m (fun d -> Working.remove d p)) with cursor = None }
  | Restore p ->
    let w = current m in
    (match item_at (Working.draft_of ~base:(Some w.base) (st ()) w.base) p with
     | Some it -> { (edit_draft m (fun d -> Working.add d p it)) with cursor = None }
     | None -> m)
  | Adding (dir, s) ->
    let key = add_key m dir in
    { m with adding = List.Assoc.add m.adding key s ~equal:String.equal }
  | Add_term dir -> { (add_item m dir (fun src -> Working.Text src)) with cursor = None }
  | Add_dir dir -> { (add_item m dir (fun _ -> Working.dir [])) with cursor = None }
  | Rename_start p ->
    { m with renaming = Some (p, Option.value (List.last p) ~default:"") }
  | Rename_text s ->
    (match m.renaming with
     | Some (p, _) -> { m with renaming = Some (p, s) }
     | None -> m)
  | Rename_cancel -> { m with renaming = None }
  | Rename_done -> apply_action m (Rename_done_as false)
  | Wire_name (p, y, target) ->
    let target = String.strip target in
    let err = ref None in
    let m =
      edit_draft m (fun d ->
        match Refactor.wire_name d p y target with
        | Ok d -> d
        | Error e ->
          err := Some e;
          d)
    in
    (match !err with
     | Some e -> { m with note = e }
     | None ->
       { m with
         note = (if String.is_empty target then sprintf "%s: wire reset (wired again only if the same path is above)" y else sprintf "%s wired to %s" y target)
       ; cursor = None
       })
  | Rename_done_as rewrite ->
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
       then { m with note = sprintf "%S is not a name (letters, digits, _ and ', not a keyword)" s }
       else if taken
       then { m with note = sprintf "%s already exists here" s }
       else (
         (* p31: the uses follow: wires move (or, asked, the callers' text changes) *)
         let notes = ref [] in
         let mode = if rewrite then Refactor.Rewrite else Refactor.Wire in
         let m =
           edit_draft m (fun d ->
             let d, n = Refactor.rename ~mode d p s in
             notes := n;
             d)
         in
         let m = rename_tabs m m.current p (dir @ [ s ]) in
         let follow f = if prefix_of p f then dir @ [ s ] @ List.drop f (List.length p) else f in
         let focus = Option.map m.focus ~f:follow in
         let focus_by =
           List.map m.focus_by ~f:(fun (t, f) -> t, if String.equal t m.current then follow f else f)
         in
         let note =
           match !notes with
           | [] -> ""
           | n -> "renamed; " ^ String.concat ~sep:" · " n
         in
         { m with renaming = None; note; cursor = None; focus; focus_by }))
  | Msg s ->
    (* the message is the change's description: describing is an edit too *)
    { (with_wt m (fun p w -> Change.describe p w s)) with msg = s }
  | Commit ->
    (* close the change; the next edit starts another *)
    let w = current m in
    if not (in_change w)
    then { m with note = "nothing in this change yet" }
    else (
      let w = if String.is_empty w.msg then Change.describe (current_p m) w "edit" else w in
      { (replace m (Change.new_change (current_p m) w)) with msg = ""; note = ""; cursor = None })
  | Undo -> { (with_wt m Change.undo) with cursor = None; note = "undid the last edit" }
  | Squash ->
    (match Change.squash (current_p m) (current m) with
     | Ok w -> { (replace m w) with note = "squashed into the change below"; cursor = None; msg = "" }
     | Error e -> { m with note = e })
  | Squash_graft path ->
    (match Change.squash_graft (current_p m) (current m) path with
     | Ok w ->
       let label =
         Option.value
           (Option.bind (Translate.descend (st ()) w.head path) ~f:(fun h -> Registry.label registry ~st:(st ()) h))
           ~default:"?"
       in
       { (replace m w) with note = path_key path ^ ": squashed; now " ^ label; cursor = None }
     | Error e -> { m with note = e })
  | Checkout (p, h) ->
    let note =
      sprintf "checked out #%s into %s" (String.prefix h 6)
        (if List.is_empty p then "the root" else path_key p ^ "/")
    in
    let m =
      if List.is_empty p
      then edit_draft m (fun _ -> Working.draft_of ~froms:false ~base:None (st ()) h)
      else
        edit_draft m (fun d ->
          Working.update_at d p (fun _ -> Some (Working.dir (Working.draft_of ~froms:false ~base:None (st ()) h))))
    in
    { m with note; cursor = None }
  | Discard ->
    (* abandon the change: back to its base *)
    let w = current m in
    let p = current_p m in
    let w' =
      { (Change.new_change p { w with head = w.base }) with change = None }
    in
    { (replace m w') with note = (if in_change w then "change abandoned" else ""); cursor = None; renaming = None; msg = "" }
  | Open_graft path ->
    let p = current_p m in
    (match Change.open_ p ~from:parties (current m) path with
     | Ok w -> replace m w
     | Error h -> { m with note = "cannot open: #" ^ String.prefix h 6 ^ " is not available from any party" })
  | Graft_pkg (pkg, version) -> apply_action m (Set_version ([ "deps"; pkg ], pkg, version))
  | Set_version (path, pkg, version) ->
    (match Registry.lookup registry ~pkg ~version with
     | None -> { m with note = pkg ^ "@" ^ version ^ " is not listed" }
     | Some onto -> apply_action m (Pin_dep (path, onto)))
  | Copy (h, name) -> { m with copied = Some (h, name); note = "copied " ^ name ^ ": pin a dependency to it from its row (⇣), or add it" }
  | Uncopy -> { m with copied = None }
  | Pin_dep (path, onto) ->
    (
       let w = current m in
       let p = current_p m in
       let others = List.filter parties ~f:(fun q -> not (phys_equal q p)) in
       let cur = Translate.descend (st ()) w.head path in
       (* adding needs the version's code; moving also needs its history to
          replay patches onto it *)
       let f =
         Remote.fetch ~into:p ~from:others
           ~limits:(if Option.is_some cur then Remote.full else Remote.shallow) onto
       in
       let upstream = Registry.upstream registry in
       let point = Registry.upstream_point registry ~st:(st ()) in
       let label h = Option.value (Registry.label registry ~st:(st ()) h) ~default:("#" ^ String.prefix h 6) in
       (match cur with
        | Some c when Merge.is_version_conflict (st ()) c ->
          { m with note = path_key path ^ " is a version conflict: take a side first" }
        | Some c when Option.is_none (point c) ->
          { m with note = path_key path ^ " does not sit on anything the registry published: cannot tell its patches apart" }
        | _ ->
          let w', r = Change.set_version ~upstream ?from:(Option.bind cur ~f:point) p w path ~onto in
          let now = Option.value_map (Translate.descend (st ()) w'.head path) ~default:"?" ~f:label in
          let what =
            match cur with
            | None ->
              sprintf "added %s and installed it (%d object(s) fetched%s)" now (List.length f.copied)
                (if List.is_empty f.absent then "" else sprintf "; %d nobody has" (List.length f.absent))
            | Some c ->
              sprintf "%s → %s%s%s%s" (label c) now
                (match r.rewritten with [] -> "" | l -> sprintf "; %d patch(es) carried" (List.length l))
                (match r.dropped with [] -> "" | l -> sprintf "; %d already upstream, dropped" (List.length l))
                (match r.conflicts with [] -> "" | l -> "; in conflict at " ^ String.concat ~sep:", " l)
          in
          (* p31: an upgrade may rename what this tree uses: advise *)
          let dep_advice =
            match cur, Translate.descend (st ()) w'.head path with
            | Some c, Some c' when not (String.equal c c') -> Some (m.current, path, c, c')
            | _ -> None
          in
          { (replace m w') with note = path_key path ^ ": " ^ what; cursor = None; dep_advice }))
  | Take_version (path, side) ->
    let m =
      edit_draft m (fun d ->
        match side with
        | Some h -> Working.graft d path h
        | None -> Working.remove d path)
    in
    { m with note = path_key path ^ ": " ^ (match side with Some _ -> "took that version" | None -> "took the removal"); cursor = None }
  | Install ->
    let p = current_p m in
    let f = Remote.fetch ~into:p ~from:(List.filter parties ~f:(fun q -> not (phys_equal q p))) ~limits:Remote.shallow (current m).head in
    { m with
      note =
        sprintf "fetched %d object(s)%s" (List.length f.copied)
          (if List.is_empty f.absent then "" else sprintf "; %d nobody has" (List.length f.absent))
    }
  | Merge_from other ->
    (match find m other with
     | None -> m
     | Some o ->
       let p = current_p m in
       ignore (Remote.fetch ~into:p ~from:parties ~limits:Remote.full o.head);
       let w', r = Change.merge_into ~upstream:(Registry.upstream registry) p (current m) o.head in
       { (replace m w') with
         note =
           (if List.is_empty r.conflicts then "merged " ^ o.name
            else sprintf "merged %s: conflicts in %s" o.name (String.concat ~sep:", " r.conflicts))
       ; cursor = None
       })
  | Rebase_onto other ->
    (match find m other with
     | None -> m
     | Some o ->
       let p = current_p m in
       ignore (Remote.fetch ~into:p ~from:parties ~limits:Remote.full o.head);
       let w', r = Change.rebase_onto ~upstream:(Registry.upstream registry) p (current m) ~onto:o.head in
       { (replace m w') with
         note = sprintf "rebased onto %s: %d replayed, %d dropped" o.name (List.length r.rewritten) (List.length r.dropped)
       ; cursor = None
       })
  | Unlist pkg ->
    Registry.unlist registry ~pkg;
    { (replace m registry.root) with note = "unlisted " ^ pkg ^ " (its objects stay servable by hash)" }
  | Set_window_view (node, view) -> send m (Wm_patch (node, [ "view", V_str view ]))
  | Edit_markers path ->
    let w = current m in
    (match item_at w.draft path with
     | Some (Working.Sealed (Namespace.Term h)) ->
       (match Store.get (st ()) h with
        | Some (Store.Conflict (_, c)) ->
          let labels = conflict_labels w.head path c in
          { m with markers = List.Assoc.add m.markers (marker_key m path) (Markers.render ~labels (st ()) c) ~equal:String.equal }
        | _ -> m)
     | _ -> m)
  | Leave_markers path -> { m with markers = List.Assoc.remove m.markers (marker_key m path) ~equal:String.equal }
  | Set_markers (path, raw) ->
    (* the stored object follows the text: a conflict while the markers
       parse, the plain text once they are gone *)
    let item =
      match Markers.parse (st ()) raw with
      | Some c ->
        let c = Store.simplify c in
        (match Store.resolved c with
         | Some (Some h) ->
           (match Store.get (st ()) h with
            | Some (Store.Text s) -> Some (Working.Text s)
            | _ -> Some (Working.Sealed (Namespace.Term h)))
         | Some None -> None
         | None -> Some (Working.Sealed (Namespace.Term (Store.put (st ()) (Store.Conflict (Store.L_text, c))))))
      | None -> Some (Working.Text raw)
    in
    let m = edit_draft m (fun d -> Working.update_at d path (fun _ -> item)) in
    let still = match item with Some (Working.Sealed _) -> true | _ -> false in
    { m with
      markers =
        (if still
         then List.Assoc.add m.markers (marker_key m path) raw ~equal:String.equal
         else List.Assoc.remove m.markers (marker_key m path) ~equal:String.equal)
    ; cursor = None
    }
  | Take_side (path, side) ->
    let m = { m with markers = List.Assoc.remove m.markers (marker_key m path) ~equal:String.equal } in
    let m =
      edit_draft m (fun d ->
        Working.update_at d path (fun _ ->
          match side with
          | Some h ->
            (match Store.get (st ()) h with
             | Some (Store.Text s) -> Some (Working.Text s)
             | _ -> None)
          | None -> None))
    in
    { m with note = "resolved " ^ path_key path; cursor = None }
  | Go p -> { m with path = p }
  | Level i -> { m with level = i }
  | Open_view v -> open_view m v
  | Wm_placements (ps, rs) ->
    (* settings nobody set: the first tree *)
    let first = (List.hd_exn m.wts).id in
    let ps =
      List.map ps ~f:(fun (p : placement) ->
        if String.is_empty p.ctx.tree
        then (
          let ctx = { p.ctx with tree = first } in
          { p with
            ctx
          ; tab =
              (match p.tab with
               | Term ("", path) -> Term (first, path)
               | t -> t)
          })
        else p)
    in
    let inspector = List.exists ps ~f:(fun p -> equal_tab p.tab (View Inspector)) in
    { m with placements = ps; regions = rs; inspector }
  | Scoped (pid, History b) ->
    (* showing or hiding the history card is this window's own choice *)
    (match find_placement m pid with
     | Some p -> send m (Wm_patch (p.node, [ "history", (if b then V_null else V_str "hidden") ]))
     | None -> m)
  | Scoped (pid, a) ->
    (match find_placement m pid with
     | None -> apply_action m a
     | Some p ->
       let local = localize_placement m p in
       let after = apply_action { local with outbox = [] } a in
       let changed = ref [] in
       let note f v = changed := !changed @ [ target p f, field_key f, v ] in
       (* only what the action is about: an edit resets the cursor as a side
          effect, which is not a request to move the scope's cursor *)
       let about =
         match a with
         | Cursor _ | Step _ -> [ F_cursor ]
         | Level _ -> [ F_level ]
         | Against _ -> [ F_against ]
         | Switch _ | Create | Delete _ -> [ F_tree; F_cursor; F_against ]
         | _ -> []
       in
       let mem f = List.mem about f ~equal:equal_field in
       if mem F_tree && not (String.equal after.current local.current) then note F_tree (V_str after.current);
       if mem F_cursor && not (Option.equal String.equal after.cursor local.cursor)
       then note F_cursor (Option.value_map after.cursor ~default:V_null ~f:(fun h -> V_str h));
       if mem F_level && after.level <> local.level then note F_level (V_int after.level);
       if mem F_against && not (Option.equal String.equal after.against local.against)
       then note F_against (Option.value_map after.against ~default:V_null ~f:(fun a -> V_str a));
       let dir =
         if [%equal: string list] after.path local.path
         then []
         else [ Wm_patch (p.node, [ "dir", V_list after.path ]) ]
       in
       (* what it opens, it opens as of the commit it is reading *)
       (* ...and inside the scope its tree comes from (a party's column),
          so a term opened from one party never lands in another's *)
       let within =
         match List.Assoc.find p.ctx.from F_tree ~equal:equal_field with
         | Some node when not (String.equal node p.ctx.root) -> [ "__within", V_str node ]
         | _ -> []
       in
       let opened =
         List.map after.outbox ~f:(function
           | Wm_open ((Term _ as t), extra) ->
             (match p.ctx.at with
              | At _ -> Wm_open (t, extra @ [ "at", encode_at p.ctx.at ] @ within) (* bound to a fixed commit *)
              | _ -> Wm_open (t, extra @ within))
           | r -> r)
       in
       (* the global lens stays as it was: every window carries its own *)
       { after with
         current = m.current
       ; level = m.level
       ; cursor = m.cursor
       ; against = m.against
       ; path = m.path
       ; outbox = m.outbox @ opened @ patches !changed @ dir
       })
  | Pin (pid, fs) ->
    (match find_placement m pid with
     | None -> m
     | Some p ->
       let fields = List.filter (shown_fields p) ~f:(fun (f, _) -> List.mem fs f ~equal:equal_field) in
       send m (Wm_patch (p.node, List.map fields ~f:(fun (f, v) -> field_key f, v))))
  | Unpin (pid, fs) ->
    (match find_placement m pid with
     | None -> m
     | Some p -> send m (Wm_patch (p.node, List.map fs ~f:(fun f -> field_key f, V_null))))
  | Open_changes pid ->
    (match find_placement m pid with
     | Some { tab = Term (t, path); _ } ->
       send
         m
         (* what you typed: the source text *)
         (Wm_open
            (Diff ({ s_tree = Some t; s_at = Head }, { s_tree = Some t; s_at = Working }, Some path, true), [ "level", V_int 0 ]))
     | _ -> m)
  | Diff_with h ->
    (* from a scrubber: that commit against what this context shows, pinned *)
    let b =
      match m.cursor with
      | Some c -> At c
      | None -> Working
    in
    send
      m
      (Wm_open
         ( Diff ({ s_tree = Some m.current; s_at = At h }, { s_tree = Some m.current; s_at = b }, None, false)
         , [ "level", V_int m.level ] ))
  | Select_for_compare pid ->
    (match find_placement m pid with
     | Some p ->
       let path =
         match p.tab with
         | Term (_, path) -> Some path
         | _ -> None
       in
       { m with
         compare_base = Some ({ s_tree = Some p.ctx.tree; s_at = shown_at p.ctx }, path)
       ; note = "selected for compare: " ^ Option.value_map path ~default:"the tree" ~f:path_key
       }
     | None -> m)
  | Compare_with_selected pid ->
    (match find_placement m pid, m.compare_base with
     | Some p, Some (a, path_a) ->
       let path_b =
         match p.tab with
         | Term (_, path) -> Some path
         | _ -> None
       in
       let path = if Option.equal [%equal: string list] path_a path_b then path_a else Option.first_some path_b path_a in
       send m (Wm_open (Diff (a, { s_tree = Some p.ctx.tree; s_at = shown_at p.ctx }, path, true), []))
     | _ -> m)
  | Highlight n -> send m (Wm_highlight n)
  | Lens_menu o -> { m with lens_open = (if Option.equal [%equal: string * field] o m.lens_open then None else o) }
  | Set_field (pid, f, v) ->
    (match find_placement m pid with
     | Some p -> send { m with lens_open = None } (Wm_patch (p.node, [ field_key f, v ]))
     | None -> m)
  | Restore_from pid ->
    (match find_placement m pid with
     | Some ({ tab = Term (t, path); _ } as p) ->
       (match Option.bind (draft_at m t (shown_at p.ctx)) ~f:(fun d -> item_at d path) with
        | Some (Working.Text s) ->
          let saved = m.current in
          let m = edit_draft { m with current = t } (fun d -> Working.set_text d path s) in
          send { m with current = saved; note = "restored " ^ path_key path ^ " into the draft" } (Wm_patch (p.node, [ "at", V_str "working" ]))
        | _ -> m)
     | _ -> m)
  | Open_at (pid, h) ->
    (match find_placement m pid with
     | Some { tab = Term _ as tab; _ } -> send m (Wm_open (tab, [ "at", V_str h ]))
     | _ -> m)
  | Diff_at (pid, h) ->
    (match find_placement m pid with
     | Some { tab = Term (t, path); _ } ->
       send m (Wm_open (Diff ({ s_tree = Some t; s_at = At h }, { s_tree = Some t; s_at = Working }, Some path, true), [ "level", V_int 0 ]))
     | _ -> m)
  | Set_inline (pid, b) ->
    (match find_placement m pid with
     | Some p -> send m (Wm_patch (p.node, [ "inline", V_str (if b then "inline" else "side") ]))
     | None -> m)
  | Wm_focus id ->
    on_focus m (Option.bind id ~f:(fun id -> List.find_map m.placements ~f:(fun p -> Option.some_if (String.equal p.id id) p.tab)))
  | Set_trees (c, (a, b)) -> send m (Wm_patch (c, [ "a", V_str a; "b", V_str b ]))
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
  | Pick_test p -> { m with focus = Some p }
  | Play_refresh -> { m with play_tick = m.play_tick + 1 }
  | Focus None -> m
  | Pick (p, h) -> { (open_term m p) with selected = Some h }
  | Select h -> { m with selected = h }
  | Hover h -> { m with hover = h }
  | Toggle k ->
    { m with
      expanded = (if Set.mem m.expanded k then Set.remove m.expanded k else Set.add m.expanded k)
    }
  | Collapse_all -> { m with expanded = String.Set.empty }
  | Inspector b -> if b then open_view m Inspector else send m (Wm_close_view Inspector)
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

let get h = Store.get (st ()) h
let is_failure h = Store.is_failure (st ()) h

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

(* p31: a merge conflict above linked is a typed hole, not a conflict object *)
let is_conflict_hole = function
  | Store.Linked (Linked.Hole (Linked.HConflict _))
  | Store.Typed ((Linked.Hole (Linked.HConflict _) | Linked.Mark (_, Linked.Hole (Linked.HConflict _))), _) -> true
  | Store.Code { main = [ Code.Hole why ]; _ } | Store.Value (Value.Indet why) ->
    String.is_prefix why ~prefix:"conflict"
  | _ -> false
;;

let failure_msg h =
  match get h with
  | Some (Store.Failure (_, msg)) -> Some msg
  | _ -> None
;;

(* The term at a name path, at a level, in a text root (namespace or causal). *)
let term_at_level level root p = Translate.term_at (st ()) (Translate.at (st ()) level root) p

let focused m p =
  match List.Assoc.find m.focus_by m.current ~equal:String.equal with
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
      match Translate.descend (st ()) id m.path with
      | Some h when String.equal h c.id -> Some id
      | _ -> None)
;;

(* A name a term still needs: resolution looked for it from the term's
   directory upward to the package root and found nothing. A term elsewhere
   with the same last segment is suggested. *)
let explain_free (d : Working.draft) (dir : string list) (x : string) =
  let where = if List.is_empty dir then "the root" else path_key dir ^ "/" in
  match Refactor.suggest d dir x with
  | Some c -> sprintf "%s: not below %s, and nothing above wires it; did you mean %s?" x where c
  | None -> sprintf "%s: not below %s, and nothing above wires it" x where
;;

(* A timeline column, re-read at a level. Columns are always computed at
   text, so they line up across levels. A column's id is either the path's
   own causal (nested; or the root) or a root commit the path is projected
   from (rooted). *)
let ns_at level path (c : Translate.column) =
  let id' = Translate.at (st ()) level c.id in
  let own = Option.equal String.equal c.ns (Translate.ns_of (st ()) c.id) in
  if own
  then Translate.ns_of (st ()) id'
  else Option.bind (Translate.descend (st ()) id' path) ~f:(Translate.ns_of (st ()))
;;

(* Temporary commits built for the working column: present in the store but
   not part of any history. Views that scan the store skip them. *)
let is_scratch h =
  match Store.get_causal (st ()) h with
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

(* A grafted causal's registry version, at whatever level the hash is *)
let version_label h =
  match get h with
  | Some (Store.Conflict _) -> Some "⚠ version conflict"
  | _ ->
    let level = Option.value (level_of_hash h) ~default:Store.L_text in
    Registry.label ~level registry ~st:(st ()) h
;;

(* conflict terms below a causal or namespace (through grafts), by path *)
let conflicts_below h =
  Translate.flatten (st ()) h
  |> List.filter ~f:(fun (_, t) ->
    match get t with
    | Some (Store.Conflict _) -> true
    | _ -> false)
  |> List.map ~f:(fun (p, _) -> path_key p)
;;

(* How to name a copied commit: its version label, else its message *)
let commit_name h =
  match version_label h with
  | Some l -> l
  | None ->
    (match get h with
     | Some (Store.Causal (_, Causal.Commit { msg; _ })) -> "#" ^ String.prefix h 6 ^ " · " ^ msg
     | _ -> "#" ^ String.prefix h 6)
;;

(* Which package a commit belongs to: its release's, else the registry line
   that contains it. Where "add dependency" puts a copied commit. *)
let package_of h =
  match Registry.release_of registry ~st:(st ()) h with
  | Some (pkg, _, _, _) -> Some pkg
  | None ->
    let rst = registry.party.st in
    Option.bind (Translate.descend rst registry.root.head [ "packages" ]) ~f:(Translate.view rst)
    |> Option.bind ~f:(fun ns ->
      List.find_map (Namespace.children ns) ~f:(fun (pkg, line) ->
        if List.mem (Dag.ancestors rst line) h ~equal:String.equal then Some pkg else None))
;;
