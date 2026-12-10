(* The substrate pipeline behind the editor's buttons: parse -> resolve ->
   commit / create / eval, returning a State.feedback. Mutations (ingest,
   namespace bind) happen here; app.ml bumps the version so views refresh. *)

open! Core
open P20_substrate

(* p20: the vocabularies this interface knows how to draw, most specific first.
   `Json.Ui` is `Ui` plus the splice picker (`upick`); a provider is recognized by
   whichever of these its `view` returns. The list lives here because it is an
   INTERFACE fact — a vocabulary is a set of tag names `widget_view.ml` can render. *)
let vocabs = [ "Json.Ui"; "Ui" ]

let inspect (s : Substrate.t) (h : Hash.t) : Rich_editor.provider option =
  Rich_editor.inspect_any ~vocabs s.store s.ns h

let ctx_of_open_set (open_set : string list) : Editing_context.t =
  let ctx = Editing_context.make () in
  List.iter open_set ~f:(fun h -> Editing_context.open_type ctx h);
  ctx

(* :let — minimal sealing decides Normal vs Sealed inside commit. The annotation
   is optional: a blank [ty] is synthesized from the term under the current open
   set (the same type the scratch area shows), so binding a checked expression
   needs no second type entry. An explicit annotation is still honored (e.g. to
   bind at an opaque type, or to assert a particular shape). *)
let define ~(s : Substrate.t) ~(open_set : string list) ~(name : string)
    ~(ty : string) ~(expr : string) : State.feedback =
  if String.is_empty (String.strip name) then State.Err "name is required"
  else
    match Parse.parse_expr expr with
    | Error e -> State.Err ("expr: " ^ e)
    | Ok sexpr -> (
        match Resolver.resolve ~ctx:[] ~ns:s.ns ~st:s.store sexpr with
        | Error e -> State.Err e
        | Ok node -> (
            (* resolve the annotation: explicit if given, else synthesize *)
            let ann_result =
              if String.is_empty (String.strip ty) then (
                let env = Store.build_env s.store in
                match Typecheck.synth_top env open_set node with
                | Error e -> Error ("cannot infer a type (annotate it?): " ^ e)
                | Ok h -> Ok h)
              else
                match Parse.parse_ty ty with
                | Error e -> Error ("type: " ^ e)
                | Ok sty ->
                    Resolver.resolve_ty ~ns:s.ns ~st:s.store ~mint:(Some s.mint_src) sty
            in
            match ann_result with
            | Error e -> State.Err e
            | Ok ann -> (
                let ctx = ctx_of_open_set open_set in
                match Editing_context.commit s.store ctx ~term:node ~ann with
                | Error e -> State.Err e
                | Ok (h, k) ->
                    (try Namespace.rebind s.ns ~name h with _ -> ());
                    let kind =
                      match k with `Sealed -> State.Sealed | `Normal -> State.Normal
                    in
                    State.Bound
                      {
                        name;
                        kind;
                        ty = Pretty.ty ~ns:s.ns ~st:s.store ann;
                        hash = Hash.short h;
                      })))

(* New type: abstract mints a fresh opaque (returns its hash so the caller can
   auto-open it); concrete binds the witness hash directly (an alias). *)
let create_type ~(s : Substrate.t) ~(name : string) ~(body : string)
    ~(abstract : bool) : State.feedback * string option =
  if String.is_empty (String.strip name) then (State.Err "name is required", None)
  else
    (* p19: a name written with parameters — `Ui[m]` — declares a parameterized
       type synonym instead of binding a type. Same two boxes, same button: a
       synonym is notation for a type, so it is the same gesture. It cannot be
       abstract (there is no hash to mint an opaque over). *)
    match Parse.parse_ty_decl ("type " ^ String.strip name ^ " = " ^ body) with
    | Ok (sname, params, sbody) when not abstract -> (
        match
          Resolver.declare_synonym ~ns:s.ns ~st:s.store ~mint:(Some s.mint_src)
            ~name:sname ~params sbody
        with
        | Error e -> (State.Err e, None)
        | Ok h ->
            ( State.Info
                (match Store.find_synonym s.store h with
                 | Some syn ->
                     Printf.sprintf "%s  %s"
                       (Pretty.synonym ~ns:s.ns ~st:s.store ~name:sname syn)
                       (Hash.short h)
                 | None -> Printf.sprintf "type synonym %s" sname),
              None ))
    | Ok _ ->
        ( State.Err "a parameterized type synonym cannot be made abstract", None )
    | Error _ -> (
    match Parse.parse_ty body with
    | Error e -> (State.Err ("type: " ^ e), None)
    | Ok sty -> (
        match Resolver.resolve_ty ~ns:s.ns ~st:s.store ~mint:(Some s.mint_src) sty with
        | Error e -> (State.Err e, None)
        | Ok witness ->
            if abstract then (
              let m = Mint.fresh s.mint_src in
              let opaque =
                Store.ingest_type s.store (Tnode.Opaque { mint = m; witness })
              in
              (try Namespace.rebind s.ns ~name opaque with _ -> ());
              ( State.Info
                  (Printf.sprintf "abstract type %s = opaque(%s) over %s" name
                     (Mint.short m)
                     (Pretty.ty ~ns:s.ns ~st:s.store witness)),
                Some opaque ))
            else (
              (try Namespace.rebind s.ns ~name witness with _ -> ());
              ( State.Info
                  (Printf.sprintf "type %s = %s" name
                     (Pretty.ty ~ns:s.ns ~st:s.store witness)),
                None ))))

(* p20: the splices in a model — the definitions it embeds, by display name.
   `Reify` emits data only, so every reference in a reified model is a splice; there is
   nothing else a `Ref` could be doing in there. This is how a splice gets NAMED in the
   interface: arbor itself cannot see which definition a subtree came from. *)
let splices_of (s : Substrate.t) (model : Hash.t) : string list =
  Store.references s.store model
  |> List.map ~f:(fun h ->
         match Namespace.name_of s.ns h with Some n -> n | None -> Hash.short h)
  |> List.sort ~compare:String.compare

(* leaf segment of a (possibly dotted) label name *)
let leaf nm = match String.rsplit2 nm ~on:'.' with Some (_, l) -> l | None -> nm

(* Generative n-ary open of a module [node] (a Sig-typed value): ONE Open node
   mints one fresh witness-less Abstract per opaque component. Every binding's
   name is recovered from the sig's own labels — `name.t` per type component
   (manifest components bind to their equations: the translucency payoff),
   `name` for the module, `name.f` per value member. Re-opening mints fresh,
   incompatible abstracts. *)
let open_module_node ~(s : Substrate.t) ~(name : string) ~(node : Node.t) :
    State.feedback =
  let name = String.strip name in
  if String.is_empty name then State.Err "module name is required"
  else
    match Open_module.open_package s.store s.mint_src node with
    | Error e -> State.Err ("open: " ^ e)
    | Ok { type_bindings; module_hash; fields } ->
        let bind_labeled (lh, h) =
          match Namespace.name_of s.ns lh with
          | Some nm -> (
              try Namespace.rebind s.ns ~name:(name ^ "." ^ leaf nm) h with _ -> ())
          | None -> ()
        in
        List.iter type_bindings ~f:bind_labeled;
        (try Namespace.rebind s.ns ~name module_hash with _ -> ());
        List.iter fields ~f:bind_labeled;
        let tystr =
          match Store.type_of s.store module_hash with
          | Some t -> Pretty.ty ~ns:s.ns ~st:s.store t
          | None -> "?"
        in
        let tlist =
          String.concat ~sep:", "
            (List.filter_map type_bindings ~f:(fun (lh, _) ->
                 Option.map (Namespace.name_of s.ns lh) ~f:(fun nm ->
                     name ^ "." ^ leaf nm)))
        in
        State.Info (Printf.sprintf "opened %s [%s];  %s : %s" name tlist name tystr)

(* Parse + resolve an expression, then open it (work-area gesture). *)
let open_module ~(s : Substrate.t) ~(name : string) ~(expr : string) :
    State.feedback =
  match Parse.parse_expr expr with
  | Error e -> State.Err ("expr: " ^ e)
  | Ok se -> (
      match Resolver.resolve ~ctx:[] ~ns:s.ns ~st:s.store se with
      | Error e -> State.Err e
      | Ok node -> open_module_node ~s ~name ~node)

(* Is the definition at [h] a term whose type is a sig? Used by the detail
   pane to show its one-click open affordance. *)
let is_module_term (s : Substrate.t) (h : Hash.t) : bool =
  match Store.find s.store h with
  | Some (Definition.Term _) -> (
      match Store.type_of s.store h with
      | Some t -> (
          match Store.find s.store t with
          | Some (Definition.Type (Tnode.Sig _)) -> true
          | _ -> false)
      | None -> false)
  | _ -> false

(* A test's status: derived live by evaluating it (no caching). *)
let test_status (s : Substrate.t) (h : Hash.t) : [ `Pass | `Fail | `Error of string ] =
  match Eval.eval_top s.store (Node.Ref h) with
  | Ok (Eval.VBool true) -> `Pass
  | Ok (Eval.VBool false) -> `Fail
  | Ok _ -> `Error "not a boolean"
  | Error m -> `Error m

(* ---- rich editors ---- *)

let display_name (s : Substrate.t) (h : Hash.t) : string =
  match Namespace.name_of s.ns h with Some n -> n | None -> Hash.short h

(* Render record fields by name in value output, now that we have a namespace. *)
let value_to_string (s : Substrate.t) (v : Eval.value) : string =
  Eval.to_string ~label_name:(fun lh -> Option.map (Namespace.name_of s.ns lh) ~f:leaf) v

let is_provider (s : Substrate.t) (h : Hash.t) : bool =
  Attachment.has s.att ~aspect:Rich_editor.aspect h
  && Option.is_some (inspect s h)

(* Which registered editor produced this term, if any — a structural check on
   `App(Ref(expand), Ref(model))`, so it costs one pattern-match per provider.
   Distinct from [is_provider]: a provider is an editor, this is a term MADE by
   one, and the browser badges them differently.

   [providers] is passed in rather than looked up, because this runs once per
   visible browser row: computing the provider list here made a render quadratic
   in (rows x providers) and was the editor lag. Callers hoist it. *)
let made_by ~(providers : Rich_editor.provider list) (s : Substrate.t) (h : Hash.t)
    : Rich_editor.provider option =
  List.find_map providers ~f:(fun p ->
      if Option.is_some (Rich_editor.provenance s.store p h) then Some p else None)

(* The text a definition would be edited as. Terms and types pretty-print
   name-aware; a label has no source form. Not guaranteed to re-parse — a `Seal`
   has no surface syntax — but the work area will say so, which is the honest
   feedback. *)
let source_text (s : Substrate.t) (h : Hash.t) : string option =
  match Store.find s.store h with
  | Some (Definition.Term node) -> Some (Pretty.term ~ns:s.ns ~st:s.store node)
  | Some (Definition.Type _) -> Some (Pretty.ty ~ns:s.ns ~st:s.store h)
  (* p19: a synonym's source form is its BODY, printed under its parameters; the
     caller pairs it with `Pretty.synonym_header` in the name box, which is the
     gesture that declares one. *)
  | Some (Definition.Synonym syn) -> Some (Pretty.synonym_body ~ns:s.ns ~st:s.store syn)
  | Some (Definition.Label _) | None -> None

(* The compatible editors for the selected term: type-directed dispatch. Several
   may apply, and each can view/edit the term — via provenance when it produced
   the term, else via [absorb]. An empty list is the ordinary answer (plain text). *)
let editor_offers (s : Substrate.t) (h : Hash.t) : State.editor_offer list =
  match Store.find s.store h with
  | Some (Definition.Term _) -> (
      match Store.type_of s.store h with
      | None -> []
      | Some ty ->
          Rich_editor.compatible ~vocabs s.store s.ns s.att ~ty
          |> List.map ~f:(fun (p : Rich_editor.provider) ->
                 {
                   State.oprovider = p.def;
                   oname = display_name s p.def;
                   omine = Option.is_some (Rich_editor.provenance s.store p h);
                 }))
  | _ -> []

(* Open an editor. On a target term: recover the exact model if this provider
   produced it (free, by structure), else absorb the term's value. With no
   target: the provider's [init]. *)
let open_editor ~(s : Substrate.t) ~(provider : string) ~(target : string option) :
    (State.session, string) Result.t =
  match inspect s provider with
  | None -> Error "not a rich editor"
  | Some p ->
      let model =
        match target with
        | None -> Rich_editor.fresh_model s.store p
        | Some t -> (
            match Rich_editor.provenance s.store p t with
            | Some m -> Ok m
            | None -> Rich_editor.absorb_into s.store p ~term:t)
      in
      Result.map model ~f:(fun model ->
          {
            State.provider;
            model;
            target;
            ename =
              (match target with
               | Some t -> Option.value (Namespace.name_of s.ns t) ~default:""
               | None -> "");
            pname = display_name s provider;
          })

(* Commit: ingest `expand model` and bind it. The committed term's own structure
   is the provenance record, so reopening this editor on it is a pattern-match. *)
let commit_editor ~(s : Substrate.t) ~(session : State.session) : State.feedback =
  let name = String.strip session.ename in
  if String.is_empty name then State.Err "a name is required to commit"
  else
    match inspect s session.provider with
    | None -> State.Err "not a rich editor"
    | Some p -> (
        match Rich_editor.invoke s.store p ~model:session.model with
        | Error e -> State.Err e
        | Ok h ->
            (try Namespace.rebind s.ns ~name h with _ -> ());
            let ty =
              match Store.type_of s.store h with
              | Some t -> Pretty.ty ~ns:s.ns ~st:s.store t
              | None -> "?"
            in
            State.Bound { name; kind = State.Normal; ty; hash = Hash.short h })

(* Evaluate a bare expression under the current open set; show type + value. *)
let eval ~(s : Substrate.t) ~(open_set : string list) ~(expr : string) :
    State.feedback =
  if String.is_empty (String.strip expr) then State.Empty
  else
    match Parse.parse_expr expr with
    | Error e -> State.Err e
    | Ok sexpr -> (
        match Resolver.resolve ~ctx:[] ~ns:s.ns ~st:s.store sexpr with
        | Error e -> State.Err e
        | Ok node -> (
            let env = Store.build_env s.store in
            match Typecheck.synth_top env open_set node with
            | Error e -> State.Err ("type error: " ^ e)
            | Ok t -> (
                let ty = Pretty.ty ~ns:s.ns ~st:s.store t in
                (* a module's sig drives the open form: every binding it would
                   create is previewed by name, types included *)
                let label_name lh =
                  match Namespace.name_of s.ns lh with
                  | Some nm -> leaf nm
                  | None -> Hash.short lh
                in
                let open_shape =
                  match Open_module.inspect s.store node with
                  | Some { type_comps; val_comps } ->
                      (* opaques come first in rank order, so their leaf names
                         are exactly the tenv for printing the member types *)
                      let tenv =
                        List.filter_map type_comps ~f:(fun (lh, m) ->
                            match m with None -> Some (label_name lh) | Some _ -> None)
                      in
                      Some
                        {
                          State.type_comps =
                            List.map type_comps ~f:(fun (lh, m) ->
                                {
                                  State.cname = label_name lh;
                                  cty =
                                    (match m with
                                     | None -> "type (opaque — mints fresh)"
                                     | Some eq ->
                                         "type = "
                                         ^ Pretty.ty_to_string ~ns:s.ns ~st:s.store
                                             ~prec:0 ~tenv eq);
                                });
                          fields =
                            List.map val_comps ~f:(fun (lh, ft) ->
                                {
                                  State.cname = label_name lh;
                                  cty =
                                    Pretty.ty_to_string ~ns:s.ns ~st:s.store ~prec:0
                                      ~tenv ft;
                                });
                        }
                  | None -> None
                in
                (* three outcomes, distinctly: a stuck term is WRONG, an
                   exhausted budget only means the term is EXPENSIVE, and
                   telling a user their correct deep recursion is "stuck" is a
                   lie the evaluator no longer has to tell *)
                match Eval.run s.store node with
                | Eval.Value v ->
                    State.Typed { ty; value = value_to_string s v; open_shape }
                | Eval.Stuck_at m ->
                    State.Typed { ty; value = "(stuck: " ^ m ^ ")"; open_shape }
                | Eval.Exhausted ->
                    State.Typed
                      {
                        ty;
                        value =
                          Printf.sprintf
                            "(too expensive to preview — over %d steps; not an error)"
                            Eval.default_fuel;
                        open_shape;
                      }
                | Eval.Too_deep ->
                    State.Typed
                      {
                        ty;
                        value = "(nested too deeply to preview; not an error)";
                        open_shape;
                      })))
