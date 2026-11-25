/* Primitives. These are not names: the surface reaches them through operators
 * and operator sections, never through an identifier, so no context can
 * rebind them.
 *
 * p31: `::` is lexed as an operator but desugars to the `Cons` form (it is
 * polymorphic, and the checker types it structurally); the binary arithmetic,
 * comparison and text operators stay primitives with fixed monomorphic
 * types. */

type t =
  | Add
  | Sub
  | Mul
  | Eq
  | Lt
  | Concat
  | Cons
  | Div /* p33 */
  | Mod
  /* after phase 8: on Float, written +. -. *. /. <. */
  | FAdd
  | FSub
  | FMul
  | FDiv
  | FLt;

let symbol =
  fun
  | Add => "+"
  | Sub => "-"
  | Mul => "*"
  | Eq => "=="
  | Lt => "<"
  | Concat => "++"
  | Cons => "::"
  | Div => "/"
  | Mod => "%"
  | FAdd => "+."
  | FSub => "-."
  | FMul => "*."
  | FDiv => "/."
  | FLt => "<.";

let tag =
  fun
  | Add => 0
  | Sub => 1
  | Mul => 2
  | Eq => 3
  | Lt => 4
  | Cons => 5
  | Concat => 7
  | Div => 8
  | Mod => 9
  | FAdd => 10
  | FSub => 11
  | FMul => 12
  | FDiv => 13
  | FLt => 14;

/* Binding power of the infix forms. */
let prec =
  fun
  | Eq
  | Lt
  | FLt => 4
  | Cons => 5
  | Add
  | Sub
  | FAdd
  | FSub
  | Concat => 6
  | Mul
  | Div
  | Mod
  | FMul
  | FDiv => 7;

let right_assoc = p => p == Cons || p == Concat;

/* argument and result types of a binary primitive */
let signature: t => (Ty.t, Ty.t, Ty.t) =
  fun
  | Add
  | Sub
  | Mul
  | Div
  | Mod => (Ty.Nat, Ty.Nat, Ty.Nat)
  | Eq
  | Lt => (Ty.Nat, Ty.Nat, Ty.Bool)
  | FAdd
  | FSub
  | FMul
  | FDiv => (Ty.Float, Ty.Float, Ty.Float)
  | FLt => (Ty.Float, Ty.Float, Ty.Bool)
  | Concat => (Ty.Text, Ty.Text, Ty.Text)
  | Cons => (Ty.Unknown, Ty.Unknown, Ty.Unknown); /* never typed as a primitive */
