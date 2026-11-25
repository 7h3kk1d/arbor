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
  | Mod;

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
  | Mod => "%";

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
  | Mod => 9;

/* Binding power of the infix forms. */
let prec =
  fun
  | Eq
  | Lt => 4
  | Cons => 5
  | Add
  | Sub
  | Concat => 6
  | Mul
  | Div
  | Mod => 7;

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
  | Concat => (Ty.Text, Ty.Text, Ty.Text)
  | Cons => (Ty.Unknown, Ty.Unknown, Ty.Unknown); /* never typed as a primitive */
