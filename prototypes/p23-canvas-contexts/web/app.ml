(* Two panes: the canvas (cells edited in place, with the store graph laid
   out from them) and an inspector for whatever is selected. *)
open! Core
open! Bonsai_web
open Bonsai.Let_syntax

module Action = struct
  type t = Model.action [@@deriving sexp, equal]
end

let component : Vdom.Node.t Bonsai.Computation.t =
  let%sub state_and_inject =
    Bonsai.state_machine0
      (module Model.Model)
      (module Action)
      ~default_model:Model.initial
      ~apply_action:(fun ~inject:_ ~schedule_event:_ m a -> Model.apply_action m a)
  in
  (* once a second (and on load): let the model forget nodes that have
     finished fading, and tell it the window width, which sets the layout's
     column widths *)
  let%sub get_time = Bonsai.Clock.get_current_time in
  let%sub () =
    Bonsai.Clock.every
      ~when_to_start_next_effect:`Every_multiple_of_period_blocking
      ~trigger_on_activate:true
      (Time_ns.Span.of_sec 1.0)
      (let%map _, inject = state_and_inject
       and get_time = get_time in
       Effect.bind get_time ~f:(fun t ->
         let width = Js_of_ocaml.Dom_html.window##.innerWidth in
         inject (Model.Tick (Time_ns.Span.to_sec (Time_ns.to_span_since_epoch t), width))))
  in
  let%arr m, inject = state_and_inject in
  Vdom.Node.div
    ~attrs:[ Vdom.Attr.class_ "app" ]
    [ Graph.view ~inject m; Detail.view ~inject m ]
;;
