(* Bonsai-visible model + action sum. Hashes are plain strings (Hash.t = string).
   [version] bumps on every substrate-mutating action so views re-render and
   re-read the Namespace / Store. [open_set] is the editing context — the set of
   abstract-type hashes currently transparent for authoring. *)

open! Core

type kind =
  | Normal
  | Sealed
[@@deriving sexp, equal]

(* Which definition sorts the browser shows. [`All] is the default; the others
   keep only bindings whose definition is of that sort. p19's synonyms are a sort
   like the rest — they have hashes and namespace names, so they belong here rather
   than in a section of their own. *)
type sort_filter =
  [ `All
  | `Terms
  | `Types
  | `Labels
  | `Syns
  ]
[@@deriving sexp, equal]

(* One component of a module's sig, for the open form. Every component is
   labeled in p17 (the sig's own labels), so opening needs NO user-supplied
   names — the form just previews what `N.<cname>` will bind. *)
type open_comp = {
  cname : string;
  cty : string;  (* "type" / "type = Int" for type components; the member type otherwise *)
}
[@@deriving sexp, equal]

(* The shape of a module (a Sig-typed value), for driving the open form. *)
type open_shape = {
  type_comps : open_comp list;
  fields : open_comp list;
}
[@@deriving sexp, equal]

type feedback =
  | Empty
  | Info of string
  | Err of string
  | Bound of { name : string; kind : kind; ty : string; hash : string }
  | Typed of { ty : string; value : string; open_shape : open_shape option }
[@@deriving sexp, equal]

(* One compatible rich editor for the selected term, for the detail-pane list. *)
type editor_offer = {
  oprovider : string;  (* provider definition hash *)
  oname : string;  (* its namespace name, or a short hash *)
  omine : bool;  (* true if THIS provider produced the selected term *)
}
[@@deriving sexp, equal]

(* An open rich-editor session. Only hashes live here: the widget tree is
   re-derived from (provider, model) on every render, so nothing structural — and
   in particular no closure — enters the Bonsai model. [target] is the term the
   editor was opened on, if any; committing rebinds its name when it had one. *)
type session = {
  provider : string;
  model : string;  (* current model term hash *)
  target : string option;  (* the term being edited, if opened on one *)
  ename : string;  (* name to bind on commit *)
  pname : string;  (* provider's display name *)
}
[@@deriving sexp, equal]

type t = {
  version : int;
  open_set : string list;  (* abstract-type hashes currently open *)
  selected : string option;  (* hash shown in the detail pane *)
  collapsed : string list;  (* namespace section path-prefixes collapsed in the browser *)
  ns_filter : string;  (* substring filter over the whole namespace *)
  sort_filter : sort_filter;  (* definition-sort filter (terms / types / labels / synonyms) *)
  ty_name : string;
  ty_body : string;
  ty_abstract : bool;
  (* the merged work area: one expression buffer, evaluated live, that can be
     bound (with an optional annotation) or opened as a module *)
  work_expr : string;  (* the live expression buffer *)
  work_fb : feedback;  (* live typecheck + eval of [work_expr]; no binding *)
  work_name : string;  (* name to bind / module name to open as *)
  work_ty : string;  (* optional annotation; synthesized if blank *)
  sel_open_name : string;  (* module name for opening the selected detail term *)
  feedback : feedback;  (* result of the last bind / create-type / open *)
  session : session option;  (* the open rich editor, if any *)
}
[@@deriving sexp, equal]

let initial : t =
  {
    version = 0;
    open_set = [];
    selected = None;
    collapsed = [];
    ns_filter = "";
    sort_filter = `All;
    ty_name = "";
    ty_body = "Int";
    ty_abstract = true;
    work_expr = "";
    work_fb = Empty;
    work_name = "";
    work_ty = "";
    sel_open_name = "";
    feedback = Empty;
    session = None;
  }

type action =
  | Toggle_open of string
  | Toggle_collapse of string
  | Set_ns_filter of string
  | Set_sort_filter of sort_filter
  | Unbind of string  (* delete a name; the definition stays in the store *)
  | Select of string
  | Set_ty_name of string
  | Set_ty_body of string
  | Toggle_ty_abstract
  | Set_work_expr of string
  | Set_work_fb of feedback
  | Set_work_name of string
  | Set_work_ty of string
  | Toggle_test of string
  | Set_sel_open_name of string
  | Open_module  (* open the work-area expression as a module *)
  | Open_selected  (* open the selected detail term as a module *)
  | Define
  | Create_type
  (* rich editors: open a provider (on a term, or fresh), step its model as the
     user interacts, then commit the expansion as a definition *)
  | Load_into_editor of string  (* dump a definition's source into the work area *)
  | Open_editor of { provider : string; target : string option }
  | Set_editor_model of string
  (* p19/MVU: a stored ACTION, to be folded into whatever the session's model is
     when this action is applied. It cannot be folded in the DOM handler: the widget
     tree closes over the model as of its render, so two events between two renders
     would fold both into the same stale model and lose one. Folding here — inside
     the state update, where the model is the state's — is what makes `update`
     worth having. Only a hash crosses this boundary, so the invariant that the
     Bonsai model never holds an arbor closure survives. *)
  | Apply_editor_action of string
  (* p20: an interaction that could not be carried out — an unresolvable name in the
     splice picker, or an action the store refused (a mis-typed splice IS refused, at
     ingest). These used to be `Vdom.Effect.Ignore`, which is the worst possible answer
     to "why did nothing happen?". *)
  | Editor_failed of string
  | Set_editor_name of string
  | Commit_editor
  | Close_editor
[@@deriving sexp]
