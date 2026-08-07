(* Right pane: the selected definition. For an abstract type, its derived
   implementation set (the sealed ops that open it) — never its witness exposed
   as a usable equation. For a sealed op, what it opens. For a term, its type
   and a best-effort evaluated value. *)

open! Core
open! Bonsai_web
open Bonsai.Let_syntax
open P20_substrate

let label_of h =
  match Namespace.name_of Substrate.global.ns h with
  | Some n -> n
  | None -> Hash.short h

let view ~(state : State.t Bonsai.Value.t)
    ~(inject : (State.action -> unit Vdom.Effect.t) Bonsai.Value.t) :
    Vdom.Node.t Bonsai.Computation.t =
  let%arr state = state and inject = inject in
  let s = Substrate.global in
  let body =
    match state.selected with
    | None ->
        [ Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "detail-empty" ] [ Vdom.Node.text "select a definition" ] ]
    | Some h ->
        (* each name carries an ✕ — deleting a name is a namespace-only edit;
           the definition (content-addressed, name-free) stays in the store *)
        let name_chips =
          List.map (Namespace.names_of s.ns h) ~f:(fun n ->
              Vdom.Node.span
                ~attrs:[ Vdom.Attr.class_ "chip chip-name" ]
                [
                  Vdom.Node.text n;
                  Vdom.Node.span
                    ~attrs:
                      [
                        Vdom.Attr.classes [ "chip-unbind"; "clickable" ];
                        Vdom.Attr.create "title" ("delete the name '" ^ n ^ "' (the definition stays)");
                        Vdom.Attr.on_click (fun _ -> inject (State.Unbind n));
                      ]
                    [ Vdom.Node.text " \xc3\x97" ];
                ])
        in
        let header =
          Vdom.Node.div
            ~attrs:[ Vdom.Attr.class_ "detail-header" ]
            (Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "mono hash" ] [ Vdom.Node.text (Hash.short h) ]
            :: name_chips)
        in
        let rows =
          match Store.find s.store h with
          | None -> [ Vdom.Node.text "dangling hash" ]
          | Some (Definition.Label _) ->
              [ Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "detail-note" ] [ Vdom.Node.text "label (record-field identity)" ] ]
          (* p19: a parameterized type synonym. It is a definition — hash, names,
             aliases, the `src` button — but not a type: it only means anything
             applied, so there is no type row and nothing to evaluate. *)
          | Some (Definition.Synonym syn) ->
              let nm =
                Option.value (Namespace.name_of s.ns h) ~default:(Hash.short h)
              in
              [
                Vdom.Node.div
                  ~attrs:[ Vdom.Attr.class_ "detail-note" ]
                  [
                    Vdom.Node.text
                      (Printf.sprintf
                         "parameterized type synonym — notation for a type, expanded \
                          before anything is hashed. Write %s to use it."
                         (Pretty.synonym_header ~name:nm syn));
                  ];
                Vdom.Node.pre
                  ~attrs:[ Vdom.Attr.class_ "detail-src" ]
                  [
                    Vdom.Node.text
                      (Pretty.synonym ~ns:s.ns ~st:s.store ~name:nm syn);
                  ];
              ]
          | Some (Definition.Type (Tnode.Opaque { mint; witness })) ->
              (* every definition that unseals this type — operations and any
                 internal definition (e.g. tests) alike; the substrate makes no
                 distinction *)
              let unsealers = Store.unsealers s.store h in
              [
                Vdom.Node.div [ Vdom.Node.text (Printf.sprintf "opaque type — opaque(%s)" (Mint.short mint)) ];
                Vdom.Node.div
                  ~attrs:[ Vdom.Attr.class_ "detail-note" ]
                  [ Vdom.Node.text (Printf.sprintf "witness: %s (hidden from consumers)" (Pretty.ty ~ns:s.ns ~st:s.store witness)) ];
                Vdom.Node.h3
                  ~attrs:[ Vdom.Attr.class_ "section-title" ]
                  [ Vdom.Node.text (Printf.sprintf "unsealing definitions (%d)" (List.length unsealers)) ];
                Vdom.Node.div
                  ~attrs:[ Vdom.Attr.class_ "impl-list" ]
                  (List.map unsealers ~f:(fun o ->
                       let ty =
                         match Store.type_of s.store o with
                         | Some t -> Pretty.ty ~ns:s.ns ~st:s.store t
                         | None -> "?"
                       in
                       Vdom.Node.div
                         ~attrs:
                           [
                             Vdom.Attr.classes [ "impl-row"; "clickable" ];
                             Vdom.Attr.on_click (fun _ -> inject (State.Select o));
                           ]
                         [
                           Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "chip chip-name" ] [ Vdom.Node.text (label_of o) ];
                           Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "feedback-type" ] [ Vdom.Node.text (" : " ^ ty) ];
                         ]));
              ]
          | Some (Definition.Type (Tnode.Abstract mint)) ->
              [
                Vdom.Node.div [ Vdom.Node.text (Printf.sprintf "abstract type — abstract(%s)" (Mint.short mint)) ];
                Vdom.Node.div
                  ~attrs:[ Vdom.Attr.class_ "detail-note" ]
                  [ Vdom.Node.text "opened from a module — no representation is visible (not even a hidden witness)" ];
              ]
          | Some (Definition.Type (Tnode.Sig comps)) ->
              (* a signature: list its components, opaque/manifest/value *)
              let leaf nm = match String.rsplit2 nm ~on:'.' with Some (_, l) -> l | None -> nm in
              let label_name lh =
                match Namespace.name_of s.ns lh with Some nm -> leaf nm | None -> Hash.short lh
              in
              let ranks = Tnode.opaque_ranks comps in
              let tenv = List.map ranks ~f:label_name in
              let comp_row (lh, c) =
                let kind, ty_s =
                  match c with
                  | Tnode.Sopaque -> ("type", "(opaque — open mints fresh)")
                  | Tnode.Smanifest e ->
                      ("type", "= " ^ Pretty.ty_to_string ~ns:s.ns ~st:s.store ~prec:0 ~tenv e)
                  | Tnode.Sval t ->
                      ("val", ": " ^ Pretty.ty_to_string ~ns:s.ns ~st:s.store ~prec:0 ~tenv t)
                in
                Vdom.Node.div
                  ~attrs:[ Vdom.Attr.class_ "impl-row" ]
                  [
                    Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "open-field-kind" ] [ Vdom.Node.text kind ];
                    Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "chip chip-name" ] [ Vdom.Node.text (label_name lh) ];
                    Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "feedback-type" ] [ Vdom.Node.text (" " ^ ty_s) ];
                  ]
              in
              [
                Vdom.Node.div [ Vdom.Node.text "signature (translucent: opaque + manifest type members)" ];
                Vdom.Node.h3
                  ~attrs:[ Vdom.Attr.class_ "section-title" ]
                  [ Vdom.Node.text (Printf.sprintf "components (%d)" (List.length comps)) ];
                Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "impl-list" ] (List.map comps ~f:comp_row);
              ]
          | Some (Definition.Type _) ->
              [ Vdom.Node.div [ Vdom.Node.text ("concrete type = " ^ Pretty.ty ~ns:s.ns ~st:s.store h) ] ]
          | Some (Definition.Term node) ->
              let ty =
                match Store.type_of s.store h with
                | Some t -> Pretty.ty ~ns:s.ns ~st:s.store t
                | None -> "?"
              in
              let kind_row =
                match node with
                | Node.Seal { opens; _ } ->
                    Vdom.Node.div
                      ~attrs:[ Vdom.Attr.class_ "detail-note" ]
                      [ Vdom.Node.text ("sealed — opens " ^ String.concat ~sep:", " (List.map opens ~f:label_of)) ]
                | _ -> Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "detail-note" ] [ Vdom.Node.text "ordinary term" ]
              in
              let source_block label src =
                Vdom.Node.div
                  ~attrs:[ Vdom.Attr.class_ "detail-source" ]
                  [
                    Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "detail-note" ] [ Vdom.Node.text label ];
                    Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "source" ] [ Vdom.Node.text src ];
                  ]
              in
              let source_row =
                match node with
                | Node.Seal { impl; _ } -> (
                    match Store.find s.store impl with
                    | Some (Definition.Term inode) ->
                        source_block "implementation (over the witness):"
                          (Pretty.term ~ns:s.ns ~st:s.store inode)
                    | _ -> Vdom.Node.none)
                | _ -> source_block "definition:" (Pretty.term ~ns:s.ns ~st:s.store node)
              in
              let eval_row =
                match Eval.eval_top s.store (Node.Ref h) with
                | Ok v -> Vdom.Node.div [ Vdom.Node.text ("eval: " ^ Ops.value_to_string s v) ]
                | Error _ -> Vdom.Node.none
              in
              (* a Bool-typed term may be marked as a test *)
              let is_bool =
                match Store.type_of s.store h with
                | Some t -> Hash.equal t (Store.bool_type s.store)
                | None -> false
              in
              let test_row =
                if not is_bool then Vdom.Node.none
                else
                  let is_test = Attachment.has s.att ~aspect:"test" h in
                  let status =
                    if not is_test then Vdom.Node.none
                    else
                      match Ops.test_status s h with
                      | `Pass -> Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "test-pass" ] [ Vdom.Node.text " PASS" ]
                      | `Fail -> Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "test-fail" ] [ Vdom.Node.text " FAIL" ]
                      | `Error m -> Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "test-err" ] [ Vdom.Node.text (" ERR: " ^ m) ]
                  in
                  Vdom.Node.div
                    ~attrs:[ Vdom.Attr.class_ "detail-test" ]
                    [
                      Vdom.Node.button
                        ~attrs:
                          [
                            Vdom.Attr.classes [ "btn-mini"; (if is_test then "btn-open-on" else "") ];
                            Vdom.Attr.on_click (fun _ -> inject (State.Toggle_test h));
                          ]
                        [ Vdom.Node.text (if is_test then "unmark test" else "mark as test") ];
                      status;
                    ]
              in
              (* a module (sig-typed term) can be opened into the namespace from here *)
              let open_row =
                if not (Ops.is_module_term s h) then Vdom.Node.none
                else
                  Vdom.Node.div
                    ~attrs:[ Vdom.Attr.class_ "detail-open" ]
                    [
                      Vdom.Node.div
                        ~attrs:[ Vdom.Attr.class_ "detail-note" ]
                        [ Vdom.Node.text "module — open its type members into the namespace:" ];
                      Vdom.Node.input
                        ~attrs:
                          [
                            Vdom.Attr.type_ "text";
                            Vdom.Attr.class_ "detail-open-name";
                            Vdom.Attr.placeholder "module name (e.g. Box)";
                            Vdom.Attr.value_prop state.sel_open_name;
                            Vdom.Attr.create "autocomplete" "off";
                            Vdom.Attr.on_input (fun _ v -> inject (State.Set_sel_open_name v));
                          ]
                        ();
                      Vdom.Node.button
                        ~attrs:
                          [ Vdom.Attr.class_ "btn-mini"; Vdom.Attr.on_click (fun _ -> inject State.Open_selected) ]
                        [ Vdom.Node.text "open" ];
                    ]
              in
              (* the text route into editing this definition *)
              let src_row =
                Vdom.Node.div
                  ~attrs:[ Vdom.Attr.class_ "btn-row" ]
                  [
                    Vdom.Node.button
                      ~attrs:
                        [
                          Vdom.Attr.class_ "btn-mini";
                          Vdom.Attr.title
                            "pretty-print this definition into the work area (not every \
                             form re-parses — a Seal has no surface syntax)";
                          Vdom.Attr.on_click (fun _ -> inject (State.Load_into_editor h));
                        ]
                      [ Vdom.Node.text "open in editor" ];
                  ]
              in
              (* p20: the splices of a committed document. A term made by an editor is
                 `App(Ref(expand), Ref(model))`, and the model is where embedded
                 definitions live — so this reads the model's references and names
                 them. Shown here because the document itself holds hashes: arbor
                 cannot tell you which definition a subtree came from, and this is the
                 interface's answer to "what does this depend on". *)
              let splices_row =
                let model =
                  match Store.find s.store h with
                  | Some (Definition.Term (Node.App (Node.Ref _, Node.Ref m))) -> Some m
                  | _ -> None
                in
                match Option.map model ~f:(Ops.splices_of s) with
                | None | Some [] -> Vdom.Node.none
                | Some names ->
                    Vdom.Node.div
                      ~attrs:[ Vdom.Attr.class_ "detail-note" ]
                      [
                        Vdom.Node.text
                          (Printf.sprintf "splices (%d): %s" (List.length names)
                             (String.concat ~sep:", " names));
                      ]
              in
              (* Type-directed dispatch: every provider whose EXPANSION TYPE is
                 this term's type can view or edit it, and several may. The one
                 that produced the term is marked — it reopens by provenance
                 (the exact model), the others go through `absorb`. No compatible
                 provider means no section at all: plain text is the fallback. *)
              let editors_row =
                match Ops.editor_offers s h with
                | [] -> Vdom.Node.none
                | offers ->
                    let offer_btn (o : State.editor_offer) =
                      Vdom.Node.button
                        ~attrs:
                          [
                            Vdom.Attr.classes
                              [ "btn-mini"; (if o.omine then "btn-open-on" else "") ];
                            Vdom.Attr.title
                              (if o.omine then
                                 "made by this editor — reopens the exact model"
                               else "opens via absorb (may be lossy)");
                            Vdom.Attr.on_click (fun _ ->
                                inject
                                  (State.Open_editor
                                     { provider = o.oprovider; target = Some h }));
                          ]
                        [ Vdom.Node.text o.oname ]
                    in
                    Vdom.Node.div
                      ~attrs:[ Vdom.Attr.class_ "detail-editors" ]
                      [
                        Vdom.Node.div
                          ~attrs:[ Vdom.Attr.class_ "detail-note" ]
                          [
                            Vdom.Node.text
                              (Printf.sprintf "rich editors for this term (%d):"
                                 (List.length offers));
                          ];
                        Vdom.Node.div
                          ~attrs:[ Vdom.Attr.class_ "btn-row" ]
                          (List.map offers ~f:offer_btn);
                      ]
              in
              [
                Vdom.Node.div
                  ~attrs:[ Vdom.Attr.class_ "feedback-type" ]
                  [ Vdom.Node.text (": " ^ ty) ];
                kind_row;
                source_row;
                src_row;
                splices_row;
                editors_row;
                open_row;
                test_row;
                eval_row;
              ]
        in
        [ header; Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "detail-body" ] rows ]
  in
  Vdom.Node.div
    ~attrs:[ Vdom.Attr.class_ "detail-pane" ]
    (Vdom.Node.h2 ~attrs:[ Vdom.Attr.class_ "panel-title" ] [ Vdom.Node.text "detail" ] :: body)
