(* Top-level Bonsai computation. Three-pane layout: namespace browser (left),
   editor + editing-context (center), detail (right). Substrate-mutating actions
   run the Ops pipeline and bump [version] so the views re-read fresh state. *)

open! Core
open! Bonsai_web
open Bonsai.Let_syntax
open P20_substrate

module Action = struct
  type t = State.action [@@deriving sexp_of]
end

let apply_action ~inject:_ ~schedule_event:_ (m : State.t) (a : State.action) : State.t =
  (* [bump] re-renders; [bump_ns] also drops the rich-editor memo. `inspect` is
     cached per definition hash across renders, and the only thing that can
     invalidate it is a NAMESPACE change (which labels the component names
     resolve to) — so binding gestures use [bump_ns] and everything else, notably
     the per-drag [Set_editor_model], stays warm. *)
  let bump (m : State.t) = { m with version = m.version + 1 } in
  let bump_ns (m : State.t) =
    Rich_editor.invalidate ();
    bump m
  in
  let s = Substrate.global in
  match a with
  | State.Toggle_open h ->
      let open_set =
        if List.mem m.open_set h ~equal:String.equal then
          List.filter m.open_set ~f:(fun x -> not (String.equal x h))
        else h :: m.open_set
      in
      { m with open_set }
  | State.Toggle_collapse path ->
      let collapsed =
        if List.mem m.collapsed path ~equal:String.equal then
          List.filter m.collapsed ~f:(fun x -> not (String.equal x path))
        else path :: m.collapsed
      in
      { m with collapsed }
  | State.Set_ns_filter v -> { m with ns_filter = v }
  | State.Set_sort_filter f -> { m with sort_filter = f }
  | State.Unbind name ->
      Namespace.unbind s.ns ~name;
      bump_ns m
  | State.Select h -> { m with selected = Some h }
  | State.Set_ty_name v -> { m with ty_name = v }
  | State.Set_ty_body v -> { m with ty_body = v }
  | State.Toggle_ty_abstract -> { m with ty_abstract = not m.ty_abstract }
  | State.Set_work_expr v -> { m with work_expr = v }
  | State.Set_work_fb fb -> { m with work_fb = fb }
  | State.Set_work_name v -> { m with work_name = v }
  | State.Set_work_ty v -> { m with work_ty = v }
  | State.Set_sel_open_name v -> { m with sel_open_name = v }
  | State.Open_module ->
      let fb = Ops.open_module ~s ~name:m.work_name ~expr:m.work_expr in
      bump_ns { m with feedback = fb }
  | State.Open_selected ->
      let fb =
        match m.selected with
        | None -> State.Err "no definition selected"
        | Some h -> Ops.open_module_node ~s ~name:m.sel_open_name ~node:(Node.Ref h)
      in
      bump_ns { m with feedback = fb }
  | State.Toggle_test h ->
      let att = Substrate.global.att in
      if Attachment.has att ~aspect:"test" h then Attachment.unmark att ~aspect:"test" h
      else Attachment.mark att ~aspect:"test" h;
      bump m
  | State.Define ->
      let fb =
        Ops.define ~s ~open_set:m.open_set ~name:m.work_name ~ty:m.work_ty ~expr:m.work_expr
      in
      bump_ns { m with feedback = fb }
  | State.Load_into_editor h -> (
      (* the text route into editing an existing definition: pretty-print it into
         the work area and prefill its name, so re-binding replaces it *)
      match Ops.source_text s h with
      | None -> { m with feedback = State.Err "this definition has no source form" }
      | Some txt ->
          let fb = Ops.eval ~s ~open_set:m.open_set ~expr:txt in
          let name = Option.value (Namespace.name_of s.ns h) ~default:"" in
          let is_type =
            match Store.find s.store h with
            | Some (Definition.Type _) | Some (Definition.Synonym _) -> true
            | _ -> false
          in
          (* a synonym's name box carries its parameters — `Ui[t]` — because that is
             what declares one; everything else goes in by its plain name *)
          let ty_name =
            match Store.find s.store h with
            | Some (Definition.Synonym syn) -> Pretty.synonym_header ~name syn
            | _ -> name
          in
          if is_type then
            (* types are authored in the type section, not the work area *)
            { m with ty_name; ty_body = txt; feedback = State.Info ("loaded type " ^ name) }
          else { m with work_expr = txt; work_fb = fb; work_name = name; feedback = State.Empty })
  | State.Open_editor { provider; target } -> (
      match Ops.open_editor ~s ~provider ~target with
      | Error e -> { m with feedback = State.Err ("open editor: " ^ e) }
      | Ok session -> bump { m with session = Some session; feedback = State.Empty })
  | State.Set_editor_model mh -> (
      (* the new model is already ingested by the widget's own handler, so this
         only advances the session; bump so the view re-renders from it *)
      match m.session with
      | None -> m
      | Some sn -> bump { m with session = Some { sn with model = mh } })
  | State.Editor_failed msg -> { m with feedback = State.Err msg }
  | State.Apply_editor_action ah -> (
      (* MVU: fold the action into the CURRENT model. Bonsai applies queued actions
         in order over the model, so two clicks in one frame compose here where they
         could not in the handler. *)
      match m.session with
      | None -> m
      | Some sn -> (
          match Ops.inspect s sn.provider with
          | None -> { m with feedback = State.Err "this definition is no longer a rich editor" }
          | Some p -> (
              match Rich_editor.fold_action s.store p ~action:ah ~model:sn.model with
              | Ok mh -> bump { m with session = Some { sn with model = mh } }
              | Error e -> { m with feedback = State.Err ("update: " ^ e) })))
  | State.Set_editor_name v -> (
      match m.session with
      | None -> m
      | Some sn -> { m with session = Some { sn with ename = v } })
  | State.Commit_editor -> (
      match m.session with
      | None -> { m with feedback = State.Err "no editor is open" }
      | Some session ->
          let fb = Ops.commit_editor ~s ~session in
          let session = match fb with State.Bound _ -> None | _ -> Some session in
          bump_ns { m with feedback = fb; session })
  | State.Close_editor -> { m with session = None }
  | State.Create_type ->
      let fb, opened = Ops.create_type ~s ~name:m.ty_name ~body:m.ty_body ~abstract:m.ty_abstract in
      let open_set =
        match opened with
        | Some h when not (List.mem m.open_set h ~equal:String.equal) -> h :: m.open_set
        | _ -> m.open_set
      in
      bump_ns { m with feedback = fb; open_set }

let component : Vdom.Node.t Bonsai.Computation.t =
  let%sub state_and_inject =
    Bonsai.state_machine0
      (module struct
        type t = State.t [@@deriving sexp, equal]
      end)
      (module Action)
      ~default_model:State.initial ~apply_action
  in
  let%sub state =
    let%arr s, _ = state_and_inject in
    s
  in
  let%sub inject =
    let%arr _, f = state_and_inject in
    f
  in
  let%sub browser = Browser.view ~state ~inject in
  let%sub editor = Editor.view ~state ~inject in
  let%sub detail = Detail.view ~state ~inject in
  let%arr browser = browser and editor = editor and detail = detail in
  Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "app" ] [ browser; editor; detail ]
