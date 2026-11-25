# p33 — Open questions

Running list. Resolved entries are struck through in place with a date.

## Declared types

- **Bare constructors in expressions.** With an expected type (bidirectional checking), `Node l
  x r` could resolve against it, as patterns do against the scrutinee. But linking runs before
  checking, and a bare capitalized name is a free name there. Resolve in the checker instead (a
  free capitalized name checked against a declared type becomes its constructor)? What would
  that do to wiring and to "open names"?
- **Inference from patterns.** A `case` whose arms name constructors could tell inference which
  declaration the scrutinee is, if constructor names were unique to a declaration. They are not
  (identity is by structure). Is "the only declaration in scope with these constructors" a rule
  arbor wants?
- **Mutual recursion.** One entry declares one type. Two entries that name each other would be
  a cycle through wiring. A bundle (p22) of declarations, hashed together, or several types in
  one entry?
- **Merging declarations.** Two sides adding different constructors is a conflict on the whole
  declaration (finding 4). A declaration is a set of constructors, so the merge could union
  them, constructor by constructor, the way a namespace merges entry by entry. Is a declaration
  a term or a small namespace?
- **Conflicts hide from types.** A conflicted declaration makes every use of it gradual, with no
  marks. Should uses of a conflicted declaration be marked (as p31 asks for conflicted values)?
- **Arity in annotations.** A declared type applied to the wrong number of arguments outside a
  declaration silently unfolds to unknown. Mark it, which needs the declaration while checking
  annotations.

## Values and the host

- **Text.** Bytes are deterministic everywhere but wrong for display widths and non-ASCII
  slicing. Code points (as Hazel and Elm use) would need the same answer from native OCaml and
  js_of_ocaml.
- **Floating point.** Games will want it; fixed-point over 32-bit `Int` is the current answer.
  Is a deterministic float (or a fixed-point type) worth adding before p34's apps?
