/* Primitives. These are not names: the surface reaches them through operators,
 * operator sections and list brackets, never through an identifier, so no
 * context can rebind them. */

type t =
  | Add
  | Sub
  | Mul
  | Eq
  | Lt
  | Cons
  | Nil;

let symbol =
  fun
  | Add => "+"
  | Sub => "-"
  | Mul => "*"
  | Eq => "=="
  | Lt => "<"
  | Cons => "::"
  | Nil => "[]";

let tag =
  fun
  | Add => 0
  | Sub => 1
  | Mul => 2
  | Eq => 3
  | Lt => 4
  | Cons => 5
  | Nil => 6;

/* Binding power of the infix forms. */
let prec =
  fun
  | Eq
  | Lt => 4
  | Cons => 5
  | Add
  | Sub => 6
  | Mul => 7
  | Nil => 0;

let right_assoc = p => p == Cons;
