(* Two panes: the worktrees (cells edited in place, each drawn as an
   e-summary) and an inspector that draws the selected cell as Fig. 1. *)
open! Core
open! Bonsai_web

module Action = struct
  type t = Model.action [@@deriving sexp, equal]
end

let component : Vdom.Node.t Bonsai.Computation.t =
  let open Bonsai.Let_syntax in
  let%sub state_and_inject =
    Bonsai.state_machine0
      (module Model.Model)
      (module Action)
      ~default_model:Model.initial
      ~apply_action:(fun ~inject:_ ~schedule_event:_ m a -> Model.apply_action m a)
  in
  let%arr m, inject = state_and_inject in
  Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "app" ] [ Bands.view ~inject m; Detail.view ~inject m ]
;;
