# p19 — open questions

Running list. Answered items keep their entry with the answer.

## Should a synonym itself be content-addressed?

Today a synonym name is a plain string key into a side table (`Namespace.syns :
string → (params, body, source-text)`). It has no hash, no reverse index, and no
rename operation. Three consequences follow, and they make synonym names behave
unlike every other name in the system: exactly **one** name per synonym (a
definition can have many); "renaming" means redeclaring under a new name and
dropping the old; and the notation memo must be keyed by **name**, which is why a
redefinition has to forget it (`Namespace.forget_expansions` — without that, an old
type printed as `Box[Int]` after `Box` was redefined, and that text re-parsed to a
*different* type).

The reason there is nothing to address is real: `Ui[m]` denotes a function from
types to types, and every other name points at a `Definition.t` with bytes to hash.
But "therefore a synonym cannot be content-addressed" does not follow, and the two
things worth separating are:

- Hashing the type **function** means hashing a type-level lambda — a
  `Tnode.Lambda` plus kind rules, i.e. F-omega, which is exactly what the synonym
  exists to avoid.
- Hashing the **abbreviation** needs none of that. A synonym's body is a type with
  *n* free type variables, and that is already representable — nothing stops a
  `Tnode` tree from containing free `TVar(i)`. So a synonym could be a definition
  (a new `Definition.t` sort, or a `Tnode` case) holding `(arity, body)` with the
  parameters as de Bruijn `TVar`s, and expansion would be n-ary `subst_ty` rather
  than re-resolving surface syntax. No kinds, no type-level beta beyond
  substitution, still fully eliminated at resolution.

What that buys: synonym names go in `by_name` like everything else, so aliases and
renames work the way every other name works; the memo keys by **synonym hash**, so
it cannot go stale (a different body is a different hash, and a rename changes only
what prints); and the stored `src` text becomes unnecessary, because the body can
be pretty-printed instead of remembered verbatim.

What it costs, and why it is not obviously right: (a) it puts a definition in the
store whose only role is notation, which *revises* p19's finding — "notation is what
content addressing forgets" would become "notation is forgotten only if you decline
to address it"; (b) parameter names would be dropped and regenerated when printing,
like every other binder, so `type Ui[m]` and `type Ui[model]` would be the same
definition — consistent with the rest of the substrate, but a real change in what a
declaration's text means; and (c) the name would resolve to a hash whose definition
is *not a type*, so every site expecting `Definition.Type` gains a case, and "bound
but unusable bare" becomes a new failure mode to explain rather than the current
"not in the namespace at all."

## Can notation be recovered from a stored type without a memo?

`Pretty.ty` folds `Ui[Colour]` back from `Namespace.expansions`, which only knows
the expansions the resolver performed this session. A type that arrived by
instantiating a `forall` prints as its full unrolling.

A complete alternative exists and was deliberately not built: resolve each synonym
once against a *sentinel* type per parameter, keep the resulting skeleton, and fold
a target type by first-order matching against it (collecting what sits where the
sentinels are, unshifting by the number of binders crossed, and requiring the
collected arguments to agree). That is a decision procedure over the stored bytes
rather than a cache, so it would answer for types this session never resolved. It
is ~50 lines with real de Bruijn subtlety, for a printing nicety. Worth doing if a
successor makes synonyms load-bearing in more than one place.

## What is the right unit for "a vocabulary" as a first-class thing?

Right now a vocabulary is a *convention*: a synonym named `Ui`, a set of tag names,
and an interface that knows them. `Rich_editor` takes `~vocab` so a second one can
coexist, but nothing ties the datatype, its constructors and its renderer together
as an object the substrate can see. A module (a sig with a `type ui` member and the
constructors as values) is the obvious candidate — but a *renderer* is host code,
so the bundle is inherently half in the store and half out. Is there a useful thing
to name for the half that is in?

## Should a new primitive widget be able to describe its own rendering?

A vocabulary extension type-checks and evaluates but draws as a named placeholder.
The next step down would be a *primitive drawing* vocabulary (boxes, text, fills,
pointer events) in the store, with today's widgets defined over it — pushing the
host boundary further down without removing it. That is roughly "arbor gets a
retained-mode scene graph", and it trades a small fixed widget vocabulary for a
small fixed *graphics* vocabulary. Whether that is a better place for the line to
sit is a real question, not a rhetorical one.

## Does the fold-into-a-function idiom mean lists need destructuring?

`Tab.setAt` and `Tab.removeAt` fold into a function of the index and apply it to
`0`, because `fold` is the only list eliminator. It works, it is even elegant, and
it is unreadable to anyone meeting it for the first time. The alternatives are a
`case` on a list (`nil`/`cons` patterns — a second elimination form, or lists as an
ordinary variant over `Mu`, which p19 can now express) or an indexed fold in the
substrate. Note that **lists could now be a library**: `mu w. variant { lnil: Int,
lcons: { hd: a, tl: w } }` — the `List`/`Nil`/`Cons`/`Fold` nodes may be as
retirable as the widget nodes were.

## Is `Str` too primitive to be useful?

`++` and `==` only. No length, no slicing, no `Int` conversion — so a text cell
cannot be validated or parsed inside arbor, and the table editor cannot turn a typed
string into a number. A minimal set (`length`, `sub`, `to_int`, `of_int`) would be
four more prims; a better answer might be that strings are lists of characters and
need a `Char`.

## What replaces `Bool -> m` for a button?

The button's handler is `Bool -> m`, invoked with `true`, because there is no
`Unit`. A one-element type is nearly free (`variant { unit: … }` needs a payload;
an empty record `{}` might do it if the parser allowed one) and would make the
signature honest. Worth checking whether `{}` parses and whether an empty
`Tnode.Record([])` behaves.

## Do the tag names belong in the namespace at all?

`Ui_vocab.decode` dispatches on the *name* a label is bound to, so renaming
`uslider` in the namespace breaks the renderer — a namespace edit with a semantic
consequence, which is exactly what the label sort was supposed to prevent. The
alternative is for an interface to resolve the names it cares about *once* and keep
the label hashes, which is what the rich-editor protocol effectively does through
its cache. Cheap to change; worth deciding deliberately rather than by default.

## Answered: is the widget vocabulary expressible in the language?

**Yes**, and the missing piece was smaller than expected: not higher-kinded
quantification but a type-level *alias*. See `00-scope.md` findings 1–3 and
`decisions.md` (2026-08-04, "The widget vocabulary moves into the store").
