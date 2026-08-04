(* Left pane: the namespace, one row per binding. Abstract types carry an
   "open for edit" / "close" toggle (browser-driven editing context); the open
   ones are highlighted. Clicking a name opens it in the detail pane. *)

open! Core
open! Bonsai_web
open Bonsai.Let_syntax
open P19_substrate

let badge cls txt =
  Vdom.Node.span ~attrs:[ Vdom.Attr.classes [ "badge"; cls ] ] [ Vdom.Node.text txt ]

let test_badge status =
  let cls, txt =
    match status with
    | `Pass -> ("test-pass", "pass")
    | `Fail -> ("test-fail", "fail")
    | `Error _ -> ("test-err", "err")
  in
  Vdom.Node.span ~attrs:[ Vdom.Attr.classes [ "badge"; cls ] ] [ Vdom.Node.text txt ]

(* the trailing controls of a bound row: a kind badge — or, for a term carrying
   the `test` aspect, its live pass/fail badge — then the short hash, and (for an
   abstract type) the editing-context toggle. Compact so the row never wraps. *)
let binding_controls ~(inject : State.action -> unit Vdom.Effect.t)
    ~(open_set : string list) ~(providers : Rich_editor.provider list) (h : Hash.t) :
    Vdom.Node.t list =
  let s = Substrate.global in
  let is_open = List.mem open_set h ~equal:String.equal in
  let is_test =
    match Store.find s.store h with
    | Some (Definition.Term _) -> Attachment.has s.att ~aspect:"test" h
    | _ -> false
  in
  let kind_badge, toggle =
    if is_test then (test_badge (Ops.test_status s h), [])
    else
      match Store.find s.store h with
      | Some (Definition.Type (Tnode.Opaque _)) ->
          (* opaque: a hidden-but-known representation (a witness you can unseal) *)
          ( badge "badge-opaque" "opaque",
            [
              Vdom.Node.button
                ~attrs:
                  [
                    Vdom.Attr.classes [ "btn-edit"; (if is_open then "btn-open-on" else "") ];
                    Vdom.Attr.on_click (fun _ -> inject (State.Toggle_open h));
                  ]
                [ Vdom.Node.text (if is_open then "editing" else "edit") ];
            ] )
      | Some (Definition.Type (Tnode.Abstract _)) ->
          (* abstract: no representation at all (extracted by opening a module) *)
          (badge "badge-abstract" "abstract", [])
      | Some (Definition.Type (Tnode.Sig _)) -> (badge "badge-type" "sig", [])
      | Some (Definition.Type _) -> (badge "badge-type" "type", [])
      | Some (Definition.Term (Node.Seal _)) -> (badge "badge-sealed" "sealed", [])
      | Some (Definition.Term _) -> (badge "badge-term" "term", [])
      | Some (Definition.Label _) -> (badge "badge-abstract" "label", [])
      | None -> (badge "badge-term" "?", [])
  in
  (* Two DIFFERENT badges, both additive (a provider is a module and has already
     earned its kind badge):
       `editor` — this definition IS a rich editor; click opens it on a new value
       `made:<n>` — this definition was MADE by editor <n>; click reopens it there,
                    recovering the exact model by provenance
     They were one badge at first, which made an editor and its output
     indistinguishable in the tree. *)
  let editor_badge =
    if Ops.is_provider s h then
      [
        Vdom.Node.button
          ~attrs:
            [
              Vdom.Attr.classes [ "badge"; "badge-editor"; "badge-clickable" ];
              Vdom.Attr.title "a rich editor — open it on a new definition";
              Vdom.Attr.on_click (fun _ ->
                  inject (State.Open_editor { provider = h; target = None }));
            ]
          [ Vdom.Node.text "editor" ];
      ]
    else
      match Ops.made_by ~providers s h with
      | None -> []
      | Some p ->
          let nm = Ops.display_name s p.def in
          [
            Vdom.Node.button
              ~attrs:
                [
                  Vdom.Attr.classes [ "badge"; "badge-made"; "badge-clickable" ];
                  Vdom.Attr.title ("made by " ^ nm ^ " — reopen with its exact model");
                  Vdom.Attr.on_click (fun _ ->
                      inject (State.Open_editor { provider = p.def; target = Some h }));
                ]
              [ Vdom.Node.text ("made: " ^ Ops.leaf nm) ];
          ]
  in
  (* the text route: dump this definition's source into the work area *)
  let edit_text =
    match Store.find s.store h with
    | Some (Definition.Label _) | None -> []
    | Some _ ->
        [
          Vdom.Node.button
            ~attrs:
              [
                Vdom.Attr.class_ "btn-src";
                Vdom.Attr.title "load source into the editor";
                Vdom.Attr.on_click (fun _ -> inject (State.Load_into_editor h));
              ]
            [ Vdom.Node.text "src" ];
        ]
  in
  [
    kind_badge;
    Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "mono hash" ] [ Vdom.Node.text (Hash.short h) ];
  ]
  @ editor_badge
  @ edit_text
  @ toggle

let row_classes ~(open_set : string list) ~(selected : string option) (h : Hash.t) =
  let sel = match selected with Some s when String.equal s h -> "row-selected" | _ -> "" in
  let opn = if List.mem open_set h ~equal:String.equal then "row-open" else "" in
  [ "browser-row"; sel; opn ]

(* A leaf binding (no children): the last path segment + its controls. *)
let leaf_row ~(inject : State.action -> unit Vdom.Effect.t) ~(state : State.t)
    ~(providers : Rich_editor.provider list) ~(seg : string) (h : Hash.t) : Vdom.Node.t =
  Vdom.Node.div
    ~attrs:[ Vdom.Attr.classes (row_classes ~open_set:state.open_set ~selected:state.selected h) ]
    (Vdom.Node.span
       ~attrs:
         [
           Vdom.Attr.classes [ "browser-name"; "clickable" ];
           Vdom.Attr.on_click (fun _ -> inject (State.Select h));
         ]
       [ Vdom.Node.text seg ]
    :: binding_controls ~inject ~open_set:state.open_set ~providers h)

(* A section header: a collapse triangle + the segment. If the section path is
   itself a binding (e.g. an opened module Box that also has Box.t/Box.empty),
   the header doubles as that binding's row. *)
let section_header ~(inject : State.action -> unit Vdom.Effect.t) ~(state : State.t)
    ~(providers : Rich_editor.provider list) ~(seg : string) ~(path : string)
    ~(collapsed : bool) ~(direct : Hash.t option) : Vdom.Node.t =
  let triangle =
    Vdom.Node.span
      ~attrs:
        [
          Vdom.Attr.classes [ "tree-triangle"; "clickable" ];
          Vdom.Attr.on_click (fun _ -> inject (State.Toggle_collapse path));
        ]
      [ Vdom.Node.text (if collapsed then "\xe2\x96\xb6" else "\xe2\x96\xbc") ]
  in
  let name_node, controls, hl =
    match direct with
    | Some h ->
        ( Vdom.Node.span
            ~attrs:
              [
                Vdom.Attr.classes [ "browser-name"; "clickable" ];
                Vdom.Attr.on_click (fun _ -> inject (State.Select h));
              ]
            [ Vdom.Node.text seg ],
          binding_controls ~inject ~open_set:state.open_set ~providers h,
          row_classes ~open_set:state.open_set ~selected:state.selected h )
    | None ->
        ( Vdom.Node.span
            ~attrs:
              [
                Vdom.Attr.classes [ "browser-name"; "clickable"; "tree-section" ];
                Vdom.Attr.on_click (fun _ -> inject (State.Toggle_collapse path));
              ]
            [ Vdom.Node.text seg ],
          [],
          [ "browser-row" ] )
  in
  Vdom.Node.div ~attrs:[ Vdom.Attr.classes ("tree-header" :: hl) ] (triangle :: name_node :: controls)

(* Render a level of the tree from entries given as (remaining_segments, hash).
   Entries are pre-sorted by full name so same-first-segment rows are adjacent. *)
let rec render_nodes ~(inject : State.action -> unit Vdom.Effect.t) ~(state : State.t)
    ~(providers : Rich_editor.provider list) ~(prefix : string)
    (entries : (string list * Hash.t) list) : Vdom.Node.t list =
  List.group entries ~break:(fun (a, _) (b, _) ->
      not (String.equal (List.hd_exn a) (List.hd_exn b)))
  |> List.concat_map ~f:(fun group ->
         let seg = match group with (s :: _, _) :: _ -> s | _ -> "?" in
         let path = if String.is_empty prefix then seg else prefix ^ "." ^ seg in
         let direct =
           List.find_map group ~f:(fun (segs, h) ->
               match segs with [ _ ] -> Some h | _ -> None)
         in
         let children =
           List.filter_map group ~f:(fun (segs, h) ->
               match segs with _ :: (_ :: _ as rest) -> Some (rest, h) | _ -> None)
         in
         if List.is_empty children then
           match direct with
           | Some h -> [ leaf_row ~inject ~state ~providers ~seg h ]
           | None -> []
         else
           (* honor the collapsed set even while filtering, so a section can be
              collapsed mid-filter (a filter narrows entries; it no longer forces
              every section open) *)
           let collapsed = List.mem state.collapsed path ~equal:String.equal in
           let header =
             section_header ~inject ~state ~providers ~seg ~path ~collapsed ~direct
           in
           if collapsed then [ Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "tree-node" ] [ header ] ]
           else
             [
               Vdom.Node.div
                 ~attrs:[ Vdom.Attr.class_ "tree-node" ]
                 [
                   header;
                   Vdom.Node.div
                     ~attrs:[ Vdom.Attr.class_ "tree-children" ]
                     (render_nodes ~inject ~state ~providers ~prefix:path children);
                 ];
             ])

(* Footer pinned to the bottom: live pass/fail tally across the `test`-aspect
   bindings that pass [keep] (so it tracks the namespace filter). Tests live
   inline in the tree (each shows its own pass/fail badge); this bar is the
   running total for what's currently shown, colored by health. *)
let tests_summary ~(keep : Hash.t -> bool) () : Vdom.Node.t =
  let s = Substrate.global in
  let results =
    Attachment.marked s.att ~aspect:"test"
    |> List.filter ~f:keep
    |> List.map ~f:(fun h -> Ops.test_status s h)
  in
  let pass = List.count results ~f:(function `Pass -> true | _ -> false) in
  let total = List.length results in
  let fail = total - pass in
  let cls =
    if total = 0 then "tests-summary"
    else if fail = 0 then "tests-summary all-pass"
    else "tests-summary has-fail"
  in
  Vdom.Node.div ~attrs:[ Vdom.Attr.class_ cls ]
    ([
       Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "tests-summary-label" ] [ Vdom.Node.text "tests" ];
       Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "tests-pass" ]
         [ Vdom.Node.text (Printf.sprintf "%d passing" pass) ];
     ]
    @ (if fail > 0 then
         [
           Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "tests-fail" ]
             [ Vdom.Node.text (Printf.sprintf "%d failing" fail) ];
         ]
       else [])
    @ [
        Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "tests-summary-total" ]
          [ Vdom.Node.text (Printf.sprintf "/ %d" total) ];
      ])

let view ~(state : State.t Bonsai.Value.t)
    ~(inject : (State.action -> unit Vdom.Effect.t) Bonsai.Value.t) :
    Vdom.Node.t Bonsai.Computation.t =
  let%arr state = state and inject = inject in
  let s = Substrate.global in
  let _ = state.version in
  (* ONCE per render, not once per row: every row asks whether it is an editor or
     was made by one, and recomputing this list per row was the editor lag. *)
  let providers = Rich_editor.all s.store s.ns s.att in
  let flt = String.strip state.ns_filter in
  let filtering =
    (not (String.is_empty flt)) || not (State.equal_sort_filter state.sort_filter `All)
  in
  let flt_lc = String.lowercase flt in
  (* one predicate, shared by the tree and the tally: a name passes if there's no
     filter, or it contains the filter substring (case-insensitive) *)
  let name_matches name =
    String.is_empty flt
    || String.is_substring (String.lowercase name) ~substring:flt_lc
  in
  (* the filter also searches hashes, so a hash copied out of the detail pane or
     a `#` prefix pasted from anywhere finds its definition *)
  let hash_matches h =
    (not (String.is_empty flt))
    && String.is_substring (String.lowercase h)
         ~substring:(String.chop_prefix_if_exists flt_lc ~prefix:"#")
  in
  let row_matches h = List.exists (Namespace.names_of s.ns h) ~f:name_matches || hash_matches h in
  (* the sort filter keeps only bindings whose definition is of that sort *)
  let sort_matches h =
    match state.sort_filter, Store.find s.store h with
    | `All, _ -> true
    | `Terms, Some (Definition.Term _) -> true
    | `Types, Some (Definition.Type _) -> true
    | `Labels, Some (Definition.Label _) -> true
    | _, _ -> false
  in
  let keep h = sort_matches h && row_matches h in
  let entries =
    Namespace.entries s.ns
    |> List.filter ~f:(fun (name, h) ->
           sort_matches h && (name_matches name || hash_matches h))
    |> List.sort ~compare:(fun (a, _) (b, _) -> String.compare a b)
    |> List.map ~f:(fun (name, h) -> (String.split name ~on:'.', h))
  in
  (* Definitions with NO namespace name — intermediate types, superseded terms,
     anything reachable only by hash. Only shown while filtering: the store holds
     hundreds of them and they would swamp the tree by default. *)
  let unnamed_cap = 60 in
  let unnamed_all =
    if not filtering then []
    else
      Store.entries s.store
      |> List.filter ~f:(fun (h, _) ->
             List.is_empty (Namespace.names_of s.ns h) && sort_matches h && hash_matches h)
      |> List.sort ~compare:(fun (a, _) (b, _) -> String.compare a b)
  in
  let unnamed = List.take unnamed_all unnamed_cap in
  let dropped = List.length unnamed_all - List.length unnamed in
  let filter_input =
    Vdom.Node.input
      ~attrs:
        [
          Vdom.Attr.type_ "text";
          Vdom.Attr.class_ "ns-filter";
          Vdom.Attr.placeholder "filter by name or hash (e.g. Paint, Tests, #a3f)";
          Vdom.Attr.value_prop state.ns_filter;
          Vdom.Attr.create "autocomplete" "off";
          Vdom.Attr.create "spellcheck" "false";
          Vdom.Attr.on_input (fun _ v -> inject (State.Set_ns_filter v));
        ]
      ()
  in
  let sort_chips =
    let chip (f : State.sort_filter) label =
      let active = State.equal_sort_filter state.sort_filter f in
      Vdom.Node.button
        ~attrs:
          [
            Vdom.Attr.classes [ "btn-mini"; "sort-chip"; (if active then "btn-open-on" else "") ];
            Vdom.Attr.on_click (fun _ -> inject (State.Set_sort_filter f));
          ]
        [ Vdom.Node.text label ]
    in
    Vdom.Node.div
      ~attrs:[ Vdom.Attr.class_ "sort-filter-row" ]
      [ chip `All "all"; chip `Terms "terms"; chip `Types "types"; chip `Labels "labels" ]
  in
  let tree =
    if List.is_empty entries && List.is_empty unnamed then
      [
        Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "feedback-empty" ]
          [ Vdom.Node.text (if filtering then "(no matches)" else "(empty)") ];
      ]
    else render_nodes ~inject ~state ~providers ~prefix:"" entries
  in
  (* the unnamed section: no names, so rows are labeled by short hash *)
  let unnamed_section =
    if List.is_empty unnamed then []
    else
      [
        Vdom.Node.div
          ~attrs:[ Vdom.Attr.class_ "unnamed-section" ]
          (Vdom.Node.div
             ~attrs:[ Vdom.Attr.class_ "unnamed-header" ]
             [
               Vdom.Node.text
                 (Printf.sprintf "unnamed (%d%s)" (List.length unnamed)
                    (if dropped > 0 then Printf.sprintf " of %d" (List.length unnamed_all)
                     else ""));
             ]
          :: List.map unnamed ~f:(fun (h, _) ->
                 leaf_row ~inject ~state ~providers ~seg:(Hash.short h) h)
          @ (if dropped > 0 then
               [
                 Vdom.Node.div
                   ~attrs:[ Vdom.Attr.class_ "detail-note" ]
                   [
                     Vdom.Node.text
                       (Printf.sprintf "%d more not shown — narrow the filter" dropped);
                   ];
               ]
             else []));
      ]
  in
  (* p19: parameterized type synonyms. They are not definitions — a synonym has no
     hash, because `Ui[m]` denotes a function from types to types — so they cannot
     appear in the tree above, and there is nothing to click through to. What there
     IS, is the text the user wrote, which is the one thing the store cannot keep.
     Listing them makes the widget vocabulary visible as the thing it is: notation,
     over definitions that ARE in the tree (`Ui.slider`, `Ui.map`, …). *)
  let synonym_section =
    let syns =
      Namespace.synonyms s.ns
      |> List.filter ~f:(fun (name, (syn : Namespace.synonym)) ->
             (not filtering)
             || String.is_substring (String.lowercase name) ~substring:(String.lowercase flt)
             || String.is_substring (String.lowercase syn.src)
                  ~substring:(String.lowercase flt))
    in
    if List.is_empty syns || not (State.equal_sort_filter state.sort_filter `All) then []
    else
      [
        Vdom.Node.div
          ~attrs:[ Vdom.Attr.class_ "unnamed-section" ]
          (Vdom.Node.div
             ~attrs:[ Vdom.Attr.class_ "unnamed-header" ]
             [
               Vdom.Node.text
                 (Printf.sprintf "type synonyms (%d) — notation, not definitions"
                    (List.length syns));
             ]
          (* stacked rather than a `browser-row`: a synonym's source is the whole
             point of listing it, and it is far too long to sit beside the name *)
          :: List.map syns ~f:(fun (name, (syn : Namespace.synonym)) ->
                 Vdom.Node.div
                   ~attrs:[ Vdom.Attr.class_ "syn-row" ]
                   [
                     Vdom.Node.div
                       ~attrs:[ Vdom.Attr.class_ "syn-name" ]
                       [ Vdom.Node.text (Namespace.synonym_header name syn) ];
                     Vdom.Node.div
                       ~attrs:[ Vdom.Attr.class_ "syn-src" ]
                       [ Vdom.Node.text syn.src ];
                   ]));
      ]
  in
  Vdom.Node.div
    ~attrs:[ Vdom.Attr.class_ "browser-pane" ]
    ([
       Vdom.Node.h2 ~attrs:[ Vdom.Attr.class_ "panel-title" ] [ Vdom.Node.text "namespace" ];
       filter_input;
       sort_chips;
     ]
    @ tree
    @ unnamed_section
    @ synonym_section
    @ [ tests_summary ~keep () ])
