(* Three panes: canvases, the store graph, the selected object. *)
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
  let%arr m, inject = state_and_inject in
  Vdom.Node.div
    ~attrs:[ Vdom.Attr.class_ "app" ]
    [ Canvases.view ~inject m; Graph.view ~inject m; Detail.view ~inject m ]
;;
